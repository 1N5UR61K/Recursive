// Common interface for every effect module in the chain.
// Portable C++ only: no JUCE types, so the same code can later run on
// hardware or inside a bigger plugin.
#pragma once
#include <cmath>
#include <algorithm>

namespace mmfx {

// Musical context shared by all modules for one host block.
struct ProcessContext {
  bool noteOn = false;      // a MIDI note-on happened in this block
  bool gate = false;        // at least one MIDI note is held
  float note = 60.0f;       // most recent MIDI note number
  bool midiActive = false;  // a MIDI note has been received since load
  const float* sideL = nullptr;  // optional sidechain input (may be null)
  const float* sideR = nullptr;

  // Transport (from the host, or an internal clock when stopped / standalone).
  double bpm = 120.0;
  double ppq = 0.0;            // position at the start of this block, in quarter notes
  double barQuarters = 4.0;    // bar length in quarter notes (4/4 -> 4, 6/8 -> 3)
  bool playing = false;        // host transport running
};

enum ModuleId {
  MODULE_DRIVE = 0,
  MODULE_FILTER,
  MODULE_WARPS,
  MODULE_RINGS,
  MODULE_GLITCH,   // Sediment (was Beads up to v0.4)
  MODULE_COUNT
};

class Module {
 public:
  virtual ~Module() = default;
  virtual void prepare(double sampleRate, int maxBlock) = 0;
  virtual void reset() = 0;
  // Constant latency in host samples (must not change after prepare()).
  virtual int latency() const = 0;
  // In-place, 100% wet. The chain handles dry/wet and bypass.
  virtual void process(float* l, float* r, int n, const ProcessContext& ctx) = 0;
};

// One-pole parameter smoother.
struct Smoother {
  float value = 0.0f, coef = 0.0f;
  void init(double sr, float ms, float v) { coef = float(1.0 - std::exp(-1.0 / (0.001 * ms * sr))); value = v; }
  inline float next(float target) { value += coef * (target - value); return value; }
};

inline float dbToGain(float db) { return std::pow(10.0f, db * 0.05f); }

}  // namespace mmfx
