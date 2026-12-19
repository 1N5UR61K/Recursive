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

// The loop as a row of slots. Slot k sits at timeline frames start[k]..start[k+1] and
// plays the sample's audio from src[k] for its own length (reversed: the same audio
// backwards). Moving a slice swaps or rotates audio regions, so nothing is ever
// stretched to fit another slot. One slot covering everything (src 0) = "not sliced".
struct SliceMap {
  static constexpr int kMax = 128;
  const void* sampleId = nullptr;  // which sample this map was made for
  int length = 0;                  // sample length (frames)
  int count = 0;                   // number of slots
  int start[kMax + 1] = {};        // slot start frames on the timeline; start[count] == length
  int src[kMax] = {};              // where in the sample each slot's audio starts
  int order[kMax] = {};            // (old sessions only: identity in new maps)
  // Per-slot edits (they move with the audio when slices are moved).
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
  int len(int k) const { return start[k + 1] - start[k]; }
  bool sliced() const { return count > 1; }
  double slotBeat(int k, double beats) const { return length > 0 ? double(start[k]) / length * beats : 0.0; }
  int slotAtFrame(int f) const {
    int lo = 0, hi = count - 1;
    while (lo < hi) { const int mid = (lo + hi + 1) / 2; if (start[mid] <= f) lo = mid; else hi = mid - 1; }
    return lo;
  }

  // ---- Editing (message thread) ----
  // One slot over the whole sample (nothing sliced).
  void initWhole(int frames);
  // Splits the slot under frame f (if f isn't already an edge). Keeps every edit.
  // Returns the slot that now starts at f, or -1 (outside, or no room).
  int cutAt(int f);
  // Copies the per-slot data of slot a into slot b (used when re-laying slots).
  void copySlot(int from, int to, const SliceMap& srcMap);
  // Moves slot a so that it starts where slot b starts, keeping its own length.
  // The audio that was there takes its old place (a region swap); when the two
  // regions overlap the slots in between shift along instead. False = not possible.
  bool moveSlot(int a, int b);
  // Removes the edge at the start of slot k (k >= 1): the slot before grows over it.
  void removeEdge(int k);
  // Every slot plays the audio of its own position again (undoes all moves).
  void resetPositions() { for (int k = 0; k < count; ++k) src[k] = start[k]; }
  // Re-lays the neighbouring slots first..first+n-1 in a new order, each keeping its
  // own length: slot first+i gets what was at first+perm[i].
  void permuteRun(int first, const std::vector<int>& perm);

 private:
  bool swapRegions(int x0, int y0, int n);
  void rotateIn(int b, int a);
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
    float density = 1.0f;     // share of the slots that play (decided once per loop pass)
    double beats = 0.0;       // whole-sample length in beats, 0 = auto / speed (old sessions)
    double sampleBeats = 0.0; // the sample's own length in beats at 1x (its tempo), 0 = guess from the length
    double speed = 1.0;       // loop speed (x2 = twice as fast)
    double loopStart = 0.0, loopEnd = 1.0;  // the part of the timeline that loops (0..1)
    bool evolve = false;      // generative pitch on every play
    float evolveChance = 0.5f;
    int evolveRange = 12;     // semitones
    int scale = 3;            // mmfx::Scales index
    float level = 1.0f;
    bool normalize = false;   // play every slice at full level (SliceMap::norm)
  } params;

  struct Transport {
    bool synced = false;   // follow host tempo/position (else run on its own clock)
    bool playing = true;   // synced: the DAW transport; free: the Play/Stop buttons (Play restarts from the top)
    double ppq = 0.0;      // host position (quarter notes) at the start of the block
    double bpm = 120.0;    // synced: the host tempo; free: the Free BPM; <= 0 = the sample's own tempo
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
  std::atomic<float> loopPhase { 0.0f };    // 0..1 along the whole timeline
  std::atomic<float> clockBpmUI { 0.0f };   // tempo the sampler runs at now
  // Density: each slot's draw for the current loop pass; it plays while draw < density.
  std::atomic<float> densityDraw[SliceMap::kMax] {};
  double sampleTempo() const { return tempo_; }
  double activeBeats() const { return beats_; }
  // The sampler's clock at the start of the last process() call (audio thread).
  double clockPpq() const { return clockPpq_; }
  // Move the playhead (0..1 of the whole sample). Free clock only; the next block applies it.
  void requestSeek(float frac) { seekReq_.store(frac); }
  double clockNow() const { return freePpq_; }  // free clock: where the next block starts
  double clockBpm() const { return clockBpm_; }
  bool clockRunning() const { return wasPlaying_; }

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
  void trigger(int slot, double rateScale, float pitchSemis, double elapsed);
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
  double startPpq_ = 0.0;                 // where Play starts (set by a seek)
  std::atomic<float> seekReq_ { -1.0f };
  double clockPpq_ = 0.0, clockBpm_ = 120.0;
  bool wasPlaying_ = false;
  long long lastPass_ = -(1LL << 62);
  float draw_[SliceMap::kMax] = {};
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
