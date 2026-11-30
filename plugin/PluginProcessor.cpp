#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <juce_audio_formats/juce_audio_formats.h>

using APF = juce::AudioParameterFloat;
using APB = juce::AudioParameterBool;
using APC = juce::AudioParameterChoice;
using Range = juce::NormalisableRange<float>;
using mmfx::Chain;

namespace {
juce::String noteName(float v) {
  return juce::MidiMessage::getMidiNoteName(juce::roundToInt(v), true, true, 3);
}
juce::String percent(float v) { return juce::String(juce::roundToInt(v * 100.0f)) + "%"; }
juce::String db(float v) { return juce::String(v, 1) + " dB"; }
// Must match mmfx::ScaleWalker::Scale.
juce::StringArray scaleNames() {
  return { "Major", "Minor", "Pentatonic Major", "Pentatonic Minor", "Dorian", "Phrygian",
           "Harmonic Minor", "Chromatic", "Root + Fifth" };
}
}  // namespace

juce::AudioProcessorValueTreeState::ParameterLayout params::createLayout() {
  std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
  auto attr = [](std::function<juce::String(float)> f) {
    return juce::AudioParameterFloatAttributes().withStringFromValueFunction(
        [f](float v, int) { return f(v); });
  };
  auto pct = [&](const char* id, const char* name, float def, float lo = 0.0f, float hi = 1.0f) {
    p.push_back(std::make_unique<APF>(juce::ParameterID { id, 1 }, name, Range(lo, hi, 0.0001f), def,
                                      attr([](float v) { return percent(v); })));
  };
  auto dbp = [&](const char* id, const char* name, float lo, float hi, float def) {
    p.push_back(std::make_unique<APF>(juce::ParameterID { id, 1 }, name, Range(lo, hi, 0.01f), def,
                                      attr([](float v) { return db(v); })));
  };
  auto note = [&](const char* id, const char* name, float lo, float hi, float def) {
    p.push_back(std::make_unique<APF>(juce::ParameterID { id, 1 }, name, Range(lo, hi, 0.01f), def,
                                      attr([](float v) { return noteName(v); })));
  };
  auto choice = [&](const char* id, const char* name, juce::StringArray items, int def) {
    p.push_back(std::make_unique<APC>(juce::ParameterID { id, 1 }, name, items, def));
  };
  auto toggle = [&](const char* id, const char* name, bool def) {
    p.push_back(std::make_unique<APB>(juce::ParameterID { id, 1 }, name, def));
  };
  auto msKnob = [&](const char* id, const char* name, float lo, float hi, float centre, float def) {
    Range r(lo, hi, 0.1f);
    r.setSkewForCentre(centre);
    p.push_back(std::make_unique<APF>(juce::ParameterID { id, 1 }, name, r, def,
        attr([](float v) { return juce::String(juce::roundToInt(v)) + " ms"; })));
  };
  auto holdMs = [&](const char* id, const char* name) { msKnob(id, name, 10.0f, 1000.0f, 120.0f, 60.0f); };

  // Global
  dbp("in_gain", "Input Gain", -24.0f, 24.0f, 0.0f);
  dbp("out_gain", "Output Gain", -24.0f, 24.0f, 0.0f);
  choice("in_src", "Input Source", { "Live Input", "Sample", "Live + Sample", "Sample as Sidechain" }, 0);

  // Slots: on/off + mix
  const bool defOn[] = { true, true, false, false, true };
  const float defMix[] = { 1.0f, 1.0f, 0.5f, 0.5f, 0.4f };
  for (int m = 0; m < Chain::kSlots; ++m) {
    juce::String pre = params::slotPrefix(m);
    juce::String nm = Chain::moduleName(m);
    p.push_back(std::make_unique<APB>(juce::ParameterID { pre + "_on", 1 }, nm + " On", defOn[m]));
    p.push_back(std::make_unique<APF>(juce::ParameterID { pre + "_mix", 1 }, nm + " Mix",
                                      Range(0.0f, 1.0f, 0.0001f), defMix[m],
                                      attr([](float v) { return percent(v); })));
  }

  // Magma (drive)
  choice("drv_algo", "Magma Type", { "Tube", "Tape", "Hard Clip", "Wavefold", "Bitcrush", "Decimate" }, 0);
  dbp("drv_drive", "Magma Drive", 0.0f, 36.0f, 9.0f);
  pct("drv_char", "Magma Character", 0.3f);
  pct("drv_tone", "Magma Tone", 1.0f);
  dbp("drv_out", "Magma Output", -24.0f, 12.0f, 0.0f);

  // Erosion (filter)
  choice("flt_model", "Erosion Model", { "MS-20", "Polivoks", "Ladder", "Diode", "Comb" }, 0);
  choice("flt_mode", "Erosion Mode", { "Low-pass", "Band-pass", "High-pass", "Notch" }, 0);
  {
    Range r(20.0f, 20000.0f, 0.01f);
    r.setSkewForCentre(632.0f);
    p.push_back(std::make_unique<APF>(juce::ParameterID { "flt_cutoff", 1 }, "Erosion Cutoff", r, 8000.0f,
        attr([](float v) { return v < 1000.0f ? juce::String(juce::roundToInt(v)) + " Hz"
                                              : juce::String(v / 1000.0f, 2) + " kHz"; })));
  }
  pct("flt_res", "Erosion Resonance", 0.2f);
  pct("flt_drive", "Erosion Drive", 0.2f);
  pct("flt_env", "Erosion Env Amount", 0.0f, -1.0f, 1.0f);
  dbp("flt_thresh", "Erosion Env Threshold", -60.0f, 0.0f, -40.0f);
  {
    Range r(5.0f, 1000.0f, 0.1f);
    r.setSkewForCentre(120.0f);
    p.push_back(std::make_unique<APF>(juce::ParameterID { "flt_release", 1 }, "Erosion Env Release", r, 120.0f,
        attr([](float v) { return juce::String(juce::roundToInt(v)) + " ms"; })));
  }

  // Metamorph (cross-modulation, Warps DSP)
  choice("wrp_carrier", "Metamorph Carrier", { "Sine", "Triangle", "Saw", "Sidechain" }, 0);
  pct("wrp_algo", "Metamorph Algorithm", 0.3f);
  pct("wrp_timbre", "Metamorph Timbre", 0.5f);
  note("wrp_pitch", "Metamorph Pitch", 24.0f, 96.0f, 48.0f);
  pct("wrp_level", "Metamorph Input Level", 0.6f);
  pct("wrp_sclevel", "Metamorph Sidechain Level", 0.6f);
  toggle("wrp_midi", "Metamorph MIDI Pitch", true);
  choice("wrp_mode", "Metamorph Mode", { "Cross-mod", "Synth", "Cross-mod + Synth" }, 0);
  msKnob("wrp_atk", "Metamorph Synth Attack", 0.5f, 500.0f, 20.0f, 5.0f);
  msKnob("wrp_rel", "Metamorph Synth Release", 5.0f, 2000.0f, 200.0f, 150.0f);
  choice("wrp_notes", "Metamorph Notes", { "Fixed", "Scale Up", "Scale Random" }, 0);
  choice("wrp_scale", "Metamorph Scale", scaleNames(), 3);
  p.push_back(std::make_unique<APF>(juce::ParameterID { "wrp_range", 1 }, "Metamorph Note Range",
      Range(1.0f, 3.0f, 1.0f), 1.0f, attr([](float v) { return juce::String(juce::roundToInt(v)) + " oct"; })));
  dbp("wrp_tthr", "Metamorph Threshold", -60.0f, 0.0f, -30.0f);
  pct("wrp_tsens", "Metamorph Trigger Sensitivity", 0.5f);
  holdMs("wrp_thold", "Metamorph Trigger Hold");

  // Crystal (resonator, Rings DSP)
  choice("rng_model", "Crystal Model", { "Modal", "Sympathetic Strings", "String", "FM Voice",
                                       "Sympathetic Quantized", "String + Reverb" }, 0);
  choice("rng_poly", "Crystal Polyphony", { "1", "2", "4" }, 0);
  choice("rng_exciter", "Crystal Exciter", { "Audio Input", "Internal (MIDI)" }, 0);
  pct("rng_struct", "Crystal Structure", 0.4f);
  pct("rng_bright", "Crystal Brightness", 0.5f);
  pct("rng_damp", "Crystal Damping", 0.6f);
  pct("rng_pos", "Crystal Position", 0.3f);
  note("rng_pitch", "Crystal Pitch", 24.0f, 84.0f, 48.0f);
  pct("rng_in", "Crystal Input Gain", 0.5f);
  toggle("rng_midi", "Crystal MIDI Pitch", true);
  choice("rng_trig", "Crystal Played By", { "MIDI", "Audio", "MIDI + Audio" }, 0);
  choice("rng_notes", "Crystal Notes", { "Fixed", "Scale Up", "Scale Random" }, 0);
  choice("rng_scale", "Crystal Scale", scaleNames(), 3);
  p.push_back(std::make_unique<APF>(juce::ParameterID { "rng_range", 1 }, "Crystal Note Range",
      Range(1.0f, 3.0f, 1.0f), 1.0f, attr([](float v) { return juce::String(juce::roundToInt(v)) + " oct"; })));
  dbp("rng_tthr", "Crystal Trigger Threshold", -60.0f, 0.0f, -30.0f);
  pct("rng_tsens", "Crystal Trigger Sensitivity", 0.5f);
  holdMs("rng_thold", "Crystal Trigger Hold");

  // Sediment (glitch slicer)
  auto num = [&](const char* id, const char* name, float lo, float hi, float def, float step, const char* suffix) {
    juce::String suf(suffix);
    p.push_back(std::make_unique<APF>(juce::ParameterID { id, 1 }, name, Range(lo, hi, step), def,
        attr([suf, step](float v) { return (step >= 1.0f ? juce::String(juce::roundToInt(v)) : juce::String(v, 1)) + suf; })));
  };
  choice("sed_style", "Sediment Style", { "Stutter", "Warp", "Pusher" }, 0);
  choice("sed_subdiv", "Sediment Subdivision", { "6", "8", "12", "16", "24", "32" }, 3);
  num("sed_phrase", "Sediment Max Phrase", 1.0f, 8.0f, 4.0f, 1.0f, " bars");
  num("sed_repeats", "Sediment Repeats", 1.0f, 5.0f, 2.0f, 1.0f, "x");
  pct("sed_stutter", "Sediment Stutter", 0.8f);
  pct("sed_area", "Sediment Stutter Area", 0.5f);
  pct("sed_straight", "Sediment Straight", 0.3f);
  p.push_back(std::make_unique<APF>(juce::ParameterID { "sed_speed", 1 }, "Sediment Roll Speed",
      Range(0.5f, 0.99f, 0.001f), 0.9f, attr([](float v) { return juce::String(juce::roundToInt((v - 0.5f) / 0.49f * 100.0f)) + "%"; })));
  pct("sed_activity", "Sediment Activity", 0.5f);
  pct("sed_gate", "Sediment Gate", 1.0f);
  num("sed_fade", "Sediment Fade", 0.0f, 20.0f, 2.0f, 0.1f, " ms");
  pct("sed_ampvar", "Sediment Volume Random", 0.0f);
  pct("sed_pan", "Sediment Pan Spread", 0.2f);
  p.push_back(std::make_unique<APF>(juce::ParameterID { "sed_pitch", 1 }, "Sediment Pitch",
      Range(-24.0f, 24.0f, 0.01f), 0.0f,
      attr([](float v) { return (v > 0 ? "+" : "") + juce::String(v, 1) + " st"; })));
  pct("sed_crush", "Sediment Crush", 0.0f);
  pct("sed_comb", "Sediment Comb", 0.0f);
  num("sed_bpm", "Sediment Free BPM", 40.0f, 240.0f, 120.0f, 0.1f, " bpm");
  choice("sed_sync", "Sediment Tempo", { "DAW", "Free" }, 0);

  return { p.begin(), p.end() };
}

// -----------------------------------------------------------------------------

GrimoireProcessor::GrimoireProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts(*this, nullptr, "STATE", params::createLayout()) {
  auto def = Chain::defaultOrder();
  for (int i = 0; i < Chain::kSlots; ++i) order_[i].store(def[i]);
  apvts.state.setProperty("order", "0,1,2,3,4", nullptr);
}

bool GrimoireProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
  const auto out = layouts.getMainOutputChannelSet();
  const auto in = layouts.getMainInputChannelSet();
  if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono()) return false;
  if (in != out) return false;
  if (layouts.inputBuses.size() > 1) {
    const auto sc = layouts.getChannelSet(true, 1);
    if (!sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
      return false;
  }
  return true;
}

void GrimoireProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
  maxBlock_ = std::max(64, std::min(samplesPerBlock, 2048));
  pullParameters();
  chain.prepare(sampleRate, maxBlock_);
  scL.assign(maxBlock_, 0.0f);
  scR.assign(maxBlock_, 0.0f);
  smpL.assign(maxBlock_, 0.0f);
  smpR.assign(maxBlock_, 0.0f);
  sc2R.assign(maxBlock_, 0.0f);
  hostRate_ = sampleRate > 0 ? sampleRate : 44100.0;
  latencySamples = chain.latency();
  setLatencySamples(chain.latency());
  notesHeld_ = 0;
  held_.fill(false);
}

static float getF(juce::AudioProcessorValueTreeState& s, const char* id) {
  return s.getRawParameterValue(id)->load();
}
static int getI(juce::AudioProcessorValueTreeState& s, const char* id) {
  return juce::roundToInt(s.getRawParameterValue(id)->load());
}
static bool getB(juce::AudioProcessorValueTreeState& s, const char* id) {
  return s.getRawParameterValue(id)->load() > 0.5f;
}

void GrimoireProcessor::pullParameters() {
  auto& s = apvts;
  chain.inputGainDb = getF(s, "in_gain");
  chain.outputGainDb = getF(s, "out_gain");
  source_ = getI(s, "in_src");
  for (int m = 0; m < Chain::kSlots; ++m) {
    juce::String pre = params::slotPrefix(m);
    chain.slot[m].enabled = s.getRawParameterValue(pre + "_on")->load() > 0.5f;
    chain.slot[m].mix = s.getRawParameterValue(pre + "_mix")->load();
  }
  auto& d = chain.drive.params;
  d.algo = getI(s, "drv_algo");
  d.driveDb = getF(s, "drv_drive");
  d.character = getF(s, "drv_char");
  d.tone = getF(s, "drv_tone");
  d.outputDb = getF(s, "drv_out");

  auto& f = chain.filter.params;
  f.model = getI(s, "flt_model");
  f.mode = getI(s, "flt_mode");
  f.cutoffHz = getF(s, "flt_cutoff");
  f.resonance = getF(s, "flt_res");
  f.drive = getF(s, "flt_drive");
  f.envAmount = getF(s, "flt_env");
  f.envThresholdDb = getF(s, "flt_thresh");
  f.envReleaseMs = getF(s, "flt_release");

  auto& w = chain.warps.params;
  w.carrier = getI(s, "wrp_carrier");
  w.algorithm = getF(s, "wrp_algo");
  w.timbre = getF(s, "wrp_timbre");
  w.pitch = getF(s, "wrp_pitch");
  w.inputDrive = getF(s, "wrp_level");
  w.carrierDrive = getF(s, "wrp_sclevel");
  w.followMidi = getB(s, "wrp_midi");
  w.mode = getI(s, "wrp_mode");
  w.attackMs = getF(s, "wrp_atk");
  w.releaseMs = getF(s, "wrp_rel");
  w.noteMode = getI(s, "wrp_notes");
  w.scale = getI(s, "wrp_scale");
  w.octaves = getI(s, "wrp_range");
  w.trigThresholdDb = getF(s, "wrp_tthr");
  w.trigSensitivity = getF(s, "wrp_tsens");
  w.trigHoldMs = getF(s, "wrp_thold");

  auto& r = chain.rings.params;
  r.model = getI(s, "rng_model");
  const int polys[] = { 1, 2, 4 };
  r.polyphony = polys[juce::jlimit(0, 2, getI(s, "rng_poly"))];
  r.exciter = getI(s, "rng_exciter");
  r.structure = getF(s, "rng_struct");
  r.brightness = getF(s, "rng_bright");
  r.damping = getF(s, "rng_damp");
  r.position = getF(s, "rng_pos");
  r.pitch = getF(s, "rng_pitch");
  r.inputGain = getF(s, "rng_in");
  r.followMidi = getB(s, "rng_midi");
  r.trigger = getI(s, "rng_trig");
  r.noteMode = getI(s, "rng_notes");
  r.scale = getI(s, "rng_scale");
  r.octaves = getI(s, "rng_range");
  r.trigThresholdDb = getF(s, "rng_tthr");
  r.trigSensitivity = getF(s, "rng_tsens");
  r.trigHoldMs = getF(s, "rng_thold");

  auto& g = chain.glitch.params;
  g.style = getI(s, "sed_style");
  const int subs[] = { 6, 8, 12, 16, 24, 32 };
  g.subdivision = subs[juce::jlimit(0, 5, getI(s, "sed_subdiv"))];
  g.maxPhraseBars = getI(s, "sed_phrase");
  g.maxRepeats = getI(s, "sed_repeats");
  g.stutterChance = getF(s, "sed_stutter");
  g.stutterArea = getF(s, "sed_area");
  g.straight = getF(s, "sed_straight");
  g.rollSpeed = getF(s, "sed_speed");
  g.activity = getF(s, "sed_activity");
  g.gate = std::max(0.05f, getF(s, "sed_gate"));
  g.fadeMs = getF(s, "sed_fade");
  g.ampVar = getF(s, "sed_ampvar");
  g.panSpread = getF(s, "sed_pan");
  g.pitch = getF(s, "sed_pitch");
  g.crush = getF(s, "sed_crush");
  g.comb = getF(s, "sed_comb");
  freeBpm_ = getF(s, "sed_bpm");
  forceFree_ = getI(s, "sed_sync") == 1;

  chain.setOrder(getOrder());
}

void GrimoireProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
  juce::ScopedNoDenormals noDenormals;
  pullParameters();

  // MIDI -> context (block resolution is plenty for these modules).
  mmfx::ProcessContext ctx;
  for (const auto meta : midi) {
    const auto m = meta.getMessage();
    if (m.isNoteOn()) {
      int n = m.getNoteNumber();
      if (!held_[n]) { held_[n] = true; ++notesHeld_; }
      lastNote_ = float(n);
      midiSeen_ = true;
      ctx.noteOn = true;
    } else if (m.isNoteOff()) {
      int n = m.getNoteNumber();
      if (held_[n]) { held_[n] = false; --notesHeld_; }
    } else if (m.isAllNotesOff() || m.isAllSoundOff()) {
      held_.fill(false); notesHeld_ = 0;
    }
  }
  ctx.gate = notesHeld_ > 0;
  ctx.note = lastNote_;
  ctx.midiActive = midiSeen_;

  // Transport: in "DAW" mode follow the host if it tells us anything, otherwise
  // (or in "Free" mode) run free at the Free BPM knob.
  ctx.bpm = freeBpm_;
  ctx.playing = false;
  bool hostTempo = false;
  bool sampleRun = true;  // no transport (e.g. standalone): the sample loops freely
  if (auto* ph = getPlayHead()) {
    if (auto pos = ph->getPosition()) {
      sampleRun = pos->getIsPlaying();  // in a DAW: play with the transport
      if (auto bpm = pos->getBpm()) {
        hostBpm.store(float(*bpm));
        hostTempo = true;
        if (!forceFree_) ctx.bpm = *bpm;
      }
      if (auto ts = pos->getTimeSignature())
        if (ts->numerator > 0 && ts->denominator > 0) ctx.barQuarters = 4.0 * ts->numerator / ts->denominator;
      if (!forceFree_) {
        if (auto ppq = pos->getPpqPosition()) ctx.ppq = *ppq;
        ctx.playing = pos->getIsPlaying() && pos->getPpqPosition().hasValue();
      }
    }
  }
  hostHasTempo.store(hostTempo);
  activeBpm.store(float(ctx.bpm));

  auto mainIn = getBusBuffer(buffer, true, 0);
  auto mainOut = getBusBuffer(buffer, false, 0);
  const int numCh = mainOut.getNumChannels();
  const int n = buffer.getNumSamples();
  float* l = mainOut.getWritePointer(0);
  float* r = numCh > 1 ? mainOut.getWritePointer(1) : nullptr;
  juce::ignoreUnused(mainIn);

  // Optional sidechain (only used by Metamorph when its carrier is "Sidechain").
  const float* sideL = nullptr;
  const float* sideR = nullptr;
  if (getBusCount(true) > 1) {
    auto* bus = getBus(true, 1);
    if (bus != nullptr && bus->isEnabled()) {
      auto sc = getBusBuffer(buffer, true, 1);
      if (sc.getNumChannels() > 0) {
        sideL = sc.getReadPointer(0);
        sideR = sc.getNumChannels() > 1 ? sc.getReadPointer(1) : sideL;
      }
    }
  }

  // Restart the sample when the DAW starts playing.
  if (sampleRun && !wasPlaying_) playPos_ = 0.0;
  wasPlaying_ = sampleRun;
  const bool useSample = source_ != 0 || smpW_ > 1e-4f || scW_ > 1e-4f;
  const float tLive = (source_ == 1) ? 0.0f : 1.0f;
  const float tSmp = (source_ == 1 || source_ == 2) ? 1.0f : 0.0f;
  const float tSc = (source_ == 3) ? 1.0f : 0.0f;
  const float k = 1.0f - std::exp(-1.0f / (0.01f * float(hostRate_)));  // 10 ms crossfades

  for (int off = 0; off < n; off += maxBlock_) {
    const int len = std::min(maxBlock_, n - off);
    float* L = l + off;
    float* R = r ? r + off : nullptr;
    if (!R) { std::copy(L, L + len, scR.data()); R = scR.data(); }
    mmfx::ProcessContext c = ctx;
    if (off > 0) c.noteOn = false;
    c.ppq = ctx.ppq + double(off) / getSampleRate() * ctx.bpm / 60.0;
    if (sideL) {
      std::copy(sideL + off, sideL + off + len, scL.data());
      std::copy(sideR + off, sideR + off + len, sc2R.data());
    } else if (useSample) {
      std::fill(scL.begin(), scL.begin() + len, 0.0f);
      std::fill(sc2R.begin(), sc2R.begin() + len, 0.0f);
    }
    if (useSample) {
      renderSample(smpL.data(), smpR.data(), len, sampleRun);
      for (int i = 0; i < len; ++i) {
        liveW_ += k * (tLive - liveW_);
        smpW_ += k * (tSmp - smpW_);
        scW_ += k * (tSc - scW_);
        L[i] = L[i] * liveW_ + smpL[size_t(i)] * smpW_;
        R[i] = R[i] * liveW_ + smpR[size_t(i)] * smpW_;
        scL[size_t(i)] = scL[size_t(i)] * (1.0f - scW_) + smpL[size_t(i)] * scW_;
        sc2R[size_t(i)] = sc2R[size_t(i)] * (1.0f - scW_) + smpR[size_t(i)] * scW_;
      }
    } else {
      liveW_ = 1.0f;
    }
    if (sideL || scW_ > 1e-4f) {
      c.sideL = scL.data();
      c.sideR = sc2R.data();
    }
    chain.process(L, R, len, c);
    if (!r) for (int i = 0; i < len; ++i) L[i] = 0.5f * (L[i] + R[i]);
  }

  for (int ch = numCh; ch < buffer.getNumChannels(); ++ch) buffer.clear(ch, 0, n);
}

// ---- Sample player -----------------------------------------------------------

// Audio thread. Loops the loaded sample (linear interpolation, so any file rate
// plays at the right speed), with short fades at the loop point and when the
// transport stops/starts so nothing clicks.
void GrimoireProcessor::renderSample(float* outL, float* outR, int n, bool run) {
  auto* s = sample_.load(std::memory_order_acquire);
  if (s != playing_) { playing_ = s; playPos_ = 0.0; }
  if (s == nullptr || s->audio.getNumSamples() < 2) {
    std::fill(outL, outL + n, 0.0f);
    std::fill(outR, outR + n, 0.0f);
    samplePosition.store(0.0f);
    return;
  }
  const int len = s->audio.getNumSamples();
  const float* a = s->audio.getReadPointer(0);
  const float* b = s->audio.getReadPointer(s->audio.getNumChannels() > 1 ? 1 : 0);
  const double step = s->rate / hostRate_;
  const double fade = std::max(1.0, std::min(0.003 * s->rate, len / 4.0));
  const float k = 1.0f - std::exp(-1.0f / (0.005f * float(hostRate_)));
  const float target = run ? 1.0f : 0.0f;
  for (int i = 0; i < n; ++i) {
    runGain_ += k * (target - runGain_);
    if (!run && runGain_ < 1e-4f) { runGain_ = 0.0f; outL[i] = outR[i] = 0.0f; continue; }
    const int i0 = int(playPos_);
    const int i1 = (i0 + 1 < len) ? i0 + 1 : 0;
    const float fr = float(playPos_ - i0);
    const double edge = std::min(playPos_, double(len) - playPos_);
    const float g = runGain_ * float(std::min(1.0, edge / fade));
    outL[i] = (a[i0] + fr * (a[i1] - a[i0])) * g;
    outR[i] = (b[i0] + fr * (b[i1] - b[i0])) * g;
    playPos_ += step;
    if (playPos_ >= double(len)) playPos_ -= double(len);
  }
  samplePosition.store(float(playPos_ / double(len)));
}

juce::String GrimoireProcessor::sampleFormats() { return "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3"; }

bool GrimoireProcessor::loadSample(const juce::File& file, juce::String& error) {
  juce::AudioFormatManager fm;
  fm.registerBasicFormats();
  std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(file));
  if (reader == nullptr) { error = "Can't read " + file.getFileName() + " (try WAV, AIFF or FLAC)."; return false; }
  const double rate = reader->sampleRate > 0 ? reader->sampleRate : 44100.0;
  const juce::int64 maxLen = juce::int64(rate * 600.0);  // 10 minutes is plenty
  const int len = int(std::min<juce::int64>(reader->lengthInSamples, maxLen));
  if (len < 16) { error = file.getFileName() + " is empty."; return false; }
  auto s = std::make_unique<LoadedSample>();
  const int ch = reader->numChannels > 1 ? 2 : 1;
  s->audio.setSize(ch, len);
  reader->read(&s->audio, 0, len, 0, true, ch > 1);
  s->rate = rate;
  s->path = file.getFullPathName();

  const juce::ScopedLock sl(sampleLoadLock_);
  sampleRetired_ = std::move(sampleOwned_);  // kept alive in case the audio thread still reads it
  sampleOwned_ = std::move(s);
  sample_.store(sampleOwned_.get(), std::memory_order_release);
  apvts.state.setProperty("samplePath", file.getFullPathName(), nullptr);
  return true;
}

void GrimoireProcessor::clearSample() {
  const juce::ScopedLock sl(sampleLoadLock_);
  sample_.store(nullptr, std::memory_order_release);
  sampleRetired_ = std::move(sampleOwned_);
  apvts.state.setProperty("samplePath", "", nullptr);
}

juce::String GrimoireProcessor::getSampleName() const {
  auto* s = sample_.load();
  return s ? juce::File(s->path).getFileName() : juce::String();
}

// -----------------------------------------------------------------------------

std::array<int, Chain::kSlots> GrimoireProcessor::getOrder() const {
  std::array<int, Chain::kSlots> o;
  for (int i = 0; i < Chain::kSlots; ++i) o[i] = order_[i].load();
  return o;
}

void GrimoireProcessor::setOrder(const std::array<int, Chain::kSlots>& order) {
  bool seen[Chain::kSlots] = {};
  for (int v : order) {
    if (v < 0 || v >= Chain::kSlots || seen[v]) return;
    seen[v] = true;
  }
  juce::StringArray parts;
  for (int i = 0; i < Chain::kSlots; ++i) { order_[i].store(order[i]); parts.add(juce::String(order[i])); }
  apvts.state.setProperty("order", parts.joinIntoString(","), nullptr);
}

void GrimoireProcessor::loadOrderFromState() {
  auto s = apvts.state.getProperty("order").toString();
  auto parts = juce::StringArray::fromTokens(s, ",", "");
  if (parts.size() != Chain::kSlots) return;
  std::array<int, Chain::kSlots> o;
  for (int i = 0; i < Chain::kSlots; ++i) o[i] = parts[i].getIntValue();
  setOrder(o);
}

void GrimoireProcessor::getStateInformation(juce::MemoryBlock& dest) {
  auto state = apvts.copyState();
  if (auto xml = state.createXml()) copyXmlToBinary(*xml, dest);
}

void GrimoireProcessor::setStateInformation(const void* data, int size) {
  if (auto xml = getXmlFromBinary(data, size)) {
    if (xml->hasTagName(apvts.state.getType())) {
      apvts.replaceState(juce::ValueTree::fromXml(*xml));
      loadOrderFromState();
      // Reload the sample this project used (the path is saved, not the audio).
      const juce::String path = apvts.state.getProperty("samplePath").toString();
      auto* cur = sample_.load();
      if (path.isEmpty()) {
        if (cur != nullptr) clearSample();
      } else if (cur == nullptr || cur->path != path) {
        juce::String err;
        juce::File f(path);
        if (f.existsAsFile()) loadSample(f, err);
        lastSampleError = f.existsAsFile() ? err : "Sample not found: " + path;
      }
    }
  }
}

juce::AudioProcessorEditor* GrimoireProcessor::createEditor() { return new GrimoireEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new GrimoireProcessor(); }
