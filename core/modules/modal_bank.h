// Plangent's "Modal Bank": our own modal resonator. Each voice is a bank of up to 64
// tuned resonators (modes); the material sets their frequency ratios, levels and decay
// times. Two materials can be morphed seamlessly (every mode glides from one to the
// other). Used as a filter (the input rings through the modes) or struck like an
// instrument (MIDI / audio hits). Real-time safe: tables are built in prepare().
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>

namespace mmfx {

class ModalBank {
 public:
  static constexpr int kModes = 64;
  static constexpr int kVoices = 4;
  static constexpr int kMaterials = 29;
  enum Material {
    WOOD = 0, GLASS, METAL, SPRING, LASER, CLUSTER, AUGMENTED, DIMINISHED, SHEPARD, CHORD1, CHORD2, CHORD3,
    SAW, SQUARE, HYPERSQUARE, PIANO, VIBRAPHONE, BELL, DETUNE, NOISE1, NOISE2, NOISE3,
    AH, IH, EH, OH, UH, MEMBRANE, GONG
  };
  static const char* materialName(int m) {
    static const char* n[kMaterials] = {
      "Wood", "Glass", "Metal", "Spring", "Laser", "Cluster", "Augmented", "Diminished", "Shepard",
      "Chord 1", "Chord 2", "Chord 3", "Saw", "Square", "Hypersquare", "Piano", "Vibraphone", "Bell",
      "Detune", "Noise 1", "Noise 2", "Noise 3", "Ah", "Ih", "Eh", "Oh", "Uh", "Membrane", "Gong" };
    return (m >= 0 && m < kMaterials) ? n[m] : "?";
  }

  struct Params {
    int matA = BELL, matB = GLASS;
    float morph = 0.0f;       // 0 = A, 1 = B
    float partials = 32.0f;   // 1..64 (fractional: the last mode fades in)
    float stretch = 0.5f;     // 0.5 = the material as it is (Structure knob)
    float brightness = 0.5f;
    float damping = 0.6f;     // up = shorter
    float position = 0.3f;    // strike position: which modes are excited
    float inputGain = 1.0f;   // linear
    bool inputExcites = true; // Exciter = Input (a filter); else struck only
    int voices = 1;           // 1, 2, 4
  } params;

  // For the display: the modes of the voice played last (Hz, 0..1 level).
  std::atomic<float> shownHz[kModes], shownGain[kModes];
  std::atomic<int> shownCount { 0 };

  // The tables and voices live on the heap (about 35 KB): a module can sit on a small stack.
  ModalBank() : tab_(new Table[kMaterials]), voice_(new Voice[kVoices]) {
    for (int k = 0; k < kModes; ++k) { shownHz[k].store(0.0f); shownGain[k].store(0.0f); }
  }

  void prepare(double sr) {
    sr_ = sr;
    buildTables();
    reset();
  }
  void reset() {
    for (int vi = 0; vi < kVoices; ++vi) {
      Voice& v = voice_[vi];
      for (int k = 0; k < kModes; ++k) { v.s[k] = v.c[k] = 0.0f; v.g[k] = 0.0f; }
      v.excN = 1 << 30; v.level = 0.0f; v.on = false; v.note = 48.0f;
    }
    voice_[0].on = true;
    next_ = 0; last_ = 0;
  }

  // Voice for a new note. followRoot = it keeps following the root (pitch knob / MIDI).
  void strike(float note, float velocity, bool excite) {
    const int nv = std::max(1, std::min(kVoices, params.voices));
    const int v = nv == 1 ? 0 : next_ % nv;
    next_ = (v + 1) % nv;
    last_ = v;
    Voice& V = voice_[v];
    V.note = note;
    V.on = true;
    V.fresh = true;
    if (excite) { V.excN = 0; V.vel = std::max(0.05f, std::min(1.0f, velocity)); }
  }
  // The voice played last follows this note (pitch knob turns, MIDI pitch).
  void setLastNote(float note) { voice_[last_].note = note; }

  // Adds the bank's output to outL/outR. in = mono input (may be null).
  void process(const float* in, float* outL, float* outR, int n) {
    const int nv = std::max(1, std::min(kVoices, params.voices));
    for (int off = 0; off < n; off += kCtl) {
      const int len = std::min(kCtl, n - off);
      for (int v = 0; v < kVoices; ++v) {
        Voice& V = voice_[v];
        if (v >= nv) { if (V.level > 0.0f) silence(V); continue; }
        const bool feed = params.inputExcites && in != nullptr && V.on;
        if (!feed && V.excN > kExcLen && V.level < 1e-6f && !V.fresh) continue;  // asleep
        update(V, v == last_);
        run(V, feed ? in + off : nullptr, outL + off, outR + off, len);
      }
    }
  }

 private:
  static constexpr int kCtl = 32;      // coefficients update every 32 samples
  static constexpr int kExcLen = 1200; // exciter burst length cap (samples)

  struct Table { float r[kModes], g[kModes], d[kModes]; int count = 0; bool vowel = false; float f[3] = {}, bw[3] = {}; };
  std::unique_ptr<Table[]> tab_;

  struct Voice {
    float s[kModes], c[kModes];          // resonator state (coupled form)
    float g[kModes];                     // current (smoothed) mode levels
    float cw[kModes], sw[kModes], rr[kModes], inG[kModes];
    float pl[kModes], pr[kModes];        // pan
    int active = 0;
    float norm = 1.0f;
    float note = 48.0f;
    bool on = false, fresh = false;
    int excN = 1 << 30;
    float vel = 0.8f, excLen = 200.0f, excBright = 0.5f;
    float level = 0.0f;
    uint32_t rng = 0x1234567u;
  };
  std::unique_ptr<Voice[]> voice_;
  int next_ = 0, last_ = 0;
  double sr_ = 48000.0;

  static void silence(Voice& V) {
    for (int k = 0; k < kModes; ++k) { V.s[k] = V.c[k] = 0.0f; V.g[k] = 0.0f; }
    V.level = 0.0f; V.on = false;
  }

  // ---- materials -------------------------------------------------------------------
  void buildTables() {
    uint32_t seed = 12345u;
    auto rnd = [&seed]() { seed = seed * 1664525u + 1013904223u; return float((seed >> 8) & 0xffffff) / 16777216.0f; };
    for (int m = 0; m < kMaterials; ++m) {
      Table& T = tab_[m];
      T = Table();
      float r[kModes], g[kModes], d[kModes];
      int n = 0;
      auto add = [&](float ratio, float gain, float decay) {
        if (n < kModes && ratio > 0.0f) { r[n] = ratio; g[n] = gain; d[n] = decay; ++n; }
      };
      auto chord = [&](const int* st, int count, float decay) {  // chord tones in 5 octaves, 3 harmonics each
        for (int o = 0; o < 5; ++o)
          for (int i = 0; i < count; ++i)
            for (int h = 1; h <= 3; ++h)
              add(float(h) * std::pow(2.0f, (st[i] + 12.0f * o) / 12.0f), 1.0f / (float(h) * (1.0f + 0.7f * o)), decay);
      };
      switch (m) {
        case WOOD:  // free bar, short and dull up high
          add(1.0f, 1.0f, 1.0f); add(2.756f, 0.5f, 0.45f); add(5.404f, 0.3f, 0.25f);
          for (int k = 3; n < kModes; ++k) { const float x = (2.0f * k + 1.0f) / 3.0f; add(x * x * 1.0f, 0.5f / k, 0.2f / k); }
          for (int k = 0; k < n; ++k) d[k] *= 0.3f;
          break;
        case GLASS: {
          const float base[] = { 1.0f, 2.32f, 4.25f, 6.63f, 9.38f, 12.6f, 16.2f };
          for (float b : base) add(b, 0.85f / std::sqrt(b), 1.4f / (1.0f + 0.05f * b));
          for (int k = 7; n < kModes; ++k) { const float x = 16.2f * std::pow(1.22f, float(k - 6)); add(x, 0.25f / k, 1.0f / (1.0f + 0.05f * x)); }
          break;
        }
        case METAL: {  // rectangular plate: (i^2 + (1.37 j)^2), many close modes
          float tmp[256]; int c = 0;
          for (int i = 1; i <= 12; ++i) for (int j = 1; j <= 12; ++j) tmp[c++] = float(i * i) + 1.877f * float(j * j);
          std::sort(tmp, tmp + c);
          const float f0 = tmp[0];
          for (int k = 0; k < c && n < kModes; ++k) { const float x = tmp[k] / f0; add(x, 0.9f / std::pow(x, 0.35f), 1.3f / (1.0f + 0.03f * x)); }
          break;
        }
        case SPRING:  // strongly dispersive: chirpy, boingy
          for (int k = 1; n < kModes; ++k) add(float(k) * (1.0f + 0.02f * k * k) / 1.02f, 1.0f / std::sqrt(float(k)), 1.0f);
          break;
        case LASER:  // stretched upwards, highs ring longest
          for (int k = 0; n < kModes; ++k) add(1.0f + 0.18f * std::pow(float(k), 1.5f), std::pow(0.93f, float(k)), 1.0f + 0.04f * k);
          for (int k = 0; k < n; ++k) d[k] *= 1.6f;
          break;
        case CLUSTER:
          for (int k = 0; n < kModes; ++k) add(1.0f + 1.6f * rnd(), 0.5f + 0.5f * rnd(), 0.8f + 0.4f * rnd());
          break;
        case AUGMENTED: { const int s[] = { 0, 4, 8 }; chord(s, 3, 1.0f); break; }
        case DIMINISHED: { const int s[] = { 0, 3, 6, 9 }; chord(s, 4, 1.0f); break; }
        case SHEPARD:  // octaves (and their fifths) under a bell-shaped curve
          for (int o = 0; o < 10; ++o) {
            const float w = std::exp(-0.5f * std::pow((o - 4.0f) / 1.8f, 2.0f));
            add(std::pow(2.0f, float(o)), w, 1.0f);
            add(std::pow(2.0f, float(o)) * 1.4983f, 0.4f * w, 1.0f);
            add(std::pow(2.0f, float(o)) * 1.003f, 0.6f * w, 1.0f);
          }
          break;
        case CHORD1: { const int s[] = { 0, 4, 7, 11 }; chord(s, 4, 1.0f); break; }        // major 7
        case CHORD2: { const int s[] = { 0, 3, 7, 10, 14 }; chord(s, 5, 1.0f); break; }    // minor 9
        case CHORD3: { const int s[] = { 0, 5, 10, 15 }; chord(s, 4, 1.0f); break; }       // stacked fourths
        case SAW: for (int k = 1; n < kModes; ++k) add(float(k), 1.0f / k, 1.0f); break;
        case SQUARE: for (int k = 1; n < kModes; ++k) add(float(2 * k - 1), 1.0f / (2 * k - 1), 1.0f); break;
        case HYPERSQUARE:
          for (int k = 1; n < kModes; ++k) { const float x = float(2 * k - 1); add(x * (1.0f + 0.0006f * x * x), 1.0f / std::sqrt(x), 1.0f); }
          break;
        case PIANO: {
          const float B = 0.0006f;
          for (int k = 1; n < kModes; ++k) add(float(k) * std::sqrt(1.0f + B * k * k) / std::sqrt(1.0f + B), 1.0f / std::pow(float(k), 0.7f), 1.0f / (1.0f + 0.08f * (k - 1)));
          break;
        }
        case VIBRAPHONE: {
          const float base[] = { 1.0f, 3.98f, 9.1f, 15.4f, 23.3f, 32.9f };
          const float gg[] = { 1.0f, 0.45f, 0.25f, 0.12f, 0.08f, 0.05f };
          for (int i = 0; i < 6; ++i) add(base[i], gg[i], 1.8f / (1.0f + 0.04f * base[i]));
          for (int k = 6; n < kModes; ++k) { const float x = 32.9f + 11.0f * (k - 5); add(x, 0.03f, 0.3f); }
          break;
        }
        case BELL: {
          const float base[] = { 0.5f, 1.0f, 1.183f, 1.506f, 2.0f, 2.514f, 2.662f, 3.011f, 4.166f, 5.433f, 6.796f, 8.215f };
          const float gg[] = { 0.7f, 1.0f, 0.8f, 0.5f, 0.6f, 0.4f, 0.35f, 0.3f, 0.25f, 0.2f, 0.15f, 0.12f };
          for (int i = 0; i < 12; ++i) add(base[i], gg[i], (i == 0 ? 2.5f : 1.6f) / (1.0f + 0.06f * base[i]));
          for (int k = 12; n < kModes; ++k) { const float x = 8.215f * std::pow(1.17f, float(k - 11)); add(x, 0.1f / (k - 10), 0.6f / (1.0f + 0.05f * x)); }
          break;
        }
        case DETUNE:
          for (int k = 1; n < kModes; ++k) {
            const float dt = 0.004f * std::pow(float(k), 0.3f);
            add(float(k) * (1.0f - dt), 0.7f / k, 1.0f);
            add(float(k) * (1.0f + dt), 0.7f / k, 1.0f);
          }
          break;
        case NOISE1: for (int k = 0; n < kModes; ++k) add(1.0f + 19.0f * rnd(), 0.4f + 0.6f * rnd(), 0.6f + 0.6f * rnd()); break;
        case NOISE2: for (int k = 0; n < kModes; ++k) add(std::pow(2.0f, 5.0f * rnd()), 0.3f + 0.7f * rnd(), 0.4f + 1.2f * rnd()); break;
        case NOISE3: for (int k = 0; n < kModes; ++k) add(4.0f + 36.0f * rnd(), 0.5f + 0.5f * rnd(), 0.15f + 0.25f * rnd()); break;
        case AH: case IH: case EH: case OH: case UH: {
          static const float F[5][3] = { { 730, 1090, 2440 }, { 390, 1990, 2550 }, { 530, 1840, 2480 }, { 570, 840, 2410 }, { 520, 1190, 2390 } };
          T.vowel = true;
          for (int i = 0; i < 3; ++i) { T.f[i] = F[m - AH][i]; T.bw[i] = 70.0f + 40.0f * i; }
          for (int k = 1; n < kModes; ++k) add(float(k), 1.0f, 1.0f);
          break;
        }
        case MEMBRANE: {
          const float base[] = { 1.0f, 1.594f, 2.136f, 2.296f, 2.653f, 2.918f, 3.156f, 3.501f, 3.600f, 3.652f, 4.060f, 4.154f, 4.601f, 4.832f, 4.903f, 5.131f, 5.412f, 5.494f, 5.540f, 5.650f };
          for (float b : base) add(b, 1.0f / std::sqrt(b), 0.5f / (1.0f + 0.3f * (b - 1.0f)));
          for (int k = 20; n < kModes; ++k) { const float x = 5.65f + 0.32f * (k - 19); add(x, 0.4f / std::sqrt(x), 0.5f / (1.0f + 0.3f * (x - 1.0f))); }
          break;
        }
        case GONG:
          for (int k = 1; n < kModes; ++k) add(std::pow(float(k), 0.92f) * (1.0f + 0.04f * (rnd() - 0.5f)), std::pow(0.97f, float(k)), 2.4f);
          break;
        default: break;
      }
      // Sort by ratio (morphing pairs modes in order) and keep them.
      for (int i = 1; i < n; ++i)
        for (int j = i; j > 0 && r[j] < r[j - 1]; --j) { std::swap(r[j], r[j - 1]); std::swap(g[j], g[j - 1]); std::swap(d[j], d[j - 1]); }
      float gmax = 1e-6f;
      for (int k = 0; k < n; ++k) gmax = std::max(gmax, g[k]);
      for (int k = 0; k < n; ++k) { T.r[k] = r[k]; T.g[k] = g[k] / gmax; T.d[k] = d[k]; }
      for (int k = n; k < kModes; ++k) { T.r[k] = (n > 0 ? T.r[n - 1] : 1.0f) * (1.0f + 0.1f * (k - n + 1)); T.g[k] = 0.0f; T.d[k] = 0.3f; }
      T.count = n;
    }
  }

  float modeGain(const Table& T, int k, float hz) const {
    if (!T.vowel) return T.g[k];
    float a = 0.015f;
    const float amp[3] = { 1.0f, 0.55f, 0.3f };
    for (int i = 0; i < 3; ++i) { const float x = (hz - T.f[i]) / T.bw[i]; a += amp[i] / (1.0f + x * x); }
    return std::min(1.0f, a);
  }

  // New coefficients and target levels for one voice (control rate).
  void update(Voice& V, bool show) {
    const Params& P = params;
    const float f0 = 440.0f * std::pow(2.0f, (V.note - 69.0f) / 12.0f);
    const Table& A = tab_[std::max(0, std::min(kMaterials - 1, P.matA))];
    const Table& B = tab_[std::max(0, std::min(kMaterials - 1, P.matB))];
    const float m = std::max(0.0f, std::min(1.0f, P.morph));
    const float stretch = 1.0f + (std::max(0.0f, std::min(1.0f, P.stretch)) - 0.5f) * 0.6f;
    const float tiltExp = -1.2f + 1.6f * std::max(0.0f, std::min(1.0f, P.brightness));
    const float t60 = 20.0f * std::exp(-5.8f * std::max(0.0f, std::min(1.0f, P.damping)));
    const float partials = std::max(1.0f, std::min(float(kModes), P.partials));
    const float pos = std::max(0.0f, std::min(1.0f, P.position));
    const float nyq = float(0.46 * sr_);
    float sumG2 = 0.0f;
    int active = 0;
    for (int k = 0; k < kModes; ++k) {
      float target = 0.0f;
      const float lim = std::min(1.0f, std::max(0.0f, partials - float(k)));
      float hz = 0.0f;
      if (lim > 0.0f) {
        const float rA = A.r[k], rB = B.r[k];
        float ratio = rA * std::pow(rB / rA, m);           // glide between the two materials
        ratio = std::pow(ratio, stretch);
        hz = f0 * ratio;
        if (hz > 15.0f && hz < nyq) {
          const float gA = modeGain(A, k, hz), gB = modeGain(B, k, hz);
          float gain = gA + m * (gB - gA);
          gain *= std::pow(std::max(0.25f, ratio), tiltExp);
          gain *= 0.3f + 0.7f * std::fabs(std::sin(3.14159265f * float(k + 1) * (0.05f + 0.9f * pos)));
          target = gain * lim;
          const float dec = A.d[k] + m * (B.d[k] - A.d[k]);
          const float T = std::max(0.008f, std::min(60.0f, t60 * dec * std::pow(std::max(0.25f, ratio), -0.25f)));
          const float r = std::exp(-6.9078f / (T * float(sr_)));
          const float w = 6.2831853f * hz / float(sr_);
          V.cw[k] = std::cos(w); V.sw[k] = std::sin(w); V.rr[k] = r;
          // Input level: (1 - r) would give each mode a peak gain of 1, but a narrow mode then lets
          // very little of a broad sound through. The ^0.75 makes up part of that (longer ring = more gain).
          V.inG[k] = 3.0f * std::pow(1.0f - r, 0.75f);
          const float pan = (k == 0) ? 0.0f : ((k & 1) ? 0.55f : -0.55f);
          V.pl[k] = 1.0f - std::max(0.0f, pan); V.pr[k] = 1.0f + std::min(0.0f, pan);
          active = k + 1;
        }
      }
      if (V.fresh) V.g[k] = target;  // a new strike rings at full level from its first sample
      else V.g[k] += 0.25f * (target - V.g[k]);
      if (target == 0.0f && V.g[k] < 1e-5f) V.g[k] = 0.0f;
      sumG2 += V.g[k] * V.g[k];
      if (show) { shownHz[k].store(target > 0.0f ? hz : 0.0f, std::memory_order_relaxed); shownGain[k].store(target, std::memory_order_relaxed); }
    }
    if (show) shownCount.store(active, std::memory_order_relaxed);
    V.active = std::max(active, V.active);
    V.norm = 1.0f / std::sqrt(std::max(0.05f, sumG2));
    V.excLen = 40.0f + float(sr_) * 0.012f * (1.0f - P.brightness);  // softer mallet = longer burst
    V.excBright = P.brightness;
    V.fresh = false;
  }

  void run(Voice& V, const float* in, float* outL, float* outR, int len) {
    const int nm = V.active;
    const float ig = params.inputGain;
    float peak = 0.0f;
    for (int i = 0; i < len; ++i) {
      // Exciter: a click plus a short noise burst (a mallet), or the input.
      float exc = 0.0f;
      if (V.excN < kExcLen && float(V.excN) < V.excLen) {
        V.rng ^= V.rng << 13; V.rng ^= V.rng >> 17; V.rng ^= V.rng << 5;
        const float nz = float(int32_t(V.rng)) * (1.0f / 2147483648.0f);
        const float env = std::exp(-5.0f * float(V.excN) / V.excLen);
        exc = V.vel * ((V.excN == 0 ? 0.45f : 0.0f) + nz * env * (0.05f + 0.25f * V.excBright));
        ++V.excN;
      } else if (V.excN < (1 << 30)) {
        V.excN = 1 << 30;
      }
      const float x = in != nullptr ? in[i] * ig : 0.0f;
      float l = 0.0f, r = 0.0f;
      for (int k = 0; k < nm; ++k) {
        const float g = V.g[k];
        if (g == 0.0f) { V.s[k] *= 0.9f; V.c[k] *= 0.9f; continue; }
        const float s = V.s[k], c = V.c[k];
        const float ns = V.rr[k] * (V.cw[k] * s + V.sw[k] * c) + g * (V.inG[k] * x + exc);
        const float nc = V.rr[k] * (V.cw[k] * c - V.sw[k] * s);
        V.s[k] = ns; V.c[k] = nc;
        l += ns * V.pl[k]; r += ns * V.pr[k];
      }
      l *= V.norm; r *= V.norm;
      peak = std::max(peak, std::fabs(l) + std::fabs(r));
      outL[i] += l; outR[i] += r;
    }
    V.level = peak;
    // Denormal guard / sleep: a silent struck voice stops costing CPU.
    if (peak < 1e-7f && in == nullptr) for (int k = 0; k < kModes; ++k) { V.s[k] = V.c[k] = 0.0f; }
  }
};

}  // namespace mmfx
