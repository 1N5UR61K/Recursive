// Headless test of the plugin classes: processes audio + MIDI, checks state
// save/restore, and renders the editor to PNG files for a visual check.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "../../plugin/PluginProcessor.h"
#include "../../plugin/PluginEditor.h"

int main() {
  juce::ScopedJuceInitialiser_GUI gui;
  GrimoireProcessor proc;
  proc.enableAllBuses();
  proc.setPlayConfigDetails(4, 2, 44100.0, 512);
  proc.prepareToPlay(44100.0, 512);
  printf("latency %d samples\n", proc.getLatencySamples());

  for (int m = 0; m < 5; ++m) proc.apvts.getParameter(juce::String(params::slotPrefix(m)) + "_on")->setValueNotifyingHost(1.0f);
  proc.setOrder({4, 3, 2, 1, 0});

  juce::AudioBuffer<float> buf(4, 512);
  double peak = 0; bool nan = false;
  for (int b = 0; b < 400; ++b) {
    for (int i = 0; i < 512; ++i) {
      float t = float(b * 512 + i) / 44100.0f;
      float s = 0.3f * std::sin(2.0f * 3.14159f * 220.0f * t) * (std::fmod(t, 0.5f) < 0.1f ? 1.0f : 0.2f);
      buf.setSample(0, i, s); buf.setSample(1, i, s);
      buf.setSample(2, i, 0.2f * std::sin(2.0f * 3.14159f * 110.0f * t)); buf.setSample(3, i, buf.getSample(2, i));
    }
    juce::MidiBuffer midi;
    if (b % 20 == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 48 + (b / 20) % 12, 0.8f), 10);
    if (b % 20 == 10) midi.addEvent(juce::MidiMessage::noteOff(1, 48 + (b / 20) % 12), 0);
    proc.processBlock(buf, midi);
    for (int c = 0; c < 2; ++c) for (int i = 0; i < 512; ++i) {
      float v = buf.getSample(c, i); if (!std::isfinite(v)) nan = true; peak = std::max(peak, (double)std::fabs(v)); }
  }
  printf("processed: peak %.3f %s\n", peak, nan ? "NaN!" : "ok");

  juce::MemoryBlock state; proc.getStateInformation(state);
  GrimoireProcessor proc2; proc2.setStateInformation(state.getData(), int(state.getSize()));
  auto o = proc2.getOrder();
  printf("restored order: %d %d %d %d %d\n", o[0], o[1], o[2], o[3], o[4]);

  // --- Tempo sync: a fake DAW at 140 BPM.
  struct FakeHost : juce::AudioPlayHead {
    juce::Optional<PositionInfo> getPosition() const override {
      PositionInfo p; p.setBpm(140.0); p.setPpqPosition(8.0); p.setIsPlaying(true);
      p.setTimeSignature(TimeSignature { 4, 4 }); return p;
    }
  } host;
  {
    auto tpp = std::make_unique<GrimoireProcessor>();  // too big for the stack
    auto& tp = *tpp;
    tp.setPlayConfigDetails(2, 2, 44100.0, 512);
    tp.prepareToPlay(44100.0, 512);
    juce::AudioBuffer<float> b2(2, 512); b2.clear(); juce::MidiBuffer mm;
    tp.processBlock(b2, mm);
    printf("tempo, no DAW:     %.1f bpm (expect 120 = Free BPM)\n", tp.activeBpm.load());
    tp.setPlayHead(&host);
    tp.processBlock(b2, mm);
    printf("tempo, DAW mode:   %.1f bpm (expect 140) host=%d\n", tp.activeBpm.load(), int(tp.hostHasTempo.load()));
    tp.apvts.getParameter("sed_sync")->setValueNotifyingHost(1.0f);
    tp.processBlock(b2, mm);
    printf("tempo, Free mode:  %.1f bpm (expect 120)\n", tp.activeBpm.load());
    tp.setPlayHead(nullptr);
  }

  // --- Window size.
  if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
    printf("screen user area %dx%d, scale %.2f\n", d->userArea.getWidth(), d->userArea.getHeight(), d->scale);
  {
    std::unique_ptr<juce::AudioProcessorEditor> e1(proc.createEditor());
    auto* ge = dynamic_cast<GrimoireEditor*>(e1.get());
    printf("first open: %dx%d (%d%%, auto = %d%%)\n", e1->getWidth(), e1->getHeight(), ge->currentPercent(),
           GrimoireEditor::autoPercent());
    ge->applySizeChoice(125);
    printf("after choosing 125%%: %dx%d\n", e1->getWidth(), e1->getHeight());
  }
  {
    std::unique_ptr<juce::AudioProcessorEditor> e2(proc.createEditor());
    printf("reopen (remembered): %dx%d\n", e2->getWidth(), e2->getHeight());
    dynamic_cast<GrimoireEditor*>(e2.get())->applySizeChoice(0);
    printf("after choosing Auto: %dx%d\n", e2->getWidth(), e2->getHeight());
  }

  proc.setPlayHead(&host);
  std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
  auto* se = &dynamic_cast<GrimoireEditor*>(ed.get())->getView();
  auto feed = [&](int blocks) {
    static int b0 = 0;
    for (int b = 0; b < blocks; ++b, ++b0) {
      for (int i = 0; i < 512; ++i) {
        float t = float(b0 * 512 + i) / 44100.0f;
        float s = 0.3f * std::sin(2.0f * 3.14159f * 220.0f * t) * (std::fmod(t, 0.5f) < 0.1f ? 1.0f : 0.3f)
                + 0.1f * std::sin(2.0f * 3.14159f * 331.0f * t);
        for (int c = 0; c < 4; ++c) buf.setSample(c, i, s);
      }
      juce::MidiBuffer midi;
      if (b0 % 20 == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 48 + (b0 / 20) % 12, 0.8f), 10);
      proc.processBlock(buf, midi);
      juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
    }
  };
  ed->setVisible(true);
  ed->setSize(1300, 1079);  // resized window: everything should scale
  // Show the new hybrid modes in the screenshots.
  proc.apvts.getParameter("wrp_mode")->setValueNotifyingHost(0.5f);   // Synth
  proc.apvts.getParameter("wrp_notes")->setValueNotifyingHost(1.0f);  // Scale Random
  proc.apvts.getParameter("rng_exciter")->setValueNotifyingHost(1.0f);
  proc.apvts.getParameter("rng_trig")->setValueNotifyingHost(0.5f);   // Audio
  proc.apvts.getParameter("rng_notes")->setValueNotifyingHost(0.5f);  // Scale Up
  for (int m = 0; m < 5; ++m) {
    se->select(m);
    feed(160);
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    juce::File f(juce::File::getCurrentWorkingDirectory().getChildFile("ui_" + juce::String(m) + ".png"));
    f.deleteFile();
    juce::FileOutputStream os(f);
    juce::PNGImageFormat().writeImageToStream(img, os);
  }
  printf("snapshots written\n");
  ed.reset();
  proc.setPlayHead(nullptr);
  return 0;
}
