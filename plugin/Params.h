// Parameter IDs and the layout description shared by processor and editor.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

namespace params {

// One row in a module page: what control to draw for which parameter.
enum class Ctl { Knob, Choice, Toggle };
struct Item { const char* id; const char* label; Ctl ctl; };

// The order matters: it is the layout order of each module page.
inline const std::vector<Item>& pageItems(int moduleId) {
  static const std::vector<Item> drive = {
    { "drv_algo", "Type", Ctl::Choice },
    { "drv_drive", "Drive", Ctl::Knob },
    { "drv_char", "Character", Ctl::Knob },
    { "drv_tone", "Tone", Ctl::Knob },
    { "drv_out", "Output", Ctl::Knob },
  };
  static const std::vector<Item> filter = {
    { "flt_model", "Model", Ctl::Choice },
    { "flt_mode", "Mode", Ctl::Choice },
    { "flt_cutoff", "Cutoff", Ctl::Knob },
    { "flt_res", "Resonance", Ctl::Knob },
    { "flt_drive", "Drive", Ctl::Knob },
    { "flt_env", "Env Amount", Ctl::Knob },
    { "flt_thresh", "Env Threshold", Ctl::Knob },
    { "flt_release", "Env Release", Ctl::Knob },
  };
  static const std::vector<Item> warps = {
    { "wrp_carrier", "Carrier", Ctl::Choice },
    { "wrp_algo", "Algorithm", Ctl::Knob },
    { "wrp_timbre", "Timbre", Ctl::Knob },
    { "wrp_pitch", "Pitch", Ctl::Knob },
    { "wrp_level", "Input Level", Ctl::Knob },
    { "wrp_sclevel", "Sidechain Lvl", Ctl::Knob },
    { "wrp_midi", "MIDI Pitch", Ctl::Toggle },
  };
  static const std::vector<Item> rings = {
    { "rng_model", "Model", Ctl::Choice },
    { "rng_poly", "Polyphony", Ctl::Choice },
    { "rng_exciter", "Exciter", Ctl::Choice },
    { "rng_struct", "Structure", Ctl::Knob },
    { "rng_bright", "Brightness", Ctl::Knob },
    { "rng_damp", "Damping", Ctl::Knob },
    { "rng_pos", "Position", Ctl::Knob },
    { "rng_pitch", "Pitch", Ctl::Knob },
    { "rng_in", "Input Gain", Ctl::Knob },
    { "rng_midi", "MIDI Pitch", Ctl::Toggle },
  };
  static const std::vector<Item> sediment = {
    { "sed_style", "Style", Ctl::Choice },
    { "sed_subdiv", "Subdivision", Ctl::Choice },
    { "sed_sync", "Tempo", Ctl::Choice },
    { "sed_phrase", "Max Phrase", Ctl::Knob },
    { "sed_repeats", "Repeats", Ctl::Knob },
    { "sed_stutter", "Stutter", Ctl::Knob },
    { "sed_area", "Stutter Area", Ctl::Knob },
    { "sed_straight", "Straight", Ctl::Knob },
    { "sed_speed", "Roll Speed", Ctl::Knob },
    { "sed_activity", "Activity", Ctl::Knob },
    { "sed_gate", "Gate", Ctl::Knob },
    { "sed_fade", "Fade", Ctl::Knob },
    { "sed_ampvar", "Volume Rnd", Ctl::Knob },
    { "sed_pan", "Pan Spread", Ctl::Knob },
    { "sed_pitch", "Pitch", Ctl::Knob },
    { "sed_crush", "Crush", Ctl::Knob },
    { "sed_comb", "Comb", Ctl::Knob },
    { "sed_bpm", "Free BPM", Ctl::Knob },
  };
  static const std::vector<Item> none;
  switch (moduleId) {
    case 0: return drive;
    case 1: return filter;
    case 2: return warps;
    case 3: return rings;
    case 4: return sediment;
    default: return none;
  }
}

// Per-slot parameters: "<prefix>_on" and "<prefix>_mix".
// Which knobs matter for the current Sediment style (others are dimmed).
inline bool sedimentKnobActive(const juce::String& id, int style) {
  if (id == "sed_repeats" || id == "sed_stutter" || id == "sed_area") return style == 0;
  if (id == "sed_straight" || id == "sed_speed") return style == 1;
  if (id == "sed_activity") return style == 2;
  return true;
}

inline const char* slotPrefix(int moduleId) {
  static const char* p[] = { "drv", "flt", "wrp", "rng", "sed" };
  return (moduleId >= 0 && moduleId < 5) ? p[moduleId] : "x";
}

juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

}  // namespace params
