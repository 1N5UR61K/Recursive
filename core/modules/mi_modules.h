// Wrappers around the Mutable Instruments Warps and Rings DSP (MIT licence, Emilie Gillet).
// Each engine runs at its native sample rate and block size inside a
// RateAdapter, so the host can run at any rate.
#pragma once
#include <memory>
#include "module.h"
#include "../common/rate_adapter.h"

namespace mmfx {

// ---------------------------------------------------------------- Warps ----
class WarpsModule : public Module {
 public:
  enum Carrier { CARRIER_SINE = 0, CARRIER_TRIANGLE, CARRIER_SAW, CARRIER_SIDECHAIN };
  struct Params {
    float algorithm = 0.25f;   // 0..1 morph: xfade, fold, ring mods, xor, compare, spectral, vocoder
    float timbre = 0.5f;       // 0..1
    int carrier = CARRIER_SINE;
    float pitch = 48.0f;       // carrier note (MIDI number), or transpose base when following MIDI
    bool followMidi = true;    // carrier pitch tracks incoming MIDI notes
    float inputDrive = 0.6f;   // 0..1 (level of the signal being modulated)
    float carrierDrive = 0.6f; // 0..1 (sidechain level when carrier = sidechain)
  } params;

  WarpsModule();
  ~WarpsModule() override;
  void prepare(double sr, int maxBlock) override;
  void reset() override;
  int latency() const override { return latency_; }
  void process(float* l, float* r, int n, const ProcessContext& ctx) override;

  struct Impl;
 private:
  std::unique_ptr<Impl> impl_;
  int latency_ = 0;
};

// ---------------------------------------------------------------- Rings ----
class RingsModule : public Module {
 public:
  enum Model { MODAL = 0, SYMPATHETIC, STRING, FM_VOICE, SYMPATHETIC_QUANTIZED, STRING_REVERB, MODEL_COUNT };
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
  } params;

  RingsModule();
  ~RingsModule() override;
  void prepare(double sr, int maxBlock) override;
  void reset() override;
  int latency() const override { return latency_; }
  void process(float* l, float* r, int n, const ProcessContext& ctx) override;

  struct Impl;
 private:
  std::unique_ptr<Impl> impl_;
  int latency_ = 0;
};

}  // namespace mmfx
