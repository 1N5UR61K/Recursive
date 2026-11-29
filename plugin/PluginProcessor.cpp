#include "PluginProcessor.h"
#include "PluginEditor.h"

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

  // Global
  dbp("in_gain", "Input Gain", -24.0f, 24.0f, 0.0f);
  dbp("out_gain", "Output Gain", -24.0f, 24.0f, 0.0f);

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
  choice("flt_model", "Erosion Model", { "MS-20", "Polivoks" }, 0);
  choice("flt_mode", "Erosion Mode", { "Low-pass", "High-pass / Band-pass" }, 0);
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

  // Metamorph (cross-modulation, Warps DSP)
  choice("wrp_carrier", "Metamorph Carrier", { "Sine", "Triangle", "Saw", "Sidechain" }, 0);
  pct("wrp_algo", "Metamorph Algorithm", 0.3f);
  pct("wrp_timbre", "Metamorph Timbre", 0.5f);
  note("wrp_pitch", "Metamorph Pitch", 24.0f, 96.0f, 48.0f);
  pct("wrp_level", "Metamorph Input Level", 0.6f);
  pct("wrp_sclevel", "Metamorph Sidechain Level", 0.6f);
  toggle("wrp_midi", "Metamorph MIDI Pitch", true);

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

  // Sediment (granular, Beads DSP)
  choice("bds_quality", "Sediment Quality", { "48k 16-bit", "32k 12-bit", "24k clean tape", "24k dirty tape" }, 0);
  pct("bds_time", "Sediment Time", 0.2f);
  pct("bds_size", "Sediment Size", 0.5f);
  pct("bds_shape", "Sediment Shape", 0.5f);
  p.push_back(std::make_unique<APF>(juce::ParameterID { "bds_pitch", 1 }, "Sediment Pitch",
      Range(-24.0f, 24.0f, 0.01f), 0.0f,
      attr([](float v) { return (v > 0 ? "+" : "") + juce::String(v, 1) + " st"; })));
  pct("bds_density", "Sediment Density", 0.8f);
  pct("bds_time_r", "Sediment Time Random", 0.0f);
  pct("bds_size_r", "Sediment Size Random", 0.0f);
  pct("bds_shape_r", "Sediment Shape Random", 0.0f);
  pct("bds_pitch_r", "Sediment Pitch Random", 0.0f);
  pct("bds_feedback", "Sediment Feedback", 0.0f);
  pct("bds_reverb", "Sediment Reverb", 0.2f);
  toggle("bds_freeze", "Sediment Freeze", false);
  toggle("bds_seedlock", "Sediment Seed Lock", true);
  toggle("bds_midiseed", "Sediment MIDI Seed", false);
  toggle("bds_mono", "Sediment Mono", false);

  return { p.begin(), p.end() };
}

// -----------------------------------------------------------------------------

StrataProcessor::StrataProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts(*this, nullptr, "STATE", params::createLayout()) {
  auto def = Chain::defaultOrder();
  for (int i = 0; i < Chain::kSlots; ++i) order_[i].store(def[i]);
  apvts.state.setProperty("order", "0,1,2,3,4", nullptr);
}

bool StrataProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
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

void StrataProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
  maxBlock_ = std::max(64, std::min(samplesPerBlock, 2048));
  pullParameters();
  chain.prepare(sampleRate, maxBlock_);
  scL.assign(maxBlock_, 0.0f);
  scR.assign(maxBlock_, 0.0f);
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

void StrataProcessor::pullParameters() {
  auto& s = apvts;
  chain.inputGainDb = getF(s, "in_gain");
  chain.outputGainDb = getF(s, "out_gain");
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

  auto& w = chain.warps.params;
  w.carrier = getI(s, "wrp_carrier");
  w.algorithm = getF(s, "wrp_algo");
  w.timbre = getF(s, "wrp_timbre");
  w.pitch = getF(s, "wrp_pitch");
  w.inputDrive = getF(s, "wrp_level");
  w.carrierDrive = getF(s, "wrp_sclevel");
  w.followMidi = getB(s, "wrp_midi");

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

  auto& b = chain.beads.params;
  b.quality = getI(s, "bds_quality");
  b.time = getF(s, "bds_time");
  b.size = getF(s, "bds_size");
  b.shape = getF(s, "bds_shape");
  b.pitch = getF(s, "bds_pitch");
  b.density = getF(s, "bds_density");
  b.timeRand = getF(s, "bds_time_r");
  b.sizeRand = getF(s, "bds_size_r");
  b.shapeRand = getF(s, "bds_shape_r");
  b.pitchRand = getF(s, "bds_pitch_r");
  b.feedback = getF(s, "bds_feedback");
  b.reverb = getF(s, "bds_reverb");
  b.freeze = getB(s, "bds_freeze");
  b.seedLock = getB(s, "bds_seedlock");
  b.midiSeed = getB(s, "bds_midiseed");
  b.mono = getB(s, "bds_mono");
  b.seedHeld = seedButton.load();

  chain.setOrder(getOrder());
}

void StrataProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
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

  for (int off = 0; off < n; off += maxBlock_) {
    const int len = std::min(maxBlock_, n - off);
    float* L = l + off;
    float* R = r ? r + off : nullptr;
    if (!R) { std::copy(L, L + len, scR.data()); R = scR.data(); }
    mmfx::ProcessContext c = ctx;
    if (off > 0) c.noteOn = false;
    if (sideL) {
      std::copy(sideL + off, sideL + off + len, scL.data());
      c.sideL = scL.data();
      c.sideR = sideR + off;
    }
    chain.process(L, R, len, c);
    if (!r) for (int i = 0; i < len; ++i) L[i] = 0.5f * (L[i] + R[i]);
  }

  for (int ch = numCh; ch < buffer.getNumChannels(); ++ch) buffer.clear(ch, 0, n);
}

// -----------------------------------------------------------------------------

std::array<int, Chain::kSlots> StrataProcessor::getOrder() const {
  std::array<int, Chain::kSlots> o;
  for (int i = 0; i < Chain::kSlots; ++i) o[i] = order_[i].load();
  return o;
}

void StrataProcessor::setOrder(const std::array<int, Chain::kSlots>& order) {
  bool seen[Chain::kSlots] = {};
  for (int v : order) {
    if (v < 0 || v >= Chain::kSlots || seen[v]) return;
    seen[v] = true;
  }
  juce::StringArray parts;
  for (int i = 0; i < Chain::kSlots; ++i) { order_[i].store(order[i]); parts.add(juce::String(order[i])); }
  apvts.state.setProperty("order", parts.joinIntoString(","), nullptr);
}

void StrataProcessor::loadOrderFromState() {
  auto s = apvts.state.getProperty("order").toString();
  auto parts = juce::StringArray::fromTokens(s, ",", "");
  if (parts.size() != Chain::kSlots) return;
  std::array<int, Chain::kSlots> o;
  for (int i = 0; i < Chain::kSlots; ++i) o[i] = parts[i].getIntValue();
  setOrder(o);
}

void StrataProcessor::getStateInformation(juce::MemoryBlock& dest) {
  auto state = apvts.copyState();
  if (auto xml = state.createXml()) copyXmlToBinary(*xml, dest);
}

void StrataProcessor::setStateInformation(const void* data, int size) {
  if (auto xml = getXmlFromBinary(data, size)) {
    if (xml->hasTagName(apvts.state.getType())) {
      apvts.replaceState(juce::ValueTree::fromXml(*xml));
      loadOrderFromState();
    }
  }
}

juce::AudioProcessorEditor* StrataProcessor::createEditor() { return new StrataEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new StrataProcessor(); }
