#ifndef SETTINGS_H
#define SETTINGS_H

/*
  settings.h - Wi-Fi, pins, sample rate, filters, and display scale.

  Sinkron dengan PCB 1-Layer Terbaru (PCB_PCB_bioemdis_2.json, 100x80 mm, Tanpa LCD):
    ESP32 D14 -> R9 (100R) -> ADS1292R Pin 5  (SCK)
    ESP32 D13 -> R7 (100R) -> ADS1292R Pin 7  (MOSI)
    ESP32 D35 -> R8 (100R) -> ADS1292R Pin 6  (MISO)
    ESP32 D27 -> R6 (100R) -> ADS1292R Pin 8  (!CS)
    ESP32 D34 -> R5 (100R) -> ADS1292R Pin 9  (!DRDY)
    ESP32 D25 -> R4 (100R) -> ADS1292R Pin 10 (START)
    ESP32 D26 -> R3 (100R) -> ADS1292R Pin 11 (!PWDN/RESET)

  Mode saat ini: USE_TFT_LCD = 0 (tanpa LCD, akses via Wi-Fi AP "ECG-Monitor" / pass "ecg12345"
  di http://192.168.4.1 atau sambungkan ke Dashboard AI Skrining di laptop).

  Included from the sketch. This file is not a separate program.
*/

#include <stdint.h>

// 0 = Tanpa LCD (hanya Web Dashboard via Wi-Fi, tidak perlu install/setting TFT_eSPI)
// 1 = Pakai LCD ILI9488 3.5" SPI (aktifkan kembali kalau LCD sudah dipasang)
#define USE_TFT_LCD 0

namespace cfg {
  constexpr int ADS_SCLK = 14, ADS_MOSI = 13, ADS_MISO = 35;
  constexpr int ADS_CS = 27, ADS_DRDY = 34, ADS_START = 25, ADS_RESET = 26;

  // Kosongkan WIFI_SSID ("") agar ESP32 membuat hotspot sendiri: "ECG-Monitor" (pass: ecg12345)
  // Lalu hubungkan HP/Laptop ke Wi-Fi "ECG-Monitor" dan buka http://192.168.4.1 di browser.
  constexpr const char* WIFI_SSID = "";
  constexpr const char* WIFI_PASSWORD = "";
  constexpr const char* WIFI_AP_SSID = "ECG-Monitor";
  constexpr const char* WIFI_AP_PASSWORD = "ecg12345";
  constexpr int WEB_TRACE = 512;
  constexpr uint32_t ADS_SPI_HZ = 500000; // Register access <= 2*fCLK; fCLK=512 kHz.
  constexpr uint32_t SPI_MARGIN_US = 20;  // Exceeds 4*tCLK at the specified internal clock.
  constexpr uint32_t SAMPLE_HZ = 500;
  constexpr uint32_t PERIOD_US = 1000000 / SAMPLE_HZ;
  constexpr uint32_t MAX_READ_LATENCY_US = 1000;
  constexpr uint32_t NO_FRAME_TIMEOUT_US = 250000;
  constexpr uint32_t REG_AUDIT_INTERVAL_US = 2000000;
  constexpr uint8_t MAX_AUTO_RECOVERIES = 3; // Total per boot/manual R, not endless retries.
  constexpr bool START_BY_OPCODE = false; // false: physical START high; true: opcode, pin low.
  // Internal square-wave test; no displayed patient values.
  constexpr bool STARTUP_SELF_TEST = true;
  constexpr uint32_t SELF_TEST_MS = 4000;
  // Used only when a connected patient disturbs the 1 mV square wave.
  constexpr uint32_t SHORT_TEST_MS = 1500;
  // ~1.2 mV at gain 6. A leaked electrode signal is far larger.
  constexpr int32_t SHORT_MAX_PP = 25000;
  constexpr int32_t SHORT_MAX_ABS = 200000;

  // Board-dependent analog settings: verify against your actual CJMCU circuitry.
  constexpr bool RESP_ENABLED = true;
  constexpr uint8_t RESP_PHASE_CODE = 12; // 135 degrees at 32 kHz; not universal calibration.
  constexpr uint8_t CH1SET = 0x00;        // CH1 normal inputs, gain 6.
  constexpr uint8_t CH2SET = 0x00;        // CH2 normal inputs, gain 6.
  constexpr float VREF_V = 2.42f;
  constexpr float GAIN1 = 6.0f, GAIN2 = 6.0f;
  constexpr float UV_PER_COUNT1 = VREF_V * 1.0e6f / (GAIN1 * 8388608.0f);
  constexpr float UV_PER_COUNT2 = VREF_V * 1.0e6f / (GAIN2 * 8388608.0f);
  constexpr uint8_t ECG_LEAD_MASK = 0x0C; // CH2P + CH2N only. Not RLD/CH1 continuity.
  // LOFF: COMP_TH=95%/5%, bit4 must be 1, ILEAD_OFF=22 nA, DC. 6 nA left an open jack inside the window.
  constexpr uint8_t LOFF_CFG = 0x14;
  constexpr float NOTCH_HZ = 50.0f; // 50.0f untuk listrik Indonesia (PLN 50 Hz); 0 disables.

  // Engineering heuristics, NOT medical alarm thresholds. Validate on a simulator.
  constexpr float ECG_MIN_PP_UV = 100.0f;
  constexpr float ECG_MAX_PP_UV = 6000.0f;
  constexpr float ECG_MAX_HF_RMS_UV = 250.0f;
  constexpr float QRS_MIN_PEAK_UV = 60.0f;
  constexpr float RESP_MIN_RMS_UV = 5.0f;
  constexpr float RESP_MAX_RMS_UV = 20000.0f;
  constexpr uint64_t ECG_WARMUP_US = 3000000;
  constexpr uint64_t RESP_WARMUP_US = 8000000;
  constexpr int32_t CLIP_CODE = 0x780000;

  // Preserve the finalized ILI9488 layout and display bus speed.
  constexpr int SCREEN_W = 480, SCREEN_H = 320;
  constexpr int PLOT_X = 15, PLOT_Y = 80, PLOT_W = 300, PLOT_H = 170;
  constexpr int SIDE_X = 330, SIDE_W = 142;
  constexpr int HEART_Y = 48, RESP_Y = 132, VITAL_H = 80;
  constexpr int RR_Y = 216, LEAD_Y = 243, SMALL_H = 23;
  constexpr float ECG_PIXELS_PER_UV = 0.0875f; // 1.25x the previous 0.070 trace scale.
  constexpr float ECG_POLARITY = 1.0f;
  constexpr uint32_t PLOT_DECIMATION = 4; // 125 points/s; chart advances by received points.
  constexpr uint32_t RENDER_INTERVAL_MS = 96;
  constexpr int16_t PLOT_GAP = INT16_MIN;
  constexpr uint16_t PLOT_QUEUE_SIZE = 512;
  constexpr uint8_t VITAL_FONT = 7;
  static_assert(CH1SET == 0x00 && CH2SET == 0x00 && GAIN1 == 6.0f && GAIN2 == 6.0f,
                "This audited profile requires gain 6 on both channels; update scaling/calibration "
                "together.");
  static_assert(NOTCH_HZ == 0.0f || NOTCH_HZ == 50.0f || NOTCH_HZ == 60.0f,
                "Notch: choose 0, 50 or 60 Hz");
  static_assert(RESP_PHASE_CODE <= 15, "Invalid respiration phase code");
  static_assert(ADS_SPI_HZ <= 1000000, "Keep ADS register SPI within the internal-clock limit");
  static_assert(PLOT_DECIMATION > 0 && SAMPLE_HZ % PLOT_DECIMATION == 0, "Invalid plot decimation");
} // namespace cfg

#endif // SETTINGS_H
