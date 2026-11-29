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
  static const std::vector<Item> beads = {
    { "bds_quality", "Quality", Ctl::Choice },
    { "bds_time", "Time", Ctl::Knob },
    { "bds_size", "Size", Ctl::Knob },
    { "bds_shape", "Shape", Ctl::Knob },
    { "bds_pitch", "Pitch", Ctl::Knob },
    { "bds_density", "Density", Ctl::Knob },
    { "bds_time_r", "Time Rnd", Ctl::Knob },
    { "bds_size_r", "Size Rnd", Ctl::Knob },
    { "bds_shape_r", "Shape Rnd", Ctl::Knob },
    { "bds_pitch_r", "Pitch Rnd", Ctl::Knob },
    { "bds_feedback", "Feedback", Ctl::Knob },
    { "bds_reverb", "Reverb", Ctl::Knob },
    { "bds_freeze", "Freeze", Ctl::Toggle },
    { "bds_seedlock", "Seed Lock", Ctl::Toggle },
    { "bds_midiseed", "MIDI = Seed", Ctl::Toggle },
    { "bds_mono", "Mono (2x time)", Ctl::Toggle },
  };
  static const std::vector<Item> none;
  switch (moduleId) {
    case 0: return drive;
    case 1: return filter;
    case 2: return warps;
    case 3: return rings;
    case 4: return beads;
    default: return none;
  }
}

// Per-slot parameters: "<prefix>_on" and "<prefix>_mix".
inline const char* slotPrefix(int moduleId) {
  static const char* p[] = { "drv", "flt", "wrp", "rng", "bds" };
  return (moduleId >= 0 && moduleId < 5) ? p[moduleId] : "x";
}

juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

}  // namespace params
