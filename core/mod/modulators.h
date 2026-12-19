// Modulators: LFO, envelope follower, random, AD, drawn shape, step sequencer and
// macro. Portable C++ (no JUCE). The audio thread calls tick() once per small
// block (about 1-2 ms) and reads value(); the UI reads the history for display.
#pragma once
#include <atomic>
#include <cstdint>
#include "../modules/module.h"

namespace mmfx {

// Drawn curve (Shape) and step values (Step Mod) of one modulator: edited on the UI
// thread, copied to the audio thread through a LatestBox.
struct ModData {
  static constexpr int kMaxNodes = 32, kMaxSteps = 32;
  struct Node { float x, y, curve; };  // x, y in 0..1; curve -1..1 = bend of the segment after this node
  int nodeCount = 0;
  Node nodes[kMaxNodes] {};
  float steps[kMaxSteps] {};
  ModData() { setPreset(0); for (int i = 0; i < kMaxSteps; ++i) steps[i] = (i % 4 == 0) ? 1.0f : (i % 2 ? 0.25f : 0.6f); }
  // Curve presets for Shape: ADSR, Ramp Down, Ramp Up, Ducker, Swell, Sweep, Bowl, Flat.
  static constexpr int kPresets = 8;
  static const char* presetName(int i);
  void setPreset(int i);
  float shapeAt(float x) const;  // the drawn curve at x (0..1)
  void sortNodes();              // keeps the first at x = 0, the last at x = 1, start level = end level
};

// Single writer, single reader: the writer publishes whole values, the reader picks up
// the newest one. No locks, no allocation.
template <class T>
class LatestBox {
 public:
  void publish(const T& v) {
    buf_[write_] = v;
    write_ = back_.exchange(write_ | kDirty) & 3;
  }
  bool fetch(T& out) {
    if ((back_.load() & kDirty) == 0) return false;
    read_ = back_.exchange(read_) & 3;
    out = buf_[read_];
    return true;
  }
 private:
  static constexpr int kDirty = 4;
  T buf_[3] {};
  int write_ = 0, read_ = 1;
  std::atomic<int> back_ { 2 };
};

struct ModClock {
  double ppq = 0.0, bpm = 120.0;
  bool running = false;  // a transport is running (positions are meaningful)
};

class Modulator {
 public:
  enum Type { OFF = 0, LFO, ENV, RANDOM, AD, SHAPE, STEP, MACRO, TYPE_COUNT };
  enum Wave { SINE = 0, TRIANGLE, SAW, PULSE, RAMP, LOG, SH1, SH2, WAVE_COUNT };
  enum Slope { NO_SLOPE = 0, SLOPE_RISE, SLOPE_FALL, SLOPE_ALL };
  struct Params {
    int type = OFF;
    bool sync = true;          // Sync = tempo + position; Free = Rate in Hz
    float rateHz = 1.0f;
    int note = 6;              // index into noteName() (1/4)
    int wave = SINE;
    float shape = 0.5f;        // waveform shape, 0..1
    float phase = 0.0f;        // start phase, 0..1
    bool randomPhase = false;  // Shape: random start phase on retrigger
    float attackMs = 10.0f, releaseMs = 200.0f, thresholdDb = -50.0f, gainDb = 0.0f;  // envelope follower
    int model = 0;             // random model
    float speed = 0.5f;        // random speed 0..1
    float curve = 0.0f, skew = 0.0f;  // AD
    bool oneShot = false;      // Shape: one-shot (MIDI) instead of loop
    int steps = 16;            // Step Mod
    int slope = NO_SLOPE;
    float slopeAmount = 0.3f;
    float macro = 0.0f;
  } params;

  static const char* typeName(int t);
  static const char* waveName(int w);
  static const char* modelName(int m);
  static constexpr int kModels = 5;
  static const char* noteName(int i);
  static double noteBeats(int i);
  static constexpr int kNotes = 19;
  static bool bipolar(int type) { return type == LFO || type == RANDOM; }

  void prepare(double sr);
  void reset();
  void setData(const ModData& d) { data_ = d; }
  const ModData& data() const { return data_; }
  // Feed the audio the envelope follower listens to (the chain input).
  void listen(const float* l, const float* r, int n);
  // Advance by n samples. retrigger restarts LFO / AD / Shape / Step at Phase. fromNote = it came
  // from a MIDI note (synced and running: the cycle then counts from that note, still in tempo).
  void tick(int n, const ModClock& clock, bool retrigger, bool fromNote = false);
  float value() const { return out_; }  // -1..1 (LFO, Random) or 0..1

  // Display: one value every 4 ms in a ring (UI reads it).
  static constexpr int kHist = 4096;
  static constexpr double kHistStep = 0.004;
  std::atomic<float> hist[kHist] {};
  std::atomic<int> histPos { 0 };
  std::atomic<float> shownPhase { 0.0f };  // where the cycle is now (Shape / Step editors)

 private:
  float lfo(double p);
  float randomModel(double dt);
  float uni();  // 0..1
  double cycleBeats() const { return noteBeats(params.note); }
  double sr_ = 48000.0;
  ModData data_;
  double phase_ = 0.0, lastCycle_ = 0.0;
  bool oneShotDone_ = true;
  float out_ = 0.0f;
  float env_ = 0.0f;
  // S&H / random state
  float shPrev_ = 0.0f, shNext_ = 0.0f;
  int shCount_ = 0;
  float stepPrev_ = 0.0f;
  int stepIdx_ = -1;
  double rx_ = 0.1, ry_ = 0.0, rz_ = 0.0;  // Lorenz / Rossler state
  double rT_ = 0.0;                        // Perlin time / logistic clock
  float rA_ = 0.0f, rB_ = 0.0f, rOut_ = 0.0f;
  uint32_t seed_ = 0x12345678u;
  bool wasRunning_ = false;
  double syncAnchor_ = 0.0;  // ppq of the note that restarted a synced cycle (0 = song grid)
  double histAcc_ = 0.0;
  int lastType_ = -1;
};

}  // namespace mmfx
