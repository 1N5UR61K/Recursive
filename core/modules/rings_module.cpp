#include "mi_modules.h"
#include <vector>
#include "rings/dsp/part.h"
#include "rings/dsp/strummer.h"

namespace mmfx {

namespace {
constexpr double kRingsRate = 48000.0;
constexpr int kRingsBlock = 24;   // rings::kMaxBlockSize
constexpr int kNumChords = 11;

struct RingsEngine : BlockEngine {
  rings::Part part;
  rings::Strummer strummer;
  std::vector<uint16_t> reverb;
  RingsModule::Params p;
  bool pendingStrum = false;
  bool audioTriggered = false;  // our hit detector strums, not the engine's own
  bool midiNote = false;    // pitch comes from MIDI
  float midiPitch = 48.0f;
  int model = -1, poly = -1;

  void init() {
    reverb.assign(65536, 0);
    part.Init(reverb.data());
    strummer.Init(0.01f, float(kRingsRate / kRingsBlock));
    model = poly = -1;
  }

  void processBlock(float* l, float* r, int n) override {
    if (p.model != model) { model = p.model; part.set_model(rings::ResonatorModel(model)); }
    if (p.polyphony != poly) { poly = p.polyphony; part.set_polyphony(poly); }

    rings::Patch patch;
    patch.structure = std::max(0.0f, std::min(0.9995f, p.structure));
    patch.brightness = std::max(0.0f, std::min(1.0f, p.brightness));
    patch.damping = std::max(0.0f, std::min(0.9995f, p.damping));
    patch.position = std::max(0.0f, std::min(0.9995f, p.position));

    rings::PerformanceState ps;
    ps.internal_exciter = p.exciter == RingsModule::EXCITER_INTERNAL;
    ps.fm = 0.0f;
    ps.chord = std::max(0, std::min(kNumChords - 1, int(patch.structure * (kNumChords - 1) + 0.5f)));
    if (midiNote) {
      ps.internal_note = false;
      ps.tonic = 0.0f;
      ps.note = midiPitch;
    } else {
      ps.internal_note = true;
      ps.tonic = p.pitch;
      ps.note = 0.0f;
    }
    if (pendingStrum) {
      ps.internal_strum = false;
      ps.strum = true;
      pendingStrum = false;
    } else {
      // Audio onsets (or note changes) trigger the resonator by themselves.
      // With the internal exciter only MIDI notes strike the resonator.
      // When "Played by" includes Audio, only our detector strikes.
      ps.internal_strum = !ps.internal_exciter && !audioTriggered;
      ps.strum = false;
    }

    float in[kRingsBlock], out[kRingsBlock], aux[kRingsBlock];
    const float g = dbToGain(-24.0f + 36.0f * p.inputGain);
    for (int i = 0; i < n; ++i) in[i] = 0.5f * (l[i] + r[i]) * g;
    strummer.Process(ps.internal_exciter ? nullptr : in, size_t(n), &ps);
    part.Process(ps, patch, in, out, aux, size_t(n));
    for (int i = 0; i < n; ++i) { l[i] = out[i]; r[i] = aux[i]; }
  }
};
}  // namespace

struct RingsModule::Impl {
  RingsEngine eng;
  RateAdapter ad;
};

RingsModule::RingsModule() : impl_(new Impl) {}
RingsModule::~RingsModule() = default;

void RingsModule::prepare(double sr, int maxBlock) {
  impl_->eng.init();
  impl_->ad.prepare(sr, kRingsRate, kRingsBlock, maxBlock);
  latency_ = measureAdapterLatency(sr, kRingsRate, kRingsBlock);
  detector.prepare(sr);
  walker_.reset();
  heldNote_ = -1.0f;
}

void RingsModule::reset() {
  impl_->eng.init(); impl_->ad.reset();
  detector.reset(); walker_.reset(); heldNote_ = -1.0f;
}

void RingsModule::process(float* l, float* r, int n, const ProcessContext& ctx) {
  RingsEngine& E = impl_->eng;
  E.p = params;
  E.p.polyphony = params.polyphony >= 4 ? 4 : (params.polyphony >= 2 ? 2 : 1);
  E.p.model = std::max(0, std::min(int(MODEL_COUNT) - 1, params.model));

  const bool midiStrikes = params.trigger != TRIG_AUDIO;
  const bool audioStrikes = params.trigger != TRIG_MIDI;
  const bool useMidiPitch = params.followMidi && ctx.midiActive;
  const float root = useMidiPitch ? ctx.note + (params.pitch - 48.0f) : params.pitch;

  const bool walking = params.noteMode != ScaleWalker::FIXED;
  // Every strike steps the note pattern: MIDI notes (from the played note) and audio hits.
  if (params.followMidi && ctx.noteOn && midiStrikes) {
    E.pendingStrum = true;
    heldNote_ = walking ? walker_.next(params.noteMode, params.scale, root, params.octaves, params.variation) : -1.0f;
  }
  E.audioTriggered = audioStrikes;

  if (!audioStrikes && !walking) {  // original behaviour
    E.midiNote = useMidiPitch;
    E.midiPitch = root;
    impl_->ad.process(E, l, r, n);
    return;
  }

  // Audio hits: scan in short chunks so hits land within ~1 ms. When only MIDI strikes,
  // hits still move the note (like Morphic's synth), so the notes follow your beat.
  constexpr int kChunk = 32;
  for (int off = 0; off < n; off += kChunk) {
    const int len = std::min(kChunk, n - off);
    float vel = 0.0f;
    if (detector.process(l + off, r + off, len, params.trigThresholdDb, params.trigSensitivity,
                         params.trigHoldMs, vel) >= 0) {
      if (walking) heldNote_ = walker_.next(params.noteMode, params.scale, root, params.octaves, params.variation);
      if (audioStrikes) E.pendingStrum = true;
    }
    if (params.noteMode != ScaleWalker::FIXED && heldNote_ >= 0.0f) {
      E.midiNote = true;
      E.midiPitch = heldNote_;
    } else {
      E.midiNote = useMidiPitch;
      E.midiPitch = root;
    }
    impl_->ad.process(E, l + off, r + off, len);
  }
}

}  // namespace mmfx
