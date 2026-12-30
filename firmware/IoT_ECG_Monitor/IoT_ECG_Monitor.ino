/*
  ESP32 DevKit + ILI9488 + ADS1292R - real-data monitor.

  Sketch files:
    IoT_ECG_Monitor.ino  setup and loop
    tft_setup.h          ILI9488 pins, LCD numbers, IP address, and web server
    settings.h           Wi-Fi name, password, and monitor settings
    ecg_processing.h     filters, heart rate, respiration rate
    webpage.h            browser page
    ADS1292.h            ADS1292R reader and sample task

  Open this .ino in the Arduino IDE. TFT_eSPI loads the pin macros from tft_setup.h.
  Serial Monitor: 115200 baud. R = restart/self-test; S = stop acquisition.
  The LCD shows heart rate, respiration, the IP, and a fix message on errors.
  The live ECG trace is the page in webpage.h, opened at that IP.
  Leave WIFI_SSID in settings.h empty to start the ECG-Monitor access point.
  Prototype firmware. Use a simulator for initial testing, not a person.
*/
#include <SPI.h>
#include <WiFi.h>
#include <WebServer.h>
#include "settings.h"
#if USE_TFT_LCD
#include <TFT_eSPI.h>
#endif
#define TFT_DISPLAY_CODE
#include "tft_setup.h"

void setup()
{
  monitorBegin();
}

void loop()
{
  monitorLoop();
}
