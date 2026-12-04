#include "drive.h"

namespace mmfx {

namespace {
inline float fastTanh(float x) {
  if (x > 4.5f) return 1.0f;
  if (x < -4.5f) return -1.0f;
  float x2 = x * x;
  return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}
}  // namespace

float DriveModule::transfer(int algo, float x, float k) {
  switch (algo) {
    case TAPE: return x / std::sqrt(1.0f + x * x);
    case BITCRUSH: {
      float bits = 16.0f - 14.0f * k;
      float q = std::pow(2.0f, bits - 1.0f);
      return std::round(std::max(-1.0f, std::min(1.0f, x)) * q) / q;
    }
    case DECIMATE: return std::max(-1.5f, std::min(1.5f, x));
    default: {
      // TUBE / HARD_CLIP / FOLD are memoryless: reuse the real curve.
      Channel scratch;
      return shape(scratch, x, algo, k);
    }
  }
}

void DriveModule::prepare(double sr, int) {
  sr_ = sr;
  drive_.init(sr, 20.0f, params.driveDb);
  character_.init(sr, 20.0f, params.character);
  tone_.init(sr, 20.0f, params.tone);
  out_.init(sr, 20.0f, params.outputDb);
  env_.init(sr, 15.0f, params.envAmount);
  reset();
}

void DriveModule::reset() {
  for (auto& c : ch_) {
    c.os.reset();
    c.tapeLp = c.tapeHyst = c.preEmphZ = c.deEmphZ = 0;
    c.dcX = c.dcY = 0; c.toneZ = 0; c.holdSample = 0; c.holdPhase = 0;
    std::fill(std::begin(c.crushDelay), std::end(c.crushDelay), 0.0f); c.crushPos = 0;
  }
  envLevel_ = 0.0f;
}

// Runs at 4x the host rate for the analogue-style algorithms.
float DriveModule::shape(Channel& c, float x, int algo, float k) {
  switch (algo) {
    case TUBE: {
      // Asymmetric triode-like curve; character = bias (even harmonics).
      float bias = 0.6f * k;
      float v = x + bias;
      float y = v >= 0.0f ? fastTanh(v) : fastTanh(v * 0.6f) / 0.6f * 0.75f;
      float b = bias >= 0.0f ? fastTanh(bias) : 0.0f;
      return y - b;
    }
    case TAPE: {
      // Soft saturation with a touch of "magnetic memory" (hysteresis).
      float mem = 0.15f + 0.5f * k;
      float v = x + mem * (c.tapeHyst - x) * 0.5f;
      float y = v / std::sqrt(1.0f + v * v);
      c.tapeHyst = y;
      return y;
    }
    case HARD_CLIP: {
      // character = asymmetry of the clip points
      float lo = -1.0f + 0.8f * k;
      return std::min(1.0f, std::max(lo, x));
    }
    case FOLD: {
      // Sine-ish wave folder, character = offset (changes the fold pattern).
      float v = x * 0.5f + k * 0.5f;
      float y = std::sin(v * 3.14159265f);
      return y;
    }
    default:
      return x;
  }
}

void DriveModule::process(float* l, float* r, int n, const ProcessContext&) {
  const int wanted = std::max(0, std::min(int(ALGO_COUNT) - 1, params.algo));
  if (lastAlgo_ < 0) lastAlgo_ = wanted;
  const float fadeStep = float(1.0 / (0.005 * sr_));
  const int crushLat = Oversampler4x::latency();
  const float dcR = float(1.0 - 2.0 * M_PI * 10.0 / sr_);
  // Envelope follower: very fast attack, adjustable release, dB threshold (as in Magma).
  const float atk = float(1.0 - std::exp(-1.0 / (0.0005 * sr_)));
  const float rel = float(1.0 - std::exp(-1.0 / (std::max(5.0f, params.envReleaseMs) * 0.001 * sr_)));
  const float thr = params.envThresholdDb;

  for (int i = 0; i < n; ++i) {
    const float level = std::max(std::fabs(l[i]), std::fabs(r[i]));
    envLevel_ += (level > envLevel_ ? atk : rel) * (level - envLevel_);
    const float env = std::max(0.0f, std::min(1.0f, (20.0f * std::log10(envLevel_ + 1e-6f) - thr) / 24.0f));
    const float envDb = env_.next(params.envAmount) * 36.0f * env;
    if (i == n - 1) displayEnv.store(env, std::memory_order_relaxed);
    float driveDb = std::max(-12.0f, std::min(48.0f, drive_.next(params.driveDb) + envDb));
    float k = character_.next(params.character);
    float tone = tone_.next(params.tone);
    float outDb = out_.next(params.outputDb);
    float g = dbToGain(driveDb);
    // Rough auto-gain so turning up drive adds dirt, not just volume.
    float makeup = 1.0f / std::sqrt(g);
    float toneHz = 700.0f * std::pow(28.0f, tone);  // 700 Hz .. ~20 kHz
    float toneA = float(1.0 - std::exp(-2.0 * M_PI * std::min<double>(toneHz, 0.45 * sr_) / sr_));
    float outG = dbToGain(outDb);
    // Algorithm changes: fade out (5 ms), switch, fade back in (5 ms).
    if (wanted != lastAlgo_) {
      algoFade_ -= fadeStep;
      if (algoFade_ <= 0.0f) { algoFade_ = 0.0f; lastAlgo_ = wanted; }
    } else if (algoFade_ < 1.0f) {
      algoFade_ = std::min(1.0f, algoFade_ + fadeStep);
    }
    const int algo = lastAlgo_;
    float fadeIn = algoFade_;

    float* io[2] = { &l[i], &r[i] };
    for (int c = 0; c < 2; ++c) {
      Channel& C = ch_[c];
      float x = *io[c] * g;
      float y;
      if (algo == BITCRUSH || algo == DECIMATE) {
        // Deliberately not oversampled: aliasing is the sound.
        float v;
        if (algo == BITCRUSH) {
          float bits = 16.0f - 14.0f * k;  // 16 .. 2 bits
          float q = std::pow(2.0f, bits - 1.0f);
          float s = std::max(-1.0f, std::min(1.0f, x));
          v = std::round(s * q) / q;
        } else {
          float ratio = std::pow(64.0f, k);  // hold factor 1 .. 64
          C.holdPhase += 1.0f;
          if (C.holdPhase >= ratio) { C.holdPhase -= ratio; C.holdSample = x; }
          v = std::max(-1.5f, std::min(1.5f, C.holdSample));
        }
        // Delay to match the oversampled algorithms' latency.
        C.crushDelay[C.crushPos] = v;
        int rd = (C.crushPos - crushLat + 64) & 63;
        y = C.crushDelay[rd];
        C.crushPos = (C.crushPos + 1) & 63;
        y *= std::sqrt(makeup);
        // keep the oversampler state warm (and in sync) for clean switching
        C.os.process(0.0f, [](float s) { return s; });
      } else {
        if (algo == TAPE) {
          // Pre-emphasis: tape saturates the highs first.
          float hp = x - C.preEmphZ; C.preEmphZ += 0.25f * hp;
          x = x + 0.6f * hp;
        }
        y = C.os.process(x, [&](float s) { return shape(C, s, algo, k); });
        if (algo == TAPE) {
          // De-emphasis + age-dependent head loss.
          float a = 0.6f - 0.45f * k;
          C.deEmphZ += a * (y - C.deEmphZ);
          y = C.deEmphZ;
        }
        if (algo != FOLD) y *= std::max(makeup, 0.35f);
        else y *= 0.8f;
      }
      // DC blocker (asymmetric curves create DC).
      float dc = y - C.dcX + dcR * C.dcY;
      C.dcX = y; C.dcY = dc;
      // Tone (gentle low-pass, fully open = bypassed).
      C.toneZ += toneA * (dc - C.toneZ);
      float t = tone > 0.995f ? dc : C.toneZ;
      *io[c] = t * outG * fadeIn;
    }
  }
}

}  // namespace mmfx
