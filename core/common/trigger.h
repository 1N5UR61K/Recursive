// Audio-driven triggering shared by the hybrid FX/synth modules (Crystal, Metamorph).
// Portable C++, no allocation after prepare(), safe on the audio thread.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace mmfx {

// Detects hits (onsets) in an audio stream: short-term power jumping up by `rise` dB
// compared with its average over the last ~20 ms, while also being above an
// absolute threshold. Slow swells (pads, beating chords) don't count, sudden
// attacks (drums, plucks) do.
class OnsetTrigger {
 public:
  void prepare(double sr, double shortMs = 5.0, double lookMs = 60.0, double skipMs = 5.0) {
    sr_ = sr;
    atk_ = rel_ = coef(shortMs);  // short-term power
    stride_ = std::max(1, int(sr * 0.001 * lookMs / kSlots + 0.5));  // look-back window
    // The newest few slots are skipped so the rise itself doesn't raise the average.
    skip_ = std::max(0, std::min(kSlots - 4, int(skipMs / lookMs * kSlots + 0.5)));
    reset();
  }
  void reset() {
    env_ = 0.0f; holdLeft_ = 0; count_ = 0; pos_ = 0;
    std::fill(hist_, hist_ + kSlots, 0.0f);
  }

  // Scans n samples. Returns the sample index of the first hit (or -1) and its
  // velocity (0..1). thresholdDb: -60..0, sensitivity: 0..1, holdMs: re-trigger lock.
  int process(const float* l, const float* r, int n, float thresholdDb, float sensitivity, float holdMs,
              float& velocity) {
    const float riseDb = 12.0f - 9.0f * std::max(0.0f, std::min(1.0f, sensitivity));  // 12..3 dB
    // env_ is a mean-square (power) envelope, so dB -> ratio uses 0.1.
    const float thr = std::pow(10.0f, thresholdDb * 0.1f);
    const float riseRatio = std::pow(10.0f, riseDb * 0.1f);
    const int hold = int(std::max(5.0f, holdMs) * 0.001 * sr_);
    int hit = -1;
    for (int i = 0; i < n; ++i) {
      const float x = 0.5f * (l[i] * l[i] + r[i] * r[i]);
      env_ += (x > env_ ? atk_ : rel_) * (x - env_);
      if (++count_ >= stride_) {  // envelope history, one slot every ~0.3 ms
        count_ = 0;
        hist_[pos_] = env_;
        pos_ = (pos_ + 1) % kSlots;
      }
      if (holdLeft_ > 0) { --holdLeft_; continue; }
      if (hit < 0 && env_ > thr) {
        float avg = 0.0f;  // average power over the look-back window (minus the newest slots)
        const int used = kSlots - skip_;
        for (int k = 0; k < used; ++k) avg += hist_[(pos_ + k) % kSlots];  // oldest first
        avg *= 1.0f / float(used);
        if (env_ <= avg * riseRatio + 1e-10f) continue;
        hit = i;
        const float db = 10.0f * std::log10(env_ + 1e-12f);
        velocity = std::max(0.1f, std::min(1.0f, (db - thresholdDb) / 30.0f + 0.3f));
        holdLeft_ = hold;
        hits.fetch_add(1, std::memory_order_relaxed);
      }
    }
    return hit;
  }

  std::atomic<int> hits { 0 };  // counts hits, for the UI's trigger light

 private:
  float coef(double ms) const { return float(1.0 - std::exp(-1.0 / (0.001 * ms * sr_))); }
  static constexpr int kSlots = 32;
  double sr_ = 48000.0;
  float atk_ = 0, rel_ = 0, env_ = 0;
  float hist_[kSlots] = {};
  int stride_ = 1, count_ = 0, pos_ = 0, skip_ = 0;
  int holdLeft_ = 0;
};

// Picks the note for each hit from a scale.
class ScaleWalker {
 public:
  enum Mode { FIXED = 0, UP, RANDOM };
  enum Scale { MAJOR = 0, MINOR, PENTA_MAJOR, PENTA_MINOR, DORIAN, PHRYGIAN, HARMONIC_MINOR, CHROMATIC,
               ROOT_FIFTH, SCALE_COUNT };

  // root: MIDI note; octaves: 1..3. Returns the note to play for this hit.
  float next(int mode, int scale, float root, int octaves) {
    if (mode == FIXED) return root;
    int len = 0;
    const int* deg = degrees(scale, len);
    const int total = len * std::max(1, std::min(3, octaves));
    int idx;
    if (mode == UP) {
      idx = step_ = (step_ + 1) % total;
    } else {
      idx = int(rnd() * float(total)) % total;
      if (idx == last_ && total > 1) idx = (idx + 1 + int(rnd() * float(total - 1))) % total;
    }
    last_ = idx;
    return root + float(12 * (idx / len) + deg[idx % len]);
  }
  void reset() { step_ = -1; last_ = -1; }

 private:
  static const int* degrees(int scale, int& len) {
    static const int major[] = { 0, 2, 4, 5, 7, 9, 11 };
    static const int minor[] = { 0, 2, 3, 5, 7, 8, 10 };
    static const int pmaj[] = { 0, 2, 4, 7, 9 };
    static const int pmin[] = { 0, 3, 5, 7, 10 };
    static const int dorian[] = { 0, 2, 3, 5, 7, 9, 10 };
    static const int phryg[] = { 0, 1, 3, 5, 7, 8, 10 };
    static const int hmin[] = { 0, 2, 3, 5, 7, 8, 11 };
    static const int chrom[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 };
    static const int r5[] = { 0, 7 };
    switch (scale) {
      case MAJOR: len = 7; return major;
      case MINOR: len = 7; return minor;
      case PENTA_MAJOR: len = 5; return pmaj;
      case DORIAN: len = 7; return dorian;
      case PHRYGIAN: len = 7; return phryg;
      case HARMONIC_MINOR: len = 7; return hmin;
      case CHROMATIC: len = 12; return chrom;
      case ROOT_FIFTH: len = 2; return r5;
      case PENTA_MINOR: default: len = 5; return pmin;
    }
  }
  float rnd() { s_ ^= s_ << 13; s_ ^= s_ >> 17; s_ ^= s_ << 5; return float(s_ >> 8) / 16777216.0f; }
  uint32_t s_ = 0x1234567u;
  int step_ = -1, last_ = -1;
};

}  // namespace mmfx
