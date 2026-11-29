#pragma once
#include <array>
#include <atomic>
#include <juce_audio_processors/juce_audio_processors.h>
#include "chain.h"
#include "Params.h"

class GrimoireProcessor : public juce::AudioProcessor {
 public:
  GrimoireProcessor();
  ~GrimoireProcessor() override = default;

  void prepareToPlay(double sampleRate, int samplesPerBlock) override;
  void releaseResources() override {}
  bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
  void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

  juce::AudioProcessorEditor* createEditor() override;
  bool hasEditor() const override { return true; }

  const juce::String getName() const override { return "Grimoire"; }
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

  mmfx::Chain& getChain() { return chain; }

  juce::AudioProcessorValueTreeState apvts;
  std::atomic<int> latencySamples { 0 };
  // Tempo info for the UI (written by the audio thread).
  std::atomic<float> activeBpm { 120.0f };   // tempo Sediment is actually using
  std::atomic<float> hostBpm { 0.0f };       // last tempo the DAW reported
  std::atomic<bool> hostHasTempo { false };  // does the DAW report a tempo?

 private:
  void pullParameters();
  void loadOrderFromState();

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
