#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <thread>
#include "sampler/tempo.h"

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
// From the core tables (append-only, so saved projects keep their choice).
juce::StringArray scaleNames() {
  juce::StringArray s;
  for (int i = 0; i < mmfx::Scales::count(); ++i) s.add(mmfx::Scales::name(i));
  return s;
}
juce::StringArray noteModeNames() {
  juce::StringArray s;
  for (int i = 0; i < mmfx::ScaleWalker::MODE_COUNT; ++i) s.add(mmfx::ScaleWalker::modeName(i));
  return s;
}
}  // namespace

juce::AudioProcessorValueTreeState::ParameterLayout params::createLayout() {
  std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
  auto attr = [](std::function<juce::String(float)> f) {
    return juce::AudioParameterFloatAttributes().withStringFromValueFunction(
        [f](float v, int) { return f(v); });
  };
  auto pct = [&](const juce::String& id, const juce::String& name, float def, float lo = 0.0f, float hi = 1.0f) {
    p.push_back(std::make_unique<APF>(juce::ParameterID { id, 1 }, name, Range(lo, hi, 0.0001f), def,
                                      attr([](float v) { return percent(v); })));
  };
  auto dbp = [&](const juce::String& id, const juce::String& name, float lo, float hi, float def) {
    p.push_back(std::make_unique<APF>(juce::ParameterID { id, 1 }, name, Range(lo, hi, 0.01f), def,
                                      attr([](float v) { return db(v); })));
  };
  auto note = [&](const juce::String& id, const juce::String& name, float lo, float hi, float def) {
    p.push_back(std::make_unique<APF>(juce::ParameterID { id, 1 }, name, Range(lo, hi, 0.01f), def,
                                      attr([](float v) { return noteName(v); })));
  };
  auto choice = [&](const juce::String& id, const juce::String& name, juce::StringArray items, int def) {
    p.push_back(std::make_unique<APC>(juce::ParameterID { id, 1 }, name, items, def));
  };
  auto toggle = [&](const juce::String& id, const juce::String& name, bool def) {
    p.push_back(std::make_unique<APB>(juce::ParameterID { id, 1 }, name, def));
  };
  auto msKnob = [&](const juce::String& id, const juce::String& name, float lo, float hi, float centre, float def) {
    Range r(lo, hi, 0.1f);
    r.setSkewForCentre(centre);
    p.push_back(std::make_unique<APF>(juce::ParameterID { id, 1 }, name, r, def,
        attr([](float v) { return juce::String(juce::roundToInt(v)) + " ms"; })));
  };
  auto holdMs = [&](const juce::String& id, const juce::String& name) { msKnob(id, name, 10.0f, 1000.0f, 120.0f, 60.0f); };

  // Global
  dbp("in_gain", "Input Gain", -24.0f, 24.0f, 0.0f);
  dbp("out_gain", "Output Gain", -24.0f, 24.0f, 0.0f);
  choice("in_src", "Input Source", { "Live Input", "Sample", "Live + Sample", "Sample as Sidechain" }, 0);

  // Slots: on/off + mix
  const bool defOn[] = { false, false, false, false, false };  // v1.0: everything starts off
  const float defMix[] = { 1.0f, 1.0f, 0.5f, 0.5f, 0.4f };
  for (int m = 0; m < Chain::kSlots; ++m) {
    juce::String pre = params::slotPrefix(m);
    juce::String nm = Chain::moduleName(m);
    p.push_back(std::make_unique<APB>(juce::ParameterID { pre + "_on", 1 }, nm + " On", defOn[m]));
    p.push_back(std::make_unique<APF>(juce::ParameterID { pre + "_mix", 1 }, nm + " Mix",
                                      Range(0.0f, 1.0f, 0.0001f), defMix[m],
                                      attr([](float v) { return percent(v); })));
  }

  auto num = [&](const juce::String& id, const juce::String& name, float lo, float hi, float def, float step, const char* suffix) {
    juce::String suf(suffix);
    p.push_back(std::make_unique<APF>(juce::ParameterID { id, 1 }, name, Range(lo, hi, step), def,
        attr([suf, step](float v) { return (step >= 1.0f ? juce::String(juce::roundToInt(v)) : juce::String(v, 1)) + suf; })));
  };
  // The five module types' parameters. Each type's own slot uses the plain ids (as before v1.1);
  // every other slot gets a full copy named "s<slot>_<id>" (params::slotParamId), added at the end.
  auto addModule = [&](int slotIndex, int type) {
    const juce::String pre = params::slotParamId(slotIndex, type, "");
    const juce::String namePre = slotIndex == type ? juce::String() : "Slot " + juce::String(slotIndex + 1) + " ";
    auto I = [&](const char* id) { return pre + id; };
    auto N = [&](const char* name) { return namePre + name; };
    switch (type) {
      case mmfx::MODULE_DRIVE: {  // Erosion (drive)
        choice(I("drv_algo"), N("Erosion Type"), { "Tube", "Tape", "Hard Clip", "Wavefold", "Bitcrush", "Decimate" }, 0);
        dbp(I("drv_drive"), N("Erosion Drive"), 0.0f, 36.0f, 9.0f);
        pct(I("drv_char"), N("Erosion Character"), 0.3f);
        pct(I("drv_tone"), N("Erosion Tone"), 1.0f);
        dbp(I("drv_out"), N("Erosion Output"), -24.0f, 12.0f, 0.0f);
        pct(I("drv_env"), N("Erosion Env Amount"), 0.0f, -1.0f, 1.0f);
        dbp(I("drv_thresh"), N("Erosion Env Threshold"), -60.0f, 0.0f, -40.0f);
        msKnob(I("drv_release"), N("Erosion Env Release"), 5.0f, 1000.0f, 120.0f, 120.0f);
        break;
      }
      case mmfx::MODULE_FILTER: {  // Magma (filter)
        choice(I("flt_model"), N("Magma Model"), { "MS-20", "Polivoks", "Ladder", "Diode", "Comb" }, 0);
        choice(I("flt_mode"), N("Magma Mode"), { "Low-pass", "Band-pass", "High-pass", "Notch" }, 0);
        {
          Range r(20.0f, 20000.0f, 0.01f);
          r.setSkewForCentre(632.0f);
          p.push_back(std::make_unique<APF>(juce::ParameterID { I("flt_cutoff"), 1 }, N("Magma Cutoff"), r, 8000.0f,
              attr([](float v) { return v < 1000.0f ? juce::String(juce::roundToInt(v)) + " Hz"
                                                    : juce::String(v / 1000.0f, 2) + " kHz"; })));
        }
        pct(I("flt_res"), N("Magma Resonance"), 0.2f);
        pct(I("flt_drive"), N("Magma Drive"), 0.2f);
        pct(I("flt_env"), N("Magma Follower Amount"), 0.0f, -1.0f, 1.0f);
        dbp(I("flt_thresh"), N("Magma Follower Threshold"), -60.0f, 0.0f, -40.0f);
        {
          Range r(5.0f, 1000.0f, 0.1f);
          r.setSkewForCentre(120.0f);
          p.push_back(std::make_unique<APF>(juce::ParameterID { I("flt_release"), 1 }, N("Magma Follower Release"), r, 120.0f,
              attr([](float v) { return juce::String(juce::roundToInt(v)) + " ms"; })));
        }
        {  // v1.5: ADSR on the cutoff (MIDI notes, or audio hits when no MIDI has come in)
          auto ms = attr([](float v) { return v < 10.0f ? juce::String(v, 1) + " ms" : v < 1000.0f ? juce::String(juce::roundToInt(v)) + " ms"
                                                                                       : juce::String(v / 1000.0f, 2) + " s"; });
          Range a(0.5f, 5000.0f, 0.01f); a.setSkewForCentre(40.0f);
          p.push_back(std::make_unique<APF>(juce::ParameterID { I("flt_eatk"), 1 }, N("Magma ADSR Attack"), a, 3.0f, ms));
          Range d(2.0f, 5000.0f, 0.1f); d.setSkewForCentre(300.0f);
          p.push_back(std::make_unique<APF>(juce::ParameterID { I("flt_edec"), 1 }, N("Magma ADSR Decay"), d, 250.0f, ms));
          pct(I("flt_esus"), N("Magma ADSR Sustain"), 0.0f);
          p.push_back(std::make_unique<APF>(juce::ParameterID { I("flt_erel"), 1 }, N("Magma ADSR Release"), d, 150.0f, ms));
          pct(I("flt_eamt"), N("Magma ADSR Amount"), 0.0f, -1.0f, 1.0f);
        }
        break;
      }
      case mmfx::MODULE_WARPS: {  // Morphic (cross-modulation, Warps DSP)
        choice(I("wrp_carrier"), N("Morphic Carrier"), { "Sine", "Triangle", "Saw", "Sidechain", "Square", "Wavetable",
                                                         "Supersaw", "FM", "Sync", "Fold", "Formant", "Harmonics", "Chord", "Noise", "Phase Dist",
                                                         "FM Stack", "FM Bell", "FM Duo" }, 0);
        pct(I("wrp_shape"), N("Morphic Wave Shape"), 0.5f);
        pct(I("wrp_pw"), N("Morphic Pulse Width"), 0.5f, 0.05f, 0.95f);
        pct(I("wrp_wtpos"), N("Morphic Wavetable Position"), 0.0f);
        pct(I("wrp_algo"), N("Morphic Algorithm"), 0.3f);
        pct(I("wrp_timbre"), N("Morphic Timbre"), 0.5f);
        note(I("wrp_pitch"), N("Morphic Pitch"), 24.0f, 96.0f, 48.0f);
        pct(I("wrp_level"), N("Morphic Input Level"), 0.6f);
        pct(I("wrp_sclevel"), N("Morphic Sidechain Level"), 0.6f);
        toggle(I("wrp_midi"), N("Morphic MIDI Pitch"), true);
        choice(I("wrp_mode"), N("Morphic Mode"), { "Cross-mod", "Synth", "Cross-mod + Synth" }, 0);
        msKnob(I("wrp_atk"), N("Morphic Synth Attack"), 0.5f, 500.0f, 20.0f, 5.0f);
        msKnob(I("wrp_rel"), N("Morphic Synth Release"), 5.0f, 2000.0f, 200.0f, 150.0f);
        choice(I("wrp_notes"), N("Morphic Notes"), noteModeNames(), 0);
        pct(I("wrp_nvar"), N("Morphic Pattern"), 0.5f);
        choice(I("wrp_scale"), N("Morphic Scale"), scaleNames(), 3);
        p.push_back(std::make_unique<APF>(juce::ParameterID { I("wrp_range"), 1 }, N("Morphic Note Range"),
            Range(1.0f, 3.0f, 1.0f), 1.0f, attr([](float v) { return juce::String(juce::roundToInt(v)) + " oct"; })));
        dbp(I("wrp_tthr"), N("Morphic Threshold"), -60.0f, 0.0f, -30.0f);
        pct(I("wrp_tsens"), N("Morphic Trigger Sensitivity"), 0.5f);
        holdMs(I("wrp_thold"), N("Morphic Trigger Hold"));
        break;
      }
      case mmfx::MODULE_RINGS: {  // Plangent (resonator, Rings DSP)
        choice(I("rng_model"), N("Plangent Model"), { "Modal", "Sympathetic Strings", "String", "FM Voice",
                                             "Sympathetic Quantized", "String + Reverb", "Modal Bank" }, 6);
        {  // Modal Bank (v1.0.5): two materials, morph, partials
          juce::StringArray mats;
          for (int m = 0; m < mmfx::ModalBank::kMaterials; ++m) mats.add(mmfx::ModalBank::materialName(m));
          choice(I("rng_mata"), N("Plangent Material A"), mats, mmfx::ModalBank::BELL);
          choice(I("rng_matb"), N("Plangent Material B"), mats, mmfx::ModalBank::GLASS);
        }
        pct(I("rng_morph"), N("Plangent Morph"), 0.0f);
        p.push_back(std::make_unique<APF>(juce::ParameterID { I("rng_partials"), 1 }, N("Plangent Partials"),
            Range(1.0f, 64.0f, 0.01f), 32.0f, attr([](float v) { return juce::String(juce::roundToInt(v)); })));
        choice(I("rng_poly"), N("Plangent Polyphony"), { "1", "2", "4" }, 0);
        choice(I("rng_exciter"), N("Plangent Exciter"), { "Audio Input", "Internal (MIDI)" }, 0);
        pct(I("rng_struct"), N("Plangent Structure"), 0.4f);
        pct(I("rng_bright"), N("Plangent Brightness"), 0.5f);
        pct(I("rng_damp"), N("Plangent Damping"), 0.6f);
        pct(I("rng_pos"), N("Plangent Position"), 0.3f);
        note(I("rng_pitch"), N("Plangent Pitch"), 24.0f, 84.0f, 48.0f);
        pct(I("rng_in"), N("Plangent Input Gain"), 0.5f);
        toggle(I("rng_midi"), N("Plangent MIDI Pitch"), true);
        choice(I("rng_trig"), N("Plangent Played By"), { "MIDI", "Audio", "MIDI + Audio" }, 0);
        choice(I("rng_notes"), N("Plangent Notes"), noteModeNames(), 0);
        pct(I("rng_nvar"), N("Plangent Pattern"), 0.5f);
        choice(I("rng_scale"), N("Plangent Scale"), scaleNames(), 3);
        p.push_back(std::make_unique<APF>(juce::ParameterID { I("rng_range"), 1 }, N("Plangent Note Range"),
            Range(1.0f, 3.0f, 1.0f), 1.0f, attr([](float v) { return juce::String(juce::roundToInt(v)) + " oct"; })));
        dbp(I("rng_tthr"), N("Plangent Trigger Threshold"), -60.0f, 0.0f, -30.0f);
        pct(I("rng_tsens"), N("Plangent Trigger Sensitivity"), 0.5f);
        holdMs(I("rng_thold"), N("Plangent Trigger Hold"));
        break;
      }
      case mmfx::MODULE_GLITCH: {  // Sediment (glitch slicer)
        choice(I("sed_style"), N("Sediment Style"), { "Stutter", "Warp", "Pusher" }, 0);
        choice(I("sed_subdiv"), N("Sediment Subdivision"), { "6", "8", "12", "16", "24", "32" }, 3);
        num(I("sed_phrase"), N("Sediment Max Phrase"), 1.0f, 8.0f, 4.0f, 1.0f, " bars");
        num(I("sed_repeats"), N("Sediment Repeats"), 1.0f, 5.0f, 2.0f, 1.0f, "x");
        pct(I("sed_stutter"), N("Sediment Stutter"), 0.8f);
        pct(I("sed_area"), N("Sediment Stutter Area"), 0.5f);
        pct(I("sed_straight"), N("Sediment Straight"), 0.3f);
        p.push_back(std::make_unique<APF>(juce::ParameterID { I("sed_speed"), 1 }, N("Sediment Roll Speed"),
            Range(0.5f, 0.99f, 0.001f), 0.9f, attr([](float v) { return juce::String(juce::roundToInt((v - 0.5f) / 0.49f * 100.0f)) + "%"; })));
        pct(I("sed_activity"), N("Sediment Activity"), 0.5f);
        pct(I("sed_gate"), N("Sediment Gate"), 1.0f);
        num(I("sed_fade"), N("Sediment Fade"), 0.0f, 20.0f, 2.0f, 0.1f, " ms");
        pct(I("sed_ampvar"), N("Sediment Volume Random"), 0.0f);
        pct(I("sed_pan"), N("Sediment Pan Spread"), 0.2f);
        p.push_back(std::make_unique<APF>(juce::ParameterID { I("sed_pitch"), 1 }, N("Sediment Pitch"),
            Range(-24.0f, 24.0f, 0.01f), 0.0f,
            attr([](float v) { return (v > 0 ? "+" : "") + juce::String(v, 1) + " st"; })));
        pct(I("sed_crush"), N("Sediment Crush"), 0.0f);
        pct(I("sed_comb"), N("Sediment Comb"), 0.0f);
        {  // v1.6: Pitch and Pan Spread have a Min and a Max end (sed_pitch / sed_pan stay as plain offsets for old sessions)
          auto st = attr([](float v) { return (v > 0 ? "+" : "") + juce::String(v, 1) + " st"; });
          p.push_back(std::make_unique<APF>(juce::ParameterID { I("sed_pmin"), 1 }, N("Sediment Pitch Min"), Range(-24.0f, 0.0f, 0.01f), 0.0f, st));
          p.push_back(std::make_unique<APF>(juce::ParameterID { I("sed_pmax"), 1 }, N("Sediment Pitch Max"), Range(0.0f, 24.0f, 0.01f), 0.0f, st));
          pct(I("sed_panl"), N("Sediment Pan Left"), 0.2f);
          pct(I("sed_panr"), N("Sediment Pan Right"), 0.2f);
        }
        if (slotIndex == type) {  // one Free BPM and Tempo mode for the whole plugin (also the sampler's free clock)
          num("sed_bpm", "Sediment Free BPM", 40.0f, 240.0f, 120.0f, 0.1f, " bpm");
          choice("sed_sync", "Sediment Tempo", { "DAW", "Free", "Own" }, 0);
        }
        break;
      }
      default: break;
    }
  };
  for (int t = 0; t < mmfx::MODULE_COUNT; ++t) addModule(t, t);

  // Sample player / slicer
  {
    juce::StringArray q;
    for (int i = 0; i < mmfx::Quantize::kCount; ++i) q.add(mmfx::Quantize::name(i));
    choice("smp_quant", "Sampler Rearrange Quantize", q, 11);  // retrigger size
    choice("smp_gridq", "Sampler Grid", q, 5);                  // grid lines in the slice view (1/4)
    choice("smp_slq", "Sampler Slice Quantize", q, 11);         // slicing to a grid (1/16)
  }
  pct("smp_scatter", "Sampler Slice Scatter", 0.0f);
  toggle("smp_norm", "Sampler Normalize Slices", false);
  choice("smp_sync", "Sampler Sync", { "DAW", "Free", "Own" }, 0);
  num("smp_bpm", "Sampler Free BPM", 40.0f, 240.0f, 120.0f, 0.1f, " bpm");
  choice("smp_speed", "Sampler Loop Speed (old)", { "1/8x", "1/4x", "1/2x", "1x", "2x", "4x", "8x" }, 3);  // old sessions
  choice("smp_spd", "Sampler Loop Speed", params::loopSpeedNames(), 9);
  p.push_back(std::make_unique<APF>(juce::ParameterID { "smp_lstart", 1 }, "Sampler Loop Start",
      Range(0.0f, 1.0f, 0.00001f), 0.0f, attr([](float v) { return percent(v); })));
  p.push_back(std::make_unique<APF>(juce::ParameterID { "smp_lend", 1 }, "Sampler Loop End",
      Range(0.0f, 1.0f, 0.00001f), 1.0f, attr([](float v) { return percent(v); })));
  choice("smp_len", "Sampler Loop Length", { "Auto", "1 beat", "2 beats", "1 bar", "2 bars", "4 bars", "8 bars",
                                              "16 bars", "32 bars" }, 0);
  choice("smp_algo", "Sampler Stretch", { "Off", "Tape", "Granular", "Elastic" }, 3);
  pct("smp_density", "Sampler Density", 1.0f);
  dbp("smp_level", "Sampler Level", -24.0f, 12.0f, 0.0f);
  choice("smp_slmode", "Sampler Slice Mode", { "Hitpoints", "Quantize" }, 0);  // (no longer shown: two Slice buttons)
  pct("smp_slsens", "Sampler Slice Sensitivity", 0.5f);
  pct("smp_var", "Sampler Shuffle Variation", 0.5f);
  toggle("smp_evolve", "Sampler Evolve Pitch", false);
  pct("smp_genamt", "Sampler Pitch Chance", 0.5f);
  num("smp_genrng", "Sampler Pitch Range", 1.0f, 24.0f, 12.0f, 1.0f, " st");
  choice("smp_scale", "Sampler Scale", scaleNames(), 3);
  // Rolling resampler (keeps the last N seconds).
  choice("rs_len", "Resample Length", { "11 s", "30 s", "1 min", "2 min", "5 min", "11 min" }, 2);
  choice("rs_src", "Resample Source", { "Output", "Input", "Sampler only", "Wet" }, 0);  // v1.7: Input is no longer offered (an old session using it records Output)
  // v1.2: the notes of the two user scales (bit k = k semitones above the root), shared by Morphic, Plangent and
  // the sampler. Edited with the keyboard next to the Scale menu.
  p.push_back(std::make_unique<juce::AudioParameterInt>(juce::ParameterID { "usr1_notes", 1 }, "User Scale 1 Notes", 0, 4095,
                                                        mmfx::Scales::kUser1Default));
  p.push_back(std::make_unique<juce::AudioParameterInt>(juce::ParameterID { "usr2_notes", 1 }, "User Scale 2 Notes", 0, 4095,
                                                        mmfx::Scales::kUser2Default));

  // Modulators (8 slots; v1.0.7 added mod5..mod8, older sessions load them as Off).
  {
    juce::StringArray types, waves, models, notes;
    for (int i = 0; i < mmfx::Modulator::TYPE_COUNT; ++i) types.add(mmfx::Modulator::typeName(i));
    for (int i = 0; i < mmfx::Modulator::WAVE_COUNT; ++i) waves.add(mmfx::Modulator::waveName(i));
    for (int i = 0; i < mmfx::Modulator::kModels; ++i) models.add(mmfx::Modulator::modelName(i));
    for (int i = 0; i < mmfx::Modulator::kNotes; ++i) notes.add(mmfx::Modulator::noteName(i));
    for (int m = 0; m < GrimoireProcessor::kMods; ++m) {
      const juce::String pre = "mod" + juce::String(m + 1) + "_", nm = "Mod " + juce::String(m + 1) + " ";
      auto id = [&](const char* s) { return pre + s; };
      auto nmf = [&](const char* s) { return nm + s; };
      p.push_back(std::make_unique<APC>(juce::ParameterID { id("type"), 1 }, nmf("Type"), types, 0));
      p.push_back(std::make_unique<APC>(juce::ParameterID { id("sync"), 1 }, nmf("Sync"), juce::StringArray { "Free", "Sync" }, 1));
      {
        Range r(0.01f, 40.0f, 0.001f);
        r.setSkewForCentre(1.0f);
        p.push_back(std::make_unique<APF>(juce::ParameterID { id("rate"), 1 }, nmf("Rate"), r, 1.0f,
            attr([](float v) { return v < 1.0f ? juce::String(v, 2) + " Hz" : juce::String(v, 1) + " Hz"; })));
      }
      p.push_back(std::make_unique<APC>(juce::ParameterID { id("note"), 1 }, nmf("Note"), notes, 6));
      p.push_back(std::make_unique<APC>(juce::ParameterID { id("wave"), 1 }, nmf("Waveform"), waves, 0));
      p.push_back(std::make_unique<APF>(juce::ParameterID { id("shape"), 1 }, nmf("Shape"), Range(0.0f, 1.0f, 0.0001f), 0.5f,
                                        attr([](float v) { return percent(v); })));
      p.push_back(std::make_unique<APF>(juce::ParameterID { id("phase"), 1 }, nmf("Phase"), Range(0.0f, 1.0f, 0.0001f), 0.0f,
                                        attr([](float v) { return juce::String(juce::roundToInt(v * 360.0f)) + juce::String(juce::CharPointer_UTF8("\xc2\xb0")); })));
      p.push_back(std::make_unique<APB>(juce::ParameterID { id("rndph"), 1 }, nmf("Random Phase"), false));
      // v1.5: MIDI notes restart the cycle only when this is on (off = runs on, free or in tempo).
      p.push_back(std::make_unique<APB>(juce::ParameterID { id("retrig"), 1 }, nmf("Note Retrigger"), false));
      // v1.0.2: Unipolar (off: pushes the knob one way) / Bipolar (on: swings both ways around it).
      p.push_back(std::make_unique<APB>(juce::ParameterID { id("bip"), 1 }, nmf("Bipolar"), false));
      {
        Range a(0.1f, 1000.0f, 0.01f); a.setSkewForCentre(30.0f);
        p.push_back(std::make_unique<APF>(juce::ParameterID { id("atk"), 1 }, nmf("Attack"), a, 10.0f,
            attr([](float v) { return v < 10.0f ? juce::String(v, 1) + " ms" : juce::String(juce::roundToInt(v)) + " ms"; })));
        Range rl(1.0f, 5000.0f, 0.1f); rl.setSkewForCentre(300.0f);
        p.push_back(std::make_unique<APF>(juce::ParameterID { id("rel"), 1 }, nmf("Release"), rl, 200.0f,
            attr([](float v) { return juce::String(juce::roundToInt(v)) + " ms"; })));
      }
      p.push_back(std::make_unique<APF>(juce::ParameterID { id("thresh"), 1 }, nmf("Threshold"), Range(-60.0f, 0.0f, 0.01f), -50.0f,
                                        attr([](float v) { return db(v); })));
      p.push_back(std::make_unique<APF>(juce::ParameterID { id("gain"), 1 }, nmf("Gain"), Range(-24.0f, 24.0f, 0.01f), 0.0f,
                                        attr([](float v) { return db(v); })));
      p.push_back(std::make_unique<APC>(juce::ParameterID { id("model"), 1 }, nmf("Model"), models, 0));
      p.push_back(std::make_unique<APF>(juce::ParameterID { id("speed"), 1 }, nmf("Speed"), Range(0.0f, 1.0f, 0.0001f), 0.5f,
                                        attr([](float v) { return percent(v); })));
      p.push_back(std::make_unique<APF>(juce::ParameterID { id("curve"), 1 }, nmf("Curve"), Range(-1.0f, 1.0f, 0.0001f), 0.0f,
                                        attr([](float v) { return percent(v); })));
      p.push_back(std::make_unique<APF>(juce::ParameterID { id("skew"), 1 }, nmf("Skew"), Range(-1.0f, 1.0f, 0.0001f), 0.0f,
                                        attr([](float v) { return percent(v); })));
      p.push_back(std::make_unique<APC>(juce::ParameterID { id("oneshot"), 1 }, nmf("Mode"), juce::StringArray { "Loop", "One-Shot" }, 0));
      p.push_back(std::make_unique<APB>(juce::ParameterID { id("snap"), 1 }, nmf("Snap to Grid"), true));
      p.push_back(std::make_unique<APC>(juce::ParameterID { id("grid"), 1 }, nmf("Grid"), juce::StringArray { "2", "4", "8", "16", "32" }, 2));
      p.push_back(std::make_unique<APF>(juce::ParameterID { id("steps"), 1 }, nmf("Steps"), Range(1.0f, 32.0f, 1.0f), 16.0f,
                                        attr([](float v) { return juce::String(juce::roundToInt(v)); })));
      p.push_back(std::make_unique<APC>(juce::ParameterID { id("slope"), 1 }, nmf("Slope"),
                                        juce::StringArray { "No Slope", "Rising Edges", "Falling Edges", "All Edges" }, 0));
      p.push_back(std::make_unique<APF>(juce::ParameterID { id("slamt"), 1 }, nmf("Slope Amount"), Range(0.0f, 1.0f, 0.0001f), 0.3f,
                                        attr([](float v) { return percent(v); })));
      p.push_back(std::make_unique<APF>(juce::ParameterID { id("macro"), 1 }, nmf("Macro"), Range(0.0f, 1.0f, 0.0001f), 0.0f,
                                        attr([](float v) { return percent(v); })));
    }
  }
  // v1.1: every slot can hold any module type: a full copy of each other type's knobs per slot.
  for (int sl = 0; sl < Chain::kSlots; ++sl)
    for (int t = 0; t < mmfx::MODULE_COUNT; ++t)
      if (t != sl) addModule(sl, t);
  // Mod matrix (32 rows; v0.9 had 8). The target list is params::modDestinations() (append-only).
  {
    juce::StringArray dests { "None" };
    for (const auto& d : params::modDestinations()) {
      juce::String name = d;
      for (auto& prm : p)
        if (prm->getParameterID() == d) { name = prm->getName(64); break; }
      dests.add(name);
    }
    juce::StringArray sources { "None" };  // append-only: a row stores the slot number
    for (int m = 0; m < GrimoireProcessor::kMods; ++m) sources.add("Mod " + juce::String(m + 1));
    for (int r = 0; r < GrimoireProcessor::kRows; ++r) {
      const juce::String pre = "mm" + juce::String(r + 1) + "_", nm = "Matrix " + juce::String(r + 1) + " ";
      p.push_back(std::make_unique<APC>(juce::ParameterID { pre + "src", 1 }, nm + "Source", sources, 0));
      p.push_back(std::make_unique<APC>(juce::ParameterID { pre + "dst", 1 }, nm + "Target", dests, 0));
      p.push_back(std::make_unique<APF>(juce::ParameterID { pre + "amt", 1 }, nm + "Amount", Range(-1.0f, 1.0f, 0.0001f), 0.5f,
                                        attr([](float v) { return percent(v); })));
      // v1.7: Bypass = the row stays but is not heard (right-click a knob > Bypass).
      p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { pre + "byp", 1 }, nm + "Bypass", false));
    }
  }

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
  setOrder(def);  // also writes the "order" property
  setTypes(Chain::defaultTypes());  // also writes the "types" property
  // v1.1: cached pointers to every slot's knobs for every module type ("wrp_algo" in slot 3 is
  // "wrp_algo"; in slot 1 it is "s1_wrp_algo"). Keyed by the plain id.
  for (auto* prm : getParameters())
    if (auto* wid = dynamic_cast<juce::AudioProcessorParameterWithID*>(prm)) {
      const juce::String id = wid->getParameterID(), base = params::baseParamId(id);
      const int t = params::typeOfParam(base);
      if (t < 0 || base.endsWith("_on") || base.endsWith("_mix")) continue;
      auto* raw = apvts.getRawParameterValue(id);
      for (int sl = 0; sl < Chain::kSlots; ++sl)
        if (params::slotParamId(sl, t, base) == id) slotRaw_[sl][t][base.toStdString()] = raw;
    }
  for (auto* prm : getParameters()) prm->addListener(this);
  for (int m = 0; m < Chain::kSlots; ++m) {
    const juce::String pre = params::slotPrefix(m);
    slotOnRaw_[size_t(m)] = apvts.getRawParameterValue(pre + "_on");
    slotMixRaw_[size_t(m)] = apvts.getRawParameterValue(pre + "_mix");
  }
  // Modulation: cached parameter pointers (the audio thread reads them every 64 samples).
  for (const auto& d : params::modDestinations()) {
    destParams_.push_back(apvts.getParameter(d));
    destRaw_.push_back(apvts.getRawParameterValue(d));
  }
  for (int m = 0; m < kMods; ++m) {
    auto raw = [&](const char* w) { return apvts.getRawParameterValue(params::modId(m, w)); };
    modRaw_[size_t(m)] = { raw("type"), raw("sync"), raw("rate"), raw("note"), raw("wave"), raw("shape"), raw("phase"),
                           raw("rndph"), raw("atk"), raw("rel"), raw("thresh"), raw("gain"), raw("model"), raw("speed"),
                           raw("curve"), raw("skew"), raw("oneshot"), raw("steps"), raw("slope"), raw("slamt"), raw("macro") };
    modBipRaw_[size_t(m)] = raw("bip");
    modRetrigRaw_[size_t(m)] = raw("retrig");
    modBox_[size_t(m)] = std::make_unique<mmfx::LatestBox<mmfx::ModData>>();
    modBox_[size_t(m)]->publish(modData_[size_t(m)]);
  }
  for (int r = 0; r < kRows; ++r) {
    rowRaw_[size_t(r)] = { apvts.getRawParameterValue(params::rowId(r, "src")), apvts.getRawParameterValue(params::rowId(r, "dst")),
                           apvts.getRawParameterValue(params::rowId(r, "amt")), apvts.getRawParameterValue(params::rowId(r, "byp")) };
    rowShown[size_t(r)].store(-1.0f);
  }
}

GrimoireProcessor::~GrimoireProcessor() {
  for (auto* prm : getParameters()) prm->removeListener(this);
}

bool GrimoireProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
  const auto out = layouts.getMainOutputChannelSet();
  const auto in = layouts.getMainInputChannelSet();
  if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono()) return false;
  // The instrument may get no audio input at all (hosts often give instruments none).
  if (in != out && !(in.isDisabled() && !edition::kCore)) return false;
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
  dryL_.assign(16384, 0.0f);
  dryR_.assign(16384, 0.0f);
  dryW_ = 0;
  wetL_.assign(maxBlock_, 0.0f);
  wetR_.assign(maxBlock_, 0.0f);
  hostRate_ = sampleRate > 0 ? sampleRate : 44100.0;
  player_.prepare(hostRate_);
  for (auto& m : mods_) m.prepare(hostRate_);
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

float GrimoireProcessor::modded(const std::atomic<float>* raw, float plain) const {
  for (int i = 0; i < nOverrides_; ++i)
    if (overrides_[size_t(i)].raw == raw) return overrides_[size_t(i)].value;
  return plain;
}

void GrimoireProcessor::pullParameters() {
  auto& s = apvts;
  // Knob values with the mod matrix applied (only float knobs can be targets).
  auto getF = [this](juce::AudioProcessorValueTreeState& st, const char* id) {
    auto* raw = st.getRawParameterValue(id);
    return nOverrides_ > 0 ? modded(raw, raw->load()) : raw->load();
  };
  chain.inputGainDb = getF(s, "in_gain");
  chain.outputGainDb = getF(s, "out_gain");
  source_ = edition::kCore ? 0 : getI(s, "in_src");  // Core: always the live input
  for (int m = 0; m < Chain::kSlots; ++m) {  // cached pointers: no strings built on the audio thread
    chain.slot[m].enabled = slotOnRaw_[size_t(m)]->load() > 0.5f;
    chain.slot[m].mix = modded(slotMixRaw_[size_t(m)], slotMixRaw_[size_t(m)]->load());
  }
  // Every slot's module (v1.1: any type in any slot), from that slot's own knobs. While a slot
  // swaps type, both the old and the new engine get their settings.
  auto fill = [&](int sl, int type) {
    const auto& raws = slotRaw_[sl][type];
    auto R = [&raws](const char* id) -> std::atomic<float>* { auto it = raws.find(id); return it != raws.end() ? it->second : nullptr; };
    auto F = [&](const char* id) { auto* raw = R(id); if (raw == nullptr) return 0.0f; return nOverrides_ > 0 ? modded(raw, raw->load()) : raw->load(); };
    auto I = [&](const char* id) { auto* raw = R(id); return raw != nullptr ? juce::roundToInt(raw->load()) : 0; };
    auto B = [&](const char* id) { auto* raw = R(id); return raw != nullptr && raw->load() > 0.5f; };
    switch (type) {
      case mmfx::MODULE_DRIVE: {
        auto& d = chain.driveAt[sl].params;
        d.algo = I("drv_algo");
        d.driveDb = F("drv_drive");
        d.character = F("drv_char");
        d.tone = F("drv_tone");
        d.outputDb = F("drv_out");
        d.envAmount = F("drv_env");
        d.envThresholdDb = F("drv_thresh");
        d.envReleaseMs = F("drv_release");
        break;
        }
      case mmfx::MODULE_FILTER: {
        auto& f = chain.filterAt[sl].params;
        f.model = I("flt_model");
        f.mode = I("flt_mode");
        f.cutoffHz = F("flt_cutoff");
        f.resonance = F("flt_res");
        f.drive = F("flt_drive");
        f.envAmount = F("flt_env");
        f.envThresholdDb = F("flt_thresh");
        f.envReleaseMs = F("flt_release");
        f.adsrAttackMs = F("flt_eatk");
        f.adsrDecayMs = F("flt_edec");
        f.adsrSustain = F("flt_esus");
        f.adsrReleaseMs = F("flt_erel");
        f.adsrAmount = F("flt_eamt");
        break;
        }
      case mmfx::MODULE_WARPS: {
        auto& w = chain.warpsAt[sl].params;
        w.carrier = I("wrp_carrier");
        w.algorithm = F("wrp_algo");
        w.timbre = F("wrp_timbre");
        w.pitch = F("wrp_pitch");
        w.inputDrive = F("wrp_level");
        w.carrierDrive = F("wrp_sclevel");
        w.followMidi = B("wrp_midi");
        w.mode = I("wrp_mode");
        w.attackMs = F("wrp_atk");
        w.releaseMs = F("wrp_rel");
        w.noteMode = I("wrp_notes");
        w.scale = resolveScale(I("wrp_scale"));
        w.octaves = I("wrp_range");
        w.variation = F("wrp_nvar");
        w.trigThresholdDb = F("wrp_tthr");
        w.trigSensitivity = F("wrp_tsens");
        w.trigHoldMs = F("wrp_thold");
        w.pulseWidth = F("wrp_pw");
        w.wtPos = F("wrp_wtpos");
        w.shape = F("wrp_shape");
        break;
        }
      case mmfx::MODULE_RINGS: {
        auto& r = chain.ringsAt[sl].params;
        r.model = I("rng_model");
        const int polys[] = { 1, 2, 4 };
        r.polyphony = polys[juce::jlimit(0, 2, I("rng_poly"))];
        r.exciter = I("rng_exciter");
        r.structure = F("rng_struct");
        r.brightness = F("rng_bright");
        r.damping = F("rng_damp");
        r.position = F("rng_pos");
        r.pitch = F("rng_pitch");
        r.inputGain = F("rng_in");
        r.followMidi = B("rng_midi");
        r.trigger = I("rng_trig");
        r.noteMode = I("rng_notes");
        r.scale = resolveScale(I("rng_scale"));
        r.octaves = I("rng_range");
        r.variation = F("rng_nvar");
        r.trigThresholdDb = F("rng_tthr");
        r.trigSensitivity = F("rng_tsens");
        r.trigHoldMs = F("rng_thold");
        r.materialA = I("rng_mata");
        r.materialB = I("rng_matb");
        r.morph = F("rng_morph");
        r.partials = F("rng_partials");
        break;
        }
      case mmfx::MODULE_GLITCH: {
        auto& g = chain.glitchAt[sl].params;
        g.style = I("sed_style");
        const int subs[] = { 6, 8, 12, 16, 24, 32 };
        g.subdivision = subs[juce::jlimit(0, 5, I("sed_subdiv"))];
        g.maxPhraseBars = I("sed_phrase");
        g.maxRepeats = I("sed_repeats");
        g.stutterChance = F("sed_stutter");
        g.stutterArea = F("sed_area");
        g.straight = F("sed_straight");
        g.rollSpeed = F("sed_speed");
        g.activity = F("sed_activity");
        g.gate = std::max(0.05f, F("sed_gate"));
        g.fadeMs = F("sed_fade");
        g.ampVar = F("sed_ampvar");
        {  // v1.6: Min / Max ends. The old single knobs (sed_pan default 0.2, sed_pitch) now only offset them (old sessions, old matrix rows).
          const float pOld = F("sed_pitch"), panOff = F("sed_pan") - 0.2f;
          g.pitchMin = juce::jlimit(-24.0f, 0.0f, std::min(0.0f, pOld) + F("sed_pmin"));
          g.pitchMax = juce::jlimit(0.0f, 24.0f, std::max(0.0f, pOld) + F("sed_pmax"));
          g.panLeft = juce::jlimit(0.0f, 1.0f, F("sed_panl") + panOff);
          g.panRight = juce::jlimit(0.0f, 1.0f, F("sed_panr") + panOff);
        }
        g.crush = F("sed_crush");
        g.comb = F("sed_comb");
        break;
        }
      default: break;
    }
  };
  for (int sl = 0; sl < Chain::kSlots; ++sl) {
    const int want = types_[size_t(sl)].load(), playing = chain.type(sl);
    fill(sl, want);
    if (playing != want) fill(sl, playing);
    chain.setType(sl, want);
  }
  freeBpm_ = getF(s, "sed_bpm");
  sedMode_ = getI(s, "sed_sync");
  forceFree_ = sedMode_ != 0;

  auto& sp = player_.params;
  static const double lens[] = { 0, 1, 2, 4, 8, 16, 32, 64, 128 };
  sp.beats = lens[juce::jlimit(0, 8, getI(s, "smp_len"))];  // old sessions only (0 = use the speed)
  sp.speed = params::loopSpeed(getI(s, "smp_spd"));
  sp.loopStart = getF(s, "smp_lstart");
  sp.loopEnd = std::max(getF(s, "smp_lend"), getF(s, "smp_lstart") + 0.0005f);
  smpMode_ = getI(s, "smp_sync");
  smpBpm_ = getF(s, "smp_bpm");
  sp.algo = getI(s, "smp_algo");
  sp.density = getF(s, "smp_density");
  sp.level = juce::Decibels::decibelsToGain(getF(s, "smp_level"));
  sp.evolve = getB(s, "smp_evolve");
  sp.evolveChance = getF(s, "smp_genamt");
  sp.evolveRange = getI(s, "smp_genrng");
  sp.scale = resolveScale(getI(s, "smp_scale"));
  sp.normalize = getB(s, "smp_norm");
  smpSync_ = smpMode_ == 0;
  rsSrc_ = getI(s, "rs_src");
  if (rsSrc_ == 1) rsSrc_ = 0;  // "Input" was dropped in v1.7
  recGridBeats_ = mmfx::Quantize::beats(getI(s, "smp_gridq"));

  chain.setOrder(getOrder());
}

void GrimoireProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
  juce::ScopedNoDenormals noDenormals;
  blocks_.fetch_add(1);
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
  mmfx::SamplePlayer::Transport st;  // sample player: synced to the DAW when it can be
  bool hostPpq = false;
  if (auto* ph = getPlayHead()) {
    if (auto pos = ph->getPosition()) {
      st.playing = pos->getIsPlaying();
      if (auto ppq = pos->getPpqPosition()) { st.ppq = *ppq; hostPpq = true; }
      if (auto bpm = pos->getBpm()) st.bpm = *bpm;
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
  // No audio input at all (hosts often give instruments none): start from silence.
  if (mainIn.getNumChannels() == 0 && getTotalNumInputChannels() == 0) mainOut.clear();

  // Optional sidechain (only used by Morphic when its carrier is "Sidechain").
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

  // Sample player: DAW sync needs tempo + position; otherwise (standalone, or
  // Sync = Free) it loops at the sample's own tempo.
  st.synced = smpSync_ && hostTempo && hostPpq;
  samplerSynced.store(st.synced);
  const bool hostRunning = st.playing && hostPpq && hostTempo;
  const double hostPpq0 = st.ppq, hostBpm0 = st.bpm;
  if (!st.synced) {
    st.playing = freePlay_.load();                 // Play / Stop buttons (or the space bar)
    st.bpm = smpMode_ == 1 ? double(smpBpm_) : 0.0;  // Free = the BPM box, Own (or no DAW) = the sample's tempo
  }
  if (auto* s = sample_.load(std::memory_order_acquire); s != playing_) {
    playing_ = s;
    if (s) player_.setSample(s->audio.getReadPointer(0), s->audio.getReadPointer(s->audio.getNumChannels() > 1 ? 1 : 0),
                             s->audio.getNumSamples(), s->rate, s);
    else player_.setSample(nullptr, nullptr, 0, 44100.0, nullptr);
  }
  player_.params.sampleBeats = playing_ ? playing_->beats.load(std::memory_order_relaxed) : 0.0;
  const bool useSample = source_ != 0 || smpW_ > 1e-4f || scW_ > 1e-4f;
  const float tLive = (source_ == 1) ? 0.0f : 1.0f;
  const float tSmp = (source_ == 1 || source_ == 2) ? 1.0f : 0.0f;
  const float tSc = (source_ == 3) ? 1.0f : 0.0f;
  const float k = 1.0f - std::exp(-1.0f / (0.01f * float(hostRate_)));  // 10 ms crossfades
  const bool ownClock = sedMode_ == 2;  // Sediment follows the sampler's clock
  bool sampleRan = false;
  double clockPpq0 = 0.0, clockBpm0 = 0.0;  // the clock (sampler, else DAW) at the start of the sub-block
  bool haveClock = false;
  // Resampler: write, and when a stop was asked for, stop exactly on the next bar line.
  auto rsWrite = [&](float* L, float* R, int len) {
    if (!rsStopReq_.load() || !recorder_.isArmed()) { recorder_.write(L, R, len); return; }
    int upto = 0;
    float barF = 0.0f;
    if (haveClock && clockBpm0 > 1.0) {
      const double barQ = ctx.barQuarters > 0.0 ? ctx.barQuarters : 4.0;
      const double inBar = std::fmod(std::max(0.0, clockPpq0), barQ);
      const double toBar = (inBar < 1e-7 || barQ - inBar < 1e-7) ? 0.0 : barQ - inBar;
      upto = int(std::ceil(toBar * 60.0 / clockBpm0 * hostRate_));
      barF = float(barQ * 60.0 / clockBpm0 * hostRate_);
    }
    if (upto >= len) { recorder_.write(L, R, len); return; }
    if (upto > 0) recorder_.write(L, R, upto);
    recorder_.disarm();
    rsBarFrames_.store(barF);
    rsStopped_.store(true);
  };

  // Recording the live input into the sampler: starts / stops on the grid of the clock.
  auto recWrite = [&](const float* L, const float* R, int len) {
    // The clock: the sampler's or the DAW's; with neither, Play (space) runs a free one.
    bool run = haveClock && clockBpm0 > 1.0;
    // Is that the DAW's clock? Then its tempo is the take's tempo.
    const bool dawClock = run && (st.synced || (hostRunning && !(useSample && st.playing)));
    double ppq = clockPpq0, bpm = clockBpm0;
    if (!run && !st.synced && freePlay_.load()) {
      run = true;
      bpm = smpMode_ == 1 ? double(smpBpm_) : (clockBpm0 > 1.0 ? clockBpm0 : 120.0);
      ppq = recFreePpq_;
      recFreePpq_ += double(len) / hostRate_ * bpm / 60.0;
    } else if (!run) {
      recFreePpq_ = 0.0;
    }
    const bool wasRun = recWasRunning_;
    recWasRunning_ = run;
    int state = recState_.load();
    if (state == REC_IDLE) return;
    const double grid = std::max(1.0 / 128.0, recGridBeats_);
    auto toGrid = [&]() {
      const double in = std::fmod(std::max(0.0, ppq), grid);
      const double to = (in < 1e-7 || grid - in < 1e-7) ? 0.0 : grid - in;
      return int(std::ceil(to * 60.0 / bpm * hostRate_));
    };
    int from = 0, to = len;
    if (state == REC_ARMED) {
      if (!run) return;
      if (wasRun) { from = toGrid(); if (from >= len) return; }  // playing: the next grid line
      int expect = REC_ARMED;
      if (!recState_.compare_exchange_strong(expect, REC_RECORDING)) return;  // cancelled meanwhile
      recPos_.store(0);
      recBpm_ = float(bpm);
      recDaw_.store(dawClock);
      state = REC_RECORDING;
    }
    // The transport stopped while recording: the take ends here.
    if (state == REC_RECORDING && !run) { recDone_.store(true); recState_.store(REC_IDLE); return; }
    bool finish = false;
    if (state == REC_STOPPING) {
      if (!run) { to = from; finish = true; }
      else { const int k = toGrid(); if (k < len) { to = std::max(from, k); finish = true; } }
    }
    int pos = recPos_.load();
    const int cap = int(recL_.size());
    const int count = std::max(0, std::min(to - from, cap - pos));
    if (count > 0) {
      std::copy(L + from, L + from + count, recL_.data() + pos);
      std::copy(R + from, R + from + count, recR_.data() + pos);
      pos += count;
      recPos_.store(pos);
    }
    if (pos >= cap) finish = true;  // full
    if (finish) { recDone_.store(true); recState_.store(REC_IDLE); }
  };

  // Modulation runs in steps of 64 samples (about 1.4 ms) whenever a modulator is on.
  bool anyMod = false;
  for (auto& mr : modRaw_) anyMod = anyMod || mr.type->load() > 0.5f;
  if (!anyMod && nOverrides_ > 0) { nOverrides_ = 0; pullParameters(); }
  if (!anyMod) for (auto& rs : rowShown) rs.store(-1.0f, std::memory_order_relaxed);
  const int step = anyMod ? std::min(maxBlock_, 64) : maxBlock_;
  const bool transportExists = hostPpq || (useSample && playing_ != nullptr);
  // The sampler's tempo (Free = its BPM box, Own = the sample's own tempo, 120 with no sample).
  double samplerBpm = 120.0;
  if (smpMode_ == 1) samplerBpm = std::max(20.0, double(smpBpm_));
  else if (playing_ != nullptr && playing_->audio.getNumSamples() > 0) {
    const double beats = playing_->beats.load(std::memory_order_relaxed);
    if (beats > 0.0) samplerBpm = std::max(20.0, beats * 60.0 / (double(playing_->audio.getNumSamples()) / playing_->rate));
  }

  int len = 0;
  for (int off = 0; off < n; off += len) {
    len = std::min(step, n - off);
    float* L = l + off;
    float* R = r ? r + off : nullptr;
    if (!R) { std::copy(L, L + len, scR.data()); R = scR.data(); }
    // The musical clock for this sub-block: the sampler's when it plays, else the DAW's.
    sampleRan = false;
    if (useSample && (st.synced || st.playing)) {
      haveClock = st.playing;
      clockPpq0 = st.synced ? st.ppq + double(off) / hostRate_ * st.bpm / 60.0 : player_.clockNow();
      clockBpm0 = st.synced ? st.bpm : player_.clockBpm();
    } else if (!edition::kCore && !st.synced) {
      // v1.3: the instrument without a DAW clock (standalone, or Sync = Free / Own): the sampler's clock leads
      // even when the sample isn't in the sound (Live input), so synced modulators follow its tempo.
      haveClock = st.playing;
      if (!haveClock) idleClockPpq_ = 0.0;  // Play starts from the top, like the sampler
      clockPpq0 = idleClockPpq_;
      clockBpm0 = samplerBpm;
      if (haveClock) idleClockPpq_ += double(len) / hostRate_ * samplerBpm / 60.0;
    } else {
      haveClock = hostRunning;
      clockPpq0 = hostPpq0 + double(off) / hostRate_ * hostBpm0 / 60.0;
      clockBpm0 = hostBpm0;
    }
    if (anyMod) {
      mmfx::ModClock mc;
      if (haveClock && clockBpm0 > 1.0) { mc.running = true; mc.ppq = clockPpq0; mc.bpm = clockBpm0; }
      else {
        mc.running = false;
        mc.bpm = (!edition::kCore && !st.synced) ? samplerBpm : (ctx.bpm > 1.0 ? ctx.bpm : 120.0);
        mc.ppq = 0.0;
      }
      // Stopped (the DAW, or the sampler's Play): the modulators stand still, and start from
      // their Phase again when it plays. With no transport at all (live input only) they run.
      const bool paused = transportExists && !haveClock;
      const bool restart = !paused && modWasPaused_;
      modWasPaused_ = paused;
      runModulation(len, mc, ctx.noteOn && off == 0, restart, paused);
      pullParameters();
    }
    recWrite(L, R, len);                  // sampler recording: the live input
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
      mmfx::SamplePlayer::Transport tc = st;
      tc.ppq = st.ppq + double(off) / hostRate_ * st.bpm / 60.0;
      player_.process(smpL.data(), smpR.data(), len, tc, mapBox_);
      sampleRan = true;
      if (!st.synced) { clockPpq0 = player_.clockPpq(); clockBpm0 = player_.clockBpm(); haveClock = st.playing; }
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
    if (rsSrc_ == 2) {  // resampler: the sampler alone, dry (no live input, no modules)
      if (!sampleRan) { std::fill(smpL.begin(), smpL.begin() + len, 0.0f); std::fill(smpR.begin(), smpR.begin() + len, 0.0f); }
      rsWrite(smpL.data(), smpR.data(), len);
    }
    if (!dryL_.empty()) {  // remember what goes into the chain (for Wet resampling)
      const int sz = int(dryL_.size());
      for (int i = 0; i < len; ++i) { dryL_[size_t(dryW_)] = L[i]; dryR_[size_t(dryW_)] = R[i]; dryW_ = (dryW_ + 1) % sz; }
    }
    if (sideL || scW_ > 1e-4f) {
      c.sideL = scL.data();
      c.sideR = sc2R.data();
    }
    if (ownClock && sampleRan) {  // Sediment "Own": the sampler's tempo and position
      c.bpm = clockBpm0;
      c.ppq = clockPpq0;
      c.playing = player_.clockRunning();
      if (off == 0) activeBpm.store(float(clockBpm0));
    }
    if (anyMod) for (auto& m : mods_) m.listen(L, R, len);  // envelope followers hear the chain input
    chain.process(L, R, len, c);
    if (rsSrc_ == 0) rsWrite(L, R, len);  // resampler: what Recursive plays
    else if (rsSrc_ == 3 && !dryL_.empty()) {  // resampler: only what the modules add (output minus the delayed dry signal)
      const int sz = int(dryL_.size());
      const int lat = std::min(sz - len - 1, latencySamples.load());
      for (int i = 0; i < len; ++i) {
        int rp = dryW_ - len + i - lat;
        rp = ((rp % sz) + sz) % sz;
        wetL_[size_t(i)] = L[i] - dryL_[size_t(rp)];
        wetR_[size_t(i)] = R[i] - dryR_[size_t(rp)];
      }
      rsWrite(wetL_.data(), wetR_.data(), len);
    }
    if (!r) for (int i = 0; i < len; ++i) L[i] = 0.5f * (L[i] + R[i]);
  }

  // Audition (file browser preview): straight to the output, after the effects.
  audBusy_.store(true);
  if (auto* a = audition_.load(); a != audPlaying_) { audPlaying_ = a; audPos_ = 0.0; audFade_ = 0.0f; }
  if (audPlaying_ != nullptr) {
    const auto& ab = audPlaying_->audio;
    const int len = ab.getNumSamples();
    const float* al = ab.getReadPointer(0);
    const float* ar = ab.getReadPointer(ab.getNumChannels() > 1 ? 1 : 0);
    const double step = audPlaying_->rate / hostRate_;
    const float fadeStep = 1.0f / float(0.004 * hostRate_);
    for (int i = 0; i < n && audPos_ < double(len - 1); ++i) {
      const int p = int(audPos_);
      const float f = float(audPos_ - p);
      audFade_ = std::min(1.0f, audFade_ + fadeStep);
      const float tail = std::min(1.0f, float(double(len - 1) - audPos_) * fadeStep);
      const float g = audFade_ * tail * 0.9f;
      const float vl = (al[p] + f * (al[p + 1] - al[p])) * g, vr = (ar[p] + f * (ar[p + 1] - ar[p])) * g;
      l[i] += r ? vl : 0.5f * (vl + vr);
      if (r) r[i] += vr;
      audPos_ += step;
    }
    auditionPos.store(float(audPos_ / std::max(1, len)));
  }
  // Resampler pre-listen: plays the capture from where it was pressed, only while held.
  if (scrubOn_.load()) {
    audBusy_.store(true);
    if (scrubOn_.load() && capture_.getNumSamples() > 2) {
      const double rq = scrubReq_.exchange(-1.0);
      if (rq >= 0.0) { scrubPos_ = rq; scrubFade_ = 0.0f; }
      const int len = capture_.getNumSamples();
      const float* al = capture_.getReadPointer(0);
      const float* ar = capture_.getReadPointer(capture_.getNumChannels() > 1 ? 1 : 0);
      const double step = captureRate_ / hostRate_;
      const float fadeStep = 1.0f / float(0.004 * hostRate_);
      for (int i = 0; i < n && scrubPos_ < double(len - 1); ++i) {
        const int p = int(scrubPos_);
        const float f = float(scrubPos_ - p);
        scrubFade_ = std::min(1.0f, scrubFade_ + fadeStep);
        const float g = scrubFade_ * 0.9f;
        const float vl = (al[p] + f * (al[p + 1] - al[p])) * g, vr = (ar[p] + f * (ar[p + 1] - ar[p])) * g;
        l[i] += r ? vl : 0.5f * (vl + vr);
        if (r) r[i] += vr;
        scrubPos_ += step;
      }
      scrubPos.store(float(scrubPos_));
    }
    audBusy_.store(false);
  }

  for (int ch = numCh; ch < buffer.getNumChannels(); ++ch) buffer.clear(ch, 0, n);
}

// ---- Undo / redo ----------------------------------------------------------------
// Every knob/menu/button change made by hand (a "gesture") becomes one undo step,
// as do module re-orders and every slice edit. DAW automation is not recorded.

namespace {
struct ParamAction : juce::UndoableAction {
  ParamAction(juce::RangedAudioParameter& p, float from, float to) : prm(p), a(from), b(to) {}
  bool perform() override { set(b); return true; }
  bool undo() override { set(a); return true; }
  void set(float v) { prm.beginChangeGesture(); prm.setValueNotifyingHost(v); prm.endChangeGesture(); }
  int getSizeInUnits() override { return 1; }
  juce::RangedAudioParameter& prm;
  float a, b;
};
struct OrderAction : juce::UndoableAction {
  using O = std::array<int, Chain::kSlots>;
  OrderAction(GrimoireProcessor& p, O from, O to) : proc(p), a(from), b(to) {}
  bool perform() override { proc.setOrder(b); return true; }
  bool undo() override { proc.setOrder(a); return true; }
  int getSizeInUnits() override { return 1; }
  GrimoireProcessor& proc;
  O a, b;
};
struct SliceAction : juce::UndoableAction {
  SliceAction(GrimoireProcessor& p, const mmfx::SliceMap& from, const mmfx::SliceMap& to)
      : proc(p), a(std::make_unique<mmfx::SliceMap>(from)), b(std::make_unique<mmfx::SliceMap>(to)) {}
  bool perform() override { proc.setSliceMap(*b); return true; }
  bool undo() override { proc.setSliceMap(*a); return true; }
  int getSizeInUnits() override { return 20; }
  GrimoireProcessor& proc;
  std::unique_ptr<mmfx::SliceMap> a, b;
};
// Loading, replacing or removing the sample (with its slices).
struct SampleAction : juce::UndoableAction {
  using S = std::shared_ptr<GrimoireProcessor::LoadedSample>;
  SampleAction(GrimoireProcessor& p, S fromS, const mmfx::SliceMap& fromM, S toS, const mmfx::SliceMap& toM)
      : proc(p), sa(std::move(fromS)), sb(std::move(toS)),
        ma(std::make_unique<mmfx::SliceMap>(fromM)), mb(std::make_unique<mmfx::SliceMap>(toM)) {}
  bool perform() override { proc.installSample(sb, *mb); return true; }
  bool undo() override { proc.installSample(sa, *ma); return true; }
  int getSizeInUnits() override { return 20000; }  // keeps only a few samples in the history (memory)
  GrimoireProcessor& proc;
  S sa, sb;
  std::unique_ptr<mmfx::SliceMap> ma, mb;
};
}  // namespace

void GrimoireProcessor::parameterGestureChanged(int index, bool starting) {
  if (!juce::MessageManager::existsAndIsCurrentThread() || undoing_) return;
  auto* p = dynamic_cast<juce::RangedAudioParameter*>(getParameters()[index]);
  if (p == nullptr) return;
  if (starting) { gestureStart_[index] = p->getValue(); return; }
  auto it = gestureStart_.find(index);
  if (it == gestureStart_.end()) return;
  const float from = it->second, to = p->getValue();
  gestureStart_.erase(it);
  if (std::abs(from - to) < 1e-6f) return;
  undoManager.beginNewTransaction(p->getName(64));
  undoManager.perform(new ParamAction(*p, from, to));
}

struct TypeAction : juce::UndoableAction {
  using T = std::array<int, Chain::kSlots>;
  TypeAction(GrimoireProcessor& p, T from, T to) : proc(p), a(from), b(to) {}
  bool perform() override { proc.setTypes(b); return true; }
  bool undo() override { proc.setTypes(a); return true; }
  int getSizeInUnits() override { return 1; }
  GrimoireProcessor& proc;
  T a, b;
};

void GrimoireProcessor::changeType(int slot, int type) {
  if (slot < 0 || slot >= Chain::kSlots || type < 0 || type >= mmfx::MODULE_COUNT) return;
  auto before = getTypes(), after = before;
  after[size_t(slot)] = type;
  if (before == after) return;
  undoManager.beginNewTransaction("Module type");
  undoManager.perform(new TypeAction(*this, before, after));
}

std::array<int, Chain::kSlots> GrimoireProcessor::getTypes() const {
  std::array<int, Chain::kSlots> t;
  for (int i = 0; i < Chain::kSlots; ++i) t[size_t(i)] = types_[size_t(i)].load();
  return t;
}

void GrimoireProcessor::setTypes(const std::array<int, Chain::kSlots>& types) {
  for (int v : types) if (v < 0 || v >= mmfx::MODULE_COUNT) return;
  juce::StringArray parts;
  bool changed = false;
  for (int i = 0; i < Chain::kSlots; ++i) {
    changed = changed || types_[size_t(i)].load() != types[size_t(i)];
    types_[size_t(i)].store(types[size_t(i)]);
    parts.add(juce::String(types[size_t(i)]));
  }
  apvts.state.setProperty("types", parts.joinIntoString(","), nullptr);
  if (changed) typesVersion.fetch_add(1);
}

// Sessions from before v1.1 have no "types": every slot holds its own type, as before.
void GrimoireProcessor::loadTypesFromState() {
  auto parts = juce::StringArray::fromTokens(apvts.state.getProperty("types").toString(), ",", "");
  std::array<int, Chain::kSlots> t = Chain::defaultTypes();
  if (parts.size() == Chain::kSlots)
    for (int i = 0; i < Chain::kSlots; ++i) t[size_t(i)] = parts[i].getIntValue();
  setTypes(t);
}

void GrimoireProcessor::changeOrder(const std::array<int, Chain::kSlots>& order) {
  auto before = getOrder();
  if (before == order) return;
  undoManager.beginNewTransaction("Module order");
  undoManager.perform(new OrderAction(*this, before, order));
}

// A modulator's output with its Unipolar / Bipolar switch applied: 0..1 or -1..1.
float GrimoireProcessor::polarised(int m) const {
  const auto& mod = mods_[size_t(m)];
  const float v = mod.value();
  const bool natural = mmfx::Modulator::bipolar(mod.params.type);
  const bool want = modBipRaw_[size_t(m)] != nullptr && modBipRaw_[size_t(m)]->load() > 0.5f;
  if (natural && !want) return 0.5f + 0.5f * v;
  if (!natural && want) return 2.0f * v - 1.0f;
  return v;
}

int GrimoireProcessor::freeModRow() const {
  for (int r = 0; r < kRows; ++r)
    if (juce::roundToInt(rowRaw_[size_t(r)].src->load()) == 0 && juce::roundToInt(rowRaw_[size_t(r)].dst->load()) == 0) return r;
  return -1;
}

void GrimoireProcessor::setModRow(int r, int src, int dst, float amount, const juce::String& undoName) {
  if (r < 0 || r >= kRows) return;
  undoManager.beginNewTransaction(undoName);
  const juce::ScopedValueSetter<bool> quiet(undoing_, true);  // one undo step, not three
  auto set = [&](const char* what, float plain) {
    if (auto* p = apvts.getParameter(params::rowId(r, what))) {
      const float to = p->convertTo0to1(plain), from = p->getValue();
      if (std::abs(to - from) > 1e-7f) undoManager.perform(new ParamAction(*p, from, to));
    }
  };
  set("src", float(src));
  set("dst", float(dst));
  set("amt", amount);
  if (src == 0 && dst == 0) set("byp", 0.0f);  // a removed row is not bypassed any more
}

bool GrimoireProcessor::undo() { const juce::ScopedValueSetter<bool> s(undoing_, true); return undoManager.undo(); }
bool GrimoireProcessor::redo() { const juce::ScopedValueSetter<bool> s(undoing_, true); return undoManager.redo(); }

// ---- Sample player: slices --------------------------------------------------------

void GrimoireProcessor::setSliceMap(const mmfx::SliceMap& m) {
  *editMap_ = m;
  mapBox_.publish(*editMap_);
  writeSlicesToState();
}

void GrimoireProcessor::previewSliceMap(const mmfx::SliceMap& m) { setSliceMap(m); }

void GrimoireProcessor::commitSliceEdit(const mmfx::SliceMap& before, const mmfx::SliceMap& after,
                                        const juce::String& name) {
  undoManager.beginNewTransaction(name);
  undoManager.perform(new SliceAction(*this, before, after));
}

void GrimoireProcessor::editSlices(const juce::String& name, const std::function<void(mmfx::SliceMap&)>& fn) {
  auto before = std::make_unique<mmfx::SliceMap>(*editMap_);
  auto after = std::make_unique<mmfx::SliceMap>(*editMap_);
  fn(*after);
  commitSliceEdit(*before, *after, name);
}

void GrimoireProcessor::reslice() { sliceSample(getI(apvts, "smp_slmode") == 1, {}); }

void GrimoireProcessor::finishMap(mmfx::SliceMap& m) const {
  auto* s = sampleOwned_.get();
  if (!s) return;
  m.sampleId = s;
  mmfx::SamplePlayer::computeNorm(s->audio.getReadPointer(0),
                                  s->audio.getReadPointer(s->audio.getNumChannels() > 1 ? 1 : 0), m);
}

// Cut lists in timeline frames for the given timeline ranges.
std::vector<int> GrimoireProcessor::cutsFor(bool quantized, const std::vector<std::pair<int, int>>& ranges,
                                            const mmfx::SliceMap& cur) {
  std::vector<int> cuts;
  auto* s = sampleOwned_.get();
  if (s == nullptr) return cuts;
  const int len = s->audio.getNumSamples();
  if (quantized) {
    const double step = mmfx::Quantize::beats(getI(apvts, "smp_slq"));
    const float scatter = getF(apvts, "smp_scatter");
    for (auto [a, b] : ranges) {
      auto c = mmfx::SamplePlayer::gridCuts(a, b, len, currentBeats(), step, scatter,
                                            juce::Random::getSystemRandom().nextInt() | 1);
      cuts.insert(cuts.end(), c.begin(), c.end());
    }
    return cuts;
  }
  // Hits are found in the audio; a moved slot's hits are mapped to where that audio plays now.
  const float* L = s->audio.getReadPointer(0);
  const float* R = s->audio.getReadPointer(s->audio.getNumChannels() > 1 ? 1 : 0);
  const auto hits = mmfx::SamplePlayer::hitCuts(L, R, len, s->rate, getF(apvts, "smp_slsens"));
  for (int k = 0; k < cur.count; ++k) {
    const int t0 = cur.start[k], L0 = cur.len(k), s0 = cur.src[k];
    for (int h : hits) {
      if (h <= s0 || h >= s0 + L0) continue;
      const int t = cur.reverse[k] ? t0 + (s0 + L0 - h) : t0 + (h - s0);
      for (auto [a, b] : ranges)
        if (t > a && t < b) { cuts.push_back(t); break; }
    }
  }
  return cuts;
}

void GrimoireProcessor::sliceSample(bool quantized, const std::set<int>& slots,
                                    const std::vector<std::pair<int, int>>& extraRanges) {
  auto* s = sampleOwned_.get();
  if (s == nullptr) return;
  const int len = s->audio.getNumSamples();
  const auto cur = *editMap_;
  const char* name = quantized ? "Slice to quantize" : "Slice at hits";
  std::vector<std::pair<int, int>> ranges = extraRanges;
  for (int k : slots) if (k >= 0 && k < cur.count) ranges.push_back({ cur.start[k], cur.start[k + 1] });
  if (ranges.empty()) {
    // Everything: a fresh cut of the whole sample (edits and moves reset).
    auto cuts = cutsFor(quantized, { { 0, len } }, [&] { mmfx::SliceMap w; w.initWhole(len); return w; }());
    cuts.push_back(0);
    editSlices(name, [&](mmfx::SliceMap& m) {
      mmfx::SamplePlayer::setCuts(m, len, cuts);
      finishMap(m);
    });
    return;
  }
  // Only the chosen parts: add cuts there, keeping everything else (and their edits).
  auto cuts = cutsFor(quantized, ranges, cur);
  for (auto [a, b] : ranges) { cuts.push_back(a); cuts.push_back(b); }
  editSlices(name, [&](mmfx::SliceMap& m) {
    for (int c : cuts) m.cutAt(c);
    finishMap(m);
  });
}

std::vector<int> GrimoireProcessor::cutRanges(mmfx::SliceMap& m, const std::vector<std::pair<int, int>>& ranges) {
  for (auto [a, b] : ranges) { m.cutAt(a); m.cutAt(b); }
  std::vector<int> slots;
  for (int k = 0; k < m.count; ++k)
    for (auto [a, b] : ranges)
      if (m.start[k] >= a && m.start[k + 1] <= b) { slots.push_back(k); break; }
  return slots;
}

void GrimoireProcessor::removeSilences(const std::vector<int>& positions) {
  auto* s = sampleOwned_.get();
  if (s == nullptr || editMap_->count <= 0) return;
  bool silent[mmfx::SliceMap::kMax] = {};
  mmfx::SamplePlayer::findSilent(s->audio.getReadPointer(0),
                                 s->audio.getReadPointer(s->audio.getNumChannels() > 1 ? 1 : 0), *editMap_,
                                 getF(apvts, "smp_slsens"), silent);
  editSlices("Remove silences", [&](mmfx::SliceMap& m) {
    for (int k : positions)
      if (k >= 0 && k < m.count && silent[k]) m.mute[k] = true;
  });
}

int GrimoireProcessor::countSilent(const std::vector<int>& positions) {
  auto* s = sampleOwned_.get();
  if (s == nullptr || editMap_->count <= 0) return 0;
  bool silent[mmfx::SliceMap::kMax] = {};
  mmfx::SamplePlayer::findSilent(s->audio.getReadPointer(0),
                                 s->audio.getReadPointer(s->audio.getNumChannels() > 1 ? 1 : 0), *editMap_,
                                 getF(apvts, "smp_slsens"), silent);
  int n = 0;
  for (int k : positions) if (k >= 0 && k < editMap_->count && silent[k]) ++n;
  return n;
}

double GrimoireProcessor::currentBeats() const {
  static const double lens[] = { 0, 1, 2, 4, 8, 16, 32, 64, 128 };
  const int li = juce::jlimit(0, 8, juce::roundToInt(apvts.getRawParameterValue("smp_len")->load()));
  if (lens[li] > 0) return lens[li];
  const double speed = params::loopSpeed(juce::roundToInt(apvts.getRawParameterValue("smp_spd")->load()));
  return sampleBeats() / speed;
}

double GrimoireProcessor::sampleBeats() const {
  auto* s = sampleOwned_.get();
  if (s == nullptr) return 4.0;
  const double b = s->beats.load();
  return b > 0.0 ? b : mmfx::SamplePlayer::autoBeats(s->audio.getNumSamples(), s->rate);
}

double GrimoireProcessor::ownTempo() const {
  auto* s = sampleOwned_.get();
  return s ? sampleBeats() * 60.0 / (double(s->audio.getNumSamples()) / s->rate) : 0.0;
}

int GrimoireProcessor::tempoSource() const {
  auto* s = sampleOwned_.get();
  return s ? s->tempoSource.load() : 0;
}

void GrimoireProcessor::writeTempoToState() {
  auto* s = sampleOwned_.get();
  apvts.state.setProperty("sampleBeats", s ? s->beats.load() : 0.0, nullptr);
  apvts.state.setProperty("sampleTempoSource", s ? s->tempoSource.load() : 0, nullptr);
}

void GrimoireProcessor::applySampleTempo(LoadedSample* s, double beats, int source) {
  if (s == nullptr) return;
  s->beats.store(beats);
  s->tempoSource.store(source);
  if (s == sampleOwned_.get()) writeTempoToState();
}

namespace {
struct TempoAction : juce::UndoableAction {
  TempoAction(GrimoireProcessor& p, std::shared_ptr<GrimoireProcessor::LoadedSample> s, double b0, int s0, double b1, int s1)
      : proc(p), smp(std::move(s)), beatsA(b0), beatsB(b1), srcA(s0), srcB(s1) {}
  bool perform() override { proc.applySampleTempo(smp.get(), beatsB, srcB); return true; }
  bool undo() override { proc.applySampleTempo(smp.get(), beatsA, srcA); return true; }
  int getSizeInUnits() override { return 1; }
  GrimoireProcessor& proc;
  std::shared_ptr<GrimoireProcessor::LoadedSample> smp;
  double beatsA, beatsB;
  int srcA, srcB;
};
}  // namespace

void GrimoireProcessor::setSampleTempo(double bpm) {
  auto s = sampleOwned_;
  if (!s || bpm < 20.0) return;
  // A typed tempo is taken as it is (no snapping to whole beats).
  const double beats = double(s->audio.getNumSamples()) / s->rate * bpm / 60.0;
  if (std::abs(beats - s->beats.load()) < 1e-6) return;
  undoManager.beginNewTransaction("Sample tempo");
  undoManager.perform(new TempoAction(*this, s, s->beats.load(), s->tempoSource.load(), beats, mmfx::TempoGuess::EDITED));
}

const juce::AudioBuffer<float>* GrimoireProcessor::getSampleAudio(double& rate) const {
  auto* s = sampleOwned_.get();
  if (!s) return nullptr;
  rate = s->rate;
  return &s->audio;
}

void GrimoireProcessor::writeSlicesToState() {
  auto tree = apvts.state.getOrCreateChildWithName("SLICES", nullptr);
  const auto& m = *editMap_;
  juce::StringArray st, ord, rev, pit, str, ret, mut, srcs;
  for (int i = 0; i < m.count; ++i) {
    mut.add(m.mute[i] ? "1" : "0");
    srcs.add(juce::String(m.src[i]));
    st.add(juce::String(m.start[i])); ord.add(juce::String(i)); rev.add(m.reverse[i] ? "1" : "0");
    pit.add(juce::String(m.pitch[i], 2)); str.add(juce::String(m.stretch[i], 3)); ret.add(juce::String(m.retrig[i], 5));
  }
  tree.setProperty("length", m.length, nullptr);
  tree.setProperty("start", st.joinIntoString(","), nullptr);
  tree.setProperty("src", srcs.joinIntoString(","), nullptr);
  tree.setProperty("order", ord.joinIntoString(","), nullptr);
  tree.setProperty("reverse", rev.joinIntoString(","), nullptr);
  tree.setProperty("pitch", pit.joinIntoString(","), nullptr);
  tree.setProperty("stretch", str.joinIntoString(","), nullptr);
  tree.setProperty("retrig", ret.joinIntoString(","), nullptr);
  tree.setProperty("mute", mut.joinIntoString(","), nullptr);
}

bool GrimoireProcessor::readSlicesFromState(const juce::ValueTree& tree) {
  auto* s = sampleOwned_.get();
  if (!s || !tree.isValid() || int(tree.getProperty("length")) != s->audio.getNumSamples()) return false;
  auto list = [&](const char* id) { return juce::StringArray::fromTokens(tree.getProperty(id).toString(), ",", ""); };
  auto st = list("start"), ord = list("order"), rev = list("reverse"), pit = list("pitch"), str = list("stretch"),
       ret = list("retrig"), mut = list("mute"), srcs = list("src");
  const int n = st.size();
  if (n < 1 || n > mmfx::SliceMap::kMax || ord.size() != n) return false;
  auto m = std::make_unique<mmfx::SliceMap>();
  m->resetEdits();
  m->sampleId = s;
  m->length = s->audio.getNumSamples();
  m->count = n;
  const bool newFormat = srcs.size() == n;
  for (int i = 0; i < n; ++i) m->start[i] = juce::jlimit(0, m->length - 1, st[i].getIntValue());
  m->start[n] = m->length;
  for (int i = 0; i < n; ++i) {
    // Old sessions: slot i played slice order[i] (its audio and its edits).
    const int j = newFormat ? i : juce::jlimit(0, n - 1, ord[i].getIntValue());
    m->src[i] = newFormat ? juce::jlimit(0, m->length - 1, srcs[i].getIntValue()) : m->start[j];
    m->reverse[i] = rev[j] == "1";
    m->pitch[i] = juce::jlimit(-24.0f, 24.0f, pit[j].getFloatValue());
    m->stretch[i] = str[j].isEmpty() ? 1.0f : juce::jlimit(0.25f, 4.0f, str[j].getFloatValue());
    m->retrig[i] = juce::jmax(0.0f, ret[j].getFloatValue());
    m->mute[i] = j < mut.size() && mut[j] == "1";
  }
  finishMap(*m);
  setSliceMap(*m);
  return true;
}

juce::File GrimoireProcessor::exportSlot(int position) {
  auto* s = sampleOwned_.get();
  if (!s || position < 0 || position >= editMap_->count) return {};
  const double sr = getSampleRate() > 0 ? getSampleRate() : 44100.0;
  auto player = std::make_unique<mmfx::SamplePlayer>();
  auto box = std::make_unique<mmfx::SliceMapBox>();
  box->publish(*editMap_);
  player->prepare(sr);
  player->params = player_.params;
  player->params.density = 1.0f;
  player->params.evolve = false;
  player->params.loopStart = 0.0;  // the slot itself, wherever the loop is
  player->params.loopEnd = 1.0;
  player->setSample(s->audio.getReadPointer(0), s->audio.getReadPointer(s->audio.getNumChannels() > 1 ? 1 : 0),
                    s->audio.getNumSamples(), s->rate, s);
  const double beats = currentBeats();
  const double b0 = editMap_->slotBeat(position, beats), b1 = editMap_->slotBeat(position + 1, beats);
  mmfx::SamplePlayer::Transport t;
  t.synced = true; t.playing = true;
  // Rendered at the tempo it plays at now (the DAW's when synced, else the sample's own).
  const double natural = ownTempo();
  t.bpm = (smpSync_ && hostHasTempo.load()) ? double(hostBpm.load()) : natural;
  const int body = juce::jmax(32, int((b1 - b0) * 60.0 / t.bpm * sr));
  const int total = body + int(0.004 * sr);  // + the release fade
  juce::AudioBuffer<float> out(2, total);
  const int block = 512;
  int off = 0;
  while (off < total) {
    int n = std::min(block, total - off);
    if (off < body && off + n > body) n = body - off;  // stop exactly at the slot end
    t.ppq = b0 + double(off) / sr * t.bpm / 60.0;
    t.playing = off < body;
    player->process(out.getWritePointer(0, off), out.getWritePointer(1, off), n, t, *box);
    off += n;
  }
  auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("Recursive Slices");
  dir.createDirectory();
  auto file = dir.getNonexistentChildFile(juce::File(s->path).getFileNameWithoutExtension() + " slice " +
                                              juce::String(position + 1), ".wav", false);
  juce::WavAudioFormat wav;
  if (auto stream = std::make_unique<juce::FileOutputStream>(file); stream->openedOk()) {
    std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(stream.get(), sr, 2, 24, {}, 0));
    if (w) {
      stream.release();
      w->writeFromAudioSampleBuffer(out, 0, total);
      return file;
    }
  }
  return {};
}

// ---- Rolling resampler -------------------------------------------------------------

int GrimoireProcessor::resampleSeconds() const {
  static const int secs[] = { 11, 30, 60, 120, 300, 660 };
  return secs[juce::jlimit(0, 5, juce::roundToInt(apvts.getRawParameterValue("rs_len")->load()))];
}

void GrimoireProcessor::setResampling(bool on) {
  if (on) {
    if (recorder_.isArmed()) recorder_.stop();
    rsStopReq_.store(false);
    rsStopped_.store(false);
    resampleFrames_ = 0;
    const double sr = getSampleRate() > 0 ? getSampleRate() : 44100.0;
    recorder_.allocate(int(sr * resampleSeconds()));  // up to ~250 MB for 11 min at 48 kHz
    captureRate_ = sr;
    recorder_.start();
    return;
  }
  if (!recorder_.isArmed() || rsStopReq_.load()) return;
  // Stop on the next bar line (the audio thread does it), so the take is in time.
  rsStopped_.store(false);
  rsBarFrames_.store(0.0f);
  rsStopReq_.store(true);
  rsStopAsked_ = juce::Time::getMillisecondCounter();
}

bool GrimoireProcessor::pollResampleStop() {
  if (!rsStopReq_.load()) return false;
  const bool timedOut = juce::Time::getMillisecondCounter() - rsStopAsked_ > 12000;  // no audio running
  if (!rsStopped_.load() && !timedOut) return false;
  recorder_.stop();
  rsStopReq_.store(false);
  rsStopped_.store(false);
  const int n = recorder_.recorded();
  juce::AudioBuffer<float> all(2, std::max(1, n));
  if (n > 0) recorder_.copyOut(all.getWritePointer(0), all.getWritePointer(1));
  // Keep whole bars only (it ended on a bar line, so it also starts on one).
  const double bar = rsBarFrames_.load();
  int keep = n;
  if (bar > 64.0 && n > bar) keep = int(std::floor(double(n) / bar) * bar + 0.5);
  keep = juce::jlimit(0, n, keep);
  capture_.setSize(2, keep);
  for (int ch = 0; ch < 2; ++ch) capture_.copyFrom(ch, 0, all, ch, n - keep, keep);
  recorder_.allocate(0);  // give the memory back
  return true;
}

juce::File GrimoireProcessor::resampleFolder() {
  return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Recursive").getChildFile("Resamples");
}

juce::File GrimoireProcessor::writeCapture(int start, int end, juce::File target) {
  start = juce::jlimit(0, capture_.getNumSamples(), start);
  end = juce::jlimit(start, capture_.getNumSamples(), end);
  if (end - start < 16) return {};
  if (target == juce::File()) {
    auto dir = resampleFolder();
    dir.createDirectory();
    target = dir.getNonexistentChildFile("Resample " + juce::Time::getCurrentTime().formatted("%Y-%m-%d %H-%M-%S"), ".wav", false);
  }
  target.deleteFile();
  juce::WavAudioFormat wav;
  if (auto stream = std::make_unique<juce::FileOutputStream>(target); stream->openedOk()) {
    std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(stream.get(), captureRate_, 2, 24, {}, 0));
    if (w) {
      stream.release();
      w->writeFromAudioSampleBuffer(capture_, start, end - start);
      return target;
    }
  }
  return {};
}

juce::String GrimoireProcessor::sampleFormats() { return "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3"; }

std::shared_ptr<GrimoireProcessor::LoadedSample> GrimoireProcessor::readAudioFile(const juce::File& file,
                                                                                  juce::String& error, double maxSeconds) {
  juce::AudioFormatManager fm;
  fm.registerBasicFormats();
  std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(file));
  if (reader == nullptr) { error = "Can't read " + file.getFileName() + " (try WAV, AIFF or FLAC)."; return nullptr; }
  const double rate = reader->sampleRate > 0 ? reader->sampleRate : 44100.0;
  const int len = int(std::min<juce::int64>(reader->lengthInSamples, juce::int64(rate * maxSeconds)));
  if (len < 16) { error = file.getFileName() + " is empty."; return nullptr; }
  auto s = std::make_shared<LoadedSample>();
  const int ch = reader->numChannels > 1 ? 2 : 1;
  s->audio.setSize(ch, len);
  reader->read(&s->audio, 0, len, 0, true, ch > 1);
  s->rate = rate;
  s->path = file.getFullPathName();
  return s;
}

// The sample's own tempo: from its name, else heard in the audio, else guessed from its length.
static void guessSampleTempo(GrimoireProcessor::LoadedSample& s) {
  const auto g = mmfx::guessTempo(juce::File(s.path).getFileName().toStdString(), s.audio.getReadPointer(0),
                                  s.audio.getReadPointer(s.audio.getNumChannels() > 1 ? 1 : 0), s.audio.getNumSamples(), s.rate);
  s.beats.store(g.beats);
  s.tempoSource.store(g.source);
}

bool GrimoireProcessor::loadSample(const juce::File& file, juce::String& error, bool undoable) {
  auto s = readAudioFile(file, error, 720.0);  // 12 minutes (fits an 11-minute resample)
  if (!s) return false;
  guessSampleTempo(*s);
  lastSampleError = {};
  // Nothing is sliced until you use the Slice tools (its own tempo is still guessed).
  auto m = std::make_unique<mmfx::SliceMap>();
  const int len = s->audio.getNumSamples();
  m->initWhole(len);
  m->sampleId = s.get();
  mmfx::SamplePlayer::computeNorm(s->audio.getReadPointer(0),
                                  s->audio.getReadPointer(s->audio.getNumChannels() > 1 ? 1 : 0), *m);
  if (!undoable) { installSample(s, *m); return true; }
  // A new sample loops whole: reset the loop start / end.
  for (auto [id, v] : { std::pair<const char*, float>{ "smp_lstart", 0.0f }, { "smp_lend", 1.0f } })
    if (auto* prm = apvts.getParameter(id)) prm->setValueNotifyingHost(v);
  undoManager.beginNewTransaction("Load sample");
  undoManager.perform(new SampleAction(*this, sampleOwned_, *editMap_, s, *m));
  return true;
}

void GrimoireProcessor::clearSample(bool undoable) {
  auto m = std::make_unique<mmfx::SliceMap>();
  if (!undoable || !sampleOwned_) { installSample(nullptr, *m); return; }
  undoManager.beginNewTransaction("Remove sample");
  undoManager.perform(new SampleAction(*this, sampleOwned_, *editMap_, nullptr, *m));
}

void GrimoireProcessor::installSample(std::shared_ptr<LoadedSample> s, const mmfx::SliceMap& m) {
  // The audio thread may still be reading the old sample in this block: keep it
  // alive until a couple of blocks have passed.
  const auto now = blocks_.load();
  retired_.erase(std::remove_if(retired_.begin(), retired_.end(), [now](const auto& r) { return now > r.second + 2; }),
                 retired_.end());
  if (sampleOwned_) retired_.push_back({ sampleOwned_, now });
  sampleOwned_ = std::move(s);
  sample_.store(sampleOwned_.get(), std::memory_order_release);
  apvts.state.setProperty("samplePath", sampleOwned_ ? sampleOwned_->path : juce::String(), nullptr);
  writeTempoToState();
  setSliceMap(m);
}

// ---- Audition (file browser preview) ----------------------------------------------

void GrimoireProcessor::setAudition(std::unique_ptr<LoadedSample> a) {
  audition_.store(a.get());
  // Wait until the audio thread is not inside its audition code, then free the old one.
  for (int i = 0; i < 2000 && audBusy_.load(); ++i) std::this_thread::yield();
  auditionOwned_ = std::move(a);
  auditionPos.store(0.0f);
}

bool GrimoireProcessor::auditionFile(const juce::File& file) {
  juce::String err;
  auto s = readAudioFile(file, err, 30.0);  // the first 30 seconds is plenty for a preview
  if (!s) { stopAudition(); return false; }
  auto a = std::make_unique<LoadedSample>();
  a->audio = std::move(s->audio);
  a->rate = s->rate;
  a->path = s->path;
  setAudition(std::move(a));
  return true;
}

void GrimoireProcessor::stopAudition() { setAudition(nullptr); }

void GrimoireProcessor::setResamplePaused(bool p) { recorder_.setPaused(p); }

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
  // The standalone app restores its last state when it opens. It starts from the
  // default state instead, unless "Load last state on start" is ticked in Settings.
  const bool freshStart = firstState_ && wrapperType == wrapperType_Standalone &&
                          juce::Time::getMillisecondCounter() - createdAt_ < 5000;
  firstState_ = false;
  if (freshStart && !loadLastStateOnStart()) return;
  if (auto xml = getXmlFromBinary(data, size)) {
    if (xml->hasTagName(apvts.state.getType())) {
      const bool hasNewSpeed = xml->getChildByAttribute("id", "smp_spd") != nullptr;
      const bool hasPolarity = xml->getChildByAttribute("id", "mod1_bip") != nullptr;
      apvts.replaceState(juce::ValueTree::fromXml(*xml));
      // Sessions from before v1.0.2: LFO and Random were always bipolar, the rest unipolar.
      if (!hasPolarity)
        for (int m = 0; m < kMods; ++m) {
          const int type = juce::roundToInt(apvts.getRawParameterValue(params::modId(m, "type"))->load());
          if (auto* b = apvts.getParameter(params::modId(m, "bip"))) b->setValueNotifyingHost(mmfx::Modulator::bipolar(type) ? 1.0f : 0.0f);
        }
      modStateLoaded();
      const auto savedSlices = apvts.state.getChildWithName("SLICES").createCopy();
      loadOrderFromState();
      loadTypesFromState();
      // Sessions from before v0.9 had 7 loop speeds (smp_speed): move to the longer list.
      if (!hasNewSpeed)
        if (auto* oldP = apvts.getParameter("smp_speed"))
          if (auto* newP = apvts.getParameter("smp_spd")) {
            const int oi = juce::roundToInt(oldP->convertFrom0to1(oldP->getValue()));
            newP->setValueNotifyingHost(newP->convertTo0to1(float(params::nearestLoopSpeed(std::pow(2.0, oi - 3)))));
          }
      // Reload the sample this project used (the path is saved, not the audio), with its tempo.
      const juce::String path = apvts.state.getProperty("samplePath").toString();
      const double savedBeats = double(apvts.state.getProperty("sampleBeats", 0.0));
      const int savedSource = int(apvts.state.getProperty("sampleTempoSource", 0));
      auto* cur = sample_.load();
      if (path.isEmpty()) {
        if (cur != nullptr) clearSample(false);
      } else if (edition::kCore) {
        // Recursive Core has no sampler: a project from the instrument keeps its path untouched.
      } else if (cur == nullptr || cur->path != path) {
        juce::String err;
        juce::File f(path);
        if (f.existsAsFile()) loadSample(f, err, false);
        lastSampleError = f.existsAsFile() ? err : "Sample not found: " + path;
      }
      if (auto* s = sampleOwned_.get(); s != nullptr && savedBeats > 0.0) applySampleTempo(s, savedBeats, savedSource);
      readSlicesFromState(savedSlices);  // the project's slice edits (if they match the sample)
      // Old sessions stored a loop length in beats: turn it into the nearest loop speed.
      if (auto* lenP = apvts.getParameter("smp_len")) {
        static const double lens[] = { 0, 1, 2, 4, 8, 16, 32, 64, 128 };
        const int li = juce::jlimit(0, 8, juce::roundToInt(lenP->convertFrom0to1(lenP->getValue())));
        auto* s = sampleOwned_.get();
        if (li > 0 && s != nullptr) {
          const double speed = sampleBeats() / lens[li];
          if (auto* sp = apvts.getParameter("smp_spd"))
            sp->setValueNotifyingHost(sp->convertTo0to1(float(params::nearestLoopSpeed(speed))));
          lenP->setValueNotifyingHost(0.0f);
        }
      }
      loadWavetableFromState();
      undoManager.clearUndoHistory();
    }
  }
}

// ---- Modulation -------------------------------------------------------------------

void GrimoireProcessor::runModulation(int len, const mmfx::ModClock& clock, bool noteOn, bool restart, bool paused) {
  // 1. The modulators (their own knobs can be modulated too: last step's values).
  for (int m = 0; m < kMods; ++m) {
    auto& mod = mods_[size_t(m)];
    const auto& R = modRaw_[size_t(m)];
    auto F = [this](std::atomic<float>* a) { return modded(a, a->load()); };
    auto I = [](std::atomic<float>* a) { return juce::roundToInt(a->load()); };
    auto& p = mod.params;
    p.type = I(R.type);
    if (p.type == mmfx::Modulator::OFF) { mod.tick(len, clock, false); continue; }
    // A note restarts the cycle only with Note Retrigger on (a one-shot Shape always: it is played by notes).
    p.sync = I(R.sync) == 1;
    p.rateHz = F(R.rate);
    p.note = I(R.note);
    p.wave = I(R.wave);
    p.shape = F(R.shape);
    p.phase = F(R.phase);
    p.randomPhase = R.rndph->load() > 0.5f;
    p.attackMs = F(R.atk);
    p.releaseMs = F(R.rel);
    p.thresholdDb = F(R.thresh);
    p.gainDb = F(R.gain);
    p.model = I(R.model);
    p.speed = F(R.speed);
    p.curve = F(R.curve);
    p.skew = F(R.skew);
    p.oneShot = I(R.oneshot) == 1;
    p.steps = I(R.steps);
    p.slope = I(R.slope);
    p.slopeAmount = F(R.slamt);
    p.macro = F(R.macro);
    if (modBox_[size_t(m)]->fetch(modScratch_)) mod.setData(modScratch_);
    // Stopped: hold still (the envelope follower still listens, the Macro still turns).
    if (paused && p.type != mmfx::Modulator::ENV && p.type != mmfx::Modulator::MACRO) continue;
    const bool byNote = noteOn && (modRetrigRaw_[size_t(m)]->load() > 0.5f || (p.type == mmfx::Modulator::SHAPE && p.oneShot));
    mod.tick(len, clock, restart || byNote, byNote && !restart);
  }
  // 2. The matrix: add every row's amount x modulator onto its target (normalised range).
  struct Acc { std::atomic<float>* raw; juce::RangedAudioParameter* prm; float norm; };
  std::array<Acc, kRows> acc {};
  std::array<int, kRows> rowAcc {};
  int nAcc = 0;
  const int nDest = int(destRaw_.size());
  for (int r = 0; r < kRows; ++r) {
    const auto& R = rowRaw_[size_t(r)];
    const int src = juce::roundToInt(R.src->load()), dst = juce::roundToInt(R.dst->load());
    rowAcc[size_t(r)] = -1;
    if (src < 1 || src > kMods || dst < 1 || dst > nDest || destRaw_[size_t(dst - 1)] == nullptr) continue;
    if (R.byp->load() > 0.5f) continue;  // bypassed row
    auto* raw = destRaw_[size_t(dst - 1)];
    int a = 0;
    while (a < nAcc && acc[size_t(a)].raw != raw) ++a;
    if (a == nAcc) {
      auto* prm = destParams_[size_t(dst - 1)];
      acc[size_t(a)] = { raw, prm, prm->convertTo0to1(raw->load()) };
      ++nAcc;
    }
    const auto& mod = mods_[size_t(src - 1)];
    const float v = mod.params.type == mmfx::Modulator::OFF ? 0.0f : polarised(src - 1);
    acc[size_t(a)].norm += R.amt->load() * v;
    rowAcc[size_t(r)] = a;
  }
  for (int a = 0; a < nAcc; ++a) {
    acc[size_t(a)].norm = juce::jlimit(0.0f, 1.0f, acc[size_t(a)].norm);
    overrides_[size_t(a)] = { acc[size_t(a)].raw, acc[size_t(a)].prm->convertFrom0to1(acc[size_t(a)].norm) };
  }
  nOverrides_ = nAcc;
  for (int r = 0; r < kRows; ++r)
    rowShown[size_t(r)].store(rowAcc[size_t(r)] < 0 ? -1.0f : acc[size_t(rowAcc[size_t(r)])].norm, std::memory_order_relaxed);
}

void GrimoireProcessor::setModData(int i, const mmfx::ModData& d) {
  if (i < 0 || i >= kMods) return;
  modData_[size_t(i)] = d;
  modBox_[size_t(i)]->publish(d);
  writeModDataToState(i);
}

namespace {
struct ModDataAction : juce::UndoableAction {
  ModDataAction(GrimoireProcessor& p, int i, const mmfx::ModData& a, const mmfx::ModData& b) : proc(p), idx(i), from(a), to(b) {}
  bool perform() override { proc.setModData(idx, to); return true; }
  bool undo() override { proc.setModData(idx, from); return true; }
  int getSizeInUnits() override { return 2; }
  GrimoireProcessor& proc;
  int idx;
  mmfx::ModData from, to;
};
}  // namespace

void GrimoireProcessor::commitModData(int i, const mmfx::ModData& before, const juce::String& name) {
  undoManager.beginNewTransaction(name);
  undoManager.perform(new ModDataAction(*this, i, before, modData_[size_t(i)]));
}

void GrimoireProcessor::writeModDataToState(int i) {
  auto tree = apvts.state.getOrCreateChildWithName("MODDATA", nullptr);
  const auto& d = modData_[size_t(i)];
  juce::StringArray nodes, steps;
  for (int k = 0; k < d.nodeCount; ++k)
    nodes.add(juce::String(d.nodes[k].x, 4) + " " + juce::String(d.nodes[k].y, 4) + " " + juce::String(d.nodes[k].curve, 3));
  for (int k = 0; k < mmfx::ModData::kMaxSteps; ++k) steps.add(juce::String(d.steps[k], 4));
  tree.setProperty("shape" + juce::String(i + 1), nodes.joinIntoString(";"), nullptr);
  tree.setProperty("steps" + juce::String(i + 1), steps.joinIntoString(","), nullptr);
}

void GrimoireProcessor::modStateLoaded() {
  const auto tree = apvts.state.getChildWithName("MODDATA");
  for (int i = 0; i < kMods; ++i) {
    mmfx::ModData d;
    if (tree.isValid()) {
      const auto nodes = juce::StringArray::fromTokens(tree.getProperty("shape" + juce::String(i + 1)).toString(), ";", "");
      if (nodes.size() >= 2) {
        d.nodeCount = 0;
        for (const auto& n : nodes) {
          const auto v = juce::StringArray::fromTokens(n, " ", "");
          if (v.size() < 3 || d.nodeCount >= mmfx::ModData::kMaxNodes) continue;
          d.nodes[d.nodeCount++] = { v[0].getFloatValue(), v[1].getFloatValue(), v[2].getFloatValue() };
        }
        d.sortNodes();
      }
      const auto steps = juce::StringArray::fromTokens(tree.getProperty("steps" + juce::String(i + 1)).toString(), ",", "");
      for (int k = 0; k < std::min(steps.size(), mmfx::ModData::kMaxSteps); ++k)
        d.steps[k] = juce::jlimit(0.0f, 1.0f, steps[k].getFloatValue());
    }
    modData_[size_t(i)] = d;
    modBox_[size_t(i)]->publish(d);
  }
}

// ---- App settings -------------------------------------------------------------------

juce::PropertiesFile& GrimoireProcessor::appSettings() {
  static std::unique_ptr<juce::PropertiesFile> file = [] {
    juce::PropertiesFile::Options o;
    o.applicationName = "Recursive";
    o.filenameSuffix = ".settings";
    o.folderName = "Recursive";
    o.osxLibrarySubFolder = "Application Support";
    return std::make_unique<juce::PropertiesFile>(o);
  }();
  return *file;
}

bool GrimoireProcessor::loadLastStateOnStart() { return appSettings().getBoolValue("loadLastState", false); }

void GrimoireProcessor::setLoadLastStateOnStart(bool on) {
  appSettings().setValue("loadLastState", on);
  appSettings().saveIfNeeded();
}

// ---- Morphic wavetable --------------------------------------------------------------

void GrimoireProcessor::installWavetable(std::unique_ptr<mmfx::Wavetable> w, const juce::String& path, const juce::String& name, int slot) {
  auto& wm = chain.warpsAt[slot];
  wm.wavetable.store(w.get());
  // Wait until the audio thread is not reading the old one, then free it.
  for (int i = 0; i < 20000 && wm.wavetableBusy.load(); ++i) std::this_thread::yield();
  wtOwned_[size_t(slot)] = std::move(w);
  wtPath_[size_t(slot)] = path;
  wtName_[size_t(slot)] = name;
  apvts.state.setProperty(wavetableKey(slot), path, nullptr);
}

bool GrimoireProcessor::loadWavetable(const juce::File& f, juce::String& error, int slot) {
  auto s = readAudioFile(f, error, 60.0);
  if (!s) return false;
  const int n = s->audio.getNumSamples();
  std::vector<float> mono(static_cast<size_t>(n), 0.0f);
  const int chans = s->audio.getNumChannels();
  for (int i = 0; i < n; ++i) {
    float v = 0.0f;
    for (int c = 0; c < chans; ++c) v += s->audio.getSample(c, i);
    mono[size_t(i)] = v / float(chans);
  }
  installWavetable(mmfx::Wavetable::fromFile(mono.data(), n), f.getFullPathName(), f.getFileNameWithoutExtension(), slot);
  return true;
}

bool GrimoireProcessor::wavetableFromSample(juce::String& error, int slot) {
  auto* s = sampleOwned_.get();
  if (s == nullptr) { error = "Load a sample into the sampler first."; return false; }
  // The looping part of the sample, mixed to mono.
  const int len = s->audio.getNumSamples();
  const int a = juce::jlimit(0, len - 1, int(getF(apvts, "smp_lstart") * len));
  const int b = juce::jlimit(a + 1, len, int(getF(apvts, "smp_lend") * len));
  std::vector<float> mono(static_cast<size_t>(b - a), 0.0f);
  const int chans = s->audio.getNumChannels();
  for (int i = a; i < b; ++i) {
    float v = 0.0f;
    for (int c = 0; c < chans; ++c) v += s->audio.getSample(c, i);
    mono[size_t(i - a)] = v / float(chans);
  }
  auto wt = mmfx::Wavetable::fromSound(mono.data(), int(mono.size()), 64);
  // Saved as a normal wavetable file (64 cycles of 2048), so the project can find it again.
  auto dir = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Recursive").getChildFile("Wavetables");
  dir.createDirectory();
  const juce::String name = juce::File(s->path).getFileNameWithoutExtension() + " WT";
  auto file = dir.getNonexistentChildFile(name, ".wav", false);
  juce::AudioBuffer<float> out(1, wt->frames() * mmfx::Wavetable::kSize);
  for (int f = 0; f < wt->frames(); ++f)
    out.copyFrom(0, f * mmfx::Wavetable::kSize, wt->table(f, 0), mmfx::Wavetable::kSize);
  juce::WavAudioFormat wav;
  if (auto stream = std::make_unique<juce::FileOutputStream>(file); stream->openedOk()) {
    std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(stream.get(), 44100.0, 1, 24, {}, 0));
    if (w) { stream.release(); w->writeFromAudioSampleBuffer(out, 0, out.getNumSamples()); }
  }
  installWavetable(std::move(wt), file.existsAsFile() ? file.getFullPathName() : juce::String(), name, slot);
  return true;
}

// The previous / next wavetable file in the current one's folder (by name, wraps around).
bool GrimoireProcessor::stepWavetable(int dir, juce::String& error, int slot) {
  const juce::File cur(wtPath_[size_t(slot)]);
  const auto folder = cur.getParentDirectory();
  if (wtPath_[size_t(slot)].isEmpty() || !folder.isDirectory()) { error = "Load a wavetable first: then < > step through its folder."; return false; }
  auto files = folder.findChildFiles(juce::File::findFiles, false, "*.wav;*.aif;*.aiff;*.flac");
  if (files.isEmpty()) { error = "No wavetables in " + folder.getFileName(); return false; }
  std::sort(files.begin(), files.end(), [](const juce::File& a, const juce::File& b) {
    return a.getFileName().compareNatural(b.getFileName()) < 0;
  });
  int at = files.indexOf(cur);
  if (at < 0) {  // the current file is gone: start from where its name would sort
    at = 0;
    while (at < files.size() && files[at].getFileName().compareNatural(cur.getFileName()) < 0) ++at;
    if (dir > 0) --at;
  }
  // Skip files that won't load (wrong format, too long), at most once round the folder.
  for (int tries = 0; tries < files.size(); ++tries) {
    at = ((at + dir) % files.size() + files.size()) % files.size();
    juce::String err;
    if (loadWavetable(files[at], err, slot)) return true;
    error = err;
  }
  return false;
}

void GrimoireProcessor::loadWavetableFromState() {
  for (int sl = 0; sl < Chain::kSlots; ++sl) {
    const juce::String path = apvts.state.getProperty(wavetableKey(sl)).toString();
    if (path == wtPath_[size_t(sl)]) continue;
    if (path.isEmpty()) { installWavetable(nullptr, {}, {}, sl); continue; }
    juce::String err;
    juce::File f(path);
    if (!f.existsAsFile() || !loadWavetable(f, err, sl)) { wtPath_[size_t(sl)] = path; wtName_[size_t(sl)] = "missing: " + f.getFileName(); }
  }
}

// ---- Recording into the sampler ---------------------------------------------------------

void GrimoireProcessor::toggleSamplerRecord() {
  int s = recState_.load();
  if (s == REC_ARMED) { recState_.compare_exchange_strong(s, REC_IDLE); return; }  // cancel
  if (s == REC_RECORDING) {
    recStopAsked_ = juce::Time::getMillisecondCounter();
    recState_.compare_exchange_strong(s, REC_STOPPING);
    return;
  }
  if (s != REC_IDLE || recDone_.load()) return;
  recRate_ = getSampleRate() > 0 ? getSampleRate() : 44100.0;
  const size_t cap = size_t(recRate_ * kRecMaxSeconds);
  recL_.assign(cap, 0.0f);  // allocated here, on the message thread
  recR_.assign(cap, 0.0f);
  recPos_.store(0);
  recState_.store(REC_ARMED);
}

bool GrimoireProcessor::pollSamplerRecord() {
  // No audio running while stopping: give up waiting for the grid and keep what is there.
  if (recState_.load() == REC_STOPPING && juce::Time::getMillisecondCounter() - recStopAsked_ > 15000) {
    int s = REC_STOPPING;
    if (recState_.compare_exchange_strong(s, REC_IDLE)) recDone_.store(true);
  }
  if (recState_.load() == REC_IDLE && !recDone_.load() && !recL_.empty()) {  // cancelled before it began
    recL_ = {}; recR_ = {};
  }
  if (!recDone_.load()) return false;
  recDone_.store(false);
  const int n = recPos_.load();
  if (n < 64) { recL_ = {}; recR_ = {}; return false; }
  auto take = std::make_shared<LoadedSample>();
  take->audio.setSize(2, n);
  take->audio.copyFrom(0, 0, recL_.data(), n);
  take->audio.copyFrom(1, 0, recR_.data(), n);
  take->rate = recRate_;
  recL_ = {}; recR_ = {};  // give the memory back
  // Written to Documents\Recursive\Recordings, so projects can find it again.
  auto dir = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Recursive").getChildFile("Recordings");
  dir.createDirectory();
  auto file = dir.getNonexistentChildFile("Recording " + juce::Time::getCurrentTime().formatted("%Y-%m-%d %H-%M-%S"), ".wav", false);
  juce::WavAudioFormat wav;
  if (auto stream = std::make_unique<juce::FileOutputStream>(file); stream->openedOk()) {
    std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(stream.get(), recRate_, 2, 24, {}, 0));
    if (w) { stream.release(); w->writeFromAudioSampleBuffer(take->audio, 0, n); }
  }
  take->path = file.getFullPathName();
  // Its tempo: the DAW's while it recorded (exact: it starts and stops on the grid);
  // with a free clock, the beat heard in it (the music needn't follow that clock).
  if (recDaw_.load()) {
    take->beats.store(mmfx::beatsAtTempo(n, recRate_, recBpm_, 0.05));
    take->tempoSource.store(mmfx::TempoGuess::RECORDED);
  } else {
    guessSampleTempo(*take);
    if (take->tempoSource.load() == mmfx::TempoGuess::LENGTH) {  // no clear beat: the clock it was recorded to
      take->beats.store(mmfx::beatsAtTempo(n, recRate_, recBpm_, 0.05));
      take->tempoSource.store(mmfx::TempoGuess::RECORDED);
    }
  }
  auto m = std::make_unique<mmfx::SliceMap>();
  m->initWhole(n);
  m->sampleId = take.get();
  mmfx::SamplePlayer::computeNorm(take->audio.getReadPointer(0), take->audio.getReadPointer(1), *m);
  for (auto [id, v] : { std::pair<const char*, float>{ "smp_lstart", 0.0f }, { "smp_lend", 1.0f } })
    if (auto* prm = apvts.getParameter(id)) prm->setValueNotifyingHost(v);
  lastSampleError = {};
  undoManager.beginNewTransaction("Record into sampler");
  undoManager.perform(new SampleAction(*this, sampleOwned_, *editMap_, take, *m));
  // Hear it: with the live input, the take joins it.
  if (auto* sp = apvts.getParameter("in_src"))
    if (juce::roundToInt(sp->convertFrom0to1(sp->getValue())) == 0) sp->setValueNotifyingHost(sp->convertTo0to1(2.0f));
  return true;
}

bool GrimoireProcessor::cropToLoop() {
  if (!sampleOwned_) return false;
  const auto& src = sampleOwned_->audio;
  const int len = src.getNumSamples();
  const double ls = apvts.getRawParameterValue("smp_lstart")->load();
  const double le = apvts.getRawParameterValue("smp_lend")->load();
  const int a = juce::jlimit(0, len - 1, int(std::llround(ls * len)));
  const int b = juce::jlimit(a + 1, len, int(std::llround(le * len)));
  const int n = b - a;
  if (n < 64 || n >= len) return false;  // nothing to crop (the loop is the whole sample)
  auto crop = std::make_shared<LoadedSample>();
  const int ch = src.getNumChannels() > 1 ? 2 : 1;
  crop->audio.setSize(ch, n);
  for (int c = 0; c < ch; ++c) crop->audio.copyFrom(c, 0, src, c, a, n);
  crop->rate = sampleOwned_->rate;
  // Written next to the other resamples, so the project can find it again.
  auto dir = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Recursive").getChildFile("Crops");
  dir.createDirectory();
  const auto stem = juce::File(sampleOwned_->path).getFileNameWithoutExtension();
  auto file = dir.getNonexistentChildFile((stem.isEmpty() ? juce::String("Sample") : stem) + " crop", ".wav", false);
  juce::WavAudioFormat wav;
  if (auto stream = std::make_unique<juce::FileOutputStream>(file); stream->openedOk()) {
    std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(stream.get(), crop->rate, ch, 24, {}, 0));
    if (w) { stream.release(); w->writeFromAudioSampleBuffer(crop->audio, 0, n); }
  }
  crop->path = file.existsAsFile() ? file.getFullPathName() : sampleOwned_->path;
  // Its tempo stays the same: the cut-out part keeps its share of the beats.
  crop->beats.store(sampleBeats() * double(n) / double(len));
  crop->tempoSource.store(sampleOwned_->tempoSource.load());
  auto m = std::make_unique<mmfx::SliceMap>();
  m->initWhole(n);
  m->sampleId = crop.get();
  mmfx::SamplePlayer::computeNorm(crop->audio.getReadPointer(0), crop->audio.getReadPointer(ch > 1 ? 1 : 0), *m);
  for (auto [id, v] : { std::pair<const char*, float>{ "smp_lstart", 0.0f }, { "smp_lend", 1.0f } })
    if (auto* prm = apvts.getParameter(id)) prm->setValueNotifyingHost(v);
  undoManager.beginNewTransaction("Crop to loop");
  undoManager.perform(new SampleAction(*this, sampleOwned_, *editMap_, crop, *m));
  return true;
}

juce::AudioProcessorEditor* GrimoireProcessor::createEditor() { return new GrimoireEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new GrimoireProcessor(); }

int GrimoireProcessor::resolveScale(int listIndex) const {
  using mmfx::Scales;
  if (listIndex != Scales::kUser1 && listIndex != Scales::kUser2) return listIndex;
  const auto* v = apvts.getRawParameterValue(listIndex == Scales::kUser1 ? "usr1_notes" : "usr2_notes");
  return Scales::fromMask(juce::roundToInt(v->load()));
}
