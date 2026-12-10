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
  OSC_COUNT
};

// Shapes that use the "Wave Shape" knob.
inline bool oscHasShapeKnob(int s) { return s >= OSC_SUPERSAW && s < OSC_COUNT; }

struct OscVoice {
  static constexpr double kTwoPi = 6.283185307179586;
  double phase = 0.0;
  double sub[7] = { 0.0, 0.13, 0.31, 0.47, 0.61, 0.79, 0.93 };  // supersaw / chord voices
  double slave = 0.0;      // hard sync
  float fmFb = 0.0f;       // FM feedback memory
  uint32_t rng = 0x9e3779b9u;
  float ic1 = 0.0f, ic2 = 0.0f;  // noise filter state
  double gInc = -1.0; float g = 0.0f;  // noise filter cutoff cache

  void reset() {
    phase = slave = 0.0; fmFb = 0.0f; ic1 = ic2 = 0.0f;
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
          y += (float(2.0 * sub[i] - 1.0) - blep(sub[i], di)) * (i == 0 ? 1.0f : 0.25f + 0.75f * amt);
        }
        return y * (0.5f / (1.0f + 1.5f * amt));
      }
      case OSC_FM: {  // 2 operators at 1:1 with feedback, Shape = brightness (index)
        const float tame = float(std::min(1.0, 0.012 / std::max(1e-6, inc)));  // less index up high (aliasing)
        const float idx = 7.0f * amt * amt * tame;
        const float m = float(std::sin(kTwoPi * p + 0.4f * amt * fmFb));
        fmFb = m;
        return float(std::sin(kTwoPi * p + idx * m));
      }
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
        const double x = std::sin(kTwoPi * p) * (1.0 + 7.0 * amt);
        return float(std::sin(1.5707963 * x));
      }
      case OSC_FORMANT: {  // a windowed sine grain per cycle, Shape = formant (1x .. 12x)
        const double r = 1.0 + 11.0 * amt;
        const double w = 0.5 - 0.5 * std::cos(kTwoPi * p);
        return float(std::sin(kTwoPi * p * r) * w * 1.4);
      }
      case OSC_HARMONICS: {  // 24 partials, Shape = from dark (fundamental) to bright
        const double s1 = std::sin(kTwoPi * p), c2 = 2.0 * std::cos(kTwoPi * p);
        const double tilt = 2.6 - 2.2 * amt;
        double sPrev = 0.0, s = s1, y = 0.0, norm = 0.0;
        for (int k = 1; k <= 24; ++k) {
          if (k * inc > 0.45) break;
          const double a = std::pow(double(k), -tilt);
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
        float y = 0.0f;
        for (int i = 0; i < 4; ++i) {
          const double di = inc * std::pow(2.0, chords[c][i] / 12.0);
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
        const double d = 0.5 - 0.47 * amt;
        const double q = p < d ? 0.5 * p / d : 0.5 + 0.5 * (p - d) / (1.0 - d);
        return float(-std::cos(kTwoPi * q));
      }
      default: return float(std::sin(kTwoPi * p));
    }
  }

  // One cycle for the display (n points), drawn with a fresh voice.
  static void cycle(int shape, float amt, float pw, float pos, const Wavetable* wt, float* out, int n) {
    OscVoice v;
    v.phase = -1.0 / n;
    for (int i = 0; i < n; ++i) out[i] = v.next(shape, 1.0 / n, amt, pw, pos, wt);
  }
};

}  // namespace mmfx
