#pragma once
#include <array>
#include <atomic>
#include <juce_audio_processors/juce_audio_processors.h>
#include "chain.h"
#include "sampler/sample_player.h"
#include "sampler/retro_recorder.h"
#include "Params.h"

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

  const juce::String getName() const override { return "Recursive"; }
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

  // Undo / redo: knob, menu and button gestures, module order and slice edits.
  juce::UndoManager undoManager { 100000, 300 };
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
  bool loadSample(const juce::File& file, juce::String& error);
  void clearSample();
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
  double currentBeats() const;                    // loop length in beats
  juce::File exportSlot(int position);            // renders a slot to a temp WAV (for drag & drop)
  mmfx::SamplePlayer& getPlayer() { return player_; }

  // Rolling resampler (message thread). While on it keeps the last rs_len of the
  // output (or input); turning it off keeps that audio as the "capture".
  void setResampling(bool on);
  bool isResampling() const { return recorder_.isArmed(); }
  mmfx::RetroRecorder& getRecorder() { return recorder_; }
  const juce::AudioBuffer<float>* getCapture(double& rate) const { rate = captureRate_; return capture_.getNumSamples() > 0 ? &capture_ : nullptr; }
  void clearCapture() { capture_.setSize(2, 0); }
  // Writes capture frames [start, end) to a WAV. No target = a new file in
  // Documents/Recursive/Resamples. Returns the file ({} on failure).
  juce::File writeCapture(int start, int end, juce::File target = {});
  static juce::File resampleFolder();
  int resampleSeconds() const;

 private:
  void pullParameters();
  void loadOrderFromState();
  void writeSlicesToState();
  bool readSlicesFromState(const juce::ValueTree& tree);
  void parameterValueChanged(int, float) override {}
  void parameterGestureChanged(int index, bool starting) override;
  std::map<int, float> gestureStart_;
  bool undoing_ = false;

  mmfx::SamplePlayer player_;
  mmfx::RetroRecorder recorder_;
  int rsSrc_ = 0;
  juce::AudioBuffer<float> capture_ { 2, 0 };
  double captureRate_ = 44100.0;
  std::unique_ptr<mmfx::SliceMapBox> mapBoxPtr_ = std::make_unique<mmfx::SliceMapBox>();
  mmfx::SliceMapBox& mapBox_ = *mapBoxPtr_;
  std::unique_ptr<mmfx::SliceMap> editMap_ = std::make_unique<mmfx::SliceMap>();
  bool smpSync_ = true;

  struct LoadedSample {
    juce::AudioBuffer<float> audio;
    double rate = 44100.0;
    juce::String path;
  };
  std::unique_ptr<LoadedSample> sampleOwned_, sampleRetired_;  // message thread keeps them alive
  std::atomic<LoadedSample*> sample_ { nullptr };              // what the audio thread plays
  juce::CriticalSection sampleLoadLock_;                       // message-thread side only
  LoadedSample* playing_ = nullptr;  // audio thread: last sample seen
  double hostRate_ = 44100.0;
  float liveW_ = 1.0f, smpW_ = 0.0f, scW_ = 0.0f;
  int source_ = 0;
  std::vector<float> smpL, smpR, sc2R;

  mmfx::Chain chain;
  std::array<std::atomic<int>, mmfx::Chain::kSlots> order_;
  std::vector<float> scL, scR;
  int maxBlock_ = 512;
  double freeBpm_ = 120.0;
  bool forceFree_ = false;  // Sediment Tempo = "Free"

  // MIDI state
  int notesHeld_ = 0;
  float lastNote_ = 48.0f;
  bool midiSeen_ = false;
  std::array<bool, 128> held_ {};

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GrimoireProcessor)
};
