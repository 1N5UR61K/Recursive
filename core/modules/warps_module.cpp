#include "mi_modules.h"
#include <vector>
#include "warps/dsp/modulator.h"

namespace mmfx {

namespace {
constexpr double kWarpsRate = 96000.0;
constexpr int kWarpsBlock = 48;

inline short toShort(float x) {
  x = std::max(-1.0f, std::min(1.0f, x));
  return short(x * 32767.0f);
}

// One mono Warps voice. The adapter's "left" lane carries the audio to be
// modulated, the "right" lane carries the optional external carrier.
struct WarpsEngine : BlockEngine {
  warps::Modulator mod;
  float note = 48.0f, targetNote = 48.0f;
  warps::Parameters target{};
  bool external = false;
  void init() {
    mod.Init(float(kWarpsRate));
  }
  void processBlock(float* l, float* r, int n) override {
    warps::ShortFrame in[kWarpsBlock], out[kWarpsBlock];
    note += 0.2f * (targetNote - note);
    warps::Parameters* p = mod.mutable_parameters();
    *p = target;
    p->note = note;
    for (int i = 0; i < n; ++i) {
      // Channel 1 (l) = carrier, channel 2 (r) = modulator.
      in[i].l = external ? toShort(r[i]) : 0;
      in[i].r = toShort(l[i]);
    }
    mod.Process(in, out, size_t(n));
    for (int i = 0; i < n; ++i) {
      l[i] = out[i].l / 32768.0f;
      r[i] = 0.0f;
    }
  }
};
}  // namespace

struct WarpsModule::Impl {
  WarpsEngine eng[2];
  RateAdapter ad[2];
  std::vector<float> a[2], b[2];
  std::vector<float> sL, sR;  // synth voice buffers
  std::vector<float> car;     // our own cross-mod carrier (Square / Wavetable)
};

WarpsModule::WarpsModule() : impl_(new Impl) {}
WarpsModule::~WarpsModule() = default;

void WarpsModule::prepare(double sr, int maxBlock) {
  for (int c = 0; c < 2; ++c) {
    impl_->eng[c].init();
    impl_->ad[c].prepare(sr, kWarpsRate, kWarpsBlock, maxBlock);
    impl_->a[c].assign(maxBlock, 0.0f);
    impl_->b[c].assign(maxBlock, 0.0f);
  }
  latency_ = measureAdapterLatency(sr, kWarpsRate, kWarpsBlock);
  impl_->sL.assign(maxBlock, 0.0f);
  impl_->sR.assign(maxBlock, 0.0f);
  impl_->car.assign(maxBlock, 0.0f);
  sr_ = sr;
  detector.prepare(sr);
  synthDelay_.prepare(latency_ + 4);
  synthDelay_.setDelay(latency_);
  const bool xm = params.mode != MODE_SYNTH, sy = params.mode != MODE_CROSSMOD;
  wX_.init(sr, 20.0f, xm ? 1.0f : 0.0f);
  wS_.init(sr, 20.0f, sy ? 1.0f : 0.0f);
  pw_.init(sr, 15.0f, params.pulseWidth);
  wtPos_.init(sr, 15.0f, params.wtPos);
  shape_.init(sr, 15.0f, params.shape);
  timbre_.init(sr, 25.0f, params.timbre);
  alt_.init(sr, 25.0f, params.algorithm);
  reset();
}

void WarpsModule::reset() {
  for (int c = 0; c < 2; ++c) { impl_->eng[c].init(); impl_->ad[c].reset(); }
  detector.reset(); walker_.reset(); synthDelay_.reset();
  heldNote_ = -1.0f; voice_.reset(); xVoice_.reset(); level_ = gain_ = 0.0f;
}

// The synth voice: an oscillator whose volume follows the input, and whose note
// can step through a scale on every detected hit. Runs at the host rate.
void WarpsModule::renderSynth(const float* inL, const float* inR, float* outL, float* outR, int n, float root,
                              bool midiGate, bool midiOn) {
  const float atk = float(1.0 - std::exp(-1.0 / (0.001 * std::max(0.5f, params.attackMs) * sr_)));
  const float rel = float(1.0 - std::exp(-1.0 / (0.001 * std::max(5.0f, params.releaseMs) * sr_)));
  const float fAtk = float(1.0 - std::exp(-1.0 / (0.001 * 1.0 * sr_)));
  const float fRel = float(1.0 - std::exp(-1.0 / (0.001 * 30.0 * sr_)));
  const float thr = params.trigThresholdDb;
  const float timbreTarget = std::max(0.0f, std::min(1.0f, params.timbre));  // Timbre = wavefold amount (smoothed per sample)
  const int shape = params.carrier == CARRIER_SIDECHAIN ? CARRIER_SINE : params.carrier;
  const Wavetable* wt = wavetable.load();
  constexpr int kChunk = 32;
  // A MIDI note also steps the note pattern (the hit detector still does too).
  if (midiOn) heldNote_ = walker_.next(params.noteMode, params.scale, root, params.octaves, params.variation);
  for (int off = 0; off < n; off += kChunk) {
    const int len = std::min(kChunk, n - off);
    float vel = 0.0f;
    if (detector.process(inL + off, inR + off, len, thr, params.trigSensitivity, params.trigHoldMs, vel) >= 0)
      heldNote_ = walker_.next(params.noteMode, params.scale, root, params.octaves, params.variation);
    const float note = (params.noteMode != ScaleWalker::FIXED && heldNote_ >= 0.0f) ? heldNote_ : root;
    const double inc = 440.0 * std::pow(2.0, (double(note) - 69.0) / 12.0) / sr_;
    for (int i = off; i < off + len; ++i) {
      // Input level -> voice volume: silent below the threshold, full 24 dB above it.
      const float x = std::max(std::fabs(inL[i]), std::fabs(inR[i]));
      level_ += (x > level_ ? fAtk : fRel) * (x - level_);
      const float db = 20.0f * std::log10(level_ + 1e-9f);
      // A held MIDI note (MIDI Pitch on) opens the voice fully, with or without audio coming in.
      const float target = midiGate ? 1.0f : std::max(0.0f, std::min(1.0f, (db - thr) / 24.0f));
      gain_ += (target > gain_ ? atk : rel) * (target - gain_);

      pw_.next(std::max(0.05f, std::min(0.95f, params.pulseWidth)));
      wtPos_.next(std::max(0.0f, std::min(1.0f, params.wtPos)));
      shape_.next(std::max(0.0f, std::min(1.0f, params.shape)));
      const float tb = timbre_.next(timbreTarget);
      alt_.next(std::max(0.0f, std::min(1.0f, params.algorithm)));
      const float drive = 1.0f + 4.0f * tb * tb;
      voice_.fmLaw = params.mode == MODE_SYNTH ? fmLawFromKnob(params.algorithm) : FM_LEGACY;  // v1.3: Synth: Algorithm = FM type
      voice_.alt = params.mode == MODE_SYNTH ? alt_.value : -1.0f;  // v1.4: the other waves' Algorithm job
      const float osc = voice_.next(shape, inc, shape_.value, pw_.value, wtPos_.value, wt);
      // (A square is flat: folding it only changes its level, down to silence at Timbre ~50%. So it skips the fold.)
      // v1.4: Timbre 0% = the wave as it is (the fold used to bend even a sine); the fold fades in over the first 25%.
      const float folded = std::sin(1.5707963f * osc * (shape == CARRIER_SQUARE ? 1.0f : drive));
      const float fmix = shape == CARRIER_SQUARE ? 1.0f : std::min(1.0f, tb * 4.0f);
      const float y = (osc + (folded - osc) * fmix) * 0.5f * gain_;
      outL[i] = y; outR[i] = y;
    }
  }
}

void WarpsModule::process(float* l, float* r, int n, const ProcessContext& ctx) {
  wavetableBusy.store(true, std::memory_order_seq_cst);
  struct Done { std::atomic<bool>& b; ~Done() { b.store(false, std::memory_order_release); } } done { wavetableBusy };
  // Square / Wavetable: our own oscillator is the cross-mod carrier (fed in like a sidechain).
  const bool ownCarrier = WarpsModule::ownCarrier(params.carrier);
  const bool external = (params.carrier == CARRIER_SIDECHAIN && ctx.sideL != nullptr) || ownCarrier;
  float note = params.pitch;
  if (params.followMidi && ctx.midiActive) note = ctx.note + (params.pitch - 48.0f);
  note = std::max(0.0f, std::min(120.0f, note));

  // Synth voice (runs in every mode so switching never clicks; it is cheap).
  const float root = note;
  float* sL = impl_->sL.data();
  float* sR = impl_->sR.data();
  const bool midi = params.followMidi && ctx.midiActive;
  renderSynth(l, r, sL, sR, n, root, midi && (ctx.gate || ctx.noteOn), midi && ctx.noteOn);
  for (int i = 0; i < n; ++i) synthDelay_.process(sL[i], sR[i]);
  // In the synth modes the stepped scale note also tunes the cross-mod oscillator.
  if (params.mode != MODE_CROSSMOD && params.noteMode != ScaleWalker::FIXED && heldNote_ >= 0.0f)
    note = std::max(0.0f, std::min(120.0f, heldNote_));

  warps::Parameters p{};
  p.channel_drive[0] = params.carrierDrive * params.carrierDrive * 1.6f;
  p.channel_drive[1] = params.inputDrive * params.inputDrive * 1.6f;
  // Full clockwise (exactly 1.0) mutes the vocoder in the original code.
  p.modulation_algorithm = 0.97f * std::max(0.0f, std::min(1.0f, params.algorithm));
  p.modulation_parameter = std::max(0.0f, std::min(1.0f, params.timbre));
  p.frequency_shift_pot = 0.0f; p.frequency_shift_cv = 0.0f; p.phase_shift = 0.0f;
  // carrier_shape: 0 = external, 1..3 = internal sine / triangle / saw
  p.carrier_shape = external ? 0 : (std::max(0, std::min(2, params.carrier)) + 1);
  p.note = note;

  float* io[2] = { l, r };
  const float* side[2] = { ctx.sideL, ctx.sideR ? ctx.sideR : ctx.sideL };
  if (ownCarrier) {
    float* car = impl_->car.data();
    const double inc = 440.0 * std::pow(2.0, (double(note) - 69.0) / 12.0) / sr_;
    const Wavetable* wt = wavetable.load();
    for (int i = 0; i < n; ++i) car[i] = 0.8f * xVoice_.next(params.carrier, inc, shape_.value, pw_.value, wtPos_.value, wt);
    side[0] = side[1] = car;
  }
  for (int c = 0; c < 2; ++c) {
    Impl& I = *impl_;
    I.eng[c].target = p;
    I.eng[c].targetNote = note;
    I.eng[c].external = external;
    float* A = I.a[c].data();
    float* B = I.b[c].data();
    for (int i = 0; i < n; ++i) {
      A[i] = io[c][i];
      B[i] = external ? side[c][i] : 0.0f;
    }
    I.ad[c].process(I.eng[c], A, B, n);
    for (int i = 0; i < n; ++i) io[c][i] = A[i];
  }

  livePw.store(pw_.value, std::memory_order_relaxed);
  liveWtPos.store(wtPos_.value, std::memory_order_relaxed);
  liveShape.store(shape_.value, std::memory_order_relaxed);

  // Blend cross-mod and synth voice (smoothed, so mode changes don't click).
  const float tx = params.mode == MODE_SYNTH ? 0.0f : (params.mode == MODE_BOTH ? 0.75f : 1.0f);
  const float ts = params.mode == MODE_CROSSMOD ? 0.0f : (params.mode == MODE_BOTH ? 0.75f : 1.0f);
  for (int i = 0; i < n; ++i) {
    const float gx = wX_.next(tx), gs = wS_.next(ts);
    l[i] = l[i] * gx + sL[i] * gs;
    r[i] = r[i] * gx + sR[i] * gs;
  }
}

}  // namespace mmfx
