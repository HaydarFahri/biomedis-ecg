#ifndef ECG_PROCESSING_H
#define ECG_PROCESSING_H

/*
  ecg_processing.h - ECG and respiration filtering, beat detection, and breath rate.

  No display and no Wi-Fi. The ADS1292R reader in ADS1292.h feeds it samples.
  Included once from the sketch.
*/

#include "settings.h"
#include <stddef.h>
#include <stdint.h>
#include <math.h>
#include <algorithm>

namespace ecg {
  struct Frame {
    uint32_t status = 0;
    int32_t resp = 0, ecg = 0;
  };

  int32_t decode24(const uint8_t* p);
  bool decodeFrame(const uint8_t* p, Frame& f);

  enum class ChannelState : uint8_t {
    Acquiring,
    Ready,
    LeadOff,
    Clipped,
    Low,
    Artifact,
    NoRate,
    Unstable,
    Disabled
  };
  const char* channelText(ChannelState s);

  struct Metrics {
    int bpm = 0, rrMs = 0, rpm = 0;
    bool leadsKnown = false, leadsOn = false, plotOffscale = false;
    uint8_t leadMask = 0;
    ChannelState ecgState = ChannelState::Acquiring;
    ChannelState respState = ChannelState::Acquiring;
    float ecgPPuV = 0, respRmsuV = 0;
  };

  // Direct-form-II biquad. Coefficients are normalized at construction time.
  class Biquad {
  public:
    void highPass(float f, float fs, float q = 0.70710678f);
    void lowPass(float f, float fs, float q = 0.70710678f);
    void notch(float f, float fs, float q = 30.0f);
    void reset();
    float step(float x);

  private:
    float b0_ = 1, b1_ = 0, b2_ = 0, a1_ = 0, a2_ = 0, z1_ = 0, z2_ = 0;
  };

  class HighPass1 {
  public:
    void begin(float f, float fs);
    void reset();
    float step(float x);

  private:
    float a_ = 0, x_ = 0, y_ = 0;
    bool first_ = true;
  };

  // Stores actual accepted event intervals; median reduces isolated timing jitter.
  class Intervals {
  public:
    void reset();
    void add(uint64_t eventUs, uint32_t minUs, uint32_t maxUs);
    void expire(uint64_t now, uint64_t timeoutUs);
    uint32_t median() const;
    bool ready(unsigned needed = 3) const;
    bool unstable() const;
    int rate() const;
    int lastMs() const;

    uint64_t lastEvent() const {
      return last_;
    }

  private:
    uint64_t last_ = 0;
    uint32_t intervals_[5] = {};
    unsigned n_ = 0, head_ = 0;
    uint32_t latest_ = 0;
  };

  class QrsDetector {
  public:
    void begin();
    void reset();
    void step(float uv, uint64_t timeUs);
    int bpm() const;
    int rrMs() const;

    bool unstable() const {
      return intervals_.unstable();
    }

  private:
    Biquad hp_, lp_;
    Intervals intervals_;
    uint64_t first_ = 0, lastCandidate_ = 0, candidateStart_ = 0, peakTime_ = 0;
    float envelope_ = 0, signal_ = 100, noise_ = 10, peak_ = 0, localMax_ = 0;
    bool active_ = false;
  };

  class BreathDetector {
  public:
    void reset();
    void step(float uv, float rms, uint64_t timeUs);
    int rpm() const;

    bool unstable() const {
      return intervals_.unstable();
    }

  private:
    Intervals intervals_;
    bool armed_ = false;
  };

  // Pure C++ signal pipeline: testable without ESP32/TFT libraries.
  class SignalEngine {
  public:
    void begin();
    void reset(); // Used on ANY acquisition discontinuity.
    // smoothY is the display filter. noisyY is baseline removal only.
    bool process(const Frame& f, uint64_t sampleUs, int16_t& smoothY, int16_t& noisyY);

    const Metrics& metrics() const {
      return m_;
    }

  private:
    void resetEcg(uint64_t t);
    void resetResp(uint64_t t);
    HighPass1 ecgHP_, respHP_;
    Biquad notch_, ecgLP_, plotLP_, respLP_;
    QrsDetector qrs_;
    BreathDetector breath_;
    Metrics m_;
    uint32_t goodLeadSamples_ = 0, decimation_ = 0, respDecimation_ = 0;
    uint64_t respRailUntil_ = 0, respRailSince_ = 0;
    uint64_t ecgSince_ = 0, respSince_ = 0, ecgClipUntil_ = 0, respClipUntil_ = 0,
             plotClipUntil_ = 0, inputSettleUntil_ = 0;
    bool inputSettled_ = false, ecgClipping_ = false;
    uint32_t windowCount_ = 0;
    float winMin_ = 1e30f, winMax_ = -1e30f, hfSum_ = 0, bandSum_ = 0;
    bool ecgQuality_ = false, ecgArtifact_ = false;
    float respPower_ = 0;
  };

  // Validates association of a read with one DRDY edge. It cannot implement a CRC
  // because the ADS1292R data frame has no CRC field.
  enum class ReadCheck : uint8_t { Ok, NoEdge, Late, Overlap, Header };
  ReadCheck checkRead(uint32_t seqBefore, uint32_t seqAfter, uint64_t edgeUs, uint64_t startUs,
                      const uint8_t* bytes);
} // namespace ecg

namespace ecg {
  static constexpr float PI_F = 3.14159265358979323846f;

  int32_t decode24(const uint8_t* p) {
    uint32_t v = (uint32_t(p[0]) << 16) | (uint32_t(p[1]) << 8) | p[2];
    return (v & 0x800000u) ? int32_t(v) - 16777216L : int32_t(v);
  }

  bool decodeFrame(const uint8_t* p, Frame& f) {
    f.status = (uint32_t(p[0]) << 16) | (uint32_t(p[1]) << 8) | p[2];
    // 1100 + LOFF_STAT[4:0] + GPIO[1:0] + 13 zero bits (datasheet 8.5.1.5).
    if ((f.status & 0xF01FFFu) != 0xC00000u)
      return false;
    f.resp = decode24(p + 3);
    f.ecg = decode24(p + 6);
    return true;
  }

  ReadCheck checkRead(uint32_t before, uint32_t after, uint64_t edge, uint64_t start,
                      const uint8_t* p) {
    if (!edge)
      return ReadCheck::NoEdge;
    if (after != before)
      return ReadCheck::Overlap;
    if (start < edge || start - edge > cfg::MAX_READ_LATENCY_US)
      return ReadCheck::Late;
    Frame f;
    return decodeFrame(p, f) ? ReadCheck::Ok : ReadCheck::Header;
  }

  const char* channelText(ChannelState s) {
    switch (s) {
    case ChannelState::Ready:
      return "READY";
    case ChannelState::LeadOff:
      return "LEADS OFF";
    case ChannelState::Clipped:
      return "CLIPPED";
    case ChannelState::Low:
      return "SIGNAL LOW";
    case ChannelState::Artifact:
      return "CHECK SIGNAL";
    case ChannelState::NoRate:
      return "RATE UNAVAILABLE";
    case ChannelState::Unstable:
      return "RATE UNSTABLE";
    case ChannelState::Disabled:
      return "DISABLED";
    default:
      return "ACQUIRING";
    }
  }

  void Biquad::reset() {
    z1_ = z2_ = 0;
  }

  void Biquad::highPass(float f, float fs, float q) {
    float c = cosf(2 * PI_F * f / fs), a = sinf(2 * PI_F * f / fs) / (2 * q), d = 1 + a;
    b0_ = (1 + c) * 0.5f / d;
    b1_ = -(1 + c) / d;
    b2_ = b0_;
    a1_ = -2 * c / d;
    a2_ = (1 - a) / d;
    reset();
  }

  void Biquad::lowPass(float f, float fs, float q) {
    float c = cosf(2 * PI_F * f / fs), a = sinf(2 * PI_F * f / fs) / (2 * q), d = 1 + a;
    b0_ = (1 - c) * 0.5f / d;
    b1_ = (1 - c) / d;
    b2_ = b0_;
    a1_ = -2 * c / d;
    a2_ = (1 - a) / d;
    reset();
  }

  void Biquad::notch(float f, float fs, float q) {
    if (f <= 0) {
      b0_ = 1;
      b1_ = b2_ = a1_ = a2_ = 0;
      reset();
      return;
    }
    float c = cosf(2 * PI_F * f / fs), a = sinf(2 * PI_F * f / fs) / (2 * q), d = 1 + a;
    b0_ = 1 / d;
    b1_ = -2 * c / d;
    b2_ = b0_;
    a1_ = b1_;
    a2_ = (1 - a) / d;
    reset();
  }

  float Biquad::step(float x) {
    float y = b0_ * x + z1_;
    z1_ = b1_ * x - a1_ * y + z2_;
    z2_ = b2_ * x - a2_ * y;
    return y;
  }

  void HighPass1::begin(float f, float fs) {
    a_ = 1 / (1 + 2 * PI_F * f / fs);
    reset();
  }

  void HighPass1::reset() {
    x_ = y_ = 0;
    first_ = true;
  }

  float HighPass1::step(float x) {
    if (first_) {
      x_ = x;
      first_ = false;
      return 0;
    }
    float y = a_ * (y_ + x - x_);
    x_ = x;
    y_ = y;
    return y;
  }

  void Intervals::reset() {
    last_ = 0;
    n_ = head_ = 0;
    latest_ = 0;
  }

  void Intervals::add(uint64_t t, uint32_t low, uint32_t high) {
    if (last_ && t <= last_) {
      reset();
      last_ = t;
      return;
    }
    if (!last_) {
      last_ = t;
      return;
    }
    uint64_t dt = t - last_;
    if (dt < low)
      return; // Refractory: do not move the previous event.
    last_ = t;
    if (dt > high)
      return; // Drop this gap only. Keep the beats already accepted.
    latest_ = uint32_t(dt);
    intervals_[head_] = latest_;
    head_ = (head_ + 1) % 5;
    if (n_ < 5)
      ++n_;
  }

  void Intervals::expire(uint64_t t, uint64_t timeout) {
    if (last_ && (t < last_ || t - last_ > timeout))
      reset();
  }

  uint32_t Intervals::median() const {
    if (!n_)
      return 0;
    uint32_t v[5];
    for (unsigned i = 0; i < n_; ++i)
      v[i] = intervals_[i];
    for (unsigned i = 1; i < n_; ++i) {
      uint32_t x = v[i];
      unsigned j = i;
      while (j && v[j - 1] > x) {
        v[j] = v[j - 1];
        --j;
      }
      v[j] = x;
    }
    return v[n_ / 2];
  }

  bool Intervals::unstable() const {
    if (n_ < 3)
      return false;
    uint32_t mid = median();
    unsigned bad = 0;
    for (unsigned i = 0; i < n_; ++i)
      if (intervals_[i] < mid * 0.60f || intervals_[i] > mid * 1.50f)
        ++bad;
    return bad >= 2;
  }

  bool Intervals::ready(unsigned needed) const {
    return n_ >= needed && !unstable();
  }

  int Intervals::rate() const {
    return n_ >= 2 && median() ? int(lroundf(60000000.0f / median())) : 0;
  }

  int Intervals::lastMs() const {
    return latest_ ? int((latest_ + 500) / 1000) : 0;
  }

  void QrsDetector::begin() {
    hp_.highPass(5, cfg::SAMPLE_HZ);
    lp_.lowPass(20, cfg::SAMPLE_HZ);
    reset();
  }

  void QrsDetector::reset() {
    hp_.reset();
    lp_.reset();
    intervals_.reset();
    first_ = lastCandidate_ = candidateStart_ = peakTime_ = 0;
    envelope_ = peak_ = localMax_ = 0;
    signal_ = 100;
    noise_ = 10;
    active_ = false;
  }

  void QrsDetector::step(float uv, uint64_t t) {
    float band = fabsf(lp_.step(hp_.step(uv)));
    envelope_ += 0.15f * (band - envelope_);
    if (!first_)
      first_ = t;
    uint64_t timeout = std::max<uint64_t>(5000000, uint64_t(intervals_.median()) * 4);
    intervals_.expire(t, timeout);
    if (t - first_ < 2000000) {
      localMax_ = std::max(localMax_, envelope_);
      noise_ += 0.002f * (envelope_ - noise_);
      // A single startup spike must not become the detection threshold.
      signal_ = std::max(cfg::QRS_MIN_PEAK_UV, localMax_ * 0.40f);
      return;
    }
    float threshold = std::max(cfg::QRS_MIN_PEAK_UV, noise_ + 0.35f * (signal_ - noise_));
    if (!active_) {
      if (envelope_ > threshold && (!lastCandidate_ || t - lastCandidate_ >= 250000)) {
        active_ = true;
        candidateStart_ = peakTime_ = t;
        peak_ = envelope_;
      } else if (envelope_ < threshold)
        noise_ += 0.002f * (envelope_ - noise_);
      signal_ = std::max(cfg::QRS_MIN_PEAK_UV, signal_ * 0.9995f);
    } else {
      if (envelope_ > peak_) {
        peak_ = envelope_;
        peakTime_ = t;
      }
      if (envelope_ < threshold * 0.6f || t - candidateStart_ > 250000) {
        uint64_t width = t - candidateStart_;
        if (width >= 10000 && width <= 250000) {
          intervals_.add(peakTime_, 250000, 2400000);
          signal_ = 0.875f * signal_ + 0.125f * peak_;
        }
        lastCandidate_ = t;
        active_ = false;
      }
    }
  }

  int QrsDetector::bpm() const {
    return intervals_.rate();
  }

  int QrsDetector::rrMs() const {
    return intervals_.lastMs();
  }

  void BreathDetector::reset() {
    armed_ = false;
    intervals_.reset();
  }

  void BreathDetector::step(float uv, float rms, uint64_t t) {
    intervals_.expire(t, std::max<uint64_t>(12000000, uint64_t(intervals_.median()) * 2));
    float h = std::max(cfg::RESP_MIN_RMS_UV, 0.35f * rms);
    if (uv < -h)
      armed_ = true;
    if (armed_ && uv > h) {
      intervals_.add(t, 1200000, 10000000);
      armed_ = false;
    }
  }

  int BreathDetector::rpm() const {
    return intervals_.rate();
  }

  void SignalEngine::begin() {
    ecgHP_.begin(0.5f, cfg::SAMPLE_HZ);
    notch_.notch(cfg::NOTCH_HZ, cfg::SAMPLE_HZ);
    ecgLP_.lowPass(40, cfg::SAMPLE_HZ);
    plotLP_.lowPass(30, cfg::SAMPLE_HZ); // Smooth trace only. Beat detection stays on the 40 Hz path.
    respHP_.begin(0.05f, cfg::SAMPLE_HZ);
    respLP_.lowPass(0.8f, cfg::SAMPLE_HZ);
    qrs_.begin();
    reset();
  }

  void SignalEngine::resetEcg(uint64_t t) {
    ecgHP_.reset();
    notch_.reset();
    ecgLP_.reset();
    plotLP_.reset();
    qrs_.reset();
    ecgSince_ = t;
    windowCount_ = 0;
    winMin_ = 1e30f;
    winMax_ = -1e30f;
    hfSum_ = bandSum_ = 0;
    ecgQuality_ = ecgArtifact_ = false;
    m_.bpm = m_.rrMs = 0;
    m_.ecgPPuV = 0;
    m_.plotOffscale = false;
    plotClipUntil_ = 0;
  }

  void SignalEngine::resetResp(uint64_t t) {
    respHP_.reset();
    respLP_.reset();
    breath_.reset();
    respPower_ = 0;
    respSince_ = t;
    m_.rpm = 0;
    m_.respRmsuV = 0;
    respDecimation_ = 0;
  }

  void SignalEngine::reset() {
    m_ = Metrics{};
    goodLeadSamples_ = decimation_ = 0;
    respRailUntil_ = respRailSince_ = 0;
    ecgClipUntil_ = respClipUntil_ = inputSettleUntil_ = 0;
    inputSettled_ = false;
    ecgClipping_ = false;
    resetEcg(0);
    resetResp(0);
    if (!cfg::RESP_ENABLED)
      m_.respState = ChannelState::Disabled;
  }

  int16_t plotSample(float uv, bool clamp) {
    float y = cfg::PLOT_H / 2.0f - cfg::ECG_POLARITY * uv * cfg::ECG_PIXELS_PER_UV;
    if (!isfinite(y))
      return cfg::PLOT_GAP;
    const float lo = 2.0f;
    const float hi = float(cfg::PLOT_H - 3);
    if (clamp) {
      if (y < lo)
        y = lo;
      else if (y > hi)
        y = hi;
      return int16_t(lroundf(y));
    }
    if (y < lo || y > hi)
      return cfg::PLOT_GAP;
    return int16_t(lroundf(y));
  }

  bool SignalEngine::process(const Frame& f, uint64_t t, int16_t& smoothY, int16_t& noisyY) {
    bool output = (++decimation_ >= cfg::PLOT_DECIMATION);
    if (output)
      decimation_ = 0;
    smoothY = noisyY = cfg::PLOT_GAP;
    m_.leadsKnown = true;
    m_.leadMask = uint8_t((f.status >> 15) & cfg::ECG_LEAD_MASK);
    bool clipE = f.ecg >= cfg::CLIP_CODE || f.ecg <= -cfg::CLIP_CODE;
    bool clipR = f.resp >= cfg::CLIP_CODE || f.resp <= -cfg::CLIP_CODE;

    // After entering the live patient-input mode, let the running analog front end,
    // RLD and electrode path settle before interpreting rail hits as signal faults.
    // The ADC continues to run and frames continue to be consumed during this time.
    if (m_.leadMask) {
      goodLeadSamples_ = 0;
      m_.leadsOn = false;
      inputSettled_ = false;
      inputSettleUntil_ = 0;
      ecgClipping_ = false;
      resetEcg(0);
      resetResp(0);
      m_.ecgState = ChannelState::LeadOff;
      m_.respState = cfg::RESP_ENABLED ? ChannelState::LeadOff : ChannelState::Disabled;
      return output;
    }
    if (!inputSettled_) {
      if (!inputSettleUntil_)
        inputSettleUntil_ = t + 2000000;
      if (t < inputSettleUntil_) {
        goodLeadSamples_ = 0;
        m_.leadsOn = false;
        m_.bpm = m_.rrMs = m_.rpm = 0;
        m_.ecgState = ChannelState::Acquiring;
        m_.respState = cfg::RESP_ENABLED ? ChannelState::Acquiring : ChannelState::Disabled;
        return output;
      }
      inputSettled_ = true;
      inputSettleUntil_ = 0;
      goodLeadSamples_ = 0;
      ecgClipping_ = false;
      resetEcg(t);
      resetResp(t);
    }

    if (clipR)
      respRailUntil_ = t + 1000000;
    bool railHeld = respRailUntil_ && t < respRailUntil_;
    if (railHeld) {
      if (!respRailSince_)
        respRailSince_ = t;
    } else
      respRailSince_ = 0;
    // An unplugged 3-lead jack holds respiration at the rail. The DC comparators
    // can still read "connected", so that hold with no qualified ECG is leads-off.
    bool openInput = !ecgQuality_ && respRailSince_ && t - respRailSince_ >= 4000000;
    bool suspectOpen = !ecgQuality_ && respRailSince_ && t - respRailSince_ >= 500000;
    if (openInput) {
      // Invalidate immediately. A later recovery gets a fresh patient-input settling window.
      goodLeadSamples_ = 0;
      m_.leadsOn = false;
      inputSettled_ = false;
      inputSettleUntil_ = 0;
      ecgClipping_ = false;
      resetEcg(0);
      resetResp(0);
      m_.ecgState = ChannelState::LeadOff;
      m_.respState = cfg::RESP_ENABLED ? ChannelState::LeadOff : ChannelState::Disabled;
      return output;
    }
    if (goodLeadSamples_ < cfg::SAMPLE_HZ / 2)
      ++goodLeadSamples_;
    m_.leadsOn = goodLeadSamples_ >= cfg::SAMPLE_HZ / 2 && !suspectOpen;
    if (goodLeadSamples_ < cfg::SAMPLE_HZ / 2) {
      m_.bpm = m_.rrMs = m_.rpm = 0;
      m_.ecgState = ChannelState::Acquiring;
      m_.respState = cfg::RESP_ENABLED ? ChannelState::Acquiring : ChannelState::Disabled;
      return output;
    }
    if (!ecgSince_)
      resetEcg(t);
    if (!respSince_)
      resetResp(t);
    if (clipE) {
      // Hold the clipped state, but reset the ECG pipeline only on the transition
      // into clipping. Previously every clipped sample restarted the warm-up timer.
      ecgClipUntil_ = t + 1000000;
      if (!ecgClipping_) {
        ecgClipping_ = true;
        resetEcg(t);
      }
    } else if (ecgClipping_) {
      // One clean reset when the input leaves the rail, then allow normal warm-up.
      ecgClipping_ = false;
      resetEcg(t);
    }
    if (clipR) {
      respClipUntil_ = t + 1000000;
      resetResp(t);
    }

    float hp = ecgHP_.step(f.ecg * cfg::UV_PER_COUNT2);
    float e0 = notch_.step(hp);
    float e = ecgLP_.step(e0);
    float shown = plotLP_.step(e);
    float r = respLP_.step(respHP_.step(f.resp * cfg::UV_PER_COUNT1));
    if (!isfinite(hp) || !isfinite(e) || !isfinite(shown) || !isfinite(r)) {
      reset();
      return output;
    }
    if (t >= ecgClipUntil_) {
      winMin_ = std::min(winMin_, e);
      winMax_ = std::max(winMax_, e);
      hfSum_ += (e0 - e) * (e0 - e);
      bandSum_ += e * e;
      if (++windowCount_ >= cfg::SAMPLE_HZ * 2) {
        m_.ecgPPuV = winMax_ - winMin_;
        float hf = sqrtf(hfSum_ / windowCount_), rms = sqrtf(bandSum_ / windowCount_);
        ecgArtifact_ = m_.ecgPPuV > cfg::ECG_MAX_PP_UV || (hf > cfg::ECG_MAX_HF_RMS_UV && hf > rms);
        ecgQuality_ = m_.ecgPPuV >= cfg::ECG_MIN_PP_UV && !ecgArtifact_;
        windowCount_ = 0;
        winMin_ = 1e30f;
        winMax_ = -1e30f;
        hfSum_ = bandSum_ = 0;
      }
      qrs_.step(e, t);
    }
    m_.bpm = m_.rrMs = 0;
    if (t < ecgClipUntil_)
      m_.ecgState = ChannelState::Clipped;
    else if (t - ecgSince_ < cfg::ECG_WARMUP_US)
      m_.ecgState = ChannelState::Acquiring;
    else if (ecgArtifact_)
      m_.ecgState = ChannelState::Artifact;
    else if (!ecgQuality_)
      m_.ecgState = ChannelState::Low;
    else if (!qrs_.bpm())
      m_.ecgState = ChannelState::NoRate;
    else if (qrs_.unstable())
      m_.ecgState = ChannelState::Unstable;
    else
      m_.ecgState = ChannelState::Ready;
    // Keep the last accepted beat visible. One noisy window must not blank it.
    if (m_.ecgState != ChannelState::Clipped && m_.ecgState != ChannelState::Acquiring) {
      m_.bpm = qrs_.bpm();
      m_.rrMs = qrs_.rrMs();
    }

    respPower_ += 0.0004f * (r * r - respPower_); // ~5-second RMS time constant.
    m_.respRmsuV = sqrtf(std::max(0.0f, respPower_));
    if (++respDecimation_ >= 10) {
      respDecimation_ = 0;
      if (t >= respClipUntil_ && m_.respRmsuV >= cfg::RESP_MIN_RMS_UV &&
          m_.respRmsuV <= cfg::RESP_MAX_RMS_UV)
        breath_.step(r, m_.respRmsuV, t);
      else
        breath_.reset();
    }
    m_.rpm = 0;
    if (!cfg::RESP_ENABLED)
      m_.respState = ChannelState::Disabled;
    else if (t < respClipUntil_)
      m_.respState = ChannelState::Clipped;
    else if (t - respSince_ < cfg::RESP_WARMUP_US)
      m_.respState = ChannelState::Acquiring;
    else if (m_.respRmsuV < cfg::RESP_MIN_RMS_UV)
      m_.respState = ChannelState::Low;
    else if (m_.respRmsuV > cfg::RESP_MAX_RMS_UV)
      m_.respState = ChannelState::Artifact;
    else if (breath_.unstable())
      m_.respState = ChannelState::Unstable;
    else if (!breath_.rpm())
      m_.respState = ChannelState::NoRate;
    else {
      m_.respState = ChannelState::Ready;
      m_.rpm = breath_.rpm();
    }

    // A drawn trace does not imply a valid rate. Clipped/settling data are gaps.
    if (suspectOpen) {
      smoothY = noisyY = cfg::PLOT_GAP;
      m_.bpm = m_.rrMs = m_.rpm = 0;
      m_.ecgState = ChannelState::Acquiring;
      if (cfg::RESP_ENABLED)
        m_.respState = ChannelState::Clipped;
    }
    // Smooth uses notch + low-pass. Noisy keeps the high-pass only, so hum stays visible.
    if (output && !suspectOpen && t >= ecgClipUntil_ && t - ecgSince_ >= 500000) {
      smoothY = plotSample(shown, false);
      noisyY = plotSample(hp, true);
      if (smoothY == cfg::PLOT_GAP)
        plotClipUntil_ = t + 1000000;
    }
    m_.plotOffscale = t < plotClipUntil_;
    return output;
  }
} // namespace ecg

#endif // ECG_PROCESSING_H
