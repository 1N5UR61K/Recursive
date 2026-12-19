#include "modulators.h"
#include <algorithm>
#include <cmath>

namespace mmfx {

namespace {
inline double frac(double x) { return x - std::floor(x); }
inline float clamp01(float x) { return std::max(0.0f, std::min(1.0f, x)); }
// Bend of a segment: c > 0 starts slowly, c < 0 starts fast.
inline float warp(float t, float c) {
  t = clamp01(t);
  if (c >= 0.0f) return std::pow(t, 1.0f + 4.0f * c);
  return 1.0f - std::pow(1.0f - t, 1.0f - 4.0f * c);
}
inline float smooth(float t) { t = clamp01(t); return t * t * (3.0f - 2.0f * t); }
inline float hashUnit(int i) {  // -1..1, the same for the same i
  uint32_t h = uint32_t(i) * 0x9E3779B1u;
  h ^= h >> 15; h *= 0x85EBCA77u; h ^= h >> 13; h *= 0xC2B2AE3Du; h ^= h >> 16;
  return float(h & 0xFFFFFF) / float(0x800000) - 1.0f;
}
}  // namespace

// ---- ModData -------------------------------------------------------------------

const char* ModData::presetName(int i) {
  static const char* n[] = { "ADSR", "Ramp Down", "Ramp Up", "Ducker", "Swell", "Sweep", "Bowl", "Flat" };
  return n[std::max(0, std::min(kPresets - 1, i))];
}

void ModData::setPreset(int i) {
  auto set = [this](std::initializer_list<Node> list) {
    nodeCount = 0;
    for (const auto& n : list) if (nodeCount < kMaxNodes) nodes[nodeCount++] = n;
  };
  switch (i) {
    case 0: set({ { 0.0f, 0.0f, 0.0f }, { 0.08f, 1.0f, -0.5f }, { 0.3f, 0.6f, 0.0f }, { 0.75f, 0.6f, -0.5f }, { 1.0f, 0.0f, 0.0f } }); break;
    case 1: set({ { 0.0f, 1.0f, 0.0f }, { 0.99f, 0.0f, 0.0f }, { 1.0f, 1.0f, 0.0f } }); break;
    case 2: set({ { 0.0f, 0.0f, 0.0f }, { 0.99f, 1.0f, 0.0f }, { 1.0f, 0.0f, 0.0f } }); break;
    case 3: set({ { 0.0f, 1.0f, 0.0f }, { 0.02f, 0.0f, -0.5f }, { 0.6f, 1.0f, 0.0f }, { 1.0f, 1.0f, 0.0f } }); break;
    case 4: set({ { 0.0f, 0.0f, 0.6f }, { 0.85f, 1.0f, -0.4f }, { 1.0f, 0.0f, 0.0f } }); break;
    case 5: set({ { 0.0f, 0.0f, 0.45f }, { 0.5f, 1.0f, -0.45f }, { 1.0f, 0.0f, 0.0f } }); break;
    case 6: set({ { 0.0f, 1.0f, -0.7f }, { 0.5f, 0.0f, 0.7f }, { 1.0f, 1.0f, 0.0f } }); break;
    default: set({ { 0.0f, 0.5f, 0.0f }, { 1.0f, 0.5f, 0.0f } }); break;
  }
}

void ModData::sortNodes() {
  if (nodeCount < 2) { setPreset(7); return; }
  std::sort(nodes, nodes + nodeCount, [](const Node& a, const Node& b) { return a.x < b.x; });
  for (int i = 0; i < nodeCount; ++i) {
    nodes[i].x = clamp01(nodes[i].x);
    nodes[i].y = clamp01(nodes[i].y);
    nodes[i].curve = std::max(-1.0f, std::min(1.0f, nodes[i].curve));
  }
  nodes[0].x = 0.0f;
  nodes[nodeCount - 1].x = 1.0f;
  nodes[nodeCount - 1].y = nodes[0].y;  // a seamless cycle
}

float ModData::shapeAt(float x) const {
  if (nodeCount < 2) return 0.5f;
  x = clamp01(x);
  for (int i = 0; i + 1 < nodeCount; ++i) {
    const Node& a = nodes[i];
    const Node& b = nodes[i + 1];
    if (x <= b.x || i + 2 == nodeCount) {
      const float w = b.x - a.x;
      const float t = w > 1e-6f ? (x - a.x) / w : 1.0f;
      return a.y + (b.y - a.y) * warp(t, a.curve);
    }
  }
  return nodes[nodeCount - 1].y;
}

// ---- Modulator -------------------------------------------------------------------

const char* Modulator::typeName(int t) {
  static const char* n[] = { "Off", "LFO", "Envelope Follower", "Random", "AD", "Shape", "Step Mod", "Macro" };
  return n[std::max(0, std::min(TYPE_COUNT - 1, t))];
}
const char* Modulator::waveName(int w) {
  static const char* n[] = { "Sine", "Triangle", "Saw", "Pulse", "Ramp", "Log", "S & H 1", "S & H 2" };
  return n[std::max(0, std::min(WAVE_COUNT - 1, w))];
}
const char* Modulator::modelName(int m) {
  static const char* n[] = { "Brownian", "Perlin", "Lorenz", "Logistic", "Rossler" };
  return n[std::max(0, std::min(kModels - 1, m))];
}
const char* Modulator::noteName(int i) {
  static const char* n[] = { "4/1", "2/1", "1/1", "1/2", "1/2.", "1/2T", "1/4", "1/4.", "1/4T", "1/8", "1/8.", "1/8T",
                             "1/16", "1/16.", "1/16T", "1/32", "1/32.", "1/32T", "1/64" };
  return n[std::max(0, std::min(kNotes - 1, i))];
}
double Modulator::noteBeats(int i) {
  static const double b[] = { 16.0, 8.0, 4.0, 2.0, 3.0, 4.0 / 3.0, 1.0, 1.5, 2.0 / 3.0, 0.5, 0.75, 1.0 / 3.0,
                              0.25, 0.375, 1.0 / 6.0, 0.125, 0.1875, 1.0 / 12.0, 0.0625 };
  return b[std::max(0, std::min(kNotes - 1, i))];
}

void Modulator::prepare(double sr) { sr_ = sr > 0 ? sr : 48000.0; reset(); }

void Modulator::reset() {
  phase_ = 0.0; out_ = 0.0f; env_ = 0.0f; oneShotDone_ = true;
  shPrev_ = shNext_ = 0.0f; shCount_ = 0; stepIdx_ = -1; stepPrev_ = 0.0f;
  rx_ = 0.1; ry_ = 0.0; rz_ = 0.0; rT_ = 0.0; rA_ = rB_ = rOut_ = 0.0f;
  histAcc_ = 0.0; wasRunning_ = false; syncAnchor_ = 0.0;
}

float Modulator::uni() {
  seed_ = seed_ * 1664525u + 1013904223u;
  return float(seed_ >> 8) / float(1u << 24);
}

void Modulator::listen(const float* l, const float* r, int n) {
  if (params.type != ENV) return;
  const float atk = float(1.0 - std::exp(-1.0 / (0.001 * std::max(0.1f, params.attackMs) * sr_)));
  const float rel = float(1.0 - std::exp(-1.0 / (0.001 * std::max(1.0f, params.releaseMs) * sr_)));
  for (int i = 0; i < n; ++i) {
    const float x = std::max(std::fabs(l[i]), std::fabs(r[i]));
    env_ += (x > env_ ? atk : rel) * (x - env_);
  }
}

// LFO waveforms, p = 0..1. Shape changes each one (see Modulator::Wave).
float Modulator::lfo(double pd) {
  const float p = float(pd), s = clamp01(params.shape);
  const float d = 2.0f * s - 1.0f;  // -1..1, 0 (Shape 50%) = the pure wave
  constexpr float twoPi = 6.2831853f;
  auto peaky = [](float x, float amt) { return std::copysign(std::pow(std::fabs(x), 1.0f + 3.0f * amt), x); };
  switch (params.wave) {
    case SINE: {  // below 50%: peakier, above: harmonics
      const float sn = std::sin(twoPi * p);
      if (d <= 0.0f) return peaky(sn, -d);
      const float h = d * (0.5f * std::sin(2.0f * twoPi * p) + 0.33f * std::sin(3.0f * twoPi * p));
      return (sn + h) / (1.0f + 0.6f * d);
    }
    case TRIANGLE: {  // below 50%: pointier, above: towards a trapezoid
      const float tri = 1.0f - 4.0f * std::fabs(frac(pd + 0.25) - 0.5f);
      if (d <= 0.0f) return peaky(tri, -d);
      return std::max(-1.0f, std::min(1.0f, tri * (1.0f + 8.0f * d)));
    }
    case SAW: {  // 50% = ramp up; lower turns through a triangle into a ramp down, higher towards a triangle
      const float k = s < 0.5f ? 0.001f + 0.998f * (s / 0.5f) : 0.999f - 0.499f * d;
      return p < k ? -1.0f + 2.0f * p / k : 1.0f - 2.0f * (p - k) / (1.0f - k);
    }
    case PULSE: return p < std::max(0.02f, std::min(0.98f, s)) ? 1.0f : -1.0f;
    case RAMP: {  // waits, then ramps up
      const float k = std::min(0.98f, s);
      return p < k ? -1.0f : -1.0f + 2.0f * (p - k) / (1.0f - k);
    }
    case LOG: {  // a ramp with a curve: below 50% bends one way, above the other
      const float e = std::exp((s - 0.5f) * 4.0f);
      return 2.0f * std::pow(p, e) - 1.0f;
    }
    case SH1:
    case SH2: {
      const float g = s;
      if (g < 0.001f) return shNext_;
      return shPrev_ + (shNext_ - shPrev_) * smooth(p / g);
    }
    default: return 0.0f;
  }
}

float Modulator::randomModel(double dt) {
  const double rate = 0.05 * std::pow(400.0, double(clamp01(params.speed)));  // 0.05 .. 20 Hz
  switch (params.model) {
    case 0: {  // Brownian: a random walk that bounces off the edges
      float g = (uni() + uni() + uni() + uni() - 2.0f) * 1.7f;
      rOut_ += g * float(std::sqrt(rate * dt)) * 0.6f;
      if (rOut_ > 1.0f) rOut_ = 2.0f - rOut_;
      if (rOut_ < -1.0f) rOut_ = -2.0f - rOut_;
      return rOut_;
    }
    case 1: {  // Perlin: smooth gradient noise
      rT_ += rate * dt;
      if (rT_ > 1.0e6) rT_ -= 1.0e6;
      const int i = int(std::floor(rT_));
      const float f = float(rT_ - i);
      const float a = hashUnit(i) * f, b = hashUnit(i + 1) * (f - 1.0f);
      const float u = f * f * f * (f * (f * 6.0f - 15.0f) + 10.0f);
      return std::max(-1.0f, std::min(1.0f, 2.2f * (a + (b - a) * u)));
    }
    case 2: {  // Lorenz attractor (chaotic, swings between two lobes)
      double t = rate * dt * 0.6;
      while (t > 0.0) {
        const double h = std::min(t, 0.004);
        const double dx = 10.0 * (ry_ - rx_), dy = rx_ * (28.0 - rz_) - ry_, dz = rx_ * ry_ - 8.0 / 3.0 * rz_;
        rx_ += h * dx; ry_ += h * dy; rz_ += h * dz;
        t -= h;
      }
      return std::max(-1.0f, std::min(1.0f, float(rx_ / 20.0)));
    }
    case 3: {  // Logistic map: chaotic steps, gently glided
      rT_ += rate * dt;
      while (rT_ >= 1.0) {
        rT_ -= 1.0;
        if (rA_ <= 0.0f || rA_ >= 1.0f) rA_ = 0.31f + 0.3f * uni();
        rA_ = 3.95f * rA_ * (1.0f - rA_);
      }
      const float k = float(1.0 - std::exp(-dt * rate * 6.0));
      rOut_ += k * ((2.0f * rA_ - 1.0f) - rOut_);
      return rOut_;
    }
    default: {  // Rossler attractor: slow spirals with sudden jumps
      if (rx_ == 0.1 && ry_ == 0.0) { rx_ = 1.0; ry_ = 1.0; rz_ = 0.0; }
      double t = rate * dt * 4.0;
      while (t > 0.0) {
        const double h = std::min(t, 0.01);
        const double dx = -ry_ - rz_, dy = rx_ + 0.2 * ry_, dz = 0.2 + rz_ * (rx_ - 5.7);
        rx_ += h * dx; ry_ += h * dy; rz_ += h * dz;
        t -= h;
      }
      return std::max(-1.0f, std::min(1.0f, float(rx_ / 11.0)));
    }
  }
}

void Modulator::tick(int n, const ModClock& clock, bool retrigger, bool fromNote) {
  const double dt = double(n) / sr_;
  const int type = params.type;
  if (type != lastType_) { lastType_ = type; reset(); lastType_ = type; }
  float y = 0.0f;
  if (type == OFF) {
    y = 0.0f;
  } else if (type == MACRO) {
    y = clamp01(params.macro);
  } else if (type == ENV) {
    const float db = 20.0f * std::log10(env_ + 1e-9f);
    const float range = std::max(6.0f, -params.thresholdDb);
    y = clamp01((db - params.thresholdDb) / range * std::pow(10.0f, params.gainDb * 0.05f));
  } else if (type == RANDOM) {
    y = randomModel(dt);
  } else {
    // Cycling types: LFO, AD, Shape, Step.
    const bool oneShot = type == SHAPE && params.oneShot;
    const double prev = phase_;
    bool wrapped = false;
    const bool startRun = clock.running && !wasRunning_;
    wasRunning_ = clock.running;
    if (startRun) syncAnchor_ = 0.0;
    if (retrigger || (startRun && !params.sync)) {
      double start = params.phase;
      if (type == SHAPE && params.randomPhase) start = uni();
      phase_ = params.sync ? 0.0 : start;
      oneShotDone_ = false;
      wrapped = true;
      // Synced + a note: the cycle restarts at the note but keeps the tempo. Otherwise (transport
      // start) it lines up with the song position again.
      syncAnchor_ = (fromNote && params.sync && clock.running) ? clock.ppq : 0.0;
    }
    if (oneShot) {
      if (!oneShotDone_) {
        const double cyclesPerSec = params.sync ? clock.bpm / 60.0 / cycleBeats() : double(params.rateHz);
        phase_ += cyclesPerSec * dt;
        if (phase_ >= 1.0) { phase_ = 1.0; oneShotDone_ = true; }
      }
    } else if (params.sync && clock.running) {
      // Locked to the song position (plus the Phase offset).
      const double end = clock.ppq + dt * clock.bpm / 60.0;
      phase_ = frac((end - syncAnchor_) / cycleBeats() + params.phase);
      if (phase_ < prev) wrapped = true;
    } else {
      const double cyclesPerSec = params.sync ? clock.bpm / 60.0 / cycleBeats() : double(params.rateHz);
      phase_ += cyclesPerSec * dt;
      if (phase_ >= 1.0) { phase_ = frac(phase_); wrapped = true; }
    }
    const double p = oneShot ? std::min(1.0, phase_) : (params.sync && !clock.running ? frac(phase_ + params.phase) : phase_);
    shownPhase.store(float(p), std::memory_order_relaxed);
    switch (type) {
      case LFO:
        if (wrapped && (params.wave == SH1 || params.wave == SH2)) {
          shPrev_ = out_;
          const float r = uni();
          shNext_ = params.wave == SH1 ? 2.0f * r - 1.0f : ((++shCount_ & 1) ? r : -r);
        }
        y = lfo(p);
        break;
      case AD: {
        const float a = std::max(0.01f, std::min(0.99f, 0.5f + 0.49f * params.skew));
        const float x = float(p) < a ? float(p) / a : 1.0f - (float(p) - a) / (1.0f - a);
        y = warp(x, params.curve);
        break;
      }
      case SHAPE:
        y = data_.shapeAt(float(p));
        break;
      case STEP: {
        const int N = std::max(1, std::min(ModData::kMaxSteps, params.steps));
        const double sp = p * N;
        const int i = std::min(N - 1, int(sp));
        const float v = clamp01(data_.steps[i]);
        const float prevV = clamp01(data_.steps[(i + N - 1) % N]);
        const float f = float(sp - i);
        const bool rise = v > prevV, fall = v < prevV;
        const bool ramp = (params.slope == SLOPE_ALL && v != prevV) || (params.slope == SLOPE_RISE && rise) ||
                          (params.slope == SLOPE_FALL && fall);
        const float k = std::max(0.001f, params.slopeAmount);
        y = (ramp && f < k) ? prevV + (v - prevV) * (f / k) : v;
        stepIdx_ = i;
        break;
      }
      default: break;
    }
  }
  out_ = y;
  histAcc_ += dt;
  while (histAcc_ >= kHistStep) {
    histAcc_ -= kHistStep;
    const int w = histPos.load(std::memory_order_relaxed);
    hist[w].store(y, std::memory_order_relaxed);
    histPos.store((w + 1) % kHist, std::memory_order_release);
  }
}

}  // namespace mmfx
