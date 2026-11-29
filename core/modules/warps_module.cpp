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
}

void WarpsModule::reset() {
  for (int c = 0; c < 2; ++c) { impl_->eng[c].init(); impl_->ad[c].reset(); }
}

void WarpsModule::process(float* l, float* r, int n, const ProcessContext& ctx) {
  const bool external = params.carrier == CARRIER_SIDECHAIN && ctx.sideL != nullptr;
  float note = params.pitch;
  if (params.followMidi && ctx.midiActive) note = ctx.note + (params.pitch - 48.0f);
  note = std::max(0.0f, std::min(120.0f, note));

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
}

}  // namespace mmfx
