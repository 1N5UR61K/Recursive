// Sediment: a tempo-synced beat slicer / glitch effect.
//
// Inspired by Livecut (Remy Muller) and the BBCut algorithms by Nick Collins.
// This is an independent implementation, written from a study of how those
// work. No code is copied. It is allocation-free on the audio thread.
//
// How it works: each bar is split into `subdivision` units. A *phrase* lasts
// 1..N bars and is split into *blocks*. At the start of a block the incoming
// audio is recorded, and the block is played back as a series of *cuts*: the
// first cut plays the live input, and the following cuts replay the start of
// the block (stutters, rolls, fills), each with its own volume, pan, pitch,
// gate and optional bit-crush / comb colour.
#pragma once
#include <atomic>
#include <cstdint>
#include <vector>
#include "module.h"

namespace mmfx {

class GlitchModule : public Module {
 public:
  enum Style { STUTTER = 0, WARP, PUSHER, STYLE_COUNT };

  struct Params {
    int style = STUTTER;
    int subdivision = 16;      // units per bar: 6, 8, 12, 16, 24 or 32
    int maxPhraseBars = 4;     // 1..8
    // Stutter
    int maxRepeats = 2;        // 1..5: how many times a cut can play
    float stutterChance = 0.8f;
    float stutterArea = 0.5f;  // how much of the end of a phrase can stutter
    // Warp
    float straight = 0.3f;     // chance of a normal (unrolled) block
    float rollSpeed = 0.9f;    // acceleration of rolls, 0.5..0.99
    // Pusher
    float activity = 0.5f;
    // All styles
    float gate = 1.0f;         // duty cycle of each cut
    float fadeMs = 2.0f;
    float ampVar = 0.0f;       // 0..1 random volume drop per cut
    float panLeft = 0.2f;      // 0..1: how far left a cut may be placed (v1.6: left and right reach are separate)
    float panRight = 0.2f;     // 0..1: how far right
    float pitchMin = 0.0f;     // -24..0 semitones: the lowest pitch a cut may drift to
    float pitchMax = 0.0f;     // 0..+24 semitones: the highest
    float crush = 0.0f;        // 0..1 chance and depth of per-cut bit crushing
    float comb = 0.0f;         // 0..1 chance and depth of per-cut comb colour
  } params;

  GlitchModule();
  void prepare(double sr, int maxBlock) override;
  void reset() override;
  int latency() const override { return 0; }
  void process(float* l, float* r, int n, const ProcessContext& ctx) override;

  // For the UI (written by the audio thread, read by the editor).
  static constexpr int kMaxShownCuts = 64;
  struct Display {
    std::atomic<int> numCuts { 0 }, currentCut { 0 };
    std::atomic<int> unitsDone { 0 }, totalUnits { 0 }, subdivision { 16 };
    std::atomic<bool> active { false };
    float cutSize[kMaxShownCuts] = {};   // relative sizes (sum = 1)
    float cutAmp[kMaxShownCuts] = {};
  } display;

 private:
  struct Cut {
    int size = 0;       // samples until the next cut
    int length = 0;     // audible part (gate)
    float amp = 1.0f, pan = 0.0f, cents = 0.0f;
    float bits = 0.0f;  // 0 = off, else bit depth
    int hold = 1;       // sample-rate reduction factor
    float combMs = 0.0f, combFb = 0.0f;
  };

  // Random numbers (xorshift, real-time safe).
  uint32_t rng_ = 0x9E3779B9u;
  float rnd() { rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5; return float(rng_ >> 8) / 16777216.0f; }
  float rnd(float a, float b) { return a + (b - a) * rnd(); }
  int rndInt(int a, int b) { return a + int(rnd() * float(b - a + 1) - 1e-6f); }

  // Scheduling
  void onUnit(long bar, int sd);
  void newPhrase();
  void newBlock();
  void chooseStutter();
  void chooseWarp();
  void choosePusher();
  void addCut(double sizeSamples, float gate, float amp, float pan, float cents);
  void colourCuts();
  void startBlock();
  void beginCut(int index);

  double sr_ = 48000.0, spu_ = 3000.0;    // samples per unit
  int subdiv_ = 16;
  double barQ_ = 4.0;
  long lastUnit_ = -1;
  int totalUnits_ = 0, unitsDone_ = 0, unitsInBlock_ = 0, unitsInsideBlock_ = 0;
  bool phraseActive_ = false;
  double freePpq_ = 0.0;   // internal clock when the host is stopped
  bool wasPlaying_ = false;

  // Pusher fills
  bool fill_ = false;
  int fillNumber_ = 0, fillPos_ = 0;

  // Cuts of the current block
  static constexpr int kMaxCuts = 512;
  Cut cuts_[kMaxCuts];
  int numCuts_ = 0, curCut_ = 0;

  // Player
  std::vector<float> recL_, recR_;
  int recLen_ = 0, recMax_ = 0, readIdx_ = 0;
  double ratio_ = 1.0;
  float gLL_ = 1, gLR_ = 0, gRL_ = 0, gRR_ = 1;
  float fadeSamples_ = 96.0f;

  // Per-cut colour
  float holdL_ = 0, holdR_ = 0; int holdCount_ = 0;
  std::vector<float> combL_, combR_; int combPos_ = 0, combDelay_ = 0; float combFb_ = 0;
  int combMax_ = 0;

  bool bypassFade_ = false;
  float wetFade_ = 0.0f;  // 0 = pass-through (no phrase), 1 = slicing
};

}  // namespace mmfx
