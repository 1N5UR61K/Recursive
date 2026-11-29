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
  return 0;
}
