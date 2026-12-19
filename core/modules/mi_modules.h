// Wrappers around the Mutable Instruments Warps and Rings DSP (MIT licence, Emilie Gillet).
// Each engine runs at its native sample rate and block size inside a
// RateAdapter, so the host can run at any rate.
#pragma once
#include <atomic>
#include <memory>
#include "module.h"
#include "../common/wavetable.h"
#include "../common/osc_shapes.h"
#include "modal_bank.h"
#include "../common/rate_adapter.h"
#include "../common/trigger.h"

namespace mmfx {

// ---------------------------------------------------------------- Warps ----
class WarpsModule : public Module {
 public:
  // Square, Wavetable and everything after are our own oscillators (osc_shapes.h; fed to the
  // cross-mod as its carrier). Append-only (saved in projects).
  enum Carrier { CARRIER_SINE = 0, CARRIER_TRIANGLE, CARRIER_SAW, CARRIER_SIDECHAIN, CARRIER_SQUARE, CARRIER_WAVETABLE };
  static bool ownCarrier(int c) { return c >= CARRIER_SQUARE && c < OSC_COUNT; }
  struct Params {
    float pulseWidth = 0.5f;   // Square: 0.05 .. 0.95
    float wtPos = 0.0f;        // Wavetable: which frame, 0..1
    float shape = 0.5f;        // Wave Shape for the newer waves (supersaw detune, FM index, ...)
    float algorithm = 0.25f;   // 0..1 morph: xfade, fold, ring mods, xor, compare, spectral, vocoder
    float timbre = 0.5f;       // 0..1
    int carrier = CARRIER_SINE;
    float pitch = 48.0f;       // carrier note (MIDI number), or transpose base when following MIDI
    bool followMidi = true;    // carrier pitch tracks incoming MIDI notes
    float inputDrive = 0.6f;   // 0..1 (level of the signal being modulated)
    float carrierDrive = 0.6f; // 0..1 (sidechain level when carrier = sidechain)
    // Hybrid FX/synth: the oscillator as a voice whose volume follows the input.
    int mode = MODE_CROSSMOD;
    float attackMs = 5.0f, releaseMs = 150.0f;
    int noteMode = ScaleWalker::FIXED;
    int scale = ScaleWalker::PENTA_MINOR;
    int octaves = 1;
    float variation = 0.5f;          // "Pattern": shapes the algorithmic note modes
    float trigThresholdDb = -30.0f;  // also the level where the synth voice opens
    float trigSensitivity = 0.5f;
    float trigHoldMs = 60.0f;
  } params;
  enum Mode { MODE_CROSSMOD = 0, MODE_SYNTH, MODE_BOTH };

  WarpsModule();
  ~WarpsModule() override;
  void prepare(double sr, int maxBlock) override;
  void reset() override;
  int latency() const override { return latency_; }
  void process(float* l, float* r, int n, const ProcessContext& ctx) override;

  OnsetTrigger detector;  // public so the UI can show hits
  // The wavetable for CARRIER_WAVETABLE (owned by the caller, swapped from the message thread).
  std::atomic<const Wavetable*> wavetable { nullptr };
  std::atomic<bool> wavetableBusy { false };  // audio thread is reading it (the owner waits before freeing)
  // What the oscillator is playing right now (after modulation and smoothing), for the display.
  std::atomic<float> livePw { 0.5f }, liveWtPos { 0.0f }, liveShape { 0.5f };

  struct Impl;
 private:
  std::unique_ptr<Impl> impl_;
  int latency_ = 0;
  // midiGate: MIDI Pitch is on and a note is held (plays the voice with no audio in);
  // midiOn: a note started this block (steps the note pattern).
  void renderSynth(const float* inL, const float* inR, float* outL, float* outR, int n, float root,
                   bool midiGate, bool midiOn);

  // Synth voice state.
  double sr_ = 48000.0;
  ScaleWalker walker_;
  float heldNote_ = -1.0f;
  OscVoice voice_, xVoice_;  // synth voice / own cross-mod carrier
  Smoother pw_, wtPos_, shape_, timbre_, alt_;
  float level_ = 0.0f;   // fast input level follower
  float gain_ = 0.0f;    // voice volume (attack / release)
  Smoother wX_, wS_;     // cross-mod / synth crossfade weights
  StereoDelay synthDelay_;  // keeps the voice aligned with the cross-mod path
};

// ---------------------------------------------------------------- Rings ----
class RingsModule : public Module {
 public:
  // MODAL_BANK (v1.0.5) is our own modal resonator (modal_bank.h); the others run the original engine.
  enum Model { MODAL = 0, SYMPATHETIC, STRING, FM_VOICE, SYMPATHETIC_QUANTIZED, STRING_REVERB, MODAL_BANK, MODEL_COUNT };
  enum Exciter { EXCITER_INPUT = 0, EXCITER_INTERNAL };
  struct Params {
    int model = MODAL;
    int polyphony = 1;        // 1, 2 or 4
    int exciter = EXCITER_INPUT;
    float structure = 0.4f;
    float brightness = 0.5f;
    float damping = 0.6f;
    float position = 0.3f;
    float pitch = 48.0f;      // MIDI note (C3), used when not following MIDI
    bool followMidi = true;
    float inputGain = 0.5f;   // 0..1  (-24 .. +12 dB)
    // Hybrid FX/synth: what strikes the resonator, and which notes it plays.
    int trigger = TRIG_MIDI;
    int noteMode = ScaleWalker::FIXED;
    int scale = ScaleWalker::PENTA_MINOR;
    int octaves = 1;              // 1..3 note range for scale modes
    float variation = 0.5f;       // "Pattern": shapes the algorithmic note modes
    float trigThresholdDb = -30.0f;
    float trigSensitivity = 0.5f; // 0..1
    float trigHoldMs = 60.0f;
    // Modal Bank
    int materialA = ModalBank::BELL, materialB = ModalBank::GLASS;
    float morph = 0.0f;
    float partials = 32.0f;
  } params;
  enum Trigger { TRIG_MIDI = 0, TRIG_AUDIO, TRIG_BOTH };

  RingsModule();
  ~RingsModule() override;
  void prepare(double sr, int maxBlock) override;
  void reset() override;
  int latency() const override { return latency_; }
  void process(float* l, float* r, int n, const ProcessContext& ctx) override;

  OnsetTrigger detector;  // public so the UI can show hits
  ModalBank bank;         // public so the UI can show its modes
  std::atomic<bool> bankShown { false };  // the Modal Bank is what you hear

  struct Impl;
 private:
  std::unique_ptr<Impl> impl_;
  int latency_ = 0;
  ScaleWalker walker_;
  float heldNote_ = -1.0f;  // note chosen by the last audio hit (-1 = none yet)
  double sr_ = 48000.0;
  float inLevel_ = 0.0f;    // input level follower: MIDI strikes pluck by themselves when the input is quiet
  Smoother wR_, wB_;        // original engine / Modal Bank crossfade
  StereoDelay bankDelay_;   // keeps the bank aligned with the original engine's latency
  float lastRoot_ = -1.0f;
};

}  // namespace mmfx
