#include "mi_modules.h"
#include <vector>
#include "beads/dsp/processor.h"
#include "stmlib/utils/gate_flags.h"

namespace mmfx {

namespace {
constexpr int kMaxEngineBlock = 12;

struct QualityConfig {
  beads::Processor::Media media;
  double rate;  // the codec rate the hardware runs at for this media
};
const QualityConfig kQuality[4] = {
  { beads::Processor::MEDIA_DIGITAL, 48000.0 },
  { beads::Processor::MEDIA_VINTAGE_DIGITAL, 32000.0 },
  { beads::Processor::MEDIA_CLEAN_TAPE, 48000.0 },
  { beads::Processor::MEDIA_DIRTY_TAPE, 24000.0 },
};

struct BeadsEngine : BlockEngine {
  beads::Processor proc;
  std::vector<uint8_t> block1, block2;
  std::vector<uint16_t> reverb;
  uint8_t* buffers[3];
  BeadsModule::Params p;
  bool gate = false, prevGate = false, useGate = false;
  bool tape = false;

  void init() {
    block1.assign(512 * 1024, 0);
    block2.assign(256 * 1024, 0);
    reverb.assign(32768, 0);
    buffers[0] = block1.data();
    buffers[1] = block1.data() + 256 * 1024;
    buffers[2] = block2.data();
    proc.Init(buffers, reverb.data());
  }

  static void setRand(beads::RandomizedParameter& rp, float base, float amount) {
    rp.base = base; rp.attenuverter = amount; rp.cv = 0.0f; rp.has_cv = false;
  }

  void processBlock(float* l, float* r, int n) override {
    beads::FloatFrame in[kMaxEngineBlock], out[kMaxEngineBlock];
    bool freeze[kMaxEngineBlock];
    stmlib::GateFlags seed[kMaxEngineBlock];
    for (int i = 0; i < n; ++i) {
      float a = l[i], b = r[i];
      if (tape) {  // tape media saturate gently at the input, like the hardware
        a = a / std::sqrt(1.0f + a * a);
        b = b / std::sqrt(1.0f + b * b);
      }
      in[i].l = a; in[i].r = b;
      freeze[i] = p.freeze;
      stmlib::GateFlags f = gate ? stmlib::GATE_FLAG_HIGH : stmlib::GATE_FLAG_LOW;
      if (i == 0) {
        if (gate && !prevGate) f |= stmlib::GATE_FLAG_RISING;
        if (!gate && prevGate) f |= stmlib::GATE_FLAG_FALLING;
      }
      seed[i] = f;
    }
    prevGate = gate;

    beads::Parameters bp;
    setRand(bp.time, p.time, p.timeRand);
    setRand(bp.size, p.size, p.sizeRand);
    setRand(bp.shape, p.shape, p.shapeRand);
    setRand(bp.pitch, p.pitch, p.pitchRand);
    bp.monophonic_mode = false;

    beads::ModulatedParameter d;
    d.base = std::max(0.0f, std::min(1.0f, p.density));
    d.cv = 0.0f;

    beads::Processor::MixParameters m;
    m.feedback = std::max(0.0f, std::min(1.0f, p.feedback));
    m.dry_wet = 1.0f;  // dry/wet is handled by the chain slot
    m.reverb_amount = std::max(0.0f, std::min(1.0f, p.reverb));
    m.output_gate = false;

    beads::SeedButtonState s = p.seedLock ? beads::SEED_BUTTON_STATE_LOCKED
        : (p.seedHeld ? beads::SEED_BUTTON_STATE_ON : beads::SEED_BUTTON_STATE_OFF);

    proc.Process(s, useGate ? seed : nullptr, freeze, d, bp, m, in, out, size_t(n));
    for (int i = 0; i < n; ++i) {
      l[i] = std::max(-1.0f, std::min(1.0f, out[i].l));
      r[i] = std::max(-1.0f, std::min(1.0f, out[i].r));
    }
  }
};
}  // namespace

struct BeadsModule::Impl {
  BeadsEngine eng;
  RateAdapter ad[4];
  StereoDelay pad[4];
  int lat[4] = {};
  int active = -1;
  bool activeMono = false;
  int pendingQ = 0; bool pendingMono = false;
  float fade = 1.0f;
  double sr = 48000;
};

BeadsModule::BeadsModule() : impl_(new Impl) {}
BeadsModule::~BeadsModule() = default;

void BeadsModule::prepare(double sr, int maxBlock) {
  Impl& I = *impl_;
  I.sr = sr;
  I.eng.init();
  int maxLat = 0;
  for (int q = 0; q < 4; ++q) {
    int block = int(kQuality[q].rate / 4000.0);
    I.ad[q].prepare(sr, kQuality[q].rate, block, maxBlock);
    I.lat[q] = measureAdapterLatency(sr, kQuality[q].rate, block);
    maxLat = std::max(maxLat, I.lat[q]);
  }
  for (int q = 0; q < 4; ++q) {
    I.pad[q].prepare(maxLat + 8);
    I.pad[q].setDelay(maxLat - I.lat[q]);
  }
  latency_ = maxLat;
  I.active = -1;
  I.fade = 1.0f;
}

void BeadsModule::reset() {
  Impl& I = *impl_;
  for (int q = 0; q < 4; ++q) { I.ad[q].reset(); I.pad[q].reset(); }
  I.active = -1;
}

void BeadsModule::process(float* l, float* r, int n, const ProcessContext& ctx) {
  Impl& I = *impl_;
  BeadsEngine& E = I.eng;
  const int q = std::max(0, std::min(3, params.quality));
  if (I.active < 0) {
    I.active = q; I.activeMono = params.mono;
    E.proc.Configure(kQuality[q].media, params.mono);
    E.tape = q >= Q_24K_CLEAN_TAPE;
  }
  E.p = params;
  // Only connect the "gate input" once MIDI has actually arrived: on the
  // hardware a patched gate + locked seed turns Density into a clock divider.
  E.useGate = params.midiSeed && ctx.midiActive;
  E.gate = params.midiSeed && ctx.gate;

  const float step = float(1.0 / (0.005 * I.sr));
  const bool changePending = (q != I.active) || (params.mono != I.activeMono);
  int i = 0;
  while (i < n) {
    // Process in small chunks so a pending quality change can land mid-block.
    int chunk = std::min(32, n - i);
    I.ad[I.active].process(E, l + i, r + i, chunk);
    for (int j = 0; j < chunk; ++j) {
      I.pad[I.active].process(l[i + j], r[i + j]);
      if (changePending) I.fade = std::max(0.0f, I.fade - step);
      else I.fade = std::min(1.0f, I.fade + step);
      l[i + j] *= I.fade; r[i + j] *= I.fade;
    }
    i += chunk;
    if (changePending && I.fade <= 0.0f && (q != I.active || params.mono != I.activeMono)) {
      // Switching media clears the recording buffer, as on the hardware.
      I.active = q; I.activeMono = params.mono;
      E.proc.Configure(kQuality[q].media, params.mono);
      E.tape = q >= Q_24K_CLEAN_TAPE;
      I.ad[q].reset(); I.pad[q].reset();
      break;  // remaining samples of this block stay silent (faded)
    }
  }
  for (; i < n; ++i) { l[i] = 0.0f; r[i] = 0.0f; }
}

}  // namespace mmfx
