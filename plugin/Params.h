// Parameter IDs and the layout description shared by processor and editor.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <map>
#include <vector>
#include "common/osc_shapes.h"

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
    { "drv_env", "Env Amount", Ctl::Knob },
    { "drv_thresh", "Env Threshold", Ctl::Knob },
    { "drv_release", "Env Release", Ctl::Knob },
  };
  static const std::vector<Item> filter = {
    { "flt_model", "Model", Ctl::Choice },
    { "flt_mode", "Mode", Ctl::Choice },
    { "flt_cutoff", "Cutoff", Ctl::Knob },
    { "flt_res", "Resonance", Ctl::Knob },
    { "flt_drive", "Drive", Ctl::Knob },
    // v1.5: the envelope follower's three knobs sit under one "ENVELOPE FOLLOWER" heading, the ADSR
    // under "ENVELOPE" (ModulePage::resized lays Magma out in these two groups).
    { "flt_env", "Amount", Ctl::Knob },
    { "flt_thresh", "Threshold", Ctl::Knob },
    { "flt_release", "Release", Ctl::Knob },
    { "flt_eatk", "Attack", Ctl::Knob },
    { "flt_edec", "Decay", Ctl::Knob },
    { "flt_esus", "Sustain", Ctl::Knob },
    { "flt_erel", "Release", Ctl::Knob },
    { "flt_eamt", "Env Amount", Ctl::Knob },
  };
  static const std::vector<Item> warps = {
    { "wrp_mode", "Mode", Ctl::Choice },
    { "wrp_carrier", "Carrier / Wave", Ctl::Choice },
    { "wrp_notes", "Notes", Ctl::Choice },
    { "wrp_scale", "Scale", Ctl::Choice },
    // Row 1: the sound (7 knobs). Pulse Width / WT Position / Wave Shape share one place (one shows at a time).
    { "wrp_algo", "Algorithm", Ctl::Knob },
    { "wrp_shape", "Wave Shape", Ctl::Knob },
    { "wrp_pw", "Pulse Width", Ctl::Knob },
    { "wrp_wtpos", "WT Position", Ctl::Knob },
    { "wrp_timbre", "Timbre", Ctl::Knob },
    { "wrp_pitch", "Pitch / Root", Ctl::Knob },
    { "wrp_level", "Input Level", Ctl::Knob },
    { "wrp_sclevel", "Carrier Lvl", Ctl::Knob },
    { "wrp_range", "Note Range", Ctl::Knob },
    // Row 2: the synth voice and its hits.
    { "wrp_atk", "Attack", Ctl::Knob },
    { "wrp_rel", "Release", Ctl::Knob },
    { "wrp_tthr", "Threshold", Ctl::Knob },
    { "wrp_tsens", "Trig Sensitivity", Ctl::Knob },
    { "wrp_thold", "Trig Hold", Ctl::Knob },
    { "wrp_nvar", "Pattern", Ctl::Knob },
    { "wrp_midi", "MIDI Pitch", Ctl::Toggle },
  };
  static const std::vector<Item> rings = {
    { "rng_model", "Model", Ctl::Choice },
    { "rng_mata", "Material A", Ctl::Choice },
    { "rng_matb", "Material B", Ctl::Choice },
    { "rng_poly", "Polyphony", Ctl::Choice },
    { "rng_exciter", "Exciter", Ctl::Choice },
    { "rng_trig", "Played By", Ctl::Choice },
    { "rng_notes", "Notes", Ctl::Choice },
    { "rng_scale", "Scale", Ctl::Choice },
    // Row 1: the sound (7 knobs); row 2: input and hits.
    { "rng_morph", "Morph A > B", Ctl::Knob },
    { "rng_partials", "Partials", Ctl::Knob },
    { "rng_struct", "Structure", Ctl::Knob },
    { "rng_bright", "Brightness", Ctl::Knob },
    { "rng_damp", "Damping", Ctl::Knob },
    { "rng_pos", "Position", Ctl::Knob },
    { "rng_pitch", "Pitch / Root", Ctl::Knob },
    { "rng_in", "Input Gain", Ctl::Knob },
    { "rng_tthr", "Trig Threshold", Ctl::Knob },
    { "rng_tsens", "Trig Sensitivity", Ctl::Knob },
    { "rng_thold", "Trig Hold", Ctl::Knob },
    { "rng_range", "Note Range", Ctl::Knob },
    { "rng_nvar", "Pattern", Ctl::Knob },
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
    { "in_src", "What goes into the chain: your live input, a loaded sample (loops; follows the DAW's "
                "play/stop), both together, or the sample as the sidechain (for Morphic's Sidechain carrier)." },
    // Erosion
    { "drv_algo", "Kind of distortion. Tube and Tape are warm and smooth; Hard Clip, Wavefold, Bitcrush and Decimate are digital and harsh." },
    { "drv_drive", "How hard the signal is pushed into the distortion." },
    { "drv_char", "Shapes the distortion: softness for Tube/Tape, fold depth for Wavefold, bit depth or sample-rate reduction for the digital types." },
    { "drv_tone", "Darkens the distorted sound. Fully up = full brightness." },
    { "drv_out", "Output level of Erosion, to balance the louder distorted signal." },
    { "drv_env", "Envelope follower: how much the input's loudness moves the Drive. Right = louder hits distort harder, left = louder hits get cleaner." },
    { "drv_thresh", "The envelope only reacts to input louder than this level. Lower = reacts to quieter sounds." },
    { "drv_release", "How quickly the drive falls back after the input gets quieter." },
    // Magma
    { "flt_model", "Filter character: MS-20 screams, Polivoks is gritty, Ladder is creamy, Diode is rubbery (303-ish), Comb is pitched and metallic." },
    { "flt_mode", "Which part of the sound passes: low-pass (darker), band-pass, high-pass (thinner) or notch." },
    { "flt_cutoff", "Filter frequency. For Comb this sets the pitch." },
    { "flt_res", "Emphasis at the cutoff. High settings whistle and self-oscillate." },
    { "flt_drive", "Saturation inside the filter. Adds grit and changes how the resonance behaves." },
    { "flt_env", "Envelope follower amount: how much the input's loudness moves the cutoff. Right opens the filter, left closes it." },
    { "flt_thresh", "Envelope follower threshold: it only reacts to input louder than this. Lower = reacts to quieter sounds." },
    { "flt_release", "Envelope follower release: how quickly the cutoff falls back after the input gets quieter." },
    { "flt_eatk", "Envelope attack: how fast the cutoff rises when a note (or, with no MIDI, an audio hit) starts." },
    { "flt_edec", "Envelope decay: how fast it falls from the top to the Sustain level. Short = plucky acid." },
    { "flt_esus", "Envelope sustain: the level it holds while the note is held. 0% = a pure attack-decay pluck." },
    { "flt_erel", "Envelope release: how fast it falls back after the note ends." },
    { "flt_eamt", "Envelope amount: how far the envelope moves the cutoff (up to 5 octaves). Right opens, left closes." },
    // Morphic
    { "wrp_carrier", "The oscillator wave: sine, triangle, saw, square (Pulse Width knob), wavetable (load one, or make one from the sampler's sample; WT Position knob), or one of the modular-style waves (Supersaw, FM, Sync, Fold, Formant, Harmonics, Chord, Noise, Phase Dist; Wave Shape knob). Sidechain = the sidechain input as the cross-mod carrier (in Synth mode it plays a sine)." },
    { "wrp_pw", "Square wave: pulse width. 50% = a hollow square, lower or higher = thinner, nasal pulses." },
    { "wrp_wtpos", "Wavetable: which wave of the table plays (sweep it, or modulate it, to morph through the table). The display above shows the table and where you are in it." },
    { "wrp_shape", "Wave Shape: Supersaw = detune spread, FM = brightness (modulation depth), Sync = pitch of the synced wave, Fold = how hard it folds, Formant = the vowel-like resonance, Harmonics = dark to bright, Chord = which chord (fifths, minor, major, sus4, minor 7, major 7, minor add 9), Noise = airy to whistling (tuned to the pitch), Phase Dist = soft to saw-like." },
    // Modulation
    { "mod_type", "Type: LFO - Env Follower - Random - AD - Shape - Step Mod - Macro." },
    { "mod_sync", "Free = runs at its own Rate (Hz). Sync = follows the tempo and lines up with the song position." },
    { "mod_rate", "Speed in Hz (cycles per second), used when Free is selected." },
    { "mod_note", "Speed as a note value (1/4 = one cycle per beat; dotted and triplet too), used when Sync is selected." },
    { "mod_wave", "LFO waveform. Shape changes each one (Sine, Triangle and Saw are pure at 50%): Sine gets peakier below 50% and gains harmonics above, Triangle gets pointier below and turns into a trapezoid above, Saw is a ramp up at 50%, turns through a triangle into a ramp down below, and bends towards a triangle above, Pulse sets the high/low ratio (50% = square), Ramp waits before ramping up, Log bends the curve, S & H steps randomly (S & H 2 alternates high and low; Shape glides between steps)." },
    { "mod_shape", "Changes the waveform (see Waveform)." },
    { "mod_phase", "Where the cycle starts when it is retriggered by a MIDI note (Free), or its offset against the beat (Sync)." },
    { "mod_retrig", "Note retrig on: every MIDI note restarts the cycle (in tempo when synced). Off: it keeps running, free or in tempo." },
    { "mod_rndph", "Start at a random point of the curve on every retrigger." },
    { "mod_bip", "Unipolar: the modulation pushes the knob one way only (up with a positive amount, down with a negative one). Bipolar: it swings both ways around where the knob is set. Click to switch." },
    { "mod_atk", "Envelope follower: how fast it reacts. Longer = more of the start of a sound passes before it moves." },
    { "mod_rel", "Envelope follower: how long it takes to fall back when the sound gets quieter." },
    { "mod_thresh", "Envelope follower: only levels above this count. Lower = reacts to quieter sounds." },
    { "mod_gain", "Envelope follower: boosts or cuts its output." },
    { "mod_model", "Random: Brownian = a wandering walk, Perlin = smooth waves, Lorenz and Rossler = chaotic swirls with sudden swings, Logistic = chaotic jumps (gently glided)." },
    { "mod_speed", "Random: how fast it moves. Up = quicker, livelier changes." },
    { "mod_curve", "AD: the shape of the rise and fall, from snappy (left) to smooth and swelling (right)." },
    { "mod_skew", "AD: centred = equal attack and decay. Right = longer attack, shorter decay; left = the opposite." },
    { "mod_oneshot", "Shape: Loop = repeats like an LFO. One-Shot = plays once each time a MIDI note arrives." },
    { "mod_snap", "Snap new points (Shape) or step levels (Step Mod, in 1/12 steps) to the grid." },
    { "mod_grid", "Shape: how many vertical grid lines." },
    { "mod_steps", "Step Mod: how many steps the sequence has." },
    { "mod_slope", "Step Mod: hard steps, or ramps on rising edges, falling edges or all edges." },
    { "mod_slamt", "Step Mod: how long the ramps between steps are. Higher = smoother." },
    { "mod_macro", "The Macro knob: moves every target it is routed to in the matrix below, all at once." },
    { "mm_src", "Mod matrix: which modulator drives this row." },
    { "mm_dst", "Mod matrix: what it moves (any knob of the modules, the sampler, or another modulator)." },
    { "mm_amt", "Mod matrix: how much, and in which direction (left = inverted). 100% sweeps the whole range of the target." },
    { "wrp_algo", "Cross-mod: how the two signals are combined, sweeping through: crossfade, fold, ring mod, digital XOR, compare, spectral, vocoder." },
    { "wrp_timbre", "Cross-mod: fine character of the algorithm. Synth: wavefolding, from pure to buzzy." },
    { "wrp_pitch", "Pitch of the internal oscillator. Follows MIDI notes when MIDI Pitch is on." },
    { "wrp_level", "How hard your input drives the modulation." },
    { "wrp_sclevel", "How hard the carrier (oscillator or sidechain) drives the modulation." },
    { "wrp_midi", "Play the internal oscillator's pitch from MIDI notes." },
    { "wrp_mode", "Cross-mod = combine your sound with the oscillator. Synth = the oscillator becomes a voice whose volume follows your input (a kick can play a sub, a hat a buzz). Cross-mod + Synth = both." },
    { "wrp_atk", "Synth: how fast the voice rises when the input gets loud." },
    { "wrp_rel", "Synth: how long the voice takes to fade after the input drops. Long = droney tails." },
    { "wrp_notes", "Note for each hit. Fixed = Pitch knob or MIDI. Scale Up / Down / Up-Down step through the scale, Scale Random jumps around, Walk wanders to neighbouring notes, Euclidean climbs on an even rhythmic pattern and drops to the root in between, Fibonacci follows the number sequence, Cellular Automaton and Game of Life grow evolving patterns. The Pattern knob shapes the last five." },
    { "wrp_scale", "Scale used by Scale Up / Scale Random, starting from the Pitch / Root note." },
    { "wrp_range", "How many octaves the scale notes can spread over." },
    { "wrp_nvar", "Shapes the algorithmic note modes. Walk: chance of leaps. Euclidean: how many of 16 steps climb. Fibonacci: starting offset. Cellular Automaton: which rule (8 rules). Game of Life: how crowded the new worlds are." },
    { "wrp_tthr", "Synth: the voice is silent below this input level and opens fully 24 dB above it. Also the level a hit must reach to step the note." },
    { "wrp_tsens", "How small a jump in loudness counts as a hit (to step the note). Up = more hits." },
    { "wrp_thold", "Minimum time between hits. Raise it to stop fast rolls stepping too many notes." },
    // Plangent
    { "rng_model", "Type of resonating object. Modal Bank = our modal resonator: up to 64 tuned modes shaped by two Materials you can morph between (wood, glass, metal, bells, chords, vowels, noise...). The others: modal, sympathetic strings, plucked string, FM voice, tuned strings, string plus reverb." },
    { "rng_mata", "Modal Bank: the first material (Morph at 0%). Its modes are the frequencies the object rings at." },
    { "rng_matb", "Modal Bank: the second material (Morph at 100%). Set A and B, then sweep or modulate Morph to glide every mode from one to the other." },
    { "rng_morph", "Modal Bank: blend from Material A to Material B. Every mode glides smoothly, so you can modulate it for evolving, morphing tones." },
    { "rng_partials", "Modal Bank: how many modes ring (1 to 64). Few = pure and simple, many = rich and dense." },
    { "rng_poly", "How many notes can ring at once." },
    { "rng_exciter", "What makes it ring: your audio input (Modal Bank: a modal filter your sound rings through), or an internal strike triggered by MIDI or audio hits (turns Plangent into a synth voice)." },
    { "rng_struct", "Shape of the resonator: harmonic content, string spacing or chord, depending on the model. Modal Bank: stretches the modes (50% = the material as it is; lower squeezes, higher spreads them, from musical to mangled)." },
    { "rng_bright", "How bright the ringing is." },
    { "rng_damp", "How long the ringing lasts. Up = shorter." },
    { "rng_pos", "Where the object is struck. Changes the tone, like plucking a string near the bridge or the middle." },
    { "rng_pitch", "Base pitch of the resonator, and the root note of the scale. Follows MIDI notes when MIDI Pitch is on." },
    { "rng_in", "How much input is fed into the resonator." },
    { "rng_midi", "Tune the resonator from incoming MIDI notes." },
    { "rng_trig", "What strikes the resonator: MIDI notes, hits detected in your audio, or both. With Exciter = Internal and Played By = Audio, your beat plays Plangent like a synth." },
    { "rng_notes", "Note for each strike (a MIDI note, or a hit in your audio: hits move the notes even when Played By = MIDI). Fixed = Pitch knob or MIDI. Scale Up / Down / Up-Down step through the scale, Scale Random jumps around, Walk wanders to neighbouring notes, Euclidean climbs on an even rhythmic pattern and drops to the root in between, Fibonacci follows the number sequence, Cellular Automaton and Game of Life grow evolving patterns. The Pattern knob shapes the last five." },
    { "rng_scale", "Scale used by Scale Up / Scale Random, starting from the Pitch / Root note." },
    { "rng_range", "How many octaves the scale notes can spread over." },
    { "rng_nvar", "Shapes the algorithmic note modes. Walk: chance of leaps. Euclidean: how many of 16 steps climb. Fibonacci: starting offset. Cellular Automaton: which rule (8 rules). Game of Life: how crowded the new worlds are." },
    { "rng_tthr", "Audio hits quieter than this are ignored. Watch the HIT light while you set it." },
    { "rng_tsens", "How small a jump in loudness counts as a hit. Up = more hits (ghost notes, hats); down = only strong hits." },
    { "rng_thold", "Minimum time between hits. Raise it to stop fast flams or rolls re-triggering." },
    // Sampler
    { "smp_sync", "DAW = the loop follows your project's tempo and bar position, and your DAW's play/stop runs it. Free = it runs at the BPM you type in next to it. Own = it runs at the sample's own tempo. Free and Own use Play / Stop (or the space bar)." },
    { "smp_len", "(Old sessions) loop length in beats." },
    { "smp_speed", "(Old sessions) loop speed." },
    { "smp_spd", "Loop speed: 1x = the sample's own speed at the current tempo, 2x = twice as fast, 1/2x = half as fast, 3/2x, 2/3x and the others in between (Stretch sets how). Double-click = 1x." },
    { "smp_bpm", "Tempo used when Sync is Free. Drag up/down or double-click to type it." },
    { "smp_lstart", "Where the loop starts. Drag the left edge of the loop bar above the waveform, or drag the whole bar to move the loop while it plays." },
    { "smp_lend", "Where the loop ends. Drag the right edge of the loop bar above the waveform." },
    { "smp_quant", "Rearrange: the repeat size used by Retrigger, 1/1 to 1/128 with dotted and triplet values. Scroll the mouse wheel over it to change it quickly." },
    { "smp_gridq", "Grid lines in the slice view: 1/4 = one line per beat, 1/8 splits each beat in two, 1/16 in four... Bars are the brightest lines." },
    { "smp_slq", "Quantize slicing: the length of each new slice when you press its Slice button." },
    { "smp_scatter", "Quantize slicing: 0 = every slice gets the Quantize length. Higher = more slices get a random musical length (from 8x shorter to 8x longer at 100%)." },
    { "smp_norm", "Hitpoints: play every slice at full volume (each slice is brought up to the same peak level)." },
    { "smp_algo", "How slices follow the tempo. Off = natural speed (slices are cut or leave gaps, REX-style). Tape = speed changes, so pitch follows the tempo. Granular = textured, grainy stretching. Elastic = clean stretching that keeps the pitch (WSOLA)." },
    { "smp_density", "How much of the loop plays. Lower it to make holes at random: a new pattern every pass, and the slice view shows which slices are out (darkened) right now." },
    { "smp_level", "Volume of the sample player." },
    { "smp_slmode", "Hitpoints = cut where the hits are (Sensitivity = how quiet a hit may be). Quantize = cut into equal steps." },
    { "smp_slsens", "Hitpoints: the quietest hit that still makes a cut, by volume (down = only hits near the loudest, up = quieter hits count too). Also the level for Remove silences." },
    { "smp_var", "Shuffle: how many slices move and how far they travel. Low = a few neighbours swap; high = everything gets scrambled." },
    { "smp_evolve", "Generative: every time a slice plays it may get a new pitch from the scale (Chance and Range below). Nothing is stored; the loop keeps evolving." },
    { "smp_genamt", "Chance that a slice is repitched (by Randomize pitch or Evolve)." },
    { "smp_genrng", "How far (in semitones, up or down) the generative pitches can go." },
    { "smp_scale", "Scale for the generative pitches (relative to the sample's own pitch)." },
    { "rs_len", "How much the resampler remembers: it always keeps the last 11 seconds .. 11 minutes. Changing it while recording starts a fresh recording." },
    { "rs_src", "What the resampler records: Output = everything Recursive plays, Sampler only = the sample playing dry (no live input, no modules), Wet = only what the modules add (the output minus the dry signal)." },    // Sediment
    { "sed_style", "Stutter = repeats and end-of-phrase bursts. Warp = rolls that speed up or slow down. Pusher = drum'n'bass style fills." },
    { "sed_subdiv", "Grid of the cuts: how many slices per bar (16 = 16th notes)." },
    { "sed_sync", "DAW = follow your project's tempo. Free = use the Free BPM knob. Own = follow the sampler's clock (its tempo and loop position), so the cuts land on the sample's beat." },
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
    { "sed_pan", "Pan Spread: how far slices land to the left (Min) and to the right (Max) of the centre. Hover for the two small knobs; drag the big one to move both." },
    { "sed_pitch", "Pitch: slices drift in pitch down to Min and up to Max (semitones). Hover for the two small knobs; drag the big one to move both." },
    { "sed_pmin", "Pitch Min: the lowest a slice may drift to, in semitones (the centre is no change)." },
    { "sed_pmax", "Pitch Max: the highest a slice may drift to, in semitones." },
    { "sed_panl", "Pan Min: how far left a slice may land (0 = stays centred on this side)." },
    { "sed_panr", "Pan Max: how far right a slice may land." },
    { "sed_crush", "Chance and depth of bit-crushing on individual slices." },
    { "sed_comb", "Chance and depth of a metallic comb colour on individual slices." },
    { "sed_bpm", "Tempo used when Tempo is Free, or when there's no DAW (standalone)." },
  };
  juce::String key = id;
  // "s3_wrp_algo" -> "wrp_algo" (v1.1 slot copies share the plain id's help)
  if (id.length() > 3 && id[0] == 's' && id[1] >= '1' && id[1] <= '5' && id[2] == '_') key = id.substring(3);
  // "mod3_rate" -> "mod_rate", "mm5_amt" -> "mm_amt"
  if ((id.startsWith("mod") || id.startsWith("mm")) && id.containsChar('_'))
    key = id.upToFirstOccurrenceOf("_", false, false).retainCharacters("mod") + "_" + id.fromFirstOccurrenceOf("_", false, false);
  auto it = tips.find(key);
  return it != tips.end() ? it->second : "";
}

// ---- Modulation --------------------------------------------------------------------
// What the mod matrix can move. APPEND-ONLY: a matrix row stores the index (+1) in this list.
// v1.1: any slot can hold any module type. Slot k's own type (k) keeps the plain ids
// ("wrp_algo"); slot k holding another type uses "s<k+1>_" + the plain id ("s1_wrp_algo").
// "sed_bpm" / "sed_sync" (one Free BPM and Tempo mode for the plugin) and the slot's "_on" / "_mix" are never copied.
inline juce::String slotParamId(int slot, int type, const juce::String& base) {
  if (slot == type || base == "sed_bpm" || base == "sed_sync") return base;
  return "s" + juce::String(slot + 1) + "_" + base;
}
// The plain id of a (possibly copied) module parameter: "s3_wrp_algo" -> "wrp_algo".
inline juce::String baseParamId(const juce::String& id) {
  if (id.length() > 3 && id[0] == 's' && id[1] >= '1' && id[1] <= '5' && id[2] == '_') return id.substring(3);
  return id;
}
// Module type of a plain module parameter id (by its prefix), or -1.
inline int typeOfParam(const juce::String& base) {
  static const char* p[] = { "drv_", "flt_", "wrp_", "rng_", "sed_" };
  for (int t = 0; t < 5; ++t) if (base.startsWith(p[t])) return t;
  return -1;
}

inline const std::vector<juce::String>& modDestinations() {
  static const std::vector<juce::String> d = [] {
    std::vector<juce::String> v = {
      "in_gain", "out_gain", "drv_mix", "flt_mix", "wrp_mix", "rng_mix", "sed_mix",
      "drv_drive", "drv_char", "drv_tone", "drv_out", "drv_env", "drv_thresh", "drv_release",
      "flt_cutoff", "flt_res", "flt_drive", "flt_env", "flt_thresh", "flt_release",
      "wrp_algo", "wrp_timbre", "wrp_pitch", "wrp_level", "wrp_sclevel", "wrp_atk", "wrp_rel", "wrp_tthr", "wrp_nvar",
      "wrp_pw", "wrp_wtpos",
      "rng_struct", "rng_bright", "rng_damp", "rng_pos", "rng_pitch", "rng_in", "rng_nvar",
      "sed_stutter", "sed_area", "sed_straight", "sed_speed", "sed_activity", "sed_gate", "sed_fade", "sed_ampvar",
      "sed_pan", "sed_pitch", "sed_crush", "sed_comb",
      "smp_density", "smp_level", "smp_lstart", "smp_lend", "smp_genamt" };
    for (int i = 1; i <= 4; ++i)
      for (const char* s : { "_rate", "_shape", "_phase", "_speed", "_slamt", "_macro" })
        v.push_back("mod" + juce::String(i) + s);
    v.push_back("wrp_shape");  // v1.0.4
    v.push_back("rng_morph");  // v1.0.5
    v.push_back("rng_partials");
    for (int i = 5; i <= 8; ++i)  // v1.0.7: modulators 5-8
      for (const char* s : { "_rate", "_shape", "_phase", "_speed", "_slamt", "_macro" })
        v.push_back("mod" + juce::String(i) + s);
    // v1.1: the copies of every module knob for slots holding another type (slot by slot).
    std::vector<juce::String> home;
    for (const auto& d : v)
      if (typeOfParam(d) >= 0 && !d.endsWith("_mix")) home.push_back(d);
    for (int sl = 0; sl < 5; ++sl)
      for (int t = 0; t < 5; ++t) {
        if (t == sl) continue;
        for (const auto& d : home)
          if (typeOfParam(d) == t) v.push_back(slotParamId(sl, t, d));
      }
    // v1.5: Magma's ADSR, then its copies for the other slots (append-only: never above this line).
    const char* adsr[] = { "flt_eatk", "flt_edec", "flt_esus", "flt_erel", "flt_eamt" };
    for (const char* a : adsr) v.push_back(a);
    for (int sl = 0; sl < 5; ++sl)
      if (sl != 1)
        for (const char* a : adsr) v.push_back(slotParamId(sl, 1, a));
    // v1.6: Sediment Pitch / Pan Spread ends, then their copies.
    const char* ends[] = { "sed_pmin", "sed_pmax", "sed_panl", "sed_panr" };
    for (const char* a : ends) v.push_back(a);
    for (int sl = 0; sl < 5; ++sl)
      if (sl != 4)
        for (const char* a : ends) v.push_back(slotParamId(sl, 4, a));
    return v;
  }();
  return d;
}
inline juce::String modId(int slot, const char* what) { return "mod" + juce::String(slot + 1) + "_" + what; }
inline juce::String rowId(int row, const char* what) { return "mm" + juce::String(row + 1) + "_" + what; }

// Sampler loop speed (smp_spd): slowest to fastest. Index 9 = 1x.
inline const juce::StringArray& loopSpeedNames() {
  static const juce::StringArray n { "1/16x", "1/8x", "1/6x", "1/4x", "1/3x", "3/8x", "1/2x", "2/3x", "3/4x",
                                     "1x", "4/3x", "3/2x", "2x", "3x", "4x", "6x", "8x", "16x" };
  return n;
}
inline double loopSpeed(int index) {
  static const double v[] = { 1.0 / 16, 1.0 / 8, 1.0 / 6, 1.0 / 4, 1.0 / 3, 3.0 / 8, 1.0 / 2, 2.0 / 3, 3.0 / 4,
                              1.0, 4.0 / 3, 3.0 / 2, 2.0, 3.0, 4.0, 6.0, 8.0, 16.0 };
  return v[juce::jlimit(0, 17, index)];
}
inline int nearestLoopSpeed(double speed) {
  int best = 9;
  for (int i = 0; i < 18; ++i)
    if (std::abs(std::log2(loopSpeed(i) / speed)) < std::abs(std::log2(loopSpeed(best) / speed))) best = i;
  return best;
}

// Per-slot parameters: "<prefix>_on" and "<prefix>_mix".
// Which knobs matter for the current Sediment style (others are dimmed).
// Plangent: trigger knobs only matter when audio plays it; range only for scale modes.
inline bool crystalKnobActive(const juce::String& id, int trig, int notes, int model = 6) {
  // Audio hits strike (Played By = Audio / Both) or move the note pattern (any Notes mode but Fixed).
  if (id == "rng_tthr" || id == "rng_tsens" || id == "rng_thold") return trig != 0 || notes != 0;
  if (id == "rng_range") return notes != 0;
  if (id == "rng_mata" || id == "rng_matb" || id == "rng_morph" || id == "rng_partials") return model == 6;
  if (id == "rng_nvar") return notes >= 5;
  return true;
}
// Morphic: which controls matter in the current mode.
inline bool metamorphActive(const juce::String& id, int mode, int notes, int carrier) {
  const bool synth = mode != 0, xmod = mode != 1;
  if (id == "wrp_algo") return xmod || mmfx::oscIsFm(carrier) || mmfx::oscHasAltKnob(carrier);  // Synth: FM type / wave job  // v1.3: in Synth it picks the FM type
  if (id == "wrp_level") return xmod;
  if (id == "wrp_sclevel") return xmod && carrier >= 3;
  if (id == "wrp_shape") return carrier >= 6;
  if (id == "wrp_pw") return carrier == 4;
  if (id == "wrp_wtpos") return carrier == 5;
  if (id == "wrp_atk" || id == "wrp_rel" || id == "wrp_tthr" || id == "wrp_tsens" || id == "wrp_thold" ||
      id == "wrp_notes") return synth;
  if (id == "wrp_scale" || id == "wrp_range") return synth && notes != 0;
  if (id == "wrp_nvar") return synth && notes >= 5;
  return true;
}
// v1.4: Morphic's wave menu order (values stay append-only): the FM family right below FM.
inline const std::vector<int>& carrierMenuOrder() {
  static const std::vector<int> o { 0, 1, 2, 3, 4, 5, 6, 7, 15, 16, 17, 8, 9, 10, 11, 12, 13, 14 };
  return o;
}
// v1.3: Morphic's Wave Shape, Timbre and Algorithm tips depend on the mode (0 cross-mod, 1 synth, 2 both) and the wave.
inline juce::String morphicTip(const juce::String& id, int mode, int carrier) {
  const bool synth = mode == 1;
  if (id == "wrp_shape") {
    switch (carrier) {
      case 6: return "Wave Shape (Supersaw): how far the 7 saws drift apart, from one clean saw to a wide, beating stack.";
      case 7: return "Wave Shape (FM): modulation depth. Low = pure sine, high = bright and metallic. One modulator at the same pitch, with a touch of feedback.";
      case 8: return "Wave Shape (Sync): pitch of the synced wave, 1x to 8x. Sweep it for the classic tearing sync sound.";
      case 9: return "Wave Shape (Fold): how hard the sine is folded back on itself, from round to rich and west-coast buzzy.";
      case 10: return "Wave Shape (Formant): the vowel-like resonance, moving from low 'oo' to high 'ee'.";
      case 11: return "Wave Shape (Harmonics): from dark (mostly the fundamental) to bright (all 24 partials).";
      case 12: return "Wave Shape (Chord): which chord plays: fifths, minor, major, sus4, minor 7, major 7, minor add 9.";
      case 13: return "Wave Shape (Noise): noise tuned to the note, from airy and wide to a narrow whistle.";
      case 14: return "Wave Shape (Phase Dist): bends the wave's phase, from a soft cosine to a bright, saw-like edge.";
      case 15: return "Wave Shape (FM Stack): modulation depth. Three operators in a chain (3x into 2x into the carrier): deep, growling, evolving.";
      case 16: return "Wave Shape (FM Bell): modulation depth. Two modulators at non-harmonic ratios: bells, chimes and metallic hits.";
      case 17: return "Wave Shape (FM Duo): modulation depth. One modulator into two carriers an octave apart: thick e-piano and bass tones.";
      default: return "Wave Shape: not used by this wave (it shapes Supersaw, the FM waves, Sync, Fold, Formant, Harmonics, Chord, Noise and Phase Dist).";
    }
  }
  if (id == "wrp_timbre") {
    if (!synth)
      return mode == 0 ? "Timbre (Cross-mod): fine character of the algorithm: how hard the two signals are pushed into each other."
                       : "Timbre: fine character of the cross-mod algorithm, and wavefolding on the synth voice.";
    if (carrier == 4) return "Timbre (Synth, Square): not used. Folding a square only changes its volume, so Square skips it.";
    if (carrier == 13) return "Timbre (Synth, Noise): folds the tuned noise, from soft hiss to gritty crackle.";
    if (mmfx::oscIsFm(carrier)) return "Timbre (Synth, FM): folds the FM tone on top, from clean to hard and buzzy edges.";
    if (carrier == 5) return "Timbre (Synth, Wavetable): folds the wavetable's wave, from as-is to bright and buzzy.";
    return "Timbre (Synth): wavefolding on top of the wave, from pure to buzzy.";
  }
  if (id == "wrp_algo") {
    if (synth && mmfx::oscIsFm(carrier))
      return "FM Type: Exponential FM (in octaves) - Linear FM (in Hz) - Thru-Zero FM (past zero, into reverse).";
    if (synth) switch (carrier) {
      case 4: return "Sub: adds a square one octave down, from none to full.";
      case 6: return "Mix: level of the six detuned saws against the centre one. Left = one clean saw, right = the full stack.";
      case 9: return "Symmetry: shifts the wave before folding. Centre = symmetric (odd harmonics); either side adds even harmonics, more hollow and nasal.";
      case 10: return "Width: how long each formant grain lasts. Right = the whole cycle (smooth), left = short bursts (buzzy, vocal).";
      case 11: return "Odd / Even: left = odd harmonics only (hollow, square-like), centre = all, right = even harmonics only (bright, organ-like).";
      case 12: return "Voicing: Close - 1st inversion - 2nd inversion - Open (spread over two octaves).";
      case 14: return "PD Type: Saw - Pulse - Resonance (phase distortion shapes, like the classic Casio CZ).";
      default: return "Algorithm: used in Cross-mod mode, and in Synth mode by the FM waves, Square, Supersaw, Fold, Formant, Harmonics, Chord and Phase Dist.";
    }
  }
  return {};
}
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
