#include "filter.h"

namespace mmfx {

namespace {
inline float softClip(float x) {  // tanh-like, cheap
  if (x > 3.0f) return 1.0f;
  if (x < -3.0f) return -1.0f;
  float x2 = x * x;
  return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}
// Op-amp style rail clip: linear in the middle, quickly flattens.
inline float railClip(float x, float rail) {
  float u = x / rail;
  float u2 = u * u;
  u = u / std::sqrt(std::sqrt(1.0f + u2 * u2));
  return u * rail;
}
}  // namespace

// ---- MS-20 (Korg-35) --------------------------------------------------------

void FilterModule::Korg35::set(float g, float k, bool highpass) {
  K = k;
  float G = g / (1.0f + g);
  a.G = b.G = c.G = G;
  alpha = 1.0f / (1.0f - K * G + K * G * G);
  if (!highpass) {
    // a = LPF1, b = LPF2, c = HPF1
    b.beta = (K - K * G) / (1.0f + g);
    c.beta = -1.0f / (1.0f + g);
  } else {
    // a = HPF1, b = HPF2, c = LPF1
    b.beta = -G / (1.0f + g);
    c.beta = 1.0f / (1.0f + g);
  }
}

float FilterModule::Korg35::process(float x, float sat, bool highpass) {
  if (!highpass) {
    float y1 = a.lp(x);
    float s = b.fb() + c.fb();
    float u = alpha * (y1 + s);
    u = softClip(sat * u) / sat;  // saturating feedback loop
    float y = K * b.lp(u);
    c.hp(y);
    return y / K;
  } else {
    float y1 = a.hp(x);
    float s = b.fb() + c.fb();
    float u = alpha * (y1 + s);
    float y = K * u;
    y = softClip(sat * y) / sat;
    c.lp(b.hp(y));
    return y / K;
  }
}

// ---- Polivoks (clipping SVF) -----------------------------------------------

float FilterModule::ClipSvf::process(float x, bool band) {
  float v3 = x - ic2;
  float v1 = a1 * ic1 + a2 * v3;
  float v2 = ic2 + a2 * ic1 + a3 * v3;
  ic1 = 2.0f * v1 - ic1;
  ic2 = 2.0f * v2 - ic2;
  // The integrators clip against the op-amp rails: this is what gives the
  // Polivoks its aggressive, unstable character at high resonance.
  ic1 = railClip(ic1, 1.4f);
  ic2 = railClip(ic2, 1.6f);
  return band ? v1 : v2;
}

// ---- Module ----------------------------------------------------------------

void FilterModule::prepare(double sr, int) {
  sr_ = sr;
  cutoff_.init(sr, 15.0f, std::log2(params.cutoffHz));
  res_.init(sr, 15.0f, params.resonance);
  drive_.init(sr, 15.0f, params.drive);
  env_.init(sr, 15.0f, params.envAmount);
  reset();
}

void FilterModule::reset() {
  for (auto& c : ch_) { c.os.reset(); c.ms.reset(); c.pv.reset(); }
  envState_ = 0.0f;
}

void FilterModule::process(float* l, float* r, int n, const ProcessContext&) {
  const int model = params.model == POLIVOKS ? POLIVOKS : MS20;
  const int mode = params.mode == HIGH_OR_BAND ? HIGH_OR_BAND : LOWPASS;
  if (lastModel_ < 0) { lastModel_ = model; lastMode_ = mode; }
  const double osRate = sr_ * 2.0;
  const float fadeStep = float(1.0 / (0.005 * sr_));
  const float atk = float(1.0 - std::exp(-1.0 / (0.004 * sr_)));
  const float rel = float(1.0 - std::exp(-1.0 / (0.150 * sr_)));

  for (int i = 0; i < n; ++i) {
    // Model / mode switches: fade out, switch, clear state, fade in.
    if (model != lastModel_ || mode != lastMode_) {
      switchFade_ -= fadeStep;
      if (switchFade_ <= 0.0f) {
        switchFade_ = 0.0f; lastModel_ = model; lastMode_ = mode;
        for (auto& c : ch_) { c.ms.reset(); c.pv.reset(); }
      }
    } else if (switchFade_ < 1.0f) {
      switchFade_ = std::min(1.0f, switchFade_ + fadeStep);
    }

    // Envelope follower.
    float level = std::max(std::fabs(l[i]), std::fabs(r[i]));
    envState_ += (level > envState_ ? atk : rel) * (level - envState_);
    float envOct = env_.next(params.envAmount) * 5.0f * std::min(1.0f, envState_ * 2.0f);

    float oct = cutoff_.next(std::log2(std::max(20.0f, std::min(20000.0f, params.cutoffHz)))) + envOct;
    float fc = std::pow(2.0f, oct);
    fc = std::max(15.0f, std::min(fc, float(osRate * 0.45)));
    float g = float(std::tan(M_PI * fc / osRate));
    if (i == n - 1) displayCutoff.store(fc, std::memory_order_relaxed);
    float res = res_.next(params.resonance);
    float drv = drive_.next(params.drive);
    float inGain = 1.0f + drv * drv * 15.0f;   // up to ~ +24 dB into the filter
    float outGain = 1.0f / (1.0f + drv * 3.0f);

    if (lastModel_ == MS20) {
      float K = 0.01f + 2.07f * res;  // > 2.0 = self-oscillation (held by saturation)
      for (auto& c : ch_) c.ms.set(g, K, lastMode_ == HIGH_OR_BAND);
    } else {
      float k = 2.0f - 2.08f * res;  // slightly negative = runaway, held by clipping
      for (auto& c : ch_) c.pv.set(g, k);
    }

    float* io[2] = { &l[i], &r[i] };
    for (int c = 0; c < 2; ++c) {
      Channel& C = ch_[c];
      float x = *io[c] * inGain;
      float y;
      if (lastModel_ == MS20) {
        bool hp = lastMode_ == HIGH_OR_BAND;
        y = C.os.process(x, [&](float s) { return C.ms.process(s, 1.0f, hp); });
      } else {
        bool bp = lastMode_ == HIGH_OR_BAND;
        y = C.os.process(x, [&](float s) {
          // Input stage also clips a little, as the real one does.
          return C.pv.process(railClip(s, 2.0f), bp) * (bp ? 1.6f : 1.0f);
        });
      }
      *io[c] = y * outGain * switchFade_;
    }
  }
}

}  // namespace mmfx
