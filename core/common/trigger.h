// Audio-driven triggering shared by the hybrid FX/synth modules (Crystal, Metamorph).
// Portable C++, no allocation after prepare(), safe on the audio thread.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>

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

// Scales (12-tone approximations). The order is saved in projects: only append.
// v1.2: two user scales at the end of the list (User 1 / User 2). Their notes are not stored here: the plugin
// passes kUserBase + a 12-bit note mask (bit k = k semitones above the root) instead of the list index.
struct Scales {
  struct Def { const char* name; int len; int deg[12]; };
  static constexpr int kTable = 38;               // built-in scales
  static constexpr int kUser1 = 38, kUser2 = 39;  // list entries of the two user scales
  static constexpr int kCount = 40;
  static constexpr int kUserBase = 4096;          // kUserBase + mask = a user scale with those notes
  static constexpr int kUser1Default = 0xAB5, kUser2Default = 0x5AD;  // Major, Minor
  static int count() { return kCount; }
  static int fromMask(int mask) { return kUserBase + (mask & 0xFFF); }
  static Def get(int i) {
    if (i == kUser1) i = fromMask(kUser1Default);
    if (i == kUser2) i = fromMask(kUser2Default);
    if (i >= kUserBase) {
      Def d { "User", 0, {} };
      const int mask = (i - kUserBase) & 0xFFF;
      for (int k = 0; k < 12; ++k) if ((mask >> k) & 1) d.deg[d.len++] = k;
      if (d.len == 0) d.deg[d.len++] = 0;  // no notes picked: the root alone
      return d;
    }
    return table()[(i >= 0 && i < kTable) ? i : 3];
  }
  static const char* name(int i) { return i == kUser1 ? "User 1" : i == kUser2 ? "User 2" : get(i).name; }
  // Snaps a semitone offset (any sign) to the nearest note of the scale.
  static int snap(int semis, int scale) {
    const Def d = get(scale);
    int oct = semis >= 0 ? semis / 12 : -((-semis + 11) / 12);
    int within = semis - oct * 12, best = 0, bestDist = 99;
    for (int k = 0; k <= d.len; ++k) {
      int v = k < d.len ? d.deg[k] : 12;
      int dist = std::abs(v - within);
      if (dist < bestDist) { bestDist = dist; best = v; }
    }
    return oct * 12 + best;
  }
  static const Def (&table())[kTable] {
    static const Def t[kTable] = {
      { "Major", 7, { 0, 2, 4, 5, 7, 9, 11 } },
      { "Minor", 7, { 0, 2, 3, 5, 7, 8, 10 } },
      { "Pentatonic Major", 5, { 0, 2, 4, 7, 9 } },
      { "Pentatonic Minor", 5, { 0, 3, 5, 7, 10 } },
      { "Dorian", 7, { 0, 2, 3, 5, 7, 9, 10 } },
      { "Phrygian", 7, { 0, 1, 3, 5, 7, 8, 10 } },
      { "Harmonic Minor", 7, { 0, 2, 3, 5, 7, 8, 11 } },
      { "Chromatic", 12, { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 } },
      { "Root + Fifth", 2, { 0, 7 } },
      // v0.6 additions
      { "Lydian", 7, { 0, 2, 4, 6, 7, 9, 11 } },
      { "Mixolydian", 7, { 0, 2, 4, 5, 7, 9, 10 } },
      { "Locrian", 7, { 0, 1, 3, 5, 6, 8, 10 } },
      { "Melodic Minor", 7, { 0, 2, 3, 5, 7, 9, 11 } },
      { "Blues", 6, { 0, 3, 5, 6, 7, 10 } },
      { "Whole Tone", 6, { 0, 2, 4, 6, 8, 10 } },
      { "Diminished", 8, { 0, 1, 3, 4, 6, 7, 9, 10 } },
      { "Augmented", 6, { 0, 3, 4, 7, 8, 11 } },
      { "Hungarian Minor", 7, { 0, 2, 3, 6, 7, 8, 11 } },
      { "Gypsy", 7, { 0, 2, 3, 6, 7, 8, 10 } },
      { "Romanian Minor", 7, { 0, 2, 3, 6, 7, 9, 10 } },
      { "Hijaz / Phrygian Dominant", 7, { 0, 1, 4, 5, 7, 8, 10 } },
      { "Double Harmonic / Bhairav", 7, { 0, 1, 4, 5, 7, 8, 11 } },
      { "Arabian", 7, { 0, 2, 4, 5, 6, 8, 10 } },
      { "Persian", 7, { 0, 1, 4, 5, 6, 8, 11 } },
      { "Neapolitan Minor", 7, { 0, 1, 3, 5, 7, 8, 11 } },
      { "Enigmatic", 7, { 0, 1, 4, 6, 8, 10, 11 } },
      { "Raga Todi", 7, { 0, 1, 3, 6, 7, 8, 11 } },
      { "Raga Purvi", 7, { 0, 1, 4, 6, 7, 8, 11 } },
      { "Raga Marwa", 6, { 0, 1, 4, 6, 9, 11 } },
      { "Raga Bhupali", 5, { 0, 2, 4, 7, 9 } },
      { "Hirajoshi", 5, { 0, 2, 3, 7, 8 } },
      { "In Sen", 5, { 0, 1, 5, 7, 10 } },
      { "Iwato", 5, { 0, 1, 5, 6, 10 } },
      { "Kumoi", 5, { 0, 2, 3, 7, 9 } },
      { "Pelog", 5, { 0, 1, 3, 7, 8 } },
      { "Egyptian", 5, { 0, 2, 5, 7, 10 } },
      { "Chinese", 5, { 0, 4, 6, 7, 11 } },
      { "Prometheus", 6, { 0, 2, 4, 6, 9, 10 } },
    };
    return t;
  }
};

// Picks the note for each hit from a scale, following one of several patterns.
// `variation` (0..1, the "Pattern" knob) shapes the algorithmic modes.
class ScaleWalker {
 public:
  // The order is saved in projects: only append.
  enum Mode { FIXED = 0, UP, RANDOM, DOWN, UPDOWN, WALK, EUCLID, FIBONACCI, CELLULAR, LIFE, MODE_COUNT };
  static const char* modeName(int m) {
    static const char* n[] = { "Fixed", "Scale Up", "Scale Random", "Scale Down", "Up / Down", "Walk",
                               "Euclidean", "Fibonacci", "Cellular Automaton", "Game of Life" };
    return (m >= 0 && m < MODE_COUNT) ? n[m] : "Fixed";
  }
  // Legacy names kept for older code.
  enum Scale { MAJOR = 0, MINOR, PENTA_MAJOR, PENTA_MINOR, DORIAN, PHRYGIAN, HARMONIC_MINOR, CHROMATIC, ROOT_FIFTH };

  // root: MIDI note; octaves: 1..3. Returns the note to play for this hit.
  float next(int mode, int scale, float root, int octaves, float variation = 0.5f) {
    if (mode <= FIXED || mode >= MODE_COUNT) return root;
    const auto d = Scales::get(scale);
    const int len = d.len;
    const int total = len * std::max(1, std::min(3, octaves));
    const float v = std::max(0.0f, std::min(1.0f, variation));
    int idx = 0;
    ++hit_;
    switch (mode) {
      case UP: idx = step_ = (step_ + 1) % total; break;
      case DOWN: idx = step_ = (step_ <= 0 ? total - 1 : step_ - 1); break;
      case UPDOWN: {
        if (total < 2) { idx = 0; break; }
        step_ += dir_;
        if (step_ >= total) { step_ = total - 2; dir_ = -1; }
        if (step_ < 0) { step_ = std::min(1, total - 1); dir_ = 1; }
        idx = step_;
        break;
      }
      case WALK: {  // drunk walk: mostly neighbours, sometimes a leap (Pattern = leap chance)
        int stepSize = rnd() < v * 0.6f ? 2 + int(rnd() * 3.0f) : 1;
        int s = std::max(0, step_) + (rnd() < 0.5f ? -stepSize : stepSize);
        if (s < 0) s = -s;
        if (s >= total) s = 2 * (total - 1) - s;
        idx = step_ = std::max(0, std::min(total - 1, s));
        break;
      }
      case EUCLID: {  // Pattern = pulses in 16 steps; pulses climb the scale, rests return to the root
        const int n = 16, k = 1 + int(v * 15.0f + 0.5f);
        const int p = hit_ % n;
        const bool pulse = ((p * k) % n) < k;
        if (pulse) eu_ = (eu_ + 1) % total;
        idx = pulse ? eu_ : 0;
        break;
      }
      case FIBONACCI: {
        idx = (fa_ + int(v * float(total - 1) + 0.5f)) % total;
        const int nb = (fa_ + fb_) % 9973;
        fa_ = fb_; fb_ = nb;
        break;
      }
      case CELLULAR: {  // 1-D automaton, Pattern picks the rule
        static const uint8_t rules[] = { 30, 45, 73, 90, 105, 110, 150, 184 };
        const uint8_t rule = rules[std::min(7, int(v * 8.0f))];
        if (row_ == 0) row_ = uint16_t(1u << 8);
        uint16_t nr = 0;
        for (int b = 0; b < 16; ++b) {
          int l = (row_ >> ((b + 1) & 15)) & 1, c = (row_ >> b) & 1, r = (row_ >> ((b + 15) & 15)) & 1;
          if ((rule >> ((l << 2) | (c << 1) | r)) & 1) nr |= uint16_t(1u << b);
        }
        row_ = nr ? nr : uint16_t(1u << (int(rnd() * 16.0f) & 15));
        int pop = 0;
        for (int b = 0; b < 16; ++b) pop += (row_ >> b) & 1;
        idx = (pop + ((row_ >> 5) & 7)) % total;
        break;
      }
      case LIFE: {  // 8x8 Game of Life; one column per hit, live cells = height of the note
        const int col = hit_ % 8;
        if (col == 0 || grid_ == 0) stepLife(v);
        int cnt = 0;
        for (int y = 0; y < 8; ++y) cnt += int((grid_ >> (y * 8 + col)) & 1u);
        idx = std::min(total - 1, cnt * (total - 1) / 6);
        break;
      }
      case RANDOM: default:
        idx = int(rnd() * float(total)) % total;
        if (idx == last_ && total > 1) idx = (idx + 1 + int(rnd() * float(total - 1))) % total;
        break;
    }
    last_ = idx;
    return root + float(12 * (idx / len) + d.deg[idx % len]);
  }
  void reset() { step_ = -1; last_ = -1; dir_ = 1; hit_ = -1; eu_ = 0; fa_ = 0; fb_ = 1; row_ = 0; grid_ = 0; }
  float random01() { return rnd(); }

 private:
  void stepLife(float density) {
    if (grid_ == 0) { seedLife(density); return; }
    uint64_t ng = 0;
    for (int y = 0; y < 8; ++y)
      for (int x = 0; x < 8; ++x) {
        int nbrs = 0;
        for (int dy = -1; dy <= 1; ++dy)
          for (int dx = -1; dx <= 1; ++dx) {
            if (!dx && !dy) continue;
            nbrs += int((grid_ >> (((y + dy) & 7) * 8 + ((x + dx) & 7))) & 1u);
          }
        const bool alive = (grid_ >> (y * 8 + x)) & 1u;
        if (nbrs == 3 || (alive && nbrs == 2)) ng |= uint64_t(1) << (y * 8 + x);
      }
    // Dead or frozen worlds are reseeded so the melody keeps evolving.
    if (ng == 0 || ng == grid_ || ng == prevGrid_) seedLife(density);
    else { prevGrid_ = grid_; grid_ = ng; }
  }
  void seedLife(float density) {
    const float p = 0.2f + 0.4f * density;
    grid_ = 0;
    for (int i = 0; i < 64; ++i) if (rnd() < p) grid_ |= uint64_t(1) << i;
    prevGrid_ = 0;
  }
  float rnd() { s_ ^= s_ << 13; s_ ^= s_ >> 17; s_ ^= s_ << 5; return float(s_ >> 8) / 16777216.0f; }
  uint32_t s_ = 0x1234567u;
  int step_ = -1, last_ = -1, dir_ = 1, hit_ = -1, eu_ = 0, fa_ = 0, fb_ = 1;
  uint16_t row_ = 0;
  uint64_t grid_ = 0, prevGrid_ = 0;
};

}  // namespace mmfx
