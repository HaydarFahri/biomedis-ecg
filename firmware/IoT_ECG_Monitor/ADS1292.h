#ifndef ADS1292_H
#define ADS1292_H

/*
  ADS1292.h - ADS1292R SPI driver, self-test, and the sample task.

  Reads the chip, checks the frame, and hands plot points to the display.
  The LCD and the web server are in tft_setup.h, after the pin macros.
  Wi-Fi name and password are in settings.h.
  Filters and rates are in ecg_processing.h.
  Include this header only from the sketch, after TFT_eSPI.h.
*/

#include "settings.h"
#include "ecg_processing.h"
#include <Arduino.h>
#include <SPI.h>
#include <esp_timer.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>
#include <stdio.h>
#include <string.h>

#if !defined(CONFIG_IDF_TARGET_ESP32)
#error "This project is for classic dual-core ESP32 DevKit, not Nano/S3/C3."
#endif
#if defined(CONFIG_FREERTOS_UNICORE) && CONFIG_FREERTOS_UNICORE
#error "Select a dual-core classic ESP32 configuration."
#endif

namespace {
  SPIClass adsSPI(HSPI);
  const SPISettings adsSettings(cfg::ADS_SPI_HZ, MSBFIRST, SPI_MODE1);
  TaskHandle_t adcTaskHandle = nullptr;
  QueueHandle_t commandQueue = nullptr;
  portMUX_TYPE irqMux = portMUX_INITIALIZER_UNLOCKED;
  portMUX_TYPE stateMux = portMUX_INITIALIZER_UNLOCKED;
  portMUX_TYPE plotMux = portMUX_INITIALIZER_UNLOCKED;

  // All ISR fields are copied under irqMux. No SPI, float math, or display work in ISR.
  volatile uint32_t irqSequence = 0;
  volatile uint64_t irqTimeUs = 0;

  struct Edge {
    uint32_t seq;
    uint64_t us;
  };

  enum class State : uint8_t { Boot, Configuring, SelfTest, Running, Recovering, Stopped, Latched };
  enum class Fault : uint8_t {
    None,
    Id,
    Register,
    NoData,
    BadFrame,
    DataLoss,
    Rate,
    SelfTest,
    Stuck,
    Task,
    Memory,
    Tft,
    UiLag,
    Stopped,
    Restart
  };

  const char* faultText(Fault f) {
    switch (f) {
    case Fault::Id:
      return "ADS1292R NOT FOUND";
    case Fault::Register:
      return "ADC CONFIGURATION ERROR";
    case Fault::NoData:
      return "NO ADC DATA / DRDY";
    case Fault::BadFrame:
      return "INVALID SPI DATA";
    case Fault::DataLoss:
      return "ADC SAMPLE LOSS";
    case Fault::Rate:
      return "ADC SAMPLE RATE ERROR";
    case Fault::SelfTest:
      return "ADC SELF-TEST FAILED";
    case Fault::Stuck:
      return "ADC DATA NOT CHANGING";
    case Fault::Task:
      return "ACQUISITION TASK STALLED";
    case Fault::Memory:
      return "DISPLAY MEMORY ERROR";
    case Fault::Tft:
      return "TFT CONFIGURATION ERROR";
    case Fault::UiLag:
      return "DISPLAY BUFFER OVERRUN";
    case Fault::Stopped:
      return "ACQUISITION STOPPED";
    default:
      return "NONE";
    }
  }

  struct Snapshot {
    State state = State::Boot;
    Fault fault = Fault::None, lastFault = Fault::None;
    ecg::Metrics metrics;
    uint64_t lastFrameUs = 0, heartbeatUs = 0;
    uint32_t frames = 0, bad = 0, lost = 0, late = 0;
    float rateHz = 0;
    uint8_t recoveries = 0, id = 0;
    uint8_t failReg = 0, expected = 0, actual = 0;
    bool rateVerified = false;
  };

  Snapshot shared, work; // work belongs only to the ADC task after creation.
  ecg::SignalEngine engine;

  // Static plot queue. The producer never allocates memory or calls TFT routines.
  struct PlotSample {
    int16_t smooth;
    int16_t noisy;
  };
  PlotSample plotQueue[cfg::PLOT_QUEUE_SIZE];
  uint16_t plotHead = 0, plotTail = 0, plotCount = 0;
  uint32_t plotEpoch = 0, plotOverruns = 0;
  uint32_t uiEpoch = 0, uiOverruns = 0;
  Fault uiFault = Fault::None;


  uint64_t nowUs() {
    return uint64_t(esp_timer_get_time());
  }

  Edge edgeSnapshot() {
    portENTER_CRITICAL(&irqMux);
    Edge e{irqSequence, irqTimeUs};
    portEXIT_CRITICAL(&irqMux);
    return e;
  }

  void IRAM_ATTR onDrdy() {
    uint64_t t = uint64_t(esp_timer_get_time());
    portENTER_CRITICAL_ISR(&irqMux);
    ++irqSequence;
    irqTimeUs = t;
    portEXIT_CRITICAL_ISR(&irqMux);
    BaseType_t wake = pdFALSE;
    if (adcTaskHandle)
      vTaskNotifyGiveFromISR(adcTaskHandle, &wake);
    if (wake)
      portYIELD_FROM_ISR();
  }

  void publish() {
    work.heartbeatUs = nowUs();
    portENTER_CRITICAL(&stateMux);
    shared = work;
    portEXIT_CRITICAL(&stateMux);
  }

  Snapshot view() {
    portENTER_CRITICAL(&stateMux);
    Snapshot s = shared;
    portEXIT_CRITICAL(&stateMux);
    uint64_t now = nowUs();
    if (s.state == State::Running) {
      if (now - s.heartbeatUs > 1500000)
        s.fault = Fault::Task;
      else if (!s.lastFrameUs || now - s.lastFrameUs > cfg::NO_FRAME_TIMEOUT_US)
        s.fault = Fault::NoData;
      if (s.fault != Fault::None || !s.rateVerified)
        s.metrics.bpm = s.metrics.rrMs = s.metrics.rpm = 0;
    } else
      s.metrics.bpm = s.metrics.rrMs = s.metrics.rpm = 0;
    if (uiFault != Fault::None) {
      s.fault = uiFault;
      s.metrics.bpm = s.metrics.rrMs = s.metrics.rpm = 0;
    }
    return s;
  }

  void clearPlot() {
    portENTER_CRITICAL(&plotMux);
    plotHead = plotTail = plotCount = 0;
    ++plotEpoch;
    portEXIT_CRITICAL(&plotMux);
  }

  void pushPlot(int16_t smooth, int16_t noisy) {
    portENTER_CRITICAL(&plotMux);
    if (plotCount == cfg::PLOT_QUEUE_SIZE) {
      // Discard backlog and mark discontinuity; never display increasingly stale data.
      plotHead = plotTail = plotCount = 0;
      ++plotEpoch;
      ++plotOverruns;
    }
    plotQueue[plotHead] = PlotSample{smooth, noisy};
    plotHead = (plotHead + 1) % cfg::PLOT_QUEUE_SIZE;
    ++plotCount;
    portEXIT_CRITICAL(&plotMux);
  }

  int drainPlot(PlotSample* out, int capacity, bool& reset) {
    portENTER_CRITICAL(&plotMux);
    reset = uiEpoch != plotEpoch;
    uiEpoch = plotEpoch;
    if (plotCount > capacity) {
      plotTail = (plotTail + plotCount - capacity) % cfg::PLOT_QUEUE_SIZE;
      plotCount = capacity;
      reset = true;
      ++plotOverruns;
    }
    int n = 0;
    while (plotCount && n < capacity) {
      out[n++] = plotQueue[plotTail];
      plotTail = (plotTail + 1) % cfg::PLOT_QUEUE_SIZE;
      --plotCount;
    }
    uint32_t over = plotOverruns;
    portEXIT_CRITICAL(&plotMux);
    if (over != uiOverruns) {
      uiOverruns = over;
      Serial.println("[DISPLAY] backlog dropped; graph continuity reset");
    }
    return n;
  }

  // SPI owner is always adcTask. Register and data transactions use one conservative speed.
  void selectADS() {
    adsSPI.beginTransaction(adsSettings);
    digitalWrite(cfg::ADS_CS, LOW);
    delayMicroseconds(cfg::SPI_MARGIN_US);
  }

  void releaseADS() {
    delayMicroseconds(cfg::SPI_MARGIN_US);
    digitalWrite(cfg::ADS_CS, HIGH);
    adsSPI.endTransaction();
    delayMicroseconds(cfg::SPI_MARGIN_US);
  }

  void command(uint8_t op) {
    selectADS();
    adsSPI.transfer(op);
    releaseADS();
  }

  uint8_t readReg(uint8_t addr) {
    selectADS();
    adsSPI.transfer(0x20 | addr);
    delayMicroseconds(cfg::SPI_MARGIN_US);
    adsSPI.transfer(0);
    delayMicroseconds(cfg::SPI_MARGIN_US);
    uint8_t v = adsSPI.transfer(0);
    releaseADS();
    return v;
  }

  void writeReg(uint8_t addr, uint8_t value) {
    selectADS();
    adsSPI.transfer(0x40 | addr);
    delayMicroseconds(cfg::SPI_MARGIN_US);
    adsSPI.transfer(0);
    delayMicroseconds(cfg::SPI_MARGIN_US);
    adsSPI.transfer(value);
    releaseADS();
    delay(2);
  }

  uint8_t registerMask(uint8_t reg) {
    return reg == 8 ? 0xE0 : (reg == 11 ? 0xFC : 0xFF);
  }

  uint8_t expectedRegisters[12] = {};

  bool checkReg(uint8_t reg) {
    uint8_t v = readReg(reg), mask = registerMask(reg);
    if ((v & mask) != (expectedRegisters[reg] & mask)) {
      work.failReg = reg;
      work.expected = expectedRegisters[reg];
      work.actual = v;
      Serial.printf("[CONFIG] reg=0x%02X expected=0x%02X actual=0x%02X mask=0x%02X\n", reg,
                    work.expected, v, mask);
      return false;
    }
    return true;
  }

  bool irqAttached = false;

  void stopADC() {
    if (irqAttached) {
      detachInterrupt(digitalPinToInterrupt(cfg::ADS_DRDY));
      irqAttached = false;
    }
    digitalWrite(cfg::ADS_START, LOW);
    command(0x11);
    command(0x0A); // SDATAC, STOP. Stay in command/RDATA mode.
    delay(10);
    ulTaskNotifyTake(pdTRUE, 0);
  }

  void disableExcitation() {
    // Best effort after STOP: disable respiration excitation, RLD, and lead-off
    // currents. This is not an electrical disconnect or a safety interlock.
    writeReg(0x09, 0x02);
    writeReg(0x06, 0x00);
    writeReg(0x07, 0x00);
  }
  enum class FrontEnd : uint8_t { Patient, Square, Shorted };

  Fault configure(FrontEnd mode) {
    stopADC();
    uint8_t values[12] = {
        0x73,        0x02,
        0xE0,        cfg::LOFF_CFG,
        cfg::CH1SET, cfg::CH2SET,
        0x2C,        0x0C,
        0x00,        uint8_t(cfg::RESP_ENABLED ? (0xC2 | (cfg::RESP_PHASE_CODE << 2)) : 0x02),
        0x03,        0x0C};
    if (mode != FrontEnd::Patient) {
      // Square: internal ±1 mV, 1 Hz. Shorted: both PGA inputs tied to mid-reference.
      values[2] = mode == FrontEnd::Square ? 0xA3 : 0xA0;
      values[4] = values[5] = mode == FrontEnd::Square ? 0x05 : 0x01;
      values[6] = values[7] = 0;
      values[9] = 0x02;
    }
    memcpy(expectedRegisters, values, sizeof(values));
    for (uint8_t reg = 1; reg <= 11; ++reg) {
      writeReg(reg, values[reg]);
      if (!checkReg(reg))
        return Fault::Register;
    }
    // The reset-default gain is 6 and both live/test gains remain 6. No gain change.
    delay(300); // Internal reference startup + analog settling margin.
    return Fault::None;
  }

  void startADC() {
    portENTER_CRITICAL(&irqMux);
    irqSequence = 0;
    irqTimeUs = 0;
    portEXIT_CRITICAL(&irqMux);
    ulTaskNotifyTake(pdTRUE, 0);
    attachInterrupt(digitalPinToInterrupt(cfg::ADS_DRDY), onDrdy, FALLING);
    irqAttached = true;
    if (cfg::START_BY_OPCODE) {
      digitalWrite(cfg::ADS_START, LOW);
      command(0x08);
    } else
      digitalWrite(cfg::ADS_START, HIGH);
    // RDATAC is intentionally NEVER entered. Each fresh conversion uses RDATA.
  }

  // Reads only once for the newest edge. Old notification counts are not a FIFO.
  bool nextFrame(uint32_t& consumed, ecg::Frame& f, Edge& e, Fault& issue) {
    issue = Fault::None;
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(20));
    e = edgeSnapshot();
    if (e.seq == consumed)
      return false;
    uint32_t pending = e.seq - consumed;
    consumed = e.seq;
    if (pending > 1) {
      work.lost += pending - 1;
      issue = Fault::DataLoss;
    }
    uint64_t readStart = nowUs();
    if (readStart < e.us || readStart - e.us > cfg::MAX_READ_LATENCY_US) {
      ++work.late;
      issue = Fault::DataLoss;
      return false;
    }
    uint8_t b[9];
    selectADS();
    adsSPI.transfer(0x12);
    delayMicroseconds(cfg::SPI_MARGIN_US);
    for (uint8_t& v : b)
      v = adsSPI.transfer(0);
    releaseADS();
    // TI permits RDATA to overlap an update without corrupting its latched data.
    // We reject that overlap only to keep unambiguous sample/edge association.
    ecg::ReadCheck result = ecg::checkRead(e.seq, edgeSnapshot().seq, e.us, readStart, b);
    if (result != ecg::ReadCheck::Ok) {
      if (result == ecg::ReadCheck::Header) {
        ++work.bad;
        issue = Fault::BadFrame;
      } else {
        ++work.late;
        issue = Fault::DataLoss;
      }
      return false;
    }
    if (!ecg::decodeFrame(b, f)) {
      ++work.bad;
      issue = Fault::BadFrame;
      return false;
    }
    ++work.frames;
    work.lastFrameUs = e.us;
    return true;
  }

  bool popCommand(char& c) {
    return xQueueReceive(commandQueue, &c, 0) == pdTRUE;
  }

  // Break the trace across a missed sample. Do not reset the heart-rate
  // detector or raise a screen fault; a short gap is not a failed monitor.
  void markTraceGap() {
    pushPlot(cfg::PLOT_GAP, cfg::PLOT_GAP);
  }

  struct TestCapture {
    uint32_t edges = 0, count = 0;
    int32_t lo1 = INT32_MAX, hi1 = INT32_MIN, lo2 = INT32_MAX, hi2 = INT32_MIN;
    int flips1 = 0, flips2 = 0;
    bool intact = true;
  };

  void logTest(const char* name, const TestCapture& t) {
    Serial.printf("[SELFTEST] %s edges=%lu read=%lu CH1=%ld..%ld CH2=%ld..%ld flips=%d/%d\n", name,
                  (unsigned long)t.edges, (unsigned long)t.count, (long)t.lo1, (long)t.hi1,
                  (long)t.lo2, (long)t.hi2, t.flips1, t.flips2);
  }

  bool testStreamOk(const TestCapture& t, uint32_t windowMs) {
    if (!t.edges || !t.intact)
      return false;
    return t.edges * 1000 >= windowMs * 450 && t.edges * 1000 <= windowMs * 550 &&
           t.count * 1000 >= windowMs * 400 && t.count * 1000 <= windowMs * 540;
  }

  bool squareClean(const TestCapture& t) {
    return t.lo1 < -5000 && t.hi1 > 5000 && t.lo2 < -5000 && t.hi2 > 5000 && t.lo1 >= -80000 &&
           t.hi1 <= 80000 && t.lo2 >= -80000 && t.hi2 <= 80000 && t.flips1 >= 5 && t.flips1 <= 10 &&
           t.flips2 >= 5 && t.flips2 <= 10;
  }

  bool squareVisible(const TestCapture& t) {
    return t.lo1 < -5000 && t.hi1 > 5000 && t.lo2 < -5000 && t.hi2 > 5000 && t.flips1 >= 5 &&
           t.flips2 >= 5;
  }

  bool shortQuiet(const TestCapture& t) {
    auto absOk = [](int32_t v) { return v <= cfg::SHORT_MAX_ABS && v >= -cfg::SHORT_MAX_ABS; };
    return t.lo1 != INT32_MAX && t.lo2 != INT32_MAX && t.hi1 - t.lo1 < cfg::SHORT_MAX_PP &&
           t.hi2 - t.lo2 < cfg::SHORT_MAX_PP && absOk(t.lo1) && absOk(t.hi1) && absOk(t.lo2) &&
           absOk(t.hi2);
  }

  Fault captureTest(uint32_t windowMs, TestCapture& t) {
    t = TestCapture{};
    uint32_t consumed = 0, badAt = work.bad, lostAt = work.lost + work.late;
    int sign1 = 0, sign2 = 0;
    uint64_t start = nowUs(), lastPublish = start;
    while (nowUs() - start < uint64_t(windowMs) * 1000) {
      char c;
      if (popCommand(c) && (c == 'S' || c == 'R')) {
        stopADC();
        return c == 'R' ? Fault::Restart : Fault::Stopped;
      }
      ecg::Frame f;
      Edge e;
      Fault issue;
      if (nextFrame(consumed, f, e, issue) && nowUs() - start > 100000) {
        ++t.count;
        t.lo1 = std::min(t.lo1, f.resp);
        t.hi1 = std::max(t.hi1, f.resp);
        t.lo2 = std::min(t.lo2, f.ecg);
        t.hi2 = std::max(t.hi2, f.ecg);
        int a = f.resp > 5000 ? 1 : (f.resp < -5000 ? -1 : sign1);
        int b = f.ecg > 5000 ? 1 : (f.ecg < -5000 ? -1 : sign2);
        if (sign1 && a != sign1)
          ++t.flips1;
        if (sign2 && b != sign2)
          ++t.flips2;
        sign1 = a;
        sign2 = b;
      }
      if (nowUs() - lastPublish > 50000) {
        publish();
        lastPublish = nowUs();
      }
    }
    t.edges = edgeSnapshot().seq;
    t.intact = work.bad == badAt && work.lost + work.late == lostAt;
    stopADC();
    return Fault::None;
  }

  Fault initializeADC() {
    work.state = State::Configuring;
    work.fault = Fault::None;
    work.rateVerified = false;
    work.metrics = ecg::Metrics{};
    work.lastFrameUs = 0;
    clearPlot();
    publish();
    stopADC();
    digitalWrite(cfg::ADS_RESET, HIGH);
    delay(1000);
    digitalWrite(cfg::ADS_RESET, LOW);
    delayMicroseconds(100);
    digitalWrite(cfg::ADS_RESET, HIGH);
    delay(20);
    // Ensure a physical START transition before first DOUT use; then halt again.
    digitalWrite(cfg::ADS_START, HIGH);
    delay(20);
    digitalWrite(cfg::ADS_START, LOW);
    delay(20);
    command(0x02);
    command(0x11);
    command(0x0A);
    delay(10);
    for (unsigned i = 0; i < 3; ++i) {
      work.id = readReg(0);
      Serial.printf("[ADS] ID[%u]=0x%02X\n", i, work.id);
      if (work.id != 0x73)
        return Fault::Id;
    }
    Fault fault;
    if (cfg::STARTUP_SELF_TEST) {
      fault = configure(FrontEnd::Square);
      if (fault != Fault::None)
        return fault;
      work.state = State::SelfTest;
      publish();
      startADC();
      TestCapture square;
      fault = captureTest(cfg::SELF_TEST_MS, square);
      if (fault != Fault::None)
        return fault;
      logTest("square", square);
      if (!square.edges)
        return Fault::NoData;
      if (!testStreamOk(square, cfg::SELF_TEST_MS) || !squareVisible(square))
        return Fault::SelfTest;
      if (!squareClean(square)) {
        // A connected body couples into the 1 mV test. Confirm the converter with inputs shorted.
        Serial.println("[SELFTEST] square wave disturbed; checking shorted inputs");
        fault = configure(FrontEnd::Shorted);
        if (fault != Fault::None)
          return fault;
        work.state = State::SelfTest;
        publish();
        startADC();
        TestCapture quiet;
        fault = captureTest(cfg::SHORT_TEST_MS, quiet);
        if (fault != Fault::None)
          return fault;
        logTest("short", quiet);
        if (!quiet.edges)
          return Fault::NoData;
        if (!testStreamOk(quiet, cfg::SHORT_TEST_MS) || !shortQuiet(quiet))
          return Fault::SelfTest;
        Serial.println("[SELFTEST] shorted-input check passed");
      }
    }
    fault = configure(FrontEnd::Patient);
    if (fault != Fault::None)
      return fault;
    engine.reset();
    work.metrics = engine.metrics();
    work.state = State::Running;
    work.fault = Fault::None;
    work.rateVerified = false;
    work.lastFrameUs = 0;
    work.rateHz = 0;
    clearPlot();
    startADC();
    publish();
    return Fault::None;
  }

  Fault liveSession() {
    uint32_t consumed = 0, rateEdges = 0, repeated = 0;
    uint32_t badStreak = 0, recentErrors = 0;
    int32_t old1 = 0, old2 = 0;
    bool haveOld = false;
    uint8_t auditReg = 0;
    uint64_t start = nowUs(), rateStart = start, errorStart = start, auditStart = start,
             lastPublish = start, previousSample = 0;
    for (;;) {
      char c;
      if (popCommand(c) && (c == 'R' || c == 'S'))
        return c == 'R' ? Fault::Restart : Fault::Stopped;
      ecg::Frame f;
      Edge e;
      Fault issue;
      bool got = nextFrame(consumed, f, e, issue);
      uint64_t now = nowUs();
      if (issue != Fault::None) {
        markTraceGap();
        work.lastFault = issue;
        ++recentErrors;
        if (issue == Fault::BadFrame) {
          if (++badStreak >= 3)
            return Fault::BadFrame;
        }
      }
      if (got) {
        badStreak = 0;
        // 500 Hz samples are 2 ms apart. Ordinary scheduling jitter must not
        // wipe the rate and force the error screen. A 20 ms hole is a real gap.
        if (previousSample && (e.us <= previousSample || e.us - previousSample > 20000)) {
          markTraceGap();
          ++recentErrors;
        }
        previousSample = e.us;
        if (haveOld && f.resp == old1 && f.ecg == old2)
          ++repeated;
        else
          repeated = 0;
        old1 = f.resp;
        old2 = f.ecg;
        haveOld = true;
        // A constant analog input is not proof of SPI failure. Warn and suppress
        // rates, but do NOT automatically reset the ADC for a flat waveform.
        work.fault = repeated >= cfg::SAMPLE_HZ * 3 ? Fault::Stuck : Fault::None;
        bool hadLeads = work.metrics.leadsOn;
        int16_t y = cfg::PLOT_GAP, raw = cfg::PLOT_GAP;
        bool plotPoint = engine.process(f, e.us, y, raw);
        work.metrics = engine.metrics();
        if (hadLeads && !work.metrics.leadsOn)
          clearPlot();
        if (plotPoint)
          pushPlot(y, raw);
        // One register at a time, only just after a data read. RREG is legal because
        // the device remains in SDATAC/RDATA mode. No disruptive periodic STOP.
        if (now - auditStart >= cfg::REG_AUDIT_INTERVAL_US && now - e.us < 800) {
          if (!checkReg(auditReg))
            return Fault::Register;
          auditReg = (auditReg + 1) % 12;
          auditStart = nowUs();
        }
      }
      if (now - (work.lastFrameUs ? work.lastFrameUs : start) > cfg::NO_FRAME_TIMEOUT_US)
        return Fault::NoData;
      if (now - rateStart >= 1000000) {
        uint32_t edges = edgeSnapshot().seq;
        work.rateHz = (edges - rateEdges) * 1000000.0f / float(now - rateStart);
        rateStart = now;
        rateEdges = edges;
        if (work.rateHz < 450 || work.rateHz > 550)
          return Fault::Rate;
        work.rateVerified = true;
      }
      if (now - errorStart >= 1000000) {
        if (recentErrors >= 10)
          return Fault::DataLoss;
        recentErrors = 0;
        errorStart = now;
      }
      if (now - lastPublish >= 50000) {
        publish();
        lastPublish = now;
      }
    }
  }

  void acquisitionTask(void*) {
    adcTaskHandle = xTaskGetCurrentTaskHandle();
    adsSPI.begin(cfg::ADS_SCLK, cfg::ADS_MISO, cfg::ADS_MOSI, cfg::ADS_CS);
    engine.begin();
    bool attempt = true;
    for (;;) {
      if (!attempt) {
        publish();
        char c;
        if (xQueueReceive(commandQueue, &c, pdMS_TO_TICKS(100)) == pdTRUE && c == 'R') {
          work.recoveries = 0;
          work.lastFault = Fault::None;
          attempt = true;
        }
        continue;
      }
      Fault f = initializeADC();
      if (f == Fault::None)
        f = liveSession();
      stopADC();
      disableExcitation();
      engine.reset();
      work.metrics = engine.metrics();
      work.rateVerified = false;
      work.lastFrameUs = 0;
      clearPlot();
      if (f == Fault::Restart) {
        work.recoveries = 0;
        work.lastFault = Fault::None;
        attempt = true;
        continue;
      }
      if (f == Fault::Stopped) {
        work.state = State::Stopped;
        work.fault = f;
        attempt = false;
        publish();
        continue;
      }
      work.lastFault = work.fault = f;
      Serial.printf("[FAULT] %s; recoveries=%u/%u\n", faultText(f), work.recoveries,
                    cfg::MAX_AUTO_RECOVERIES);
      if (work.recoveries >= cfg::MAX_AUTO_RECOVERIES) {
        work.state = State::Latched;
        attempt = false;
        publish();
        continue;
      }
      ++work.recoveries;
      work.state = State::Recovering;
      publish();
      uint64_t t = nowUs();
      while (nowUs() - t < 2000000) {
        char c;
        if (popCommand(c)) {
          if (c == 'S') {
            attempt = false;
            work.state = State::Stopped;
            work.fault = Fault::Stopped;
            break;
          }
          if (c == 'R') {
            work.recoveries = 0;
            work.lastFault = Fault::None;
            break;
          }
        }
        publish();
        vTaskDelay(pdMS_TO_TICKS(50));
      }
    }
  }
} // namespace

#endif // ADS1292_H
