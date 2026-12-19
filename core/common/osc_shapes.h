// Morphic's oscillator: one voice that can play every wave shape. Our own code,
// with shapes in the spirit of classic modular oscillators (supersaw, 2-op FM,
// hard sync, west-coast folding, formant grains, additive harmonics, chords,
// tuned noise, phase distortion). Real-time safe: no allocation, no locks.
// The shape ids are the Morphic "Carrier / Wave" list (append-only).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include "wavetable.h"

namespace mmfx {

enum OscShape {
  OSC_SINE = 0, OSC_TRIANGLE, OSC_SAW, OSC_SIDECHAIN /* plays a sine */, OSC_SQUARE, OSC_WAVETABLE,
  OSC_SUPERSAW, OSC_FM, OSC_SYNC, OSC_FOLD, OSC_FORMANT, OSC_HARMONICS, OSC_CHORD, OSC_NOISE, OSC_PHASEDIST,
  OSC_FM_STACK, OSC_FM_BELL, OSC_FM_DUO,  // v1.3: three more FM operator layouts
  OSC_COUNT
};

// Shapes that use the "Wave Shape" knob.
inline bool oscHasShapeKnob(int s) { return s >= OSC_SUPERSAW && s < OSC_COUNT; }
// The four FM waves (Morphic Synth: the Algorithm knob picks how they modulate, see OscVoice::fmLaw).
inline bool oscIsFm(int s) { return s == OSC_FM || s == OSC_FM_STACK || s == OSC_FM_BELL || s == OSC_FM_DUO; }
enum FmLaw { FM_LEGACY = -1, FM_EXPO = 0, FM_LINEAR, FM_THROUGH_ZERO };
// Algorithm knob (0..1) -> FM law: thirds.
// v1.4: waves whose Algorithm knob does something in Synth mode, and what it is called there.
inline bool oscHasAltKnob(int s) {
  return s == OSC_SQUARE || s == OSC_SUPERSAW || s == OSC_FOLD || s == OSC_FORMANT || s == OSC_HARMONICS ||
         s == OSC_CHORD || s == OSC_PHASEDIST;
}
inline int pdTypeFromKnob(float a) { return a < 1.0f / 3.0f ? 0 : a < 2.0f / 3.0f ? 1 : 2; }
inline int fmLawFromKnob(float a) { return a < 1.0f / 3.0f ? FM_EXPO : a < 2.0f / 3.0f ? FM_LINEAR : FM_THROUGH_ZERO; }

struct OscVoice {
  static constexpr double kTwoPi = 6.283185307179586;
  double phase = 0.0;
  double sub[7] = { 0.0, 0.13, 0.31, 0.47, 0.61, 0.79, 0.93 };  // supersaw / chord voices
  double slave = 0.0;      // hard sync
  float fmFb = 0.0f;       // FM feedback memory
  // v1.3 FM: how the modulators bend the carrier's pitch. FM_LEGACY = the old phase modulation (cross-mod carrier).
  int fmLaw = FM_LEGACY;
  // v1.4: the Algorithm knob's job on other waves in Synth mode (0..1); below 0 = not used (the old sound).
  //   Square = Sub (a square an octave down), Supersaw = Mix (centre saw vs the detuned ones), Fold = Symmetry,
  //   Formant = Width (grain length), Harmonics = Odd / Even, Chord = Voicing, Phase Dist = type (Saw / Pulse / Reso).
  float alt = -1.0f;
  double subPh = 0.0;
  double op[2] = { 0.0, 0.0 }, fmC[2] = { 0.0, 0.0 };  // modulator and carrier phases
  uint32_t rng = 0x9e3779b9u;
  float ic1 = 0.0f, ic2 = 0.0f;  // noise filter state
  double gInc = -1.0; float g = 0.0f;  // noise filter cutoff cache

  void reset() {
    phase = slave = 0.0; fmFb = 0.0f; ic1 = ic2 = 0.0f;
    op[0] = op[1] = fmC[0] = fmC[1] = 0.0; subPh = 0.0;
    const double init[7] = { 0.0, 0.13, 0.31, 0.47, 0.61, 0.79, 0.93 };
    for (int i = 0; i < 7; ++i) sub[i] = init[i];
  }

  // polyBLEP: smooths a downward jump of size 2 at phase 0 (t = phase increment).
  static float blep(double x, double t) {
    if (t <= 0.0) return 0.0f;
    if (x < t) { const double u = x / t; return float(u + u - u * u - 1.0); }
    if (x > 1.0 - t) { const double u = (x - 1.0) / t; return float(u * u + u + u + 1.0); }
    return 0.0f;
  }
  static double wrap(double p) { return p - std::floor(p); }
  float noise() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return float(int32_t(rng)) * (1.0f / 2147483648.0f); }

  // One sample. inc = cycles per sample, amt = Wave Shape 0..1, pw = pulse width, pos = wavetable position.
  float next(int shape, double inc, float amt, float pw, float pos, const Wavetable* wt) {
    inc = std::max(0.0, std::min(0.45, inc));
    phase += inc;
    const bool wrapped = phase >= 1.0;
    if (wrapped) phase -= std::floor(phase);
    const double p = phase;
    amt = std::max(0.0f, std::min(1.0f, amt));
    switch (shape) {
      case OSC_TRIANGLE: return float(4.0 * std::fabs(p - 0.5) - 1.0);
      case OSC_SAW: return float(2.0 * p - 1.0) - blep(p, inc);
      case OSC_SQUARE: {
        float y = p < pw ? 1.0f : -1.0f;
        y += blep(p, inc);
        y -= blep(wrap(p - pw), inc);
        if (alt > 0.0f) {  // Sub: a 50% square one octave down
          const double si = inc * 0.5;
          subPh += si; if (subPh >= 1.0) subPh -= std::floor(subPh);
          float sq = subPh < 0.5 ? 1.0f : -1.0f;
          sq += blep(subPh, si);
          sq -= blep(wrap(subPh - 0.5), si);
          y = (y + alt * sq) / (1.0f + 0.6f * alt);
        }
        return y;
      }
      case OSC_WAVETABLE:
        if (wt != nullptr && wt->frames() > 0) return wt->sample(p, pos, inc);
        return float(std::sin(kTwoPi * p));
      case OSC_SUPERSAW: {  // 7 saws, Shape = detune spread (up to about a semitone)
        static const float off[7] = { 0.0f, -1.0f, 1.0f, -0.62f, 0.62f, -0.29f, 0.29f };
        float y = 0.0f;
        for (int i = 0; i < 7; ++i) {
          const double di = inc * (1.0 + 0.06 * amt * amt * off[i]);
          sub[i] += di; if (sub[i] >= 1.0) sub[i] -= std::floor(sub[i]);
          const float side = alt >= 0.0f ? alt : 0.25f + 0.75f * amt;  // Mix: the detuned saws' level
          y += (float(2.0 * sub[i] - 1.0) - blep(sub[i], di)) * (i == 0 ? 1.0f : side);
        }
        return y * (alt >= 0.0f ? 1.0f / (1.0f + 3.0f * alt) : 0.5f / (1.0f + 1.5f * amt));
      }
      case OSC_FM:
        if (fmLaw == FM_LEGACY) {  // 2 operators at 1:1 with feedback, Shape = brightness (index)
          const float tame = float(std::min(1.0, 0.012 / std::max(1e-6, inc)));  // less index up high (aliasing)
          const float idx = 7.0f * amt * amt * tame;
          const float m = float(std::sin(kTwoPi * p + 0.4f * amt * fmFb));
          fmFb = m;
          return float(std::sin(kTwoPi * p + idx * m));
        }
        return fm(shape, inc, amt);
      case OSC_FM_STACK: case OSC_FM_BELL: case OSC_FM_DUO:
        return fm(shape, inc, amt);
      case OSC_SYNC: {  // hard-synced saw, Shape = slave pitch (1x .. 8x)
        const double si = inc * (1.0 + 7.0 * amt);
        float y;
        if (wrapped) {
          const double frac = phase / inc;  // how far past the reset we are (in samples)
          const float before = float(2.0 * wrap(slave + si * (1.0 - frac)) - 1.0);
          slave = phase * (si / inc);
          // The reset jumps down by (before + 1): smooth it like a saw edge.
          y = float(2.0 * slave - 1.0) - 0.5f * (before + 1.0f) * blep(phase, inc);
        } else {
          slave += si; if (slave >= 1.0) slave -= std::floor(slave);
          y = float(2.0 * slave - 1.0) - blep(slave, si);
          if (phase > 1.0 - inc) {  // a reset is coming: start smoothing it
            const float cur = float(2.0 * slave - 1.0);
            y -= 0.5f * (cur + 1.0f) * blep(phase, inc);
          }
        }
        return y * 0.8f;
      }
      case OSC_FOLD: {  // sine through a smooth wavefolder, Shape = fold depth
        // Symmetry (Algorithm): offsets the sine before folding (centre = symmetric = the old sound): even harmonics.
        const double bias = alt >= 0.0f ? (double(alt) - 0.5) * 1.2 : 0.0;
        const double x = (std::sin(kTwoPi * p) + bias) * (1.0 + 7.0 * amt);
        const double dc = alt >= 0.0f ? std::sin(1.5707963 * bias * (1.0 + 7.0 * amt)) * 0.5 : 0.0;
        return float(std::sin(1.5707963 * x) - dc);
      }
      case OSC_FORMANT: {  // a windowed sine grain per cycle, Shape = formant (1x .. 12x)
        const double r = 1.0 + 11.0 * amt;
        // Width (Algorithm): how much of each cycle the grain lasts (full = the old sound; short = buzzy, vocal).
        const double d = alt >= 0.0f ? 0.15 + 0.85 * double(alt) : 1.0;
        if (p >= d) return 0.0f;
        const double q = p / d;
        const double w = 0.5 - 0.5 * std::cos(kTwoPi * q);
        return float(std::sin(kTwoPi * q * r) * w * 1.4);
      }
      case OSC_HARMONICS: {  // 24 partials, Shape = from dark (fundamental) to bright
        const double s1 = std::sin(kTwoPi * p), c2 = 2.0 * std::cos(kTwoPi * p);
        const double tilt = 2.6 - 2.2 * amt;
        double sPrev = 0.0, s = s1, y = 0.0, norm = 0.0;
        for (int k = 1; k <= 24; ++k) {
          if (k * inc > 0.45) break;
          double a = std::pow(double(k), -tilt);
          if (alt >= 0.0f && k > 1) {  // Odd / Even (Algorithm): left = odd only (hollow), centre = all, right = even only
            if (k % 2 == 0) a *= std::min(1.0, 2.0 * double(alt));
            else a *= std::min(1.0, 2.0 - 2.0 * double(alt));
          }
          y += a * s; norm += a;
          const double sn = c2 * s - sPrev; sPrev = s; s = sn;
        }
        return float(y / std::max(1.0, norm * 0.7));
      }
      case OSC_CHORD: {  // 4 saws, Shape picks the chord
        static const float chords[7][4] = {
          { 0, 7, 12, 19 },   // fifths (power)
          { 0, 3, 7, 12 },    // minor
          { 0, 4, 7, 12 },    // major
          { 0, 5, 7, 12 },    // sus4
          { 0, 3, 7, 10 },    // minor 7
          { 0, 4, 7, 11 },    // major 7
          { 0, 3, 7, 14 },    // minor add 9
        };
        const int c = std::min(6, int(amt * 7.0f));
        // Voicing (Algorithm): close (the old sound), 1st inversion, 2nd inversion, open (wide).
        const int voicing = alt >= 0.0f ? std::min(3, int(alt * 4.0f)) : 0;
        float y = 0.0f;
        for (int i = 0; i < 4; ++i) {
          float semis = chords[c][i];
          if (voicing == 1 && i == 1) semis -= 12.0f;
          if (voicing == 2 && (i == 1 || i == 2)) semis -= 12.0f;
          if (voicing == 3 && i == 1) semis += 12.0f;
          if (voicing == 3 && i == 3) semis += 12.0f;
          const double di = inc * std::pow(2.0, semis / 12.0);
          if (di >= 0.45) continue;
          sub[i] += di; if (sub[i] >= 1.0) sub[i] -= std::floor(sub[i]);
          y += float(2.0 * sub[i] - 1.0) - blep(sub[i], di);
        }
        return y * 0.32f;
      }
      case OSC_NOISE: {  // noise through a band-pass tuned to the note, Shape = from airy to whistling
        if (inc != gInc) { gInc = inc; g = float(std::tan(3.14159265 * std::min(0.45, inc))); }
        const float k = 2.0f - 1.97f * amt;  // 1/Q
        const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
        const float v0 = noise();
        const float v3 = v0 - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1; ic2 = 2.0f * v2 - ic2;
        const float gain = std::min(30.0f, 0.45f / std::sqrt(std::max(1e-5f, float(2.0 * inc) * k)));
        return std::max(-1.5f, std::min(1.5f, k * v1 * gain));
      }
      case OSC_PHASEDIST: {  // cosine with a bent phase, Shape = from soft to saw-like
        const int type = alt >= 0.0f ? pdTypeFromKnob(alt) : 0;
        if (type == 1) {  // Pulse: the phase races through two half-cycles, Shape = from soft to square-like
          const double d = 0.25 - 0.235 * amt;
          double q;
          if (p < 0.5) q = p < d ? 0.5 * p / d : 0.5;                         // up, then hold
          else q = (p - 0.5) < d ? 0.5 + 0.5 * (p - 0.5) / d : 1.0;            // down, then hold
          return float(-std::cos(kTwoPi * q));
        }
        if (type == 2) {  // Resonance: a faster sine under a falling window, Shape = how high it rings
          const double r = 1.0 + 15.0 * amt;
          return float(std::sin(kTwoPi * p * r) * (1.0 - p) * 1.4 - 0.0);
        }
        const double d = 0.5 - 0.47 * amt;
        const double q = p < d ? 0.5 * p / d : 0.5 + 0.5 * (p - d) / (1.0 - d);
        return float(-std::cos(kTwoPi * q));
      }
      default: return float(std::sin(kTwoPi * p));
    }
  }

  // v1.3: true frequency modulation. The modulators (sines) bend the carrier's pitch:
  //   Expo = in octaves (up to +-3, like a modular's 1 V/oct input), Linear = in Hz (never below 0),
  //   Through-zero = in Hz, through 0 into backwards (the classic bright, stable FM sound).
  // Layouts: FM = 1 modulator at 1:1 with feedback; FM Stack = 3:1 -> 2:1 -> carrier; FM Bell = two inharmonic
  // modulators (3.5:1 and 1.41:1) in parallel; FM Duo = one 1:1 modulator into two carriers (1x and 2x).
  // Shape = modulation depth.
  static double wrapBoth(double x) { return x - std::floor(x); }
  float fm(int shape, double inc, float amt) {
    const int law = fmLaw == FM_LEGACY ? FM_THROUGH_ZERO : fmLaw;
    const double tame = std::min(1.0, 0.012 / std::max(1e-6, inc));  // less depth up high (aliasing)
    const double d = double(amt) * amt * tame;
    auto bend = [law, d](double m) {
      if (law == FM_EXPO) return std::pow(2.0, 3.0 * d * m);
      const double f = 1.0 + 2.5 * d * m;
      return law == FM_LINEAR ? std::max(0.0, f) : f;
    };
    auto step = [](double& ph, double di) { ph = wrapBoth(ph + std::max(-0.45, std::min(0.45, di))); };
    double m = 0.0;
    switch (shape) {
      case OSC_FM_STACK: {
        const double m2 = std::sin(kTwoPi * op[1]);
        step(op[1], 3.0 * inc);
        m = std::sin(kTwoPi * op[0]);
        step(op[0], 2.0 * inc * bend(0.7 * m2));
        break;
      }
      case OSC_FM_BELL:
        m = 0.6 * std::sin(kTwoPi * op[0]) + 0.4 * std::sin(kTwoPi * op[1]);
        step(op[0], 3.5 * inc);
        step(op[1], 1.41421356 * inc);
        break;
      case OSC_FM_DUO:
        m = std::sin(kTwoPi * op[0]);
        step(op[0], inc);
        break;
      default:  // OSC_FM
        m = std::sin(kTwoPi * (op[0] + 0.06 * amt * fmFb));
        fmFb = float(m);
        step(op[0], inc);
        break;
    }
    const double k = bend(m);
    double y = std::sin(kTwoPi * fmC[0]);
    step(fmC[0], inc * k);
    if (shape == OSC_FM_DUO) {
      y = 0.65 * y + 0.35 * std::sin(kTwoPi * fmC[1]);
      step(fmC[1], 2.0 * inc * k);
    }
    return float(y);
  }

  // One cycle for the display (n points), drawn with a fresh voice.
  static void cycle(int shape, float amt, float pw, float pos, const Wavetable* wt, float* out, int n, int law = FM_LEGACY,
                    float alt = -1.0f) {
    OscVoice v;
    v.fmLaw = law;
    v.alt = alt;
    v.phase = -1.0 / n;
    for (int i = 0; i < n; ++i) out[i] = v.next(shape, 1.0 / n, amt, pw, pos, wt);
  }
};

}  // namespace mmfx
