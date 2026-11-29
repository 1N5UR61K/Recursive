#pragma once
#include <array>
#include <atomic>
#include <juce_audio_processors/juce_audio_processors.h>
#include "chain.h"
#include "Params.h"

class StrataProcessor : public juce::AudioProcessor {
 public:
  StrataProcessor();
  ~StrataProcessor() override = default;

  void prepareToPlay(double sampleRate, int samplesPerBlock) override;
  void releaseResources() override {}
  bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
  void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

  juce::AudioProcessorEditor* createEditor() override;
  bool hasEditor() const override { return true; }

  const juce::String getName() const override { return "Strata FX"; }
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
  std::atomic<bool> seedButton { false };
  std::atomic<int> latencySamples { 0 };

 private:
  void pullParameters();
  void loadOrderFromState();

  mmfx::Chain chain;
  std::array<std::atomic<int>, mmfx::Chain::kSlots> order_;
  std::vector<float> scL, scR;
  int maxBlock_ = 512;

  // MIDI state
  int notesHeld_ = 0;
  float lastNote_ = 48.0f;
  bool midiSeen_ = false;
  std::array<bool, 128> held_ {};

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StrataProcessor)
};
