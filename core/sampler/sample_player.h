// Slice-based sample player: plays a loaded loop as a sequence of slices locked to
// the DAW's tempo and bar position (like a REX loop), with per-slice edits:
// order, reverse, pitch, stretch and retrigger. Portable C++, no JUCE.
//
// Threading: the UI edits a SliceMap and publishes it (see SliceMapBox); the audio
// thread copies the newest one at the start of each block. The sample audio itself
// is owned by the caller and must stay alive while it is set here.
#pragma once
#include <atomic>
#include <cstdint>
#include <vector>

namespace mmfx {

struct SliceMap {
  static constexpr int kMax = 128;
  const void* sampleId = nullptr;  // which sample this map was made for
  int length = 0;                  // sample length (frames)
  int count = 0;                   // number of slices
  int start[kMax + 1] = {};        // slice start frames; start[count] == length
  int order[kMax] = {};            // order[position] = slice that plays there
  // Per-slice edits (indexed by slice, so they travel with the slice when moved).
  bool reverse[kMax] = {};
  float pitch[kMax] = {};          // semitones, -24..+24
  float stretch[kMax] = {};        // time factor: 1 = normal, 2 = half speed (longer), 0.5 = double
  float retrig[kMax] = {};         // repeat length in beats, 0 = off
  bool mute[kMax] = {};            // "removed" (silent) slices
  float norm[kMax] = {};           // gain that brings the slice's peak to full scale (used when normalizing)

  void resetEdits() {
    for (int i = 0; i < kMax; ++i) {
      order[i] = i; reverse[i] = false; pitch[i] = 0.0f; stretch[i] = 1.0f; retrig[i] = 0.0f; mute[i] = false; norm[i] = 1.0f;
    }
  }
  // Slots are the original slice positions; position k spans start[k]..start[k+1].
  double slotBeat(int k, double beats) const { return length > 0 ? double(start[k]) / length * beats : 0.0; }
};

// Lock-free hand-over of SliceMaps from the UI to the audio thread (ring of copies).
class SliceMapBox {
 public:
  void publish(const SliceMap& m) {
    const int next = (index_.load(std::memory_order_relaxed) + 1) % kRing;
    ring_[next] = m;
    index_.store(next, std::memory_order_release);
    version_.fetch_add(1, std::memory_order_release);
  }
  int version() const { return version_.load(std::memory_order_acquire); }
  const SliceMap& latest() const { return ring_[index_.load(std::memory_order_acquire)]; }

 private:
  static constexpr int kRing = 16;
  SliceMap ring_[kRing];
  std::atomic<int> index_ { 0 }, version_ { 0 };
};

// Musical note lengths for quantize menus: 1/1 .. 1/128 with dotted and triplets.
struct Quantize {
  static constexpr int kCount = 20;
  static const char* name(int i);
  static double beats(int i);  // in quarter notes
};

class SamplePlayer {
 public:
  enum Algo { ALGO_OFF = 0, ALGO_TAPE, ALGO_GRANULAR, ALGO_ELASTIC };
  struct Params {
    int algo = ALGO_ELASTIC;
    float density = 1.0f;     // chance that a slot plays
    double beats = 0.0;       // loop length in beats, 0 = auto
    bool evolve = false;      // generative pitch on every play
    float evolveChance = 0.5f;
    int evolveRange = 12;     // semitones
    int scale = 3;            // mmfx::Scales index
    float level = 1.0f;
    bool normalize = false;   // play every slice at full level (SliceMap::norm)
  } params;

  struct Transport {
    bool synced = false;   // follow host tempo/position (else run at the sample's own tempo)
    bool playing = true;   // synced: the DAW transport; free: the Play/Stop buttons (Play restarts from the top)
    double ppq = 0.0;      // host position (quarter notes) at the start of the block
    double bpm = 120.0;
  };

  void prepare(double sampleRate);
  void reset();
  // The sample (L/R may be the same pointer). Pass nullptr / 0 to clear.
  void setSample(const float* l, const float* r, int length, double rate, const void* id);
  void process(float* outL, float* outR, int n, const Transport& t, const SliceMapBox& box);

  // Analysis helpers (message thread).
  static double autoBeats(int length, double rate);
  // The sample's own tempo (its auto-guessed length): Free mode plays at this
  // tempo, so a longer loop length plays slower and a shorter one faster.
  static double naturalTempo(int length, double rate);
  static void sliceHitpoints(const float* l, const float* r, int length, double rate, float sensitivity, SliceMap& m);
  static void sliceGrid(int length, double beats, double stepBeats, SliceMap& m);
  // Cut lists (frame positions) for building maps region by region.
  static std::vector<int> hitCuts(const float* l, const float* r, int length, double rate, float sensitivity);
  // Cuts every stepBeats; scatter 0..1 makes each slice's length a random musical
  // multiple of the step (x1/8..x8 at full scatter).
  static std::vector<int> gridCuts(int from, int to, int length, double beats, double stepBeats, float scatter,
                                   uint32_t seed);
  // A fresh map from a cut list (sorted, de-duplicated, at most kMax slices; edits reset).
  static void setCuts(SliceMap& m, int length, std::vector<int> cuts);
  // Per-slice gain to full scale (SliceMap::norm).
  static void computeNorm(const float* l, const float* r, SliceMap& m);
  // Slices whose peak is below the sensitivity threshold (relative to the loudest point).
  static void findSilent(const float* l, const float* r, const SliceMap& m, float sensitivity, bool* silent);

  // UI feedback.
  std::atomic<int> playingPosition { -1 };  // slot being played
  std::atomic<float> loopPhase { 0.0f };    // 0..1
  double sampleTempo() const { return tempo_; }
  double activeBeats() const { return beats_; }

 private:
  struct Voice {
    bool on = false;
    int sliceStart = 0, sliceLen = 0;
    bool rev = false;
    int algo = 0;
    double u = 0.0;           // timeline position from the slice start (frames)
    double timeRate = 1.0;    // timeline frames per output sample
    double readRate = 1.0;    // grain read frames per output sample
    float gain = 0.0f, gainStep = 0.0f, target = 1.0f, level = 1.0f;
    bool releasing = false;
    // Grains (granular / elastic).
    struct Grain { bool on = false; bool first = false; double pos = 0.0; int age = 0; } g[2];
    int grainLen = 0, hop = 0, sinceGrain = 0, nextGrain = 0;
  };
  void trigger(int position, int slice, double rateScale, float pitchSemis, double elapsed);
  void releaseAll();
  float renderVoice(Voice& v, float& outR);
  inline void readAt(double pos, float& l, float& r) const;
  double elasticStart(const Voice& v, double candidate, const Voice::Grain& prev) const;
  float rnd() { s_ ^= s_ << 13; s_ ^= s_ >> 17; s_ ^= s_ << 5; return float(s_ >> 8) / 16777216.0f; }

  double sr_ = 48000.0;
  const float* L_ = nullptr; const float* R_ = nullptr;
  int len_ = 0; double rate_ = 44100.0; const void* id_ = nullptr;
  SliceMap map_;
  int mapVersion_ = -1;
  bool mapValid_ = false;
  double tempo_ = 120.0, beats_ = 4.0;
  double freePpq_ = 0.0;
  bool wasPlaying_ = false;
  static constexpr long long kNoKey = -(1LL << 62);
  long long lastKey_ = kNoKey;
  bool slotMuted_ = false;
  float slotPitch_ = 0.0f;
  int fadeLen_ = 128;
  static constexpr int kVoices = 4;
  Voice voices_[kVoices];
  uint32_t s_ = 0x9e3779b9u;
  float runGain_ = 0.0f;
};

}  // namespace mmfx
