# AI Skrining Awal EKG & Respirasi (Puskesmas / Klinik)

Folder ini berisi **Jupyter Notebook** untuk melatih model AI klasifikasi detak jantung (MIT-BIH Arrhythmia 125 Hz) dan **Dashboard Web Skrining** yang terhubung langsung ke ESP32 (`ADS1292R`).

## 1. Aktifkan Virtual Environment (`.venv`)
Virtual environment Python 3.12 sudah dibuat di `.venv/`. Untuk mengaktifkannya di PowerShell:
```powershell
cd c:\biomedis\ADS1292R_ECG_Monitor_Wide\ai_skrining
.\.venv\Scripts\Activate.ps1
```
*(Jika perlu install ulang library: `pip install -r requirements.txt`)*

## 2. Siapkan Dataset MIT-BIH (Kaggle)
1. Download **`ECG Heartbeat Categorization Dataset`** dari Kaggle (`mitbih_train.csv` dan `mitbih_test.csv`).
2. Taruh kedua file CSV tersebut ke dalam folder `data/`:
   - `data/mitbih_train.csv`
   - `data/mitbih_test.csv`
*(Kalau belum sempat download, notebook tetap bisa dijalankan memakai data sintetis 125 Hz untuk uji coba.)*

## 3. Training Model AI di Jupyter Notebook
```powershell
jupyter notebook train_ecg_ai.ipynb
```
Jalankan semua cell (**Run All**) → menghasilkan:
- `models/ecg_mitbih_model.joblib` (model AI siap pakai)
- `models/confusion_matrix.png` (grafik evaluasi untuk laporan)

## 4. Jalankan Dashboard Skrining Puskesmas
```powershell
python app_skrining.py
```
Lalu buka **`http://127.0.0.1:5000`** di browser laptop:
- **Mode Simulasi:** langsung bisa dicoba sekarang dengan 3 skenario pasien (Normal / Waspada / Kritis).
- **Mode ESP32 Live:** sambungkan Wi-Fi laptop ke **`ECG-Monitor`** (`ecg12345`), pilih **ESP32 Live (`192.168.4.1`)**, lalu klik **Mulai Skrining** (30/60 detik).
