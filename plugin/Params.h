// Parameter IDs and the layout description shared by processor and editor.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <map>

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

// Hover help for each control (shown as a tooltip).
inline const char* tooltip(const juce::String& id) {
  static const std::map<juce::String, const char*> tips = {
    { "in_gain", "Level going into the chain. Push it to hit the modules harder." },
    { "out_gain", "Final output level after all modules." },
    // Magma
    { "drv_algo", "Kind of distortion. Tube and Tape are warm and smooth; Hard Clip, Wavefold, Bitcrush and Decimate are digital and harsh." },
    { "drv_drive", "How hard the signal is pushed into the distortion." },
    { "drv_char", "Shapes the distortion: softness for Tube/Tape, fold depth for Wavefold, bit depth or sample-rate reduction for the digital types." },
    { "drv_tone", "Darkens the distorted sound. Fully up = full brightness." },
    { "drv_out", "Output level of Magma, to balance the louder distorted signal." },
    // Erosion
    { "flt_model", "Filter character: MS-20 screams, Polivoks is gritty, Ladder is creamy, Diode is rubbery (303-ish), Comb is pitched and metallic." },
    { "flt_mode", "Which part of the sound passes: low-pass (darker), band-pass, high-pass (thinner) or notch." },
    { "flt_cutoff", "Filter frequency. For Comb this sets the pitch." },
    { "flt_res", "Emphasis at the cutoff. High settings whistle and self-oscillate." },
    { "flt_drive", "Saturation inside the filter. Adds grit and changes how the resonance behaves." },
    { "flt_env", "How much the input's loudness moves the cutoff. Right opens the filter, left closes it." },
    { "flt_thresh", "The envelope only reacts to input louder than this level. Lower = reacts to quieter sounds." },
    { "flt_release", "How quickly the cutoff falls back after the input gets quieter." },
    // Metamorph
    { "wrp_carrier", "The second signal your sound is combined with: an internal oscillator (sine, triangle, saw) or the sidechain input." },
    { "wrp_algo", "How the two signals are combined, sweeping through: crossfade, fold, ring mod, digital XOR, compare, spectral, vocoder." },
    { "wrp_timbre", "Fine character of the chosen algorithm (brightness, amount, harmonics)." },
    { "wrp_pitch", "Pitch of the internal oscillator. Follows MIDI notes when MIDI Pitch is on." },
    { "wrp_level", "How hard your input drives the modulation." },
    { "wrp_sclevel", "How hard the carrier (oscillator or sidechain) drives the modulation." },
    { "wrp_midi", "Play the internal oscillator's pitch from MIDI notes." },
    // Crystal
    { "rng_model", "Type of resonating object: modal (bells, plates), sympathetic strings, plucked string, FM voice, tuned strings, or string plus reverb." },
    { "rng_poly", "How many notes can ring at once." },
    { "rng_exciter", "What makes it ring: your audio input, or an internal pluck triggered by MIDI (turns Crystal into a synth voice)." },
    { "rng_struct", "Shape of the resonator: harmonic content, string spacing or chord, depending on the model." },
    { "rng_bright", "How bright the ringing is." },
    { "rng_damp", "How long the ringing lasts. Up = shorter." },
    { "rng_pos", "Where the object is struck. Changes the tone, like plucking a string near the bridge or the middle." },
    { "rng_pitch", "Base pitch of the resonator. Follows MIDI notes when MIDI Pitch is on." },
    { "rng_in", "How much input is fed into the resonator." },
    { "rng_midi", "Tune the resonator from incoming MIDI notes." },
    // Sediment
    { "sed_style", "Stutter = repeats and end-of-phrase bursts. Warp = rolls that speed up or slow down. Pusher = drum'n'bass style fills." },
    { "sed_subdiv", "Grid of the cuts: how many slices per bar (16 = 16th notes)." },
    { "sed_sync", "DAW = follow your project's tempo. Free = use the Free BPM knob." },
    { "sed_phrase", "Longest phrase, in bars, before a new pattern is chosen." },
    { "sed_repeats", "Stutter: how many times a slice can repeat." },
    { "sed_stutter", "Stutter: chance that a phrase ends with a burst of repeats." },
    { "sed_area", "Stutter: how much of the end of a phrase can stutter." },
    { "sed_straight", "Warp: chance of a normal block instead of a roll." },
    { "sed_speed", "Warp: how strongly rolls speed up or slow down." },
    { "sed_activity", "Pusher: how busy the fills are." },
    { "sed_gate", "Length of each slice. Lower = choppier, with gaps between slices." },
    { "sed_fade", "Short fade on each slice edge to avoid clicks. Lower = snappier." },
    { "sed_ampvar", "Random volume drops per slice." },
    { "sed_pan", "Random left/right placement per slice." },
    { "sed_pitch", "Slices drift in pitch towards this many semitones." },
    { "sed_crush", "Chance and depth of bit-crushing on individual slices." },
    { "sed_comb", "Chance and depth of a metallic comb colour on individual slices." },
    { "sed_bpm", "Tempo used when Tempo is Free, or when there's no DAW (standalone)." },
  };
  auto it = tips.find(id);
  return it != tips.end() ? it->second : "";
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
