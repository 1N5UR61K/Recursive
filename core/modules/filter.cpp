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
// Diode-ish asymmetric saturation.
inline float diodeSat(float x) {
  return x >= 0.0f ? softClip(x) : softClip(x * 1.3f) / 1.3f;
}
}  // namespace

const char* FilterModule::modeName(int model, int mode) {
  static const char* normal[] = { "Low-pass", "Band-pass", "High-pass", "Notch" };
  static const char* comb[] = { "Comb +", "Comb -", "Flange +", "Flange -" };
  mode = std::max(0, std::min(3, mode));
  return model == COMB ? comb[mode] : normal[mode];
}

// ---- MS-20 (Korg-35) --------------------------------------------------------

void FilterModule::Korg35::set(float g, float k, bool highpass) {
  K = k;
  float G = g / (1.0f + g);
  a.G = b.G = c.G = G;
  alpha = 1.0f / (1.0f - K * G + K * G * G);
  if (!highpass) {
    b.beta = (K - K * G) / (1.0f + g);
    c.beta = -1.0f / (1.0f + g);
  } else {
    b.beta = -G / (1.0f + g);
    c.beta = 1.0f / (1.0f + g);
  }
}

float FilterModule::Korg35::process(float x, bool highpass) {
  if (!highpass) {
    float y1 = a.lp(x);
    float s = b.fb() + c.fb();
    float u = alpha * (y1 + s);
    u = softClip(u);  // saturating feedback loop
    float y = K * b.lp(u);
    c.hp(y);
    return y / K;
  }
  float y1 = a.hp(x);
  float s = b.fb() + c.fb();
  float u = alpha * (y1 + s);
  float y = softClip(K * u);
  c.lp(b.hp(y));
  return y / K;
}

// ---- Polivoks (clipping SVF) -----------------------------------------------

float FilterModule::ClipSvf::process(float x, int mode) {
  float v3 = x - ic2;
  float v1 = a1 * ic1 + a2 * v3;
  float v2 = ic2 + a2 * ic1 + a3 * v3;
  ic1 = railClip(2.0f * v1 - ic1, 1.4f);
  ic2 = railClip(2.0f * v2 - ic2, 1.6f);
  switch (mode) {
    case BANDPASS: return v1 * 1.6f;
    case HIGHPASS: return x - k * v1 - v2;
    case NOTCH: return x - k * v1;
    default: return v2;
  }
}

// ---- Ladder / Diode ladder ---------------------------------------------------

void FilterModule::Ladder::set(float g, float res, bool isDiode, float osRate) {
  diode = isDiode;
  // Diode ladders have spread poles (softer, "rubbery" slope).
  static const float spreadLadder[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
  static const float spreadDiode[4] = { 1.0f, 1.0f, 0.75f, 0.5f };
  const float* sp = diode ? spreadDiode : spreadLadder;
  for (int i = 0; i < 4; ++i) { float gi = g * sp[i]; G[i] = gi / (1.0f + gi); }
  k = diode ? 5.6f * res : 4.3f * res;  // top of the range self-oscillates
  fbCoef = float(1.0 - std::exp(-2.0 * M_PI * 120.0 / osRate));  // diode: bass loss in the loop
}

float FilterModule::Ladder::process(float x, int mode) {
  // Solve the feedback loop (zero-delay): y4 = A*u + B.
  float A = 1.0f, B = 0.0f;
  for (int i = 0; i < 4; ++i) { B = G[i] * B + (1.0f - G[i]) * z[i]; A *= G[i]; }
  // Resonance eats the low end: give some back.
  const float comp = (mode == LOWPASS) ? 1.0f + 0.5f * k : 1.0f;
  float u;
  if (diode) u = (x * comp - k * (B - fbLp)) / (1.0f + k * A);
  else u = (x * comp - k * B) / (1.0f + k * A);
  u = diode ? diodeSat(u) : softClip(u);
  float y[5];
  y[0] = u;
  for (int i = 0; i < 4; ++i) {
    float v = (y[i] - z[i]) * G[i];
    y[i + 1] = v + z[i];
    z[i] = y[i + 1] + v;
  }
  if (diode) fbLp += fbCoef * (y[4] - fbLp);
  switch (mode) {
    case BANDPASS: return 4.0f * (y[2] - 2.0f * y[3] + y[4]) * 0.7f;
    case HIGHPASS: return y[0] - 4.0f * y[1] + 6.0f * y[2] - 4.0f * y[3] + y[4];
    case NOTCH: return y[0] - 2.0f * y[1] + 2.0f * y[2];
    default: return y[4];
  }
}

// ---- Comb ------------------------------------------------------------------

float FilterModule::Comb::process(float x, int mode, float drive) {
  const int size = int(buf.size());
  float rp = float(pos) - delay;
  while (rp < 0.0f) rp += float(size);
  int i0 = int(rp);
  float fr = rp - float(i0);
  int i1 = (i0 + 1) % size;
  float d = buf[size_t(i0)] + fr * (buf[size_t(i1)] - buf[size_t(i0)]);
  float y, w;
  switch (mode) {
    case BANDPASS:  // negative feedback: hollow, odd harmonics
      lp += damp * (d - lp);
      y = x - fb * lp; w = softClip(y * drive) / drive; break;
    case HIGHPASS:  // feed-forward: flanger peaks
      y = 0.5f * (x + fb * d); w = x; break;
    case NOTCH:     // feed-forward inverted: flanger notches
      y = 0.5f * (x - fb * d); w = x; break;
    default:        // positive feedback: pitched, string-like
      lp += damp * (d - lp);
      y = x + fb * lp; w = softClip(y * drive) / drive; break;
  }
  buf[size_t(pos)] = w;
  pos = (pos + 1) % size;
  if (mode == LOWPASS || mode == BANDPASS) y *= (1.0f - 0.7f * fb);
  return y;
}

// ---- Response for the UI -----------------------------------------------------

float FilterModule::responseDb(int model, int mode, float fc, float res, float hz) {
  const float w = hz / std::max(fc, 1.0f);
  if (model == COMB) {
    // |1 / (1 -+ fb e^{-jwD})| or |1 +- g e^{-jwD}|, D = 1/fc
    const float fb = std::min(0.98f, res * 0.98f);  // (Comb: the knob as it is)
    const float ph = 2.0f * float(M_PI) * w;
    float re, im;
    switch (mode) {
      case BANDPASS: re = 1.0f + fb * std::cos(ph); im = -fb * std::sin(ph); return -20.0f * std::log10(std::sqrt(re * re + im * im)) + 20.0f * std::log10(1.0f - 0.85f * fb);
      case HIGHPASS: re = 1.0f + fb * std::cos(ph); im = -fb * std::sin(ph); return 20.0f * std::log10(0.5f * std::sqrt(re * re + im * im) + 1e-4f);
      case NOTCH: re = 1.0f - fb * std::cos(ph); im = fb * std::sin(ph); return 20.0f * std::log10(0.5f * std::sqrt(re * re + im * im) + 1e-4f);
      default: re = 1.0f - fb * std::cos(ph); im = fb * std::sin(ph); return -20.0f * std::log10(std::sqrt(re * re + im * im)) + 20.0f * std::log10(1.0f - 0.85f * fb);
    }
  }
  res = resonanceCurve(model, res);
  const float q = 0.5f + 14.0f * res * res * res;
  const float re2 = 1.0f - w * w, im2 = w / q;
  const float den2 = std::sqrt(re2 * re2 + im2 * im2);
  const int order = (model == LADDER || model == DIODE) ? 2 : 1;  // number of 2-pole sections
  float mag;
  switch (mode) {
    case BANDPASS: mag = (w / q) / den2 * q * 0.7f; break;
    case HIGHPASS: mag = w * w / den2; break;
    case NOTCH: mag = std::fabs(1.0f - w * w) / den2; break;
    default: mag = 1.0f / den2; break;
  }
  if (order == 2 && mode != NOTCH) {
    float base = mode == HIGHPASS ? w * w / std::sqrt(re2 * re2 + w * w * 2.0f)
                                  : 1.0f / std::sqrt(re2 * re2 + w * w * 2.0f);
    if (mode == BANDPASS) base = w / std::sqrt(re2 * re2 + w * w * 2.0f) * 1.4f;
    mag *= base;
  }
  return 20.0f * std::log10(std::max(mag, 1e-4f));
}

// ---- Resonance knob ----------------------------------------------------------

float FilterModule::resonanceCurve(int model, float knob) {
  knob = std::max(0.0f, std::min(1.0f, knob));
  // Where each model starts to whistle on its own (old 0..1 scale, measured with mmfx_render magma):
  // MS-20 / Polivoks 0.962, Ladder 0.931, Diode 0.78 (high cutoffs). Comb never does.
  float onset;
  switch (model) {
    case MS20: case POLIVOKS: onset = 0.96f; break;
    case LADDER: onset = 0.93f; break;
    case DIODE: onset = 0.775f; break;
    default: return knob;
  }
  const float edge = 0.995f;              // up to here: rings, but dies away with no input
  const float top = onset - 0.01f;        // just below the onset
  if (knob <= edge) return top * std::pow(knob / edge, 0.85f);  // a little more room at the top
  return top + (knob - edge) / (1.0f - edge) * (1.0f - top);     // the last half percent: oscillates
}

// ---- Module ----------------------------------------------------------------

void FilterModule::prepare(double sr, int) {
  sr_ = sr;
  cutoff_.init(sr, 15.0f, std::log2(params.cutoffHz));
  res_.init(sr, 15.0f, params.resonance);
  drive_.init(sr, 15.0f, params.drive);
  env_.init(sr, 15.0f, params.envAmount);
  adsrAmt_.init(sr, 15.0f, params.adsrAmount);
  hits_.prepare(sr);
  for (auto& c : ch_) c.cb.buf.assign(size_t(sr * 2.0 / 15.0) + 16, 0.0f);  // down to 15 Hz at 2x
  reset();
}

void FilterModule::reset() {
  for (auto& c : ch_) { c.os.reset(); c.ms.reset(); c.ms2.reset(); c.pv.reset(); c.ld.reset(); c.cb.reset(); }
  envLevel_ = 0.0f;
  stage_ = IDLE; adsr_ = 0.0f; gate_ = false; hitLevel_ = fastLevel_ = 0.0f;
  hits_.reset();
}

void FilterModule::process(float* l, float* r, int n, const ProcessContext& ctx) {
  const int model = std::max(0, std::min(int(MODEL_COUNT) - 1, params.model));
  const int mode = std::max(0, std::min(int(MODE_COUNT) - 1, params.mode));
  if (lastModel_ < 0) { lastModel_ = model; lastMode_ = mode; }
  const double osRate = sr_ * 2.0;
  const float fadeStep = float(1.0 / (0.005 * sr_));
  // Envelope follower: very fast attack, adjustable release, dB threshold.
  const float atk = float(1.0 - std::exp(-1.0 / (0.0005 * sr_)));
  const float rel = float(1.0 - std::exp(-1.0 / (std::max(5.0f, params.envReleaseMs) * 0.001 * sr_)));
  const float thr = params.envThresholdDb;
  // ADSR: analog-style curves (attack aims past the top, decay / release fall exponentially).
  auto co = [this](float ms) { return float(1.0 - std::exp(-1.0 / (std::max(0.1f, ms) * 0.001 * sr_))); };
  const float aC = co(params.adsrAttackMs * 0.6f), dC = co(params.adsrDecayMs * 0.25f), rC = co(params.adsrReleaseMs * 0.25f);
  const float sus = std::max(0.0f, std::min(1.0f, params.adsrSustain));
  // Who plays it: MIDI notes (block accurate), or audio hits while no MIDI has come in.
  int hitAt = -1;
  if (ctx.midiActive) {
    if (ctx.noteOn) stage_ = ATTACK;
    gate_ = ctx.gate || ctx.noteOn;  // a note shorter than the block still opens it for this block
  } else {
    float vel = 0.0f;
    hitAt = hits_.process(l, r, n, -45.0f, 0.5f, 40.0f, vel);
  }
  const float fastC = co(10.0f);

  for (int i = 0; i < n; ++i) {
    if (model != lastModel_ || mode != lastMode_) {
      switchFade_ -= fadeStep;
      if (switchFade_ <= 0.0f) {
        switchFade_ = 0.0f; lastModel_ = model; lastMode_ = mode;
        for (auto& c : ch_) { c.ms.reset(); c.ms2.reset(); c.pv.reset(); c.ld.reset(); c.cb.reset(); }
      }
    } else if (switchFade_ < 1.0f) {
      switchFade_ = std::min(1.0f, switchFade_ + fadeStep);
    }

    float level = std::max(std::fabs(l[i]), std::fabs(r[i]));
    envLevel_ += (level > envLevel_ ? atk : rel) * (level - envLevel_);
    if (!ctx.midiActive) {  // an audio hit holds the gate until the sound falls 12 dB below the hit
      fastLevel_ += (level > fastLevel_ ? atk : fastC) * (level - fastLevel_);
      if (i == hitAt) { stage_ = ATTACK; gate_ = true; hitLevel_ = std::max(level, 1e-4f); sinceHit_ = 0; }
      if (sinceHit_ < 1 << 30) ++sinceHit_;
      if (gate_ && sinceHit_ > 64 && fastLevel_ < hitLevel_ * 0.25f) gate_ = false;
      if (gate_ && fastLevel_ > hitLevel_) hitLevel_ = fastLevel_;
    }
    switch (stage_) {
      case ATTACK:
        adsr_ += aC * (1.3f - adsr_);
        if (adsr_ >= 1.0f) { adsr_ = 1.0f; stage_ = DECAY; }
        else if (!gate_) stage_ = RELEASE;  // let go early: release from where it got to
        break;
      case DECAY:
        adsr_ += dC * (sus - adsr_);
        break;
      case RELEASE:
        adsr_ += rC * (0.0f - adsr_);
        if (adsr_ < 1e-5f) { adsr_ = 0.0f; stage_ = IDLE; }
        break;
      default: break;
    }
    if (!gate_ && stage_ == DECAY) stage_ = RELEASE;
    const float adsrOct = adsrAmt_.next(params.adsrAmount) * 5.0f * adsr_;
    // 0 at the threshold, 1 at 24 dB above it.
    float db = 20.0f * std::log10(envLevel_ + 1e-6f);
    float env = std::max(0.0f, std::min(1.0f, (db - thr) / 24.0f));
    float envOct = env_.next(params.envAmount) * 5.0f * env;

    float oct = cutoff_.next(std::log2(std::max(20.0f, std::min(20000.0f, params.cutoffHz)))) + envOct + adsrOct;
    float fc = std::pow(2.0f, oct);
    fc = std::max(15.0f, std::min(fc, float(osRate * 0.45)));
    float g = float(std::tan(M_PI * fc / osRate));
    if (i == n - 1) { displayCutoff.store(fc, std::memory_order_relaxed); displayEnv.store(env, std::memory_order_relaxed); displayAdsr.store(adsr_, std::memory_order_relaxed); }
    float res = resonanceCurve(lastModel_, res_.next(params.resonance));
    float drv = drive_.next(params.drive);
    float inGain = 1.0f + drv * drv * 15.0f;   // up to ~ +24 dB into the filter
    float outGain = 1.0f / (1.0f + drv * 3.0f);

    const int M = lastModel_, D = lastMode_;
    switch (M) {
      case MS20: {
        float K = 0.01f + 2.07f * res;  // > 2.0 = self-oscillation (held by saturation)
        for (auto& c : ch_) {
          if (D == LOWPASS) c.ms.set(g, K, false);
          else if (D == HIGHPASS) c.ms.set(g, K, true);
          else if (D == BANDPASS) { c.ms2.set(g, 0.01f, true); c.ms.set(g, K, false); }
          else c.pv.set(g, 2.0f - 1.9f * res);  // notch: clean SVF core
        }
        break;
      }
      case POLIVOKS: { float k = 2.0f - 2.08f * res; for (auto& c : ch_) c.pv.set(g, k); break; }
      case LADDER: case DIODE: {
        // Spread poles pull the diode's resonance down: retune so the peak sits at the cutoff.
        float gg = (M == DIODE && D == LOWPASS) ? float(std::tan(M_PI * std::min(fc * 1.35f, float(osRate * 0.45)) / osRate)) : g;
        for (auto& c : ch_) { c.ld.set(gg, res, M == DIODE, float(osRate)); c.pv.set(g, 2.0f - 1.9f * res); }
        break;
      }
      case COMB: {
        float delay = float(osRate / std::max(fc, 15.0f));
        for (auto& c : ch_) {
          c.cb.delay = std::min(delay, float(c.cb.buf.size()) - 2.0f);
          c.cb.fb = std::min(0.995f, res * 0.995f);
          c.cb.damp = 0.35f + 0.65f * (1.0f - drv * 0.7f);
        }
        break;
      }
      default: break;
    }

    float* io[2] = { &l[i], &r[i] };
    for (int c = 0; c < 2; ++c) {
      Channel& C = ch_[c];
      float x = *io[c] * inGain;
      float y = 0.0f;
      switch (M) {
        case MS20:
          y = C.os.process(x, [&](float s) {
            switch (D) {
              case HIGHPASS: return C.ms.process(s, true);
              case BANDPASS: return C.ms.process(C.ms2.process(s, true), false) * 1.4f;
              case NOTCH: return C.pv.process(softClip(s * 0.7f) / 0.7f, NOTCH);
              default: return C.ms.process(s, false);
            }
          });
          break;
        case POLIVOKS:
          y = C.os.process(x, [&](float s) { return C.pv.process(railClip(s, 2.0f), D); });
          break;
        case LADDER: case DIODE:
          y = C.os.process(x, [&](float s) {
            // Ladders have no natural notch: use a clean notch core with the model's saturation.
            if (D == NOTCH) return C.pv.process(M == DIODE ? diodeSat(s * 0.7f) / 0.7f : softClip(s * 0.7f) / 0.7f, NOTCH);
            return C.ld.process(s, D);
          });
          break;
        case COMB:
          y = C.os.process(x, [&](float s) { return C.cb.process(s, D, 1.0f + drv * 3.0f); });
          break;
        default: break;
      }
      *io[c] = y * outGain * switchFade_;
    }
  }
}

}  // namespace mmfx
