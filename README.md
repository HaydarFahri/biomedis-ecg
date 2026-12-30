# Biomedis ECG & Respiration Monitor (ESP32 + ADS1292R + AI Skrining)

Proyek monitor **EKG (ECG) & Respirasi** berbasis **ESP32 DevKit v1** dan sensor **ADS1292R**, dilengkapi:
1. **PCB 1-Layer Manual Etching (100 × 80 mm)** tanpa jumper & tanpa LCD onboard (`pcb/`).
2. **Firmware ESP32** mode Wi-Fi Access Point tanpa LCD dengan filter notch 50 Hz PLN (`firmware/IoT_ECG_Monitor/`).
3. **Dashboard AI Skrining Awal Puskesmas/Klinik** berbasis Flask + model Machine Learning 2-Tahap (`ai_skrining/`):
   - **Tahap 1:** Klasifikasi detak EKG 5-kelas AAMI (MIT-BIH Arrhythmia, akurasi 97.72%).
   - **Tahap 2:** Penilaian risiko kardiopulmoner multimodal (EKG + Respirasi, akurasi 99.67%).

---

## Struktur Repositori

```text
biomedisecg/
├── firmware/
│   └── IoT_ECG_Monitor/       # Kode Arduino ESP32 (USE_TFT_LCD = 0, Notch 50 Hz)
├── ai_skrining/
│   ├── app_skrining.py        # Web Dashboard Skrining (Flask)
│   ├── train_ecg_ai.ipynb     # Notebook training model AI (MIT-BIH + Multimodal)
│   ├── templates/index.html   # Tampilan UI Monitor Klinis
│   ├── models/                # Model AI hasil training (.joblib)
│   └── requirements.txt       # Daftar library Python
└── pcb/
    ├── PCB_PCB_bioemdis_2.json          # File PCB 1-Layer EasyEDA Standard
    ├── SCH_bioemdis_UPDATE_SOKET.json   # File Skematik EasyEDA Standard
    ├── Panduan_Solder_PCB_bioemdis_2.png
    └── Panduan_Solder_PCB_bioemdis_2.pdf
```

---

## Pemetaan Pin Hardware (ESP32 ↔ ADS1292R)

Semua sinyal digital melalui resistor seri **100 Ω (1/4W)**:

| Fungsi | ESP32 (`U1`) | Resistor | ADS1292R (`U2`) |
|---|---|---|---|
| **SCK** | `D14` | `R9` | Pin 5 (`SCK`) |
| **MOSI** | `D13` | `R7` | Pin 7 (`MOSI`) |
| **MISO** | `D35` | `R8` | Pin 6 (`MISO`) |
| **CS** | `D27` | `R6` | Pin 8 (`!CS`) |
| **DRDY** | `D34` | `R5` | Pin 9 (`!DRDY`) |
| **START** | `D25` | `R4` | Pin 10 (`START`) |
| **RESET / PWDN** | `D26` | `R3` | Pin 11 (`!PWDN`) |

---

## Cara Menjalankan

### 1. Upload Firmware ESP32
1. Buka `firmware/IoT_ECG_Monitor/IoT_ECG_Monitor.ino` di Arduino IDE.
2. Pilih board **DOIT ESP32 DEVKIT V1** (tidak perlu install `TFT_eSPI` karena `USE_TFT_LCD = 0`).
3. Upload ke ESP32.
4. Hubungkan laptop/HP ke Wi-Fi **`ECG-Monitor`** (password: **`ecg12345`**), lalu buka `http://192.168.4.1`.

### 2. Jalankan Dashboard AI Skrining di Laptop
```bash
cd ai_skrining
python -m venv .venv
.venv\Scripts\activate
pip install -r requirements.txt
python app_skrining.py
```
Buka `http://127.0.0.1:5000` di browser.

> **Catatan Dataset:** File CSV MIT-BIH (`mitbih_train.csv` & `mitbih_test.csv`) tidak disertakan di repo karena berukuran >100 MB. Jika ingin melatih ulang model lewat `train_ecg_ai.ipynb`, unduh dataset *ECG Heartbeat Categorization Dataset* dari Kaggle dan letakkan di `ai_skrining/data/`.
