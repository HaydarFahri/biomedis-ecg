import csv
import io
import math
import os
import time
from collections import Counter, deque

import joblib
import numpy as np
import pandas as pd
import requests
from flask import Flask, Response, jsonify, render_template, request
from scipy.signal import find_peaks

app = Flask(__name__)

BASE_DIR = os.path.dirname(os.path.abspath(__file__))
MODEL_PATH = os.path.join(BASE_DIR, "models", "ecg_mitbih_model.joblib")
RISK_MODEL_PATH = os.path.join(BASE_DIR, "models", "risk_multimodal_model.joblib")
TEST_CSV = os.path.join(BASE_DIR, "data", "mitbih_test.csv")

CLASS_NAMES = {
    0: "N (Normal)",
    1: "S (Supraventricular)",
    2: "V (Ventricular / PVC)",
    3: "F (Fusion)",
    4: "Q (Unknown / Paced)",
}

# Global state
model_bundle = None
risk_bundle = None
sim_bank = {}  # class_id -> list of real 187-sample MIT-BIH test beats
sim_stream = deque()
ecg_buffer = deque(maxlen=625)  # 5 seconds @ 125 Hz
esp_state = {"ep": 0, "seq": 0}
sim_phase = 0.0
sim_beat_idx = 0
last_rpeak_sample_idx = 0
total_samples_seen = 0

# Active screening session state
session_state = {
    "active": False,
    "started_at": 0.0,
    "duration_sec": 30,
    "patient": {"nama": "", "rm": "", "umur": "", "keluhan": ""},
    "beats": [],          # list of (class_id, confidence)
    "hr_samples": [],
    "rpm_samples": [],
    "raw_trace": [],      # recorded 125 Hz trace for CSV export & report snapshot
    "last_beat_time": 0.0,
}


def load_ai_model():
    global model_bundle, risk_bundle, sim_bank
    if os.path.exists(MODEL_PATH):
        model_bundle = joblib.load(MODEL_PATH)
        print(f"[AI-1] ECG Model loaded: {MODEL_PATH} ({model_bundle.get('dataset_source')})")
    else:
        model_bundle = None
        print("[AI-1] Model EKG belum dilatih. Jalankan train_ecg_ai.ipynb terlebih dahulu.")

    if os.path.exists(RISK_MODEL_PATH):
        risk_bundle = joblib.load(RISK_MODEL_PATH)
        print(f"[AI-2] Multimodal Risk Model loaded: {RISK_MODEL_PATH} (Acc={risk_bundle.get('test_accuracy',0)*100:.2f}%)")
    else:
        risk_bundle = None

    # Load a small pool of real MIT-BIH test beats for realistic clinical simulation
    if os.path.exists(TEST_CSV):
        try:
            df = pd.read_csv(TEST_CSV, header=None)
            X = df.iloc[:, :187].values.astype(np.float32)
            y = df.iloc[:, 187].values.astype(int)
            for cls in range(5):
                idxs = np.where(y == cls)[0][:60]
                if len(idxs) > 0:
                    sim_bank[cls] = X[idxs]
            print(f"[SIM] Loaded real MIT-BIH test beats for simulation: { {k: len(v) for k, v in sim_bank.items()} }")
        except Exception as e:
            print("[SIM] Could not load mitbih_test.csv for simulation:", e)


def extract_mitbih_beat(arr: np.ndarray, r_start: int, r_next: int):
    """Segment 1 beat starting at R-peak (index 0), normalize 0..1, and zero-pad to 187 samples (exact MIT-BIH Kaggle format)."""
    rr = max(35, min(160, r_next - r_start))
    seg_len = min(187, int(round(rr * 0.92)), len(arr) - r_start)
    if seg_len < 30:
        return None
    seg = arr[r_start : r_start + seg_len].astype(np.float32)
    seg = (seg - seg.min()) / (seg.max() - seg.min() + 1e-8)
    out = np.zeros(187, dtype=np.float32)
    out[:seg_len] = seg
    return out


def classify_beat(window_187: np.ndarray, sim_preset: str = None):
    """Classify a 187-sample (125 Hz) MIT-BIH aligned ECG beat."""
    w = np.asarray(window_187, dtype=np.float32)
    if len(w) != 187:
        out = np.zeros(187, dtype=np.float32)
        n = min(187, len(w))
        out[:n] = w[:n]
        w = out

    if model_bundle is not None:
        clf = model_bundle["model"]
        probs = clf.predict_proba(w.reshape(1, -1))[0]
        cls = int(np.argmax(probs))
        conf = float(probs[cls])
        return cls, conf

    if sim_preset == "kritis":
        return (2, 0.91) if (sim_beat_idx % 2 == 0) else (1, 0.84)
    if sim_preset == "waspada":
        return (2, 0.88) if (sim_beat_idx % 4 == 0) else (0, 0.94)
    return (0, 0.97)


def compute_triage(bpm: int, rpm: int, beat_counts: Counter):
    """Compute Puskesmas Triage (HIJAU / KUNING / MERAH) using Stage-2 Multimodal AI (ECG + Respiration + PRQ) + clinical guardrails."""
    total_beats = sum(beat_counts.values())
    abnormal_beats = total_beats - beat_counts.get(0, 0)
    pct_normal = (beat_counts.get(0, 0) / total_beats * 100.0) if total_beats > 0 else 100.0
    pct_pvc = (beat_counts.get(2, 0) / total_beats * 100.0) if total_beats > 0 else 0.0
    pct_sve = (beat_counts.get(1, 0) / total_beats * 100.0) if total_beats > 0 else 0.0
    abn_ratio = (abnormal_beats / total_beats) if total_beats > 0 else 0.0
    prq = round(bpm / max(rpm, 1), 2) if (bpm > 0 and rpm > 0) else 0.0

    # Stage-2 Multimodal AI prediction (ECG + HR + Respiration + PRQ)
    ai_risk_level = None
    ai_risk_conf = None
    if risk_bundle is not None and bpm > 0 and rpm > 0:
        feats = np.array([[float(bpm), float(rpm), float(prq), pct_normal, pct_pvc, pct_sve]], dtype=np.float32)
        probs = risk_bundle["model"].predict_proba(feats)[0]
        pred_cls = int(np.argmax(probs))
        ai_risk_level = ["HIJAU", "KUNING", "MERAH"][pred_cls]
        ai_risk_conf = round(float(probs[pred_cls]) * 100.0, 1)

    reasons = []
    rule_level = "HIJAU"

    # Clinical safety guardrails (NEWS2/MEWS + AAMI)
    if bpm > 0 and (bpm >= 130 or bpm <= 45):
        rule_level = "MERAH"
        reasons.append(f"Denyut jantung ekstrem ({bpm} BPM)")
    if rpm > 0 and (rpm >= 28 or rpm <= 8):
        rule_level = "MERAH"
        reasons.append(f"Laju napas kritis ({rpm} RPM)")
    if total_beats >= 5 and (pct_pvc >= 25.0 or abn_ratio >= 0.35):
        rule_level = "MERAH"
        reasons.append(f"Proporsi detak aritmia tinggi ({abn_ratio*100:.0f}%)")

    if rule_level != "MERAH":
        if bpm > 0 and (bpm > 100 or bpm < 60):
            rule_level = "KUNING"
            reasons.append("Takikardia ringan" if bpm > 100 else "Bradikardia ringan")
        if rpm > 0 and (rpm > 20 or rpm < 12):
            rule_level = "KUNING"
            reasons.append("Takipnea ringan" if rpm > 20 else "Bradipnea ringan")
        if total_beats >= 4 and abn_ratio >= 0.10:
            rule_level = "KUNING"
            reasons.append(f"Terdeteksi detak ektopik ({abnormal_beats}/{total_beats} detak)")
        if prq > 0 and (prq < 2.5 or prq > 7.5):
            rule_level = "KUNING"
            reasons.append(f"Rasio HR/RR (PRQ={prq}) di luar rentang normal")

    # Combine Stage-2 AI and clinical guardrails (take the higher safety priority)
    rank = {"HIJAU": 0, "KUNING": 1, "MERAH": 2}
    level = rule_level
    if ai_risk_level and rank[ai_risk_level] > rank[level]:
        level = ai_risk_level

    if level == "HIJAU":
        rec = "Irama jantung & pola respirasi dalam batas normal. Lanjutkan pemeriksaan rutin."
        if not reasons:
            reasons.append("HR, Respirasi, PRQ, dan morfologi EKG normal")
    elif level == "KUNING":
        rec = "Perlu evaluasi lanjutan oleh Dokter Umum Puskesmas dan pemantauan ulang."
    else:
        rec = "PRIORITAS: Segera evaluasi Dokter & pertimbangkan rujukan EKG 12-lead ke Rumah Sakit."

    return {
        "level": level,
        "reasons": reasons,
        "recommendation": rec,
        "abnormal_pct": round(abn_ratio * 100, 1),
        "total_beats": total_beats,
        "prq": prq,
        "ai_risk_level": ai_risk_level,
        "ai_risk_conf": ai_risk_conf,
    }


def generate_sim_chunk(preset: str, n_samples: int = 25):
    """Generate realistic 125 Hz ECG chunk using real MIT-BIH test beats when available."""
    global sim_phase, sim_beat_idx
    if preset == "kritis":
        bpm, rpm = 136, 29
    elif preset == "waspada":
        bpm, rpm = 108, 22
    else:
        bpm, rpm = 74, 16

    # Prefer streaming real MIT-BIH test beats if loaded
    if 0 in sim_bank and 2 in sim_bank:
        rr_samples = max(45, int(round(125.0 * 60.0 / bpm)))
        while len(sim_stream) < n_samples:
            sim_beat_idx += 1
            if preset == "kritis":
                cls = 2 if (sim_beat_idx % 2 == 0) else (1 if (sim_beat_idx % 3 == 0 and 1 in sim_bank) else 0)
            elif preset == "waspada":
                cls = 2 if (sim_beat_idx % 4 == 0) else 0
            else:
                cls = 0
            pool = sim_bank.get(cls, sim_bank[0])
            beat = pool[sim_beat_idx % len(pool)]
            # Find active (non-zero-padded) length of MIT-BIH beat
            nz = np.nonzero(beat > 1e-4)[0]
            active_len = int(nz[-1]) + 1 if len(nz) > 20 else rr_samples
            take = min(active_len, rr_samples)
            for v in beat[:take]:
                sim_stream.append(round(float(v) * 100.0, 2))
            # Pad baseline if beat shorter than rr_samples
            base_v = float(beat[take - 1]) * 100.0 if take > 0 else 20.0
            for _ in range(max(0, rr_samples - take)):
                sim_stream.append(round(base_v, 2))
        out = [sim_stream.popleft() for _ in range(n_samples)]
        return out, bpm, rpm, int(60000 / bpm)

    # Synthetic fallback
    beat_period = 60.0 / bpm
    dt = 1.0 / 125.0
    out = []
    for _ in range(n_samples):
        sim_phase += dt
        if sim_phase >= beat_period:
            sim_phase -= beat_period
            sim_beat_idx += 1
        t = sim_phase / beat_period
        val = (
            0.12 * math.exp(-((t - 0.18) / 0.035) ** 2)
            - 0.15 * math.exp(-((t - 0.27) / 0.014) ** 2)
            + 1.00 * math.exp(-((t - 0.30) / 0.016) ** 2)
            - 0.22 * math.exp(-((t - 0.33) / 0.015) ** 2)
            + 0.28 * math.exp(-((t - 0.56) / 0.065) ** 2)
        )
        out.append(round((val + float(np.random.normal(0, 0.018))) * 60.0, 2))
    return out, bpm, rpm, int(60000 / bpm)


def detect_and_classify_latest_beat(sim_preset: str = None):
    """R-peak detector aligned to exact MIT-BIH Kaggle format (R-peak at index 0, zero-padded to 187)."""
    global last_rpeak_sample_idx
    if len(ecg_buffer) < 220:
        return None
    arr = np.array(ecg_buffer, dtype=np.float32)
    buf_start_idx = total_samples_seen - len(arr)

    # Adaptive R-peak detection (min distance 42 samples = ~336ms -> up to 178 BPM)
    p_min, p_max = float(np.min(arr)), float(np.max(arr))
    if p_max - p_min < 8.0:
        return None
    height_thr = p_min + 0.65 * (p_max - p_min)
    peaks, _ = find_peaks(arr, height=height_thr, distance=42)
    if len(peaks) < 2:
        return None

    r_prev = int(peaks[-2])
    r_curr = int(peaks[-1])
    abs_r_prev = buf_start_idx + r_prev
    if abs_r_prev <= last_rpeak_sample_idx:
        return None

    beat_187 = extract_mitbih_beat(arr, r_prev, r_curr)
    if beat_187 is None:
        return None
    last_rpeak_sample_idx = abs_r_prev
    return classify_beat(beat_187, sim_preset=sim_preset)


@app.route("/")
def index():
    return render_template("index.html")


@app.route("/api/status")
def api_status():
    return jsonify({
        "model_loaded": model_bundle is not None,
        "dataset_source": model_bundle.get("dataset_source") if model_bundle else "Belum dilatih (Mode Fallback)",
        "model_accuracy": round(model_bundle.get("test_accuracy", 0.0) * 100, 2) if model_bundle else None,
        "risk_model_loaded": risk_bundle is not None,
        "risk_model_accuracy": round(risk_bundle.get("test_accuracy", 0.0) * 100, 2) if risk_bundle else None,
    })


@app.route("/api/session/start", methods=["POST"])
def api_session_start():
    body = request.get_json(force=True, silent=True) or {}
    session_state["active"] = True
    session_state["started_at"] = time.time()
    session_state["duration_sec"] = int(body.get("duration", 30))
    session_state["patient"] = {
        "nama": body.get("nama", "Pasien Tanpa Nama"),
        "rm": body.get("rm", "-"),
        "umur": body.get("umur", "-"),
        "keluhan": body.get("keluhan", "-"),
    }
    session_state["beats"] = []
    session_state["hr_samples"] = []
    session_state["rpm_samples"] = []
    session_state["raw_trace"] = []
    return jsonify({"ok": True})


@app.route("/api/session/stop", methods=["POST"])
def api_session_stop():
    session_state["active"] = False
    return jsonify({"ok": True})


@app.route("/api/poll")
def api_poll():
    mode = request.args.get("mode", "sim")
    esp_ip = request.args.get("ip", "192.168.4.1").strip()
    sim_preset = request.args.get("preset", "normal")

    connected = True
    note = "Simulasi aktif"
    samples = []
    bpm, rpm, rr_ms = 0, 0, 0

    if mode == "esp32":
        try:
            url = f"http://{esp_ip}/live?ep={esp_state['ep']}&seq={esp_state['seq']}"
            r = requests.get(url, timeout=1.2)
            d = r.json()
            esp_state["ep"] = d.get("ep", 0)
            esp_state["seq"] = d.get("seq", 0)
            samples = [float(v) for v in d.get("y", []) if v is not None]
            bpm = int(d.get("bpm", 0))
            rpm = int(d.get("rpm", 0))
            rr_ms = int(d.get("rr", 0))
            note = d.get("note", "Terhubung ESP32")
            if d.get("leads", 0) == 1:
                note = "LEADS OFF — periksa elektroda"
        except Exception as e:
            connected = False
            note = f"Tidak terhubung ke ESP32 ({esp_ip})"
    else:
        samples, bpm, rpm, rr_ms = generate_sim_chunk(sim_preset, n_samples=25)

    global total_samples_seen
    for v in samples:
        ecg_buffer.append(v)
        total_samples_seen += 1

    # Beat classification
    beat_res = detect_and_classify_latest_beat(sim_preset=(sim_preset if mode == "sim" else None))
    last_beat = None
    if beat_res is not None:
        cls, conf = beat_res
        last_beat = {"class_id": cls, "label": CLASS_NAMES[cls], "confidence": round(conf * 100, 1)}
        if session_state["active"]:
            session_state["beats"].append((cls, conf))

    # Track session progress
    elapsed = 0.0
    if session_state["active"]:
        elapsed = time.time() - session_state["started_at"]
        if bpm > 0:
            session_state["hr_samples"].append(bpm)
        if rpm > 0:
            session_state["rpm_samples"].append(rpm)
        session_state["raw_trace"].extend(samples)
        if elapsed >= session_state["duration_sec"]:
            session_state["active"] = False
            elapsed = float(session_state["duration_sec"])

    counts = Counter(c for c, _ in session_state["beats"])
    avg_hr = int(round(np.mean(session_state["hr_samples"]))) if session_state["hr_samples"] else bpm
    avg_rpm = int(round(np.mean(session_state["rpm_samples"]))) if session_state["rpm_samples"] else rpm
    triage = compute_triage(avg_hr, avg_rpm, counts)

    return jsonify({
        "connected": connected,
        "note": note,
        "samples": samples,
        "bpm": bpm,
        "rpm": rpm,
        "rr_ms": rr_ms,
        "last_beat": last_beat,
        "session": {
            "active": session_state["active"],
            "elapsed": round(elapsed, 1),
            "duration": session_state["duration_sec"],
            "patient": session_state["patient"],
            "avg_hr": avg_hr,
            "avg_rpm": avg_rpm,
            "beat_counts": {CLASS_NAMES[k]: counts.get(k, 0) for k in range(5)},
            "triage": triage,
        },
    })


@app.route("/api/export/csv")
def api_export_csv():
    buf = io.StringIO()
    w = csv.writer(buf)
    p = session_state["patient"]
    w.writerow(["Nama", p.get("nama", ""), "No_RM", p.get("rm", ""), "Umur", p.get("umur", ""), "Keluhan", p.get("keluhan", "")])
    w.writerow(["sample_index", "time_sec_125hz", "ecg_value"])
    for idx, val in enumerate(session_state["raw_trace"]):
        w.writerow([idx, round(idx / 125.0, 4), val])
    return Response(
        buf.getvalue(),
        mimetype="text/csv",
        headers={"Content-Disposition": "attachment; filename=rekaman_ekg_skrining.csv"},
    )


if __name__ == "__main__":
    load_ai_model()
    print("\n=== Dashboard AI Skrining Puskesmas ===")
    print("Buka di browser: http://127.0.0.1:5000\n")
    app.run(host="127.0.0.1", port=5000, debug=False)
