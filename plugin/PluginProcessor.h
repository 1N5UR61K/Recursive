#pragma once
#include <thread>
#include <array>
#include <atomic>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <juce_audio_processors/juce_audio_processors.h>
#include "chain.h"
#include "sampler/sample_player.h"
#include "sampler/retro_recorder.h"
#include "mod/modulators.h"
#include "common/wavetable.h"
#include "Params.h"
#include "Edition.h"

class GrimoireProcessor : public juce::AudioProcessor, private juce::AudioProcessorParameter::Listener {
 public:
  GrimoireProcessor();
  ~GrimoireProcessor() override;

  void prepareToPlay(double sampleRate, int samplesPerBlock) override;
  void releaseResources() override {}
  bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
  void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

  juce::AudioProcessorEditor* createEditor() override;
  bool hasEditor() const override { return true; }

  const juce::String getName() const override { return edition::productName(); }
  bool acceptsMidi() const override { return true; }
  bool producesMidi() const override { return false; }
  double getTailLengthSeconds() const override { return 10.0; }

  int getNumPrograms() override { return 1; }
  int getCurrentProgram() override { return 0; }
  void setCurrentProgram(int) override {}
  const juce::String getProgramName(int) override { return {}; }
  void changeProgramName(int, const juce::String&) override {}

  void getStateInformation(juce::MemoryBlock&) override;
  void setStateInformation(const void*, int) override;

  // Chain order (module ids in processing order). Safe to call from the UI.
  std::array<int, mmfx::Chain::kSlots> getOrder() const;
  void setOrder(const std::array<int, mmfx::Chain::kSlots>& order);
  void changeOrder(const std::array<int, mmfx::Chain::kSlots>& order);  // from the UI: undoable
  // v1.1: module type of each slot (slot k starts as type k). Safe to call from the UI.
  int slotType(int slot) const { return types_[size_t(slot)].load(); }
  std::array<int, mmfx::Chain::kSlots> getTypes() const;
  void setTypes(const std::array<int, mmfx::Chain::kSlots>& types);
  void changeType(int slot, int type);  // from the UI: undoable
  // The parameter id of a module knob in a slot: plain id for the slot's own type, else "s<k>_" + id.
  juce::String slotParam(int slot, const juce::String& base) const { return params::slotParamId(slot, slotType(slot), base); }
  // v1.2: a Scale menu index -> the scale id the engines use (User 1/2 become their note masks).
  int resolveScale(int listIndex) const;
  // Bumped on every type change (the UI rebuilds what depends on it).
  std::atomic<int> typesVersion { 0 };

  // Undo / redo: knob, menu and button gestures, module order and slice edits.
  juce::UndoManager undoManager { 100000, 30 };  // a sample load counts 20000 units: only a few are kept
  bool undo();
  bool redo();

  mmfx::Chain& getChain() { return chain; }

  juce::AudioProcessorValueTreeState apvts;
  std::atomic<int> latencySamples { 0 };
  // Tempo info for the UI (written by the audio thread).
  std::atomic<float> activeBpm { 120.0f };   // tempo Sediment is actually using
  std::atomic<float> hostBpm { 0.0f };       // last tempo the DAW reported
  std::atomic<bool> hostHasTempo { false };  // does the DAW report a tempo?

  // Sample player: a loaded audio file that can replace or join the live input
  // (parameter "in_src"). Load/clear from the message thread only.
  // Loading / removing is undoable from the UI (undoable = false when a project loads).
  bool loadSample(const juce::File& file, juce::String& error, bool undoable = true);
  void clearSample(bool undoable = true);
  struct LoadedSample {
    juce::AudioBuffer<float> audio;
    double rate = 44100.0;
    juce::String path;
    std::atomic<double> beats { 0.0 };   // its own length in beats (its tempo); the audio thread reads it
    std::atomic<int> tempoSource { 0 };  // mmfx::TempoGuess::Source
  };
  void installSample(std::shared_ptr<LoadedSample> s, const mmfx::SliceMap& m);  // used by undo
  juce::String getSampleName() const;  // "" = none loaded
  static juce::String sampleFormats();         // "*.wav;*.aif;..." for file choosers
  juce::String lastSampleError;                // set when a project's sample can't be found
  const juce::AudioBuffer<float>* getSampleAudio(double& rate) const;  // message thread

  // Slices (message thread). Every edit goes through the undo history.
  const mmfx::SliceMap& getSliceMap() const { return *editMap_; }
  void setSliceMap(const mmfx::SliceMap& m);      // apply now, no undo step (used by undo itself)
  void previewSliceMap(const mmfx::SliceMap& m);  // live while dragging a control
  void commitSliceEdit(const mmfx::SliceMap& before, const mmfx::SliceMap& after, const juce::String& name);
  void editSlices(const juce::String& name, const std::function<void(mmfx::SliceMap&)>& fn);
  void reslice();                                 // re-cut with the current slice mode
  // Cut the selected slots (positions), or everything when empty: at the hits
  // (Sensitivity) or to the slice quantize (with Scatter). Resets the slice edits.
  // extraRanges: timeline frame ranges to cut too (grid cells picked before anything was sliced).
  void sliceSample(bool quantized, const std::set<int>& slots, const std::vector<std::pair<int, int>>& extraRanges = {});
  // Cuts a map at the edges of the ranges; returns the slots now inside them.
  static std::vector<int> cutRanges(mmfx::SliceMap& m, const std::vector<std::pair<int, int>>& ranges);
  double ownTempo() const;  // the loaded sample's own tempo (0 = none)
  double sampleBeats() const;  // its length in beats at that tempo (4 = none)
  int tempoSource() const;     // how its tempo was found (mmfx::TempoGuess::Source)
  void setSampleTempo(double bpm);  // set by hand (undoable)
  void applySampleTempo(LoadedSample* s, double beats, int source);  // (used by undo)
  void removeSilences(const std::vector<int>& positions);  // mutes the silent ones among them
  int countSilent(const std::vector<int>& positions);
  // Play / Stop when the sampler is not following the DAW (Free, or no DAW tempo).
  void setFreePlaying(bool p) { freePlay_.store(p); }
  bool cropToLoop();  // the loop region becomes the whole sample, the rest is deleted (undoable)
  void seekPlayhead(float frac) { player_.requestSeek(frac); }  // free clock only
  bool isFreePlaying() const { return freePlay_.load(); }
  std::atomic<bool> samplerSynced { false };      // audio thread: following the DAW transport now
  // Audition (preview in the file browser): plays a file straight to the output.
  bool auditionFile(const juce::File& file);
  void stopAudition();
  bool isAuditioning() const { return auditionOwned_ != nullptr; }
  std::atomic<float> auditionPos { 0.0f };        // 0..1
  double currentBeats() const;                    // loop length in beats
  juce::File exportSlot(int position);            // renders a slot to a temp WAV (for drag & drop)
  mmfx::SamplePlayer& getPlayer() { return player_; }

  // Rolling resampler (message thread). While on it keeps the last rs_len of the
  // output (or input); turning it off keeps that audio as the "capture".
  // Off = stop on the next bar line (see pollResampleStop), so the take stays in time.
  void setResampling(bool on);
  bool isResampling() const { return recorder_.isArmed() || rsStopReq_.load(); }
  bool isResampleStopping() const { return rsStopReq_.load(); }
  bool pollResampleStop();  // message thread timer: true once the stop has finished (capture ready)
  void setResamplePaused(bool p);
  bool isResamplePaused() const { return recorder_.isPaused(); }
  mmfx::RetroRecorder& getRecorder() { return recorder_; }
  const juce::AudioBuffer<float>* getCapture(double& rate) const { rate = captureRate_; return capture_.getNumSamples() > 0 ? &capture_ : nullptr; }
  void clearCapture() { stopScrub(); capture_.setSize(2, 0); }
  // Empties the rolling buffer while it keeps running (audio thread does it at the next block).
  void clearRolling() { recorder_.requestClear(); }
  // Pre-listen on the capture: plays from `frame` while held (message thread).
  void startScrub(int frame) { scrubReq_.store(double(frame)); scrubOn_.store(true); }
  void stopScrub() { scrubOn_.store(false); for (int i = 0; i < 2000 && audBusy_.load(); ++i) std::this_thread::yield(); }
  std::atomic<float> scrubPos { 0.0f };  // frames (UI)
  // Writes capture frames [start, end) to a WAV. No target = a new file in
  // Documents/Recursive/Resamples. Returns the file ({} on failure).
  juce::File writeCapture(int start, int end, juce::File target = {});
  static juce::File resampleFolder();
  int resampleSeconds() const;

  // Record the live input into the sampler, in time: armed while stopped it starts with
  // the transport; armed while playing it starts on the next grid line (smp_gridq).
  // Stopping also waits for the next grid line. Message thread.
  enum RecState { REC_IDLE = 0, REC_ARMED, REC_RECORDING, REC_STOPPING };
  void toggleSamplerRecord();
  int recordState() const { return recState_.load(); }
  double recordSeconds() const { return double(recPos_.load()) / std::max(1.0, recRate_); }
  // The take so far (message thread, while recording): frames [0, recordFrames()) are written.
  int recordFrames() const { return recL_.empty() ? 0 : recPos_.load(); }
  const float* recordData(int ch) const { return recL_.empty() ? nullptr : (ch == 0 ? recL_.data() : recR_.data()); }
  double recordRate() const { return recRate_; }
  bool pollSamplerRecord();  // message thread timer: true when a take was just loaded
  static constexpr int kRecMaxSeconds = 240;

  // App-wide settings (not saved with projects): Documents-independent settings file.
  static juce::PropertiesFile& appSettings();
  static bool loadLastStateOnStart();
  static void setLoadLastStateOnStart(bool on);

  // Morphic wavetable (message thread), one per slot (any slot can be a Morphic since v1.1).
  bool loadWavetable(const juce::File& f, juce::String& error, int slot = mmfx::MODULE_WARPS);
  bool wavetableFromSample(juce::String& error, int slot = mmfx::MODULE_WARPS);
  bool stepWavetable(int dir, juce::String& error, int slot = mmfx::MODULE_WARPS);  // -1 / +1: neighbour file in the same folder
  juce::String wavetableName(int slot = mmfx::MODULE_WARPS) const { return wtName_[size_t(slot)]; }
  const mmfx::Wavetable* getWavetable(int slot = mmfx::MODULE_WARPS) const { return wtOwned_[size_t(slot)].get(); }

  // ---- Modulation: 8 modulators + a 32-row matrix (all parameters "mod<i>_*" / "mm<r>_*").
  static constexpr int kMods = 8, kRows = 32;  // v1.0.7: 8 modulators (was 4), like Recursive Mod
  int freeModRow() const;  // first unused matrix row, -1 = full
  float polarised(int mod) const;  // output after the Unipolar / Bipolar switch
  std::array<std::atomic<float>*, kMods> modBipRaw_ {};
  std::array<std::atomic<float>*, kMods> modRetrigRaw_ {};
  // Sets a matrix row (source 0..kMods, target = modDestinations index + 1) as one undo step.
  void setModRow(int row, int src, int dst, float amount, const juce::String& undoName);
  mmfx::Modulator& modulator(int i) { return mods_[size_t(i)]; }
  // Shape nodes / steps (message thread). Edits are undoable and saved with the project.
  const mmfx::ModData& getModData(int i) const { return modData_[size_t(i)]; }
  void setModData(int i, const mmfx::ModData& d);                  // apply now (no undo step)
  void previewModData(int i, const mmfx::ModData& d) { setModData(i, d); }
  void commitModData(int i, const mmfx::ModData& before, const juce::String& name);
  // The modulated value of a matrix row's target right now (normalised 0..1, -1 = idle): for the knobs.
  std::array<std::atomic<float>, kRows> rowShown;
  // Sidebar open (saved with the project, like the window size).
  bool modPanelOpen() const { return bool(apvts.state.getProperty("modOpen", false)); }
  void setModPanelOpen(bool o) { apvts.state.setProperty("modOpen", o, nullptr); }

 private:
  void modStateLoaded();
  void writeModDataToState(int i);
  void loadWavetableFromState();
  void installWavetable(std::unique_ptr<mmfx::Wavetable> w, const juce::String& path, const juce::String& name, int slot);
  void runModulation(int len, const mmfx::ModClock& clock, bool noteOn, bool restart, bool paused);
  bool modWasPaused_ = false;
  float modded(const std::atomic<float>* raw, float plain) const;
  std::array<mmfx::Modulator, kMods> mods_;
  std::array<mmfx::ModData, kMods> modData_;                 // message thread copy
  mmfx::ModData modScratch_;                                  // audio thread
  std::array<std::unique_ptr<mmfx::LatestBox<mmfx::ModData>>, kMods> modBox_;
  struct Override { const std::atomic<float>* raw = nullptr; float value = 0.0f; };
  std::array<Override, kRows> overrides_ {};
  int nOverrides_ = 0;
  bool modActive_ = false;
  std::vector<juce::RangedAudioParameter*> destParams_;      // index = matrix destination choice - 1
  std::vector<std::atomic<float>*> destRaw_;
  struct ModRaw {
    std::atomic<float>* type; std::atomic<float>* sync; std::atomic<float>* rate; std::atomic<float>* note;
    std::atomic<float>* wave; std::atomic<float>* shape; std::atomic<float>* phase; std::atomic<float>* rndph;
    std::atomic<float>* atk; std::atomic<float>* rel; std::atomic<float>* thresh; std::atomic<float>* gain;
    std::atomic<float>* model; std::atomic<float>* speed; std::atomic<float>* curve; std::atomic<float>* skew;
    std::atomic<float>* oneshot; std::atomic<float>* steps; std::atomic<float>* slope; std::atomic<float>* slamt;
    std::atomic<float>* macro;
  };
  std::array<ModRaw, kMods> modRaw_ {};
  struct RowRaw { std::atomic<float>* src; std::atomic<float>* dst; std::atomic<float>* amt; std::atomic<float>* byp; };
  std::array<RowRaw, kRows> rowRaw_ {};
  double modFreePpq_ = 0.0;
  std::array<std::atomic<float>*, mmfx::Chain::kSlots> slotOnRaw_ {}, slotMixRaw_ {};

  // Wavetable
  std::array<std::unique_ptr<mmfx::Wavetable>, mmfx::Chain::kSlots> wtOwned_;
  std::array<juce::String, mmfx::Chain::kSlots> wtName_, wtPath_;
  static juce::String wavetableKey(int slot) {  // state property (slot 3 = Morphic's own slot keeps the old name)
    return slot == mmfx::MODULE_WARPS ? juce::String("wavetablePath") : "wavetablePath_s" + juce::String(slot + 1);
  }

  // Sampler recording
  std::atomic<int> recState_ { REC_IDLE };
  std::atomic<bool> recStopReq_ { false }, recDone_ { false };
  std::atomic<int> recPos_ { 0 };
  std::vector<float> recL_, recR_;
  double recRate_ = 44100.0;
  bool recWasRunning_ = false;
  double recFreePpq_ = 0.0;
  juce::uint32 recStopAsked_ = 0;
  float recBpm_ = 120.0f;  // tempo while it recorded
  std::atomic<bool> recDaw_ { false };  // it followed the DAW's clock (its tempo is the take's tempo)
  double recGridBeats_ = 1.0;
  void pullParameters();
  void loadOrderFromState();
  void loadTypesFromState();
  // Knob values for every slot's module, from that slot's parameter ids (cached pointers).
  std::unordered_map<std::string, std::atomic<float>*> slotRaw_[mmfx::Chain::kSlots][mmfx::MODULE_COUNT];
  void writeSlicesToState();
  void writeTempoToState();
  bool readSlicesFromState(const juce::ValueTree& tree);
  void parameterValueChanged(int, float) override {}
  void parameterGestureChanged(int index, bool starting) override;
  std::map<int, float> gestureStart_;
  bool undoing_ = false;
  double idleClockPpq_ = 0.0;  // the sampler's clock while the sample itself isn't playing in the sound

  mmfx::SamplePlayer player_;
  mmfx::RetroRecorder recorder_;
  int rsSrc_ = 0;
  juce::AudioBuffer<float> capture_ { 2, 0 };
  double captureRate_ = 44100.0;
  std::unique_ptr<mmfx::SliceMapBox> mapBoxPtr_ = std::make_unique<mmfx::SliceMapBox>();
  mmfx::SliceMapBox& mapBox_ = *mapBoxPtr_;
  std::unique_ptr<mmfx::SliceMap> editMap_ = std::make_unique<mmfx::SliceMap>();
  bool smpSync_ = true;

  static std::shared_ptr<LoadedSample> readAudioFile(const juce::File& f, juce::String& error, double maxSeconds);
  void finishMap(mmfx::SliceMap& m) const;  // tag with the sample, compute normalize gains
  std::vector<int> cutsFor(bool quantized, const std::vector<std::pair<int, int>>& ranges, const mmfx::SliceMap& cur);
  void setAudition(std::unique_ptr<LoadedSample> a);
  std::shared_ptr<LoadedSample> sampleOwned_;                   // message thread (+ undo history) keeps it alive
  std::vector<std::pair<std::shared_ptr<LoadedSample>, juce::int64>> retired_;  // replaced, freed a few blocks later
  std::atomic<LoadedSample*> sample_ { nullptr };              // what the audio thread plays
  std::atomic<juce::int64> blocks_ { 0 };                      // audio blocks processed
  LoadedSample* playing_ = nullptr;  // audio thread: last sample seen
  std::atomic<bool> freePlay_ { false };
  // Audition
  std::unique_ptr<LoadedSample> auditionOwned_;
  std::atomic<LoadedSample*> audition_ { nullptr };
  std::atomic<bool> audBusy_ { false };
  std::atomic<bool> scrubOn_ { false };
  std::atomic<double> scrubReq_ { -1.0 };
  double scrubPos_ = 0.0;
  float scrubFade_ = 0.0f;
  LoadedSample* audPlaying_ = nullptr;  // audio thread
  double audPos_ = 0.0;
  float audFade_ = 0.0f;
  double hostRate_ = 44100.0;
  float liveW_ = 1.0f, smpW_ = 0.0f, scW_ = 0.0f;
  int source_ = 0;
  std::vector<float> smpL, smpR, sc2R;
  std::vector<float> wetL_, wetR_, dryL_, dryR_;  // the signal before the chain, delayed by its latency (Wet resampling)
  int dryW_ = 0;

  mmfx::Chain chain;
  std::array<std::atomic<int>, mmfx::Chain::kSlots> order_;
  std::array<std::atomic<int>, mmfx::Chain::kSlots> types_ {};
  std::vector<float> scL, scR;
  int maxBlock_ = 512;
  double freeBpm_ = 120.0;
  bool forceFree_ = false;  // Sediment Tempo = "Free" or "Own"
  int sedMode_ = 0;         // Sediment Tempo: 0 DAW, 1 Free, 2 Own (the sampler's clock)
  int smpMode_ = 0;         // Sampler Sync: 0 DAW, 1 Free (smp_bpm), 2 Own
  float smpBpm_ = 120.0f;
  // Resampler "stop on the bar": the audio thread stops it at the next bar line.
  std::atomic<bool> rsStopReq_ { false }, rsStopped_ { false };
  std::atomic<float> rsBarFrames_ { 0.0f };  // length of a bar (frames) when it stopped, 0 = unknown
  bool firstState_ = true;  // standalone: the state restored at start-up (no old sample)
  juce::uint32 rsStopAsked_ = 0;
  juce::uint32 createdAt_ = juce::Time::getMillisecondCounter();
  int resampleFrames_ = 0;

  // MIDI state
  int notesHeld_ = 0;
  float lastNote_ = 48.0f;
  bool midiSeen_ = false;
  std::array<bool, 128> held_ {};

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GrimoireProcessor)
};
