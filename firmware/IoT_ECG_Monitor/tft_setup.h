#ifndef TFT_SETUP_H
#define TFT_SETUP_H

#define USER_SETUP_ID 100

#define ILI9488_DRIVER

#define TFT_MISO 19
#define TFT_MOSI 23
#define TFT_SCLK 18

#define TFT_CS   33
#define TFT_DC   32
#define TFT_RST   4

#define LOAD_GLCD
#define LOAD_FONT2
#define LOAD_FONT4
#define LOAD_FONT6
#define LOAD_FONT7
#define LOAD_FONT8
#define LOAD_GFXFF
#define SMOOTH_FONT

// Use slow SPI first for debugging
#define SPI_FREQUENCY 10000000

#define SPI_READ_FREQUENCY 10000000

#endif

/*
  Everything above is the ILI9488 pin setup. The TFT_eSPI library includes
  this file by itself and must see only those macros.

  The screen program below is compiled when the sketch defines
  TFT_DISPLAY_CODE after including TFT_eSPI.h.
*/

#ifdef TFT_DISPLAY_CODE
#ifndef TFT_DISPLAY_H
#define TFT_DISPLAY_H

#include "settings.h"
#include "ADS1292.h"
#include "webpage.h"
#include <WiFi.h>
#include <WebServer.h>
#if USE_TFT_LCD
#include <TFT_eSPI.h>

#if !defined(USER_SETUP_ID) || USER_SETUP_ID != 100 || !defined(ILI9488_DRIVER)
#error                                                                                             \
    "The working TFT setup was not loaded. Preserve tft_setup.h and your library setup selection."
#endif
#if TFT_SCLK != 18 || TFT_MOSI != 23 || TFT_MISO != 19 || TFT_CS != 33 || TFT_DC != 32 ||          \
    TFT_RST != 4
#error "TFT pins differ from the user's working setup."
#endif
#if SPI_FREQUENCY != 10000000
#error "Preserve the proven 10-MHz TFT setup."
#endif
#ifdef USE_HSPI_PORT
#error "TFT must use VSPI. HSPI is reserved for ADS1292R."
#endif
#ifndef LOAD_FONT7
#error "LOAD_FONT7 is needed by the finalized UI."
#endif
#endif // USE_TFT_LCD

namespace {
#if USE_TFT_LCD
  TFT_eSPI tft;
#endif
  WebServer http(80);
  int16_t webSmooth[cfg::WEB_TRACE];
  int16_t webNoisy[cfg::WEB_TRACE];
  uint32_t webSeq = 0, webEpoch = 1;
  char deviceIp[16] = "---";
  bool wifiIsAp = false;
  bool uiReady = false;
  Snapshot shown;
  bool shownOnce = false;
  uint32_t lastLogMs = 0;
  uint16_t bg, header, green, red, cyan, yellow, white, gray, card, cardAlt, lung;

  // -------------------------- Numeric LCD and web trace --------------------------
#if USE_TFT_LCD
  void text(const char* s, int x, int y, uint8_t font, uint16_t fg, uint16_t back) {
    tft.setTextSize(1);
    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(fg, back);
    tft.drawString(s, x, y, font);
  }

  void setupColors() {
    bg = tft.color565(3, 8, 14);
    header = tft.color565(8, 17, 28);
    green = tft.color565(0, 255, 105);
    red = tft.color565(255, 40, 55);
    cyan = tft.color565(0, 215, 255);
    yellow = tft.color565(255, 205, 40);
    white = tft.color565(240, 247, 250);
    gray = tft.color565(135, 155, 165);
    card = tft.color565(10, 23, 33);
    cardAlt = tft.color565(13, 29, 40);
    lung = tft.color565(255, 150, 180);
  }
#endif

  void copyIp(const IPAddress& ip) {
    snprintf(deviceIp, sizeof(deviceIp), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
  }

  void drawMessage(const char* line, const char* detail) {
#if USE_TFT_LCD
    tft.fillScreen(bg);
    tft.fillRect(0, 0, 480, 46, header);
    tft.fillRect(0, 0, 6, 46, green);
    text("ECG MONITOR", 16, 12, 4, white, header);
    text(line, 24, 130, 4, white, bg);
    text(detail, 24, 168, 2, cyan, bg);
#else
    Serial.printf("[INFO] %s: %s\n", line, detail);
#endif
  }

  void startNetwork() {
    WiFi.persistent(false);
    WiFi.setSleep(false);
    WiFi.setHostname("ecg-monitor");
    if (cfg::WIFI_SSID[0] != '\0') {
      drawMessage("JOINING Wi-Fi", cfg::WIFI_SSID);
      WiFi.mode(WIFI_STA);
      WiFi.begin(cfg::WIFI_SSID, cfg::WIFI_PASSWORD);
      uint32_t start = millis();
      while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
        delay(250);
        Serial.print('.');
      }
      Serial.println();
      if (WiFi.status() == WL_CONNECTED) {
        wifiIsAp = false;
        copyIp(WiFi.localIP());
        Serial.printf("[WIFI] connected  http://%s\n", deviceIp);
        return;
      }
      Serial.println("[WIFI] network join failed, starting access point");
      WiFi.disconnect(true);
      delay(100);
    }
    drawMessage("STARTING ACCESS POINT", cfg::WIFI_AP_SSID);
    WiFi.mode(WIFI_AP);
    if (!WiFi.softAP(cfg::WIFI_AP_SSID, cfg::WIFI_AP_PASSWORD)) {
      snprintf(deviceIp, sizeof(deviceIp), "NO WIFI");
      Serial.println("[WIFI] access point failed");
      return;
    }
    wifiIsAp = true;
    copyIp(WiFi.softAPIP());
    Serial.printf("[WIFI] join \"%s\" password \"%s\"\n", cfg::WIFI_AP_SSID, cfg::WIFI_AP_PASSWORD);
    Serial.printf("[WIFI] open  http://%s\n", deviceIp);
  }

#if USE_TFT_LCD
  constexpr int CARD_X = 16, CARD_W = 448, CARD_H = 96;
  constexpr int MARK_W = 84, MARK_H = 88;
  constexpr int HEADER_H = 40;
  constexpr int BPM_Y = 48, RESP_Y = 152;
  constexpr int NOTE_Y = 252, NOTE_H = 20;
  constexpr int IP_Y = 276, IP_H = 32;

  enum class Mark : uint8_t { Heart, Lungs };

  // Heart, and the lung silhouette taken from the supplied logo.
  void drawMark(Mark kind, int cx, int cy, uint16_t fg, uint16_t bg) {
    const int W = kind == Mark::Heart ? MARK_W : 80;
    const int H = kind == Mark::Heart ? 84 : 76;
    static uint16_t px[MARK_W * MARK_H];
    for (int i = 0; i < W * H; ++i)
      px[i] = bg;
    auto put = [&](int x, int y) {
      if (x >= 0 && y >= 0 && x < W && y < H)
        px[y * W + x] = fg;
    };
    if (kind == Mark::Heart) {
      const float ox = (W - 1) * 0.5f;
      const float oy = (H - 1) * 0.52f;
      const float s = W * 0.40f;
      for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
          float nx = (x - ox) / s;
          float ny = (oy - y) / s;
          float a = nx * nx + ny * ny - 1.0f;
          if (a * a * a - nx * nx * ny * ny * ny <= 0.0f)
            put(x, y);
        }
      }
    } else {
      // Same curved silhouette as the webpage, rasterized at 80 x 76 pixels.
      // Four-bit coverage keeps the outline smooth. RLE stays in flash:
      // high nibble = coverage (0..15); low nibble = run length minus one.
      // Blend with the supplied card color, never a separate icon background.
      static const uint8_t lungsRle[] PROGMEM = {
        0x0F, 0x0F, 0x05, 0x30, 0x81, 0x30, 0x0F, 0x0F, 0x0F, 0x0F, 0x0A, 0x70, 0xF3, 0x70, 0x0F, 0x0F,
        0x0F, 0x0F, 0x08, 0x30, 0xF5, 0x30, 0x0F, 0x0F, 0x0F, 0x0F, 0x07, 0xA0, 0xF5, 0xA0, 0x0F, 0x0F,
        0x0F, 0x0F, 0x07, 0xE0, 0xF5, 0xE0, 0x0F, 0x0F, 0x0F, 0x0F, 0x07, 0xF7, 0x0F, 0x0F, 0x0F, 0x0B,
        0x20, 0x51, 0x40, 0x10, 0x06, 0xF7, 0x06, 0x10, 0x40, 0x51, 0x20, 0x0F, 0x0F, 0x0C, 0x10, 0x80,
        0xE0, 0xF4, 0xB0, 0x30, 0x04, 0xE0, 0xF5, 0xE0, 0x04, 0x30, 0xB0, 0xF4, 0xE0, 0x80, 0x10, 0x0F,
        0x0F, 0x08, 0x60, 0xE0, 0xF8, 0x40, 0x03, 0xD0, 0xF5, 0xC0, 0x03, 0x40, 0xF8, 0xE0, 0x60, 0x0F,
        0x0F, 0x05, 0x10, 0xA0, 0xFA, 0xE0, 0x03, 0xB0, 0xF5, 0xB0, 0x03, 0xE0, 0xFA, 0xA0, 0x10, 0x0F,
        0x0F, 0x02, 0x10, 0xC0, 0xFC, 0x50, 0x02, 0x90, 0xF5, 0x90, 0x02, 0x50, 0xFC, 0xC0, 0x10, 0x0F,
        0x0F, 0x00, 0x10, 0xC0, 0xFD, 0x80, 0x02, 0x80, 0xF5, 0x80, 0x02, 0x80, 0xFD, 0xC0, 0x10, 0x0F,
        0x0E, 0x10, 0xB0, 0xFE, 0xB0, 0x02, 0x60, 0xF5, 0x60, 0x02, 0xB0, 0xFE, 0xB0, 0x10, 0x0F, 0x0D,
        0xA0, 0xFF, 0xC0, 0x02, 0x50, 0xF5, 0x50, 0x02, 0xC0, 0xFF, 0xA0, 0x0F, 0x0C, 0x80, 0xFF, 0xF0,
        0xD0, 0x02, 0x40, 0xF5, 0x40, 0x02, 0xE0, 0xFF, 0xF0, 0x80, 0x0F, 0x0A, 0x50, 0xFF, 0xF1, 0xE0,
        0x02, 0x30, 0xF5, 0x30, 0x02, 0xE0, 0xFF, 0xF1, 0x50, 0x0F, 0x08, 0x20, 0xE0, 0xFF, 0xF2, 0x02,
        0x30, 0xF5, 0x30, 0x02, 0xFF, 0xF2, 0xE0, 0x20, 0x0F, 0x07, 0xC0, 0xFF, 0xF3, 0x02, 0x30, 0xF5,
        0x30, 0x02, 0xFF, 0xF3, 0xC0, 0x0F, 0x06, 0x80, 0xFF, 0xF4, 0x02, 0x40, 0xF5, 0x40, 0x02, 0xFF,
        0xF4, 0x80, 0x0F, 0x04, 0x30, 0xFF, 0xF5, 0x02, 0x40, 0xF5, 0x40, 0x02, 0xFF, 0xF5, 0x30, 0x0F,
        0x02, 0x10, 0xD0, 0xFF, 0xF4, 0xE0, 0x02, 0x60, 0xF5, 0x60, 0x02, 0xE0, 0xFF, 0xF4, 0xD0, 0x10,
        0x0F, 0x01, 0x80, 0xFF, 0xF5, 0xD0, 0x02, 0x80, 0xF5, 0x80, 0x02, 0xD0, 0xFF, 0xF5, 0x80, 0x0F,
        0x00, 0x30, 0xFF, 0xF6, 0xC0, 0x02, 0xB0, 0xF5, 0xB0, 0x02, 0xC0, 0xFF, 0xF6, 0x30, 0x0F, 0xC0,
        0xFF, 0xF6, 0xB0, 0x01, 0x10, 0xF7, 0x10, 0x01, 0xB0, 0xFF, 0xF6, 0xC0, 0x0E, 0x60, 0xFF, 0xF7,
        0xA0, 0x01, 0x60, 0xF7, 0x60, 0x01, 0xA0, 0xFF, 0xF7, 0x60, 0x0C, 0x10, 0xE0, 0xFF, 0xF7, 0x80,
        0x00, 0x10, 0xE0, 0xF7, 0xE0, 0x10, 0x00, 0x80, 0xFF, 0xF7, 0xE0, 0x10, 0x0B, 0x80, 0xFF, 0xF8,
        0x60, 0x00, 0xA0, 0xF9, 0xA0, 0x00, 0x60, 0xFF, 0xF8, 0x80, 0x0A, 0x10, 0xE0, 0xFF, 0xF8, 0x60,
        0x80, 0xFB, 0x80, 0x60, 0xFF, 0xF8, 0xE0, 0x10, 0x09, 0x80, 0xFF, 0xFF, 0xFF, 0xFF, 0xF3, 0x80,
        0x08, 0x10, 0xE0, 0xFF, 0xFD, 0xE0, 0x80, 0x20, 0x01, 0x20, 0x80, 0xE0, 0xFF, 0xFD, 0xE0, 0x10,
        0x07, 0x70, 0xFF, 0xFD, 0xE0, 0x30, 0x05, 0x30, 0xE0, 0xFF, 0xFD, 0x70, 0x07, 0xD0, 0xFF, 0xFD,
        0x30, 0x07, 0x30, 0xFF, 0xFD, 0xD0, 0x06, 0x50, 0xFF, 0xFD, 0xB0, 0x09, 0xB0, 0xFF, 0xFD, 0x50,
        0x05, 0xB0, 0xFF, 0xFD, 0x70, 0x09, 0x70, 0xFF, 0xFD, 0xB0, 0x04, 0x10, 0xFF, 0xFE, 0x60, 0x09,
        0x60, 0xFF, 0xFE, 0x10, 0x03, 0x60, 0xFF, 0xFE, 0x60, 0x09, 0x70, 0xFF, 0xFE, 0x60, 0x03, 0xB0,
        0xFF, 0xFE, 0x70, 0x09, 0x70, 0xFF, 0xFE, 0xB0, 0x02, 0x10, 0xFF, 0xFF, 0x80, 0x09, 0x80, 0xFF,
        0xFF, 0x10, 0x01, 0x50, 0xFF, 0xFF, 0xA0, 0x09, 0xA0, 0xFF, 0xFF, 0x50, 0x01, 0x90, 0xFF, 0xFF,
        0xB0, 0x09, 0xB0, 0xFF, 0xFF, 0x90, 0x01, 0xD0, 0xFF, 0xFF, 0xD0, 0x09, 0xD0, 0xFF, 0xFF, 0xD0,
        0x00, 0x10, 0xFF, 0xFF, 0xF1, 0x09, 0xFF, 0xFF, 0xF1, 0x10, 0x40, 0xFF, 0xFF, 0xF1, 0x20, 0x07,
        0x20, 0xFF, 0xFF, 0xF1, 0x40, 0x70, 0xFF, 0xFF, 0xF1, 0x40, 0x07, 0x40, 0xFF, 0xFF, 0xF1, 0x70,
        0x90, 0xFF, 0xFF, 0xF1, 0x60, 0x07, 0x60, 0xFF, 0xFF, 0xF1, 0x90, 0xB0, 0xFF, 0xFF, 0xF1, 0x80,
        0x07, 0x80, 0xFF, 0xFF, 0xF1, 0xB0, 0xC0, 0xFF, 0xFF, 0xF1, 0xA0, 0x07, 0xA0, 0xFF, 0xFF, 0xF1,
        0xC0, 0xE0, 0xFF, 0xFF, 0xF1, 0xC0, 0x07, 0xC0, 0xFF, 0xFF, 0xF1, 0xE1, 0xFF, 0xFF, 0xF1, 0xE0,
        0x07, 0xE0, 0xFF, 0xFF, 0xF1, 0xE0, 0xFF, 0xFF, 0xF3, 0x10, 0x05, 0x10, 0xFF, 0xFF, 0xFF, 0xFF,
        0xF7, 0x20, 0x05, 0x20, 0xFF, 0xFF, 0xFF, 0xFF, 0xF7, 0x30, 0x05, 0x30, 0xFF, 0xFF, 0xF3, 0xE0,
        0xFF, 0xFF, 0xF2, 0x40, 0x05, 0x40, 0xFF, 0xFF, 0xF2, 0xE1, 0xFF, 0xFF, 0xF2, 0x40, 0x05, 0x40,
        0xFF, 0xFF, 0xF2, 0xE0, 0xD0, 0xFF, 0xFF, 0xF2, 0x30, 0x05, 0x30, 0xFF, 0xFF, 0xF2, 0xD0, 0xC0,
        0xFF, 0xFF, 0xF2, 0x10, 0x05, 0x10, 0xFF, 0xFF, 0xF2, 0xC0, 0xA0, 0xFF, 0xFF, 0xF1, 0xD0, 0x07,
        0xD0, 0xFF, 0xFF, 0xF1, 0xA0, 0x90, 0xFF, 0xFF, 0xF1, 0x80, 0x07, 0x80, 0xFF, 0xFF, 0xF1, 0x90,
        0x70, 0xFF, 0xFF, 0xF0, 0xE0, 0x20, 0x07, 0x20, 0xE0, 0xFF, 0xFF, 0xF0, 0x70, 0x50, 0xFF, 0xFF,
        0xF0, 0x70, 0x09, 0x70, 0xFF, 0xFF, 0xF0, 0x50, 0x30, 0xFF, 0xFF, 0x90, 0x0B, 0x90, 0xFF, 0xFF,
        0x30, 0x10, 0xFF, 0xFE, 0x80, 0x0D, 0x80, 0xFF, 0xFE, 0x10, 0x00, 0xD0, 0xFF, 0xFB, 0xB0, 0x30,
        0x0F, 0x30, 0xB0, 0xFF, 0xFB, 0xD0, 0x01, 0xA0, 0xFF, 0xF8, 0xC0, 0x80, 0x30, 0x0F, 0x03, 0x20,
        0x80, 0xC0, 0xFF, 0xF8, 0xA0, 0x01, 0x70, 0xFF, 0xF2, 0xC0, 0x90, 0x70, 0x50, 0x30, 0x10, 0x0F,
        0x09, 0x10, 0x30, 0x50, 0x70, 0x90, 0xC0, 0xFF, 0xF2, 0x70, 0x01, 0x30, 0xFF, 0xD0, 0x60, 0x10,
        0x0F, 0x0F, 0x05, 0x10, 0x60, 0xD0, 0xFF, 0x30, 0x02, 0xE0, 0xFD, 0x70, 0x0F, 0x0F, 0x0B, 0x70,
        0xFD, 0xE0, 0x03, 0x90, 0xFB, 0xE0, 0x30, 0x0F, 0x0F, 0x0D, 0x30, 0xE0, 0xFB, 0x90, 0x03, 0x40,
        0xFA, 0xD0, 0x20, 0x0F, 0x0F, 0x0F, 0x20, 0xD0, 0xFA, 0x40, 0x04, 0xE0, 0xF8, 0xE0, 0x30, 0x0F,
        0x0F, 0x0F, 0x01, 0x30, 0xE0, 0xF8, 0xE0, 0x05, 0x80, 0xF8, 0x40, 0x0F, 0x0F, 0x0F, 0x03, 0x40,
        0xF8, 0x70, 0x05, 0x10, 0xE0, 0xF6, 0x50, 0x0F, 0x0F, 0x0F, 0x05, 0x50, 0xF6, 0xE0, 0x10, 0x06,
        0x60, 0xF5, 0x50, 0x0F, 0x0F, 0x0F, 0x07, 0x50, 0xF5, 0x60, 0x08, 0xA0, 0xF2, 0xE0, 0x40, 0x0F,
        0x0F, 0x0F, 0x09, 0x40, 0xE0, 0xF2, 0xA0, 0x0A, 0x70, 0xA0, 0x70, 0x10, 0x0F, 0x0F, 0x0F, 0x0B,
        0x10, 0x70, 0xA0, 0x70, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x05,
      };
      uint16_t palette[16];
      const uint16_t fr = (fg >> 11) & 31, fgGreen = (fg >> 5) & 63, fb = fg & 31;
      const uint16_t br = (bg >> 11) & 31, bgGreen = (bg >> 5) & 63, bb = bg & 31;
      for (uint16_t a = 0; a < 16; ++a) {
        const uint16_t inv = 15 - a;
        const uint16_t r = (fr * a + br * inv + 7) / 15;
        const uint16_t g = (fgGreen * a + bgGreen * inv + 7) / 15;
        const uint16_t b = (fb * a + bb * inv + 7) / 15;
        palette[a] = uint16_t((r << 11) | (g << 5) | b);
      }
      int pixel = 0;
      for (size_t i = 0; i < sizeof(lungsRle) && pixel < W * H; ++i) {
        const uint8_t code = pgm_read_byte(lungsRle + i);
        uint8_t count = (code & 0x0F) + 1;
        const uint16_t color = palette[code >> 4];
        while (count-- && pixel < W * H)
          px[pixel++] = color;
      }
    }
    // ILI9488 shows a pushImage color565 buffer byte-swapped, so the card
    // color behind the icon was coming out yellow and the ink was not red/pink.
    tft.setSwapBytes(true);
    tft.pushImage(cx - W / 2, cy - H / 2, W, H, px);
    tft.setSwapBytes(false);
  }

  void drawInterval(int cx, int cy, uint16_t c) {
    tft.drawLine(cx - 11, cy, cx - 6, cy, c);
    tft.drawLine(cx - 6, cy, cx - 3, cy - 7, c);
    tft.drawLine(cx - 3, cy - 7, cx, cy + 5, c);
    tft.drawLine(cx, cy + 5, cx + 3, cy, c);
    tft.drawLine(cx + 3, cy, cx + 11, cy, c);
    tft.drawLine(cx - 10, cy + 9, cx - 10, cy + 13, c);
    tft.drawLine(cx + 10, cy + 9, cx + 10, cy + 13, c);
    tft.drawLine(cx - 10, cy + 11, cx + 10, cy + 11, c);
  }

  void drawValueCard(int y, uint16_t accent, uint16_t back, const char* label, int value,
                     const char* unit, Mark mark, int rrMs = -1, bool full = true) {
    char number[12];
    snprintf(number, sizeof(number), value > 0 ? "%d" : "--", value);
    const int iconCx = CARD_X + 16 + MARK_W / 2;
    const int numX = iconCx + MARK_W / 2 + 14;
    const int numY = y + 30;
    if (full) {
      tft.fillRoundRect(CARD_X, y, CARD_W, CARD_H, 14, back);
      tft.drawRoundRect(CARD_X, y, CARD_W, CARD_H, 14, accent);
      tft.fillRoundRect(CARD_X + 8, y + 16, 4, CARD_H - 32, 2, accent);
      text(label, numX, y + 8, 2, gray, back);
    } else {
      // Repaint the digits only. Filling the whole card made the panel flash.
      tft.fillRect(numX, numY, 200, 52, back);
      if (rrMs >= 0)
        tft.fillRect(CARD_X + CARD_W - 180, y + 12, 164, 64, back);
    }
    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(value > 0 ? white : gray, back);
    tft.drawString(number, numX, numY, 7);
    const int numW = tft.textWidth(number, 7);
    const int unitW = tft.textWidth(unit, 4);
    tft.setTextDatum(BL_DATUM);
    tft.setTextColor(accent, back);
    tft.drawString(unit, numX + numW + 12, numY + 46, 4);
    tft.setTextDatum(TL_DATUM);
    if (full)
      drawMark(mark, iconCx, y + CARD_H / 2, accent, back);
    if (rrMs >= 0) {
      char ms[16];
      snprintf(ms, sizeof(ms), rrMs > 0 ? "%d ms" : "--", rrMs);
      const int tw = tft.textWidth(ms, 2);
      int block = CARD_X + CARD_W - 22 - tw / 2;
      const int limit = numX + numW + 12 + unitW + 28;
      if (block < limit)
        block = limit;
      drawInterval(block, y + 26, yellow);
      tft.setTextDatum(TC_DATUM);
      tft.setTextColor(yellow, back);
      tft.drawString(ms, block, y + 44, 2);
      tft.setTextDatum(TL_DATUM);
    }
  }

  void drawIpBar() {
    tft.fillRoundRect(CARD_X, IP_Y, CARD_W, IP_H, 10, header);
    tft.drawRoundRect(CARD_X, IP_Y, CARD_W, IP_H, 10, cyan);
    char line[40];
    snprintf(line, sizeof(line), "http://%s", deviceIp);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(cyan, header);
    tft.drawString(line, 240, IP_Y + IP_H / 2, 4);
    tft.setTextDatum(TL_DATUM);
  }
#endif // USE_TFT_LCD

  struct Problem {
    bool blocking;
    const char* title;
    const char* fix1;
    const char* fix2;
  };

  const char* retryLine(const Snapshot& s) {
    if (s.state == State::Recovering)
      return "The monitor is trying again.";
    if (s.state == State::Latched)
      return "Retries stopped. Press R.";
    if (s.state == State::Stopped)
      return "Send R on serial to start.";
    return "Press R on serial to retry.";
  }

  Problem problemFor(const Snapshot& s) {
    if (s.fault != Fault::None) {
      const char* again = retryLine(s);
      switch (s.fault) {
      case Fault::Id:
        return {true, "ADS1292R NOT FOUND", "Check power and SPI wires.", again};
      case Fault::Register:
        return {true, "ADC CONFIG ERROR", "Check the ADS1292R wiring.", again};
      case Fault::NoData:
        return {true, "NO ADC DATA", "Check the DRDY wire.", again};
      case Fault::BadFrame:
        return {true, "INVALID SPI DATA", "Check the MISO wire.", again};
      case Fault::DataLoss:
        return {true, "ADC SAMPLE LOSS", "Keep leads still, then wait.", again};
      case Fault::Rate:
        return {true, "SAMPLE RATE ERROR", "Check the ADC clock wiring.", again};
      case Fault::SelfTest:
        return {true, "SELF-TEST FAILED", "Unplug electrodes and retry.", again};
      case Fault::Stuck:
        return {true, "ADC DATA FROZEN", "Check electrodes and wiring.", again};
      case Fault::Task:
        return {true, "ACQUISITION STALLED", "Restart the monitor.", again};
      case Fault::Memory:
        return {true, "DISPLAY MEMORY ERROR", "Restart the monitor.", again};
      case Fault::Tft:
        return {true, "TFT CONFIG ERROR", "Check the display setup.", again};
      case Fault::UiLag:
        return {true, "DISPLAY OVERRUN", "Restart the monitor.", again};
      case Fault::Stopped:
        return {true, "ACQUISITION STOPPED", "Send R on serial to start.", "The trace stays off until then."};
      default:
        return {true, "MONITOR FAULT", faultText(s.fault), again};
      }
    }
    bool leadsOff = s.metrics.leadMask || s.metrics.ecgState == ecg::ChannelState::LeadOff;
    if (leadsOff)
      return {true, "LEADS OFF", "Attach every ECG electrode.", "Wait until the status is LIVE."};
    switch (s.metrics.ecgState) {
    case ecg::ChannelState::Clipped:
      return {true, "SIGNAL CLIPPED", "Check the electrode contact.", "Hold still, then wait."};
    case ecg::ChannelState::Low:
      return {true, "SIGNAL TOO LOW", "Press the electrodes firmly.", "A weak signal cannot be read."};
    case ecg::ChannelState::Artifact:
      return {true, "CHECK THE SIGNAL", "Reseat the electrodes.", "Hold still until it settles."};
    case ecg::ChannelState::NoRate:
      return {true, "NO HEART RATE", "Wait for a clear heartbeat.", "Check that the leads are on."};
    case ecg::ChannelState::Unstable:
      return {true, "RATE UNSTABLE", "Hold still for a few seconds.", "The rate returns when steady."};
    default:
      break;
    }
    if (cfg::RESP_ENABLED && s.metrics.ecgState == ecg::ChannelState::Ready) {
      switch (s.metrics.respState) {
      case ecg::ChannelState::Clipped:
        return {false, "BREATH SIGNAL CLIPPED", "Check the chest electrodes.", "A clipped signal hides breaths."};
      case ecg::ChannelState::Low:
        return {false, "BREATH SIGNAL LOW", "Seat the respiration leads.", "Breathe normally and wait."};
      case ecg::ChannelState::Artifact:
        return {false, "BREATH SIGNAL NOISY", "Hold still and reseat leads.", "Wait for a steady breath."};
      case ecg::ChannelState::NoRate:
        return {false, "NO BREATH RATE", "Breathe steadily for a moment.", "The rate follows a few breaths."};
      case ecg::ChannelState::Unstable:
        return {false, "BREATH RATE UNSTABLE", "Breathe at a steady pace.", "The number returns when it settles."};
      default:
        break;
      }
    }
    return {false, nullptr, nullptr, nullptr};
  }

  // Hold a message until it stays the same. A beat-to-beat quality change was
  // blanking the LCD and popping the web banner on every sample.
  Problem displayProblem(const Snapshot& s) {
    static Problem held{false, nullptr, nullptr, nullptr};
    static bool holding = false;
    static const char* pending = nullptr;
    static uint32_t pendingSince = 0;
    static uint32_t mismatchSince = 0;

    Problem now = problemFor(s);
    const char* title = now.title ? now.title : "";
    const uint32_t ms = millis();
    auto armFor = [](const Snapshot& snap, const Problem& p) -> uint32_t {
      if (snap.fault != Fault::None)
        return 0;
      if (p.title && strcmp(p.title, "LEADS OFF") == 0)
        return 400;
      if (!p.title)
        return 0;
      return p.blocking ? 1000 : 1200;
    };

    if (s.fault != Fault::None && now.title) {
      held = now;
      holding = true;
      pending = now.title;
      pendingSince = ms;
      mismatchSince = 0;
      return held;
    }
    if (!holding) {
      if (!now.title) {
        pending = nullptr;
        return held;
      }
      if (pending && strcmp(pending, title) == 0) {
        if (uint32_t(ms - pendingSince) >= armFor(s, now)) {
          held = now;
          holding = true;
          mismatchSince = 0;
        }
      } else {
        pending = now.title;
        pendingSince = ms;
      }
      return held;
    }
    if (now.title && held.title && strcmp(now.title, held.title) == 0) {
      held = now;
      mismatchSince = 0;
      pending = now.title;
      return held;
    }
    if (!mismatchSince)
      mismatchSince = ms;
    const uint32_t need = held.blocking ? 1200 : 1500;
    if (uint32_t(ms - mismatchSince) < need)
      return held;
    if (!now.title) {
      held = Problem{false, nullptr, nullptr, nullptr};
      holding = false;
      pending = nullptr;
      mismatchSince = 0;
      return held;
    }
    held = now;
    holding = true;
    pending = now.title;
    pendingSince = ms;
    mismatchSince = 0;
    return held;
  }

  void linkStatus(const Snapshot& s, const Problem& p, const char*& label, uint16_t& color) {
    label = "WAIT";
    color = yellow;
    if (s.fault != Fault::None) {
      label = "FAULT";
      color = red;
    } else if (p.blocking && p.title && strcmp(p.title, "LEADS OFF") == 0) {
      label = "LEADS OFF";
      color = red;
    } else if (p.blocking) {
      label = "CHECK";
      color = red;
    } else if (p.title) {
      label = "RESP";
      color = yellow;
    } else if (s.state == State::Running && s.rateVerified && s.metrics.leadsOn) {
      label = "LIVE";
      color = green;
    }
  }

#if USE_TFT_LCD
  void drawLink(const Snapshot& s, const Problem& p) {
    const char* label = "WAIT";
    uint16_t color = yellow;
    linkStatus(s, p, label, color);
    tft.fillRect(210, 4, 254, HEADER_H - 8, header);
    tft.setTextDatum(TR_DATUM);
    tft.setTextColor(color, header);
    tft.drawString(label, 460, 12, 2);
    tft.setTextDatum(TL_DATUM);
  }

  void drawHeader(uint16_t accent) {
    tft.fillRect(0, 0, 480, HEADER_H, header);
    tft.fillRect(0, 0, 6, HEADER_H, accent);
    text("ECG MONITOR", 18, 7, 4, white, header);
  }

  void drawNote(const Problem& p) {
    tft.fillRect(CARD_X, NOTE_Y, CARD_W, NOTE_H, bg);
    if (p.blocking || !p.title || !p.fix1)
      return;
    char line[72];
    snprintf(line, sizeof(line), "PLEASE FIX: %s", p.fix1);
    if (tft.textWidth(line, 2) > 430)
      snprintf(line, sizeof(line), "%s", p.fix1);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(yellow, bg);
    tft.drawString(line, 240, NOTE_Y + NOTE_H / 2, 2);
    tft.setTextDatum(TL_DATUM);
  }

  void drawDashboard(const Snapshot& s, const Problem& p) {
    tft.fillScreen(bg);
    drawHeader(green);
    drawLink(s, p);
    drawValueCard(BPM_Y, red, card, "HEART RATE", s.metrics.bpm, "BPM", Mark::Heart, s.metrics.rrMs);
    drawValueCard(RESP_Y, lung, cardAlt, "RESPIRATION", s.metrics.rpm, "RPM", Mark::Lungs);
    drawNote(p);
    drawIpBar();
  }

  void drawErrorScreen(const Snapshot& s, const Problem& p) {
    tft.fillScreen(bg);
    drawHeader(red);
    drawLink(s, p);
    tft.fillRoundRect(CARD_X, 52, CARD_W, 210, 14, card);
    tft.drawRoundRect(CARD_X, 52, CARD_W, 210, 14, red);
    text("PLEASE FIX", 40, 70, 2, red, card);
    uint8_t font = tft.textWidth(p.title, 4) <= 400 ? 4 : 2;
    text(p.title, 40, 98, font, white, card);
    int body = font == 4 ? 146 : 128;
    text(p.fix1, 40, body, 2, yellow, card);
    text(p.fix2, 40, body + 26, 2, yellow, card);
    drawIpBar();
  }
#endif // USE_TFT_LCD

  void feedWeb(const PlotSample* points, int n, bool reset) {
    if (reset) {
      ++webEpoch;
      if (webEpoch == 0)
        webEpoch = 1;
      webSeq = 0;
    }
    for (int i = 0; i < n; ++i) {
      uint32_t slot = webSeq % cfg::WEB_TRACE;
      webSmooth[slot] = points[i].smooth;
      webNoisy[slot] = points[i].noisy;
      ++webSeq;
    }
  }

  void noteFor(const Snapshot& s, char* out, size_t n) {
    if (s.fault != Fault::None)
      snprintf(out, n, "%s", faultText(s.fault));
    else if (s.state == State::SelfTest)
      snprintf(out, n, "Self-test running. No live values yet.");
    else if (s.state == State::Configuring || s.state == State::Boot)
      snprintf(out, n, "Starting the ADS1292R.");
    else if (!s.rateVerified)
      snprintf(out, n, "Waiting for a steady 500 sample stream.");
    else if (s.metrics.leadMask || s.metrics.ecgState == ecg::ChannelState::LeadOff)
      snprintf(out, n, "ECG leads are off.");
    else if (!s.metrics.leadsOn)
      snprintf(out, n, "Checking the leads.");
    else if (s.metrics.ecgState == ecg::ChannelState::Clipped)
      snprintf(out, n, "ECG input is clipped.");
    else
      snprintf(out, n, "ECG %s  /  RESP %s", ecg::channelText(s.metrics.ecgState),
               ecg::channelText(s.metrics.respState));
  }



  void handleRoot() {
    http.sendHeader("Cache-Control", "no-cache");
    http.send_P(200, "text/html", PAGE);
  }

  void handleLive() {
    Snapshot s = view();
    uint32_t ep = 0, seq = 0;
    if (http.hasArg("ep"))
      ep = uint32_t(strtoul(http.arg("ep").c_str(), nullptr, 10));
    if (http.hasArg("seq"))
      seq = uint32_t(strtoul(http.arg("seq").c_str(), nullptr, 10));
    bool reset = ep != webEpoch || seq > webSeq || webSeq - seq > uint32_t(cfg::WEB_TRACE);
    uint32_t from = seq;
    if (reset)
      from = webSeq > 360 ? webSeq - 360 : 0;
    uint32_t count = webSeq - from;
    if (count > 80)
      count = 80;

    static char smoothJson[800];
    static char noisyJson[800];
    int usedS = 0, usedN = 0;
    smoothJson[0] = noisyJson[0] = '\0';
    uint32_t sent = 0;
    for (; sent < count; ++sent) {
      uint32_t slot = (from + sent) % cfg::WEB_TRACE;
      int16_t smooth = webSmooth[slot];
      int16_t noisy = webNoisy[slot];
      char pieceS[16], pieceN[16];
      int ns = smooth == cfg::PLOT_GAP
                   ? snprintf(pieceS, sizeof(pieceS), "%snull", sent ? "," : "")
                   : snprintf(pieceS, sizeof(pieceS), "%s%d", sent ? "," : "", int(smooth));
      int nn = noisy == cfg::PLOT_GAP
                   ? snprintf(pieceN, sizeof(pieceN), "%snull", sent ? "," : "")
                   : snprintf(pieceN, sizeof(pieceN), "%s%d", sent ? "," : "", int(noisy));
      if (ns < 0 || nn < 0 || usedS + ns >= int(sizeof(smoothJson)) ||
          usedN + nn >= int(sizeof(noisyJson)))
        break;
      memcpy(smoothJson + usedS, pieceS, size_t(ns));
      memcpy(noisyJson + usedN, pieceN, size_t(nn));
      usedS += ns;
      usedN += nn;
      smoothJson[usedS] = noisyJson[usedN] = '\0';
    }
    Problem p = displayProblem(s);
    char note[80];
    char fix[120];
    bool session = s.state == State::Running && s.fault == Fault::None && s.rateVerified;
    if (p.title) {
      snprintf(note, sizeof(note), "%s", p.title);
      snprintf(fix, sizeof(fix), "%s %s", p.fix1 ? p.fix1 : "", p.fix2 ? p.fix2 : "");
    } else if (session && s.metrics.leadsOn) {
      snprintf(note, sizeof(note), "Live signal.");
      fix[0] = '\0';
    } else {
      noteFor(s, note, sizeof(note));
      fix[0] = '\0';
    }
    bool leadsOff = p.title && strcmp(p.title, "LEADS OFF") == 0;
    bool ok = session && !p.blocking && s.metrics.leadsOn && !leadsOff;
    const char* ecgLabel =
        (session && !p.blocking && s.metrics.leadsOn) ? "Ready" : ecg::channelText(s.metrics.ecgState);
    static char json[2560];
    snprintf(json, sizeof(json),
             "{\"ep\":%lu,\"seq\":%lu,\"reset\":%d,\"h\":%d,\"hz\":%u,\"bpm\":%d,\"rr\":%d,\"rpm\":%d,"
             "\"ok\":%d,\"leads\":%d,\"ecg\":\"%s\",\"resp\":\"%s\",\"ip\":\"%s\",\"note\":\"%s\","
             "\"fix\":\"%s\",\"y\":[%s],\"u\":[%s]}",
             (unsigned long)webEpoch, (unsigned long)(from + sent), reset ? 1 : 0, cfg::PLOT_H,
             (unsigned)(cfg::SAMPLE_HZ / cfg::PLOT_DECIMATION),
             s.metrics.bpm, s.metrics.rrMs, s.metrics.rpm, ok ? 1 : 0, leadsOff ? 1 : 0,
             ecgLabel, ecg::channelText(s.metrics.respState), deviceIp,
             note, fix, smoothJson, noisyJson);
    http.sendHeader("Cache-Control", "no-store");
    http.send(200, "application/json", json);
  }

  void startWeb() {
    http.on("/", HTTP_GET, handleRoot);
    http.on("/live", HTTP_GET, handleLive);
    http.begin();
  }

#if USE_TFT_LCD
  bool checkTftSetup() {
    setup_t s;
    tft.getSetup(s);
    Serial.printf("[TFT] setup=%lu driver=%04X SPI=%d00kHz pins=%d/%d/%d CS=%d DC=%d RST=%d\n",
                  (unsigned long)s.setup_id, s.tft_driver, s.tft_spi_freq, s.pin_tft_clk,
                  s.pin_tft_mosi, s.pin_tft_miso, s.pin_tft_cs, s.pin_tft_dc, s.pin_tft_rst);
    return s.setup_id == 100 && s.tft_driver == 0x9488 && s.pin_tft_clk == 18 &&
           s.pin_tft_mosi == 23 && s.pin_tft_miso == 19 && s.pin_tft_cs == 33 &&
           s.pin_tft_dc == 32 && s.pin_tft_rst == 4 && s.tft_spi_freq == 100 && s.port != HSPI;
  }
#endif
} // namespace

void monitorBegin() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("ECG Monitor - prototype firmware; simulator validation required");
  Serial.printf("[BOOT] ESP32 reset reason=%d\n", int(esp_reset_reason()));
#if USE_TFT_LCD
  // Preserve the proven TFT setup path. Failure is also reported on Serial because
  // firmware cannot put an error onto a display whose bus/configuration is broken.
  if (!checkTftSetup()) {
    Serial.println("[FATAL] Wrong TFT build configuration. No ADS acquisition started.");
    return;
  }
  tft.init();
  tft.setRotation(1);
  if (tft.width() != 480 || tft.height() != 320) {
    Serial.println("[FATAL] Wrong display geometry");
    return;
  }
  tft.fillScreen(TFT_RED);
  delay(200);
  tft.fillScreen(TFT_GREEN);
  delay(200);
  tft.fillScreen(TFT_BLUE);
  delay(200);
  tft.fillScreen(TFT_BLACK);
  setupColors();
#else
  Serial.println("[TFT] LCD disabled (USE_TFT_LCD=0). Running in Web Dashboard mode.");
#endif
  startNetwork();
#if USE_TFT_LCD
  Snapshot boot = view();
  drawDashboard(boot, displayProblem(boot));
#endif
  startWeb();
  uiReady = true;
  commandQueue = xQueueCreate(4, sizeof(char));
  if (!commandQueue)
    uiFault = Fault::Memory;
  digitalWrite(cfg::ADS_CS, HIGH);
  pinMode(cfg::ADS_CS, OUTPUT);
  digitalWrite(cfg::ADS_START, LOW);
  pinMode(cfg::ADS_START, OUTPUT);
  digitalWrite(cfg::ADS_RESET, HIGH);
  pinMode(cfg::ADS_RESET, OUTPUT);
  pinMode(cfg::ADS_DRDY, INPUT); // GPIO34 has no internal pull resistor; do not request one.
  if (uiFault == Fault::None) {
    // Core 1 keeps the ADC off the Wi-Fi task, which runs on core 0.
    BaseType_t result = xTaskCreatePinnedToCore(acquisitionTask, "ADS1292R", 8192, nullptr, 4,
                                                &adcTaskHandle, 1);
    if (result != pdPASS) {
      uiFault = Fault::Task;
      Serial.println("[FATAL] ADC task allocation failed");
    }
  }
  Serial.println("Serial commands: R = retry/reset acquisition, S = stop.");
  Serial.println("The ECG trace is on the web page. The LCD shows heart rate, respiration, and IP.");
}

void monitorLoop() {
  while (Serial.available()) {
    char c = char(Serial.read());
    if (c == 'r')
      c = 'R';
    if (c == 's')
      c = 'S';
    if ((c == 'R' || c == 'S') && commandQueue) {
      if (xQueueSend(commandQueue, &c, 0) != pdTRUE)
        Serial.println("[COMMAND] queue full; command not accepted");
    }
  }
  if (!uiReady) {
    delay(100);
    return;
  }
  PlotSample points[128];
  bool reset = false;
  int n = drainPlot(points, 128, reset);
  if (n || reset)
    feedWeb(points, n, reset);

  Snapshot s = view();
#if USE_TFT_LCD
  Problem p = displayProblem(s);
  const char* label = "WAIT";
  uint16_t color = yellow;
  linkStatus(s, p, label, color);
  (void)color;
  static bool errorOnLcd = false;
  static char paintedTitle[48] = "";
  static char paintedFix[64] = "";
  static char paintedLabel[16] = "";
  const char* title = p.title ? p.title : "";
  const char* fix = p.fix1 ? p.fix1 : "";
  bool latchChanged = !shownOnce || strcmp(title, paintedTitle) != 0 || strcmp(fix, paintedFix) != 0;
  bool labelChanged = !shownOnce || strcmp(label, paintedLabel) != 0;
  bool modeChanged = !shownOnce || p.blocking != errorOnLcd;
  if (modeChanged) {
    if (p.blocking)
      drawErrorScreen(s, p);
    else
      drawDashboard(s, p);
  } else if (p.blocking) {
    if (latchChanged)
      drawErrorScreen(s, p);
  } else {
    if (shownOnce && (s.metrics.bpm != shown.metrics.bpm || s.metrics.rrMs != shown.metrics.rrMs))
      drawValueCard(BPM_Y, red, card, "HEART RATE", s.metrics.bpm, "BPM", Mark::Heart, s.metrics.rrMs,
                    false);
    if (shownOnce && s.metrics.rpm != shown.metrics.rpm)
      drawValueCard(RESP_Y, lung, cardAlt, "RESPIRATION", s.metrics.rpm, "RPM", Mark::Lungs, -1, false);
    if (labelChanged)
      drawLink(s, p);
    if (latchChanged)
      drawNote(p);
  }
  shown = s;
  shownOnce = true;
  errorOnLcd = p.blocking;
  snprintf(paintedTitle, sizeof(paintedTitle), "%s", title);
  snprintf(paintedFix, sizeof(paintedFix), "%s", fix);
  snprintf(paintedLabel, sizeof(paintedLabel), "%s", label);
#endif
  uint32_t now = millis();
  if (uint32_t(now - lastLogMs) >= 1000) {
    lastLogMs = now;
    if (!wifiIsAp && WiFi.status() == WL_CONNECTED) {
      char current[16];
      IPAddress ip = WiFi.localIP();
      snprintf(current, sizeof(current), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
      if (strcmp(current, deviceIp) != 0) {
        memcpy(deviceIp, current, sizeof(deviceIp));
#if USE_TFT_LCD
        drawIpBar();
#endif
      }
    }
    s = view();
    Serial.printf("[STATUS] ip=%s state=%u fault=%s rate=%.1f HR=%d RRms=%d RESP=%d lead=0x%02X "
                  "E=%s R=%s\n",
                  deviceIp, unsigned(s.state), faultText(s.fault), s.rateHz, s.metrics.bpm,
                  s.metrics.rrMs, s.metrics.rpm, s.metrics.leadMask,
                  ecg::channelText(s.metrics.ecgState), ecg::channelText(s.metrics.respState));
  }
  http.handleClient();
  delay(1);
}

#endif // TFT_DISPLAY_H

#endif // TFT_DISPLAY_CODE
