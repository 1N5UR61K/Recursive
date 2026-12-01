// Headless test of the plugin classes: processes audio + MIDI, checks state
// save/restore, and renders the editor to PNG files for a visual check.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "../../plugin/PluginProcessor.h"
#include "../../plugin/PluginEditor.h"
#include "../../plugin/SamplerPage.h"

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

  // --- Sample player: write a test WAV (48 kHz, plays in a 44.1 kHz session).
  juce::File wav = juce::File::getCurrentWorkingDirectory().getChildFile("test_sample.wav");
  {
    wav.deleteFile();
    juce::AudioBuffer<float> sb(2, 48000);
    for (int i = 0; i < 48000; ++i) {
      float t = i / 48000.0f;
      float env = std::exp(-std::fmod(t, 0.25f) * 18.0f);  // 4 hits
      float v = 0.5f * env * std::sin(2.0f * 3.14159f * 80.0f * t);
      sb.setSample(0, i, v); sb.setSample(1, i, v);
    }
    juce::WavAudioFormat fmt;
    std::unique_ptr<juce::AudioFormatWriter> w(fmt.createWriterFor(new juce::FileOutputStream(wav), 48000.0, 2, 24, {}, 0));
    w->writeFromAudioSampleBuffer(sb, 0, sb.getNumSamples());
  }
  {
    auto spp = std::make_unique<GrimoireProcessor>();
    auto& sp = *spp;
    sp.setPlayConfigDetails(2, 2, 44100.0, 512);
    sp.prepareToPlay(44100.0, 512);
    for (int m = 0; m < 5; ++m) sp.apvts.getParameter(juce::String(params::slotPrefix(m)) + "_on")->setValueNotifyingHost(0.0f);
    juce::String err;
    bool ok = sp.loadSample(wav, err);
    printf("sample load: %s %s\n", ok ? "ok" : "FAILED", err.toRawUTF8());
    juce::AudioBuffer<float> b2(2, 512); juce::MidiBuffer mm;
    auto runBlocks = [&](int blocks, double& pk, double& step, bool& bad) {
      float prev = 0.0f;
      for (int b = 0; b < blocks; ++b) {
        b2.clear();
        sp.processBlock(b2, mm);
        for (int i = 0; i < 512; ++i) {
          float v = b2.getSample(0, i);
          if (!std::isfinite(v)) bad = true;
          pk = std::max(pk, (double)std::fabs(v));
          step = std::max(step, (double)std::fabs(v - prev));
          prev = v;
        }
      }
    };
    double pk = 0, st = 0; bool bad = false;
    runBlocks(20, pk, st, bad);
    printf("source Live, silent input: peak %.3f (expect 0)\n", pk);
    sp.apvts.getParameter("in_src")->setValueNotifyingHost(sp.apvts.getParameter("in_src")->convertTo0to1(1.0f));
    pk = 0; st = 0; runBlocks(200, pk, st, bad);
    printf("source Sample: peak %.3f (expect ~0.5), max step %.4f, %s\n", pk, st, bad ? "NaN!" : "ok");
    // Sidechain: Morphic with sidechain carrier, fully wet.
    sp.apvts.getParameter("wrp_on")->setValueNotifyingHost(1.0f);
    sp.apvts.getParameter("wrp_mix")->setValueNotifyingHost(1.0f);
    sp.apvts.getParameter("wrp_carrier")->setValueNotifyingHost(1.0f);  // Sidechain
    sp.apvts.getParameter("in_src")->setValueNotifyingHost(1.0f);       // Sample as Sidechain
    pk = 0; st = 0; runBlocks(200, pk, st, bad);
    printf("sample as sidechain, silent input: peak %.3f, %s\n", pk, bad ? "NaN!" : "ok");
    // DAW stopped: the sample should fade out and stay silent.
    struct Stopped : juce::AudioPlayHead {
      juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo p; p.setIsPlaying(false); p.setBpm(120.0); p.setPpqPosition(0.0); return p;
      }
    } stopped;
    for (int m = 0; m < 5; ++m) sp.apvts.getParameter(juce::String(params::slotPrefix(m)) + "_on")->setValueNotifyingHost(0.0f);
    sp.apvts.getParameter("in_src")->setValueNotifyingHost(sp.apvts.getParameter("in_src")->convertTo0to1(1.0f));
    sp.setPlayHead(&stopped);
    pk = 0; st = 0; runBlocks(5, pk, st, bad);
    pk = 0; runBlocks(20, pk, st, bad);
    printf("DAW stopped: peak %.4f (expect 0)\n", pk);
    sp.setPlayHead(nullptr);
    printf("slices after load: %d\n", sp.getSliceMap().count);

    // --- Undo / redo.
    auto* drv = sp.apvts.getParameter("drv_drive");
    const float v0 = drv->getValue();
    drv->beginChangeGesture(); drv->setValueNotifyingHost(0.9f); drv->endChangeGesture();
    sp.undo();
    printf("undo knob:   %.3f (expect %.3f)\n", drv->getValue(), v0);
    sp.redo();
    printf("redo knob:   %.3f (expect 0.900)\n", drv->getValue());
    auto o0 = sp.getOrder();
    sp.changeOrder({ 4, 3, 2, 1, 0 });
    sp.undo();
    printf("undo order:  %s\n", sp.getOrder() == o0 ? "ok" : "FAILED");
    const int ord0 = sp.getSliceMap().order[0];
    sp.editSlices("test", [](mmfx::SliceMap& m) { std::swap(m.order[0], m.order[1]); m.reverse[m.order[0]] = true; });
    const int ord1 = sp.getSliceMap().order[0];
    sp.undo();
    printf("undo slices: order[0] %d -> %d -> %d (expect back to %d)\n", ord0, ord1, sp.getSliceMap().order[0], ord0);
    for (int i = 0; i < 40; ++i) { drv->beginChangeGesture(); drv->setValueNotifyingHost(i / 40.0f); drv->endChangeGesture(); }
    int steps = 0;
    while (sp.undo()) ++steps;
    printf("undo depth:  %d steps undone\n", steps);

    // --- Drag-out export of a slice.
    auto exported = sp.exportSlot(1);
    printf("export slot 1: %s (%lld bytes)\n", exported.getFileName().toRawUTF8(), (long long)exported.getSize());

    // Project save / reload keeps the sample and the slice edits.
    sp.editSlices("rev", [](mmfx::SliceMap& m) { m.reverse[1] = true; m.pitch[2] = 5.0f; });
    juce::MemoryBlock st2; sp.getStateInformation(st2);
    auto rp = std::make_unique<GrimoireProcessor>();
    rp->setStateInformation(st2.getData(), int(st2.getSize()));
    printf("restored sample: '%s', %d slices, reverse[1]=%d pitch[2]=%.0f\n", rp->getSampleName().toRawUTF8(),
           rp->getSliceMap().count, int(rp->getSliceMap().reverse[1]), rp->getSliceMap().pitch[2]);
  }
  { juce::String e; proc.loadSample(wav, e); }  // so the screenshots show a loaded sample
  proc.editSlices("demo", [](mmfx::SliceMap& m) {
    if (m.count > 3) { m.reverse[1] = true; m.pitch[2] = 7.0f; m.retrig[3] = 0.25f; std::swap(m.order[0], m.order[2]); }
  });
  proc.apvts.getParameter("in_src")->setValueNotifyingHost(proc.apvts.getParameter("in_src")->convertTo0to1(2.0f));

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
  for (int m = 0; m < 6; ++m) {
    se->select(m);
    if (auto* spg = dynamic_cast<SamplerPage*>(se->getPage())) { spg->selection = { 1, 2 }; spg->selectionChanged(); }
    auto shot = [&](const juce::String& name) {
      auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
      juce::File f(juce::File::getCurrentWorkingDirectory().getChildFile(name));
      f.deleteFile();
      juce::FileOutputStream os(f);
      juce::PNGImageFormat().writeImageToStream(img, os);
    };
    if (m == 5) {  // rolling resampler: record, screenshot while recording, stop and keep
      proc.apvts.getParameter("rs_len")->setValueNotifyingHost(0.0f);  // 11 s
      proc.setResampling(true);
      feed(400);
      printf("resampler: recording %d of %d frames\n", proc.getRecorder().recorded(), proc.getRecorder().capacity());
      shot("ui_5_rec.png");
      feed(800);  // > 11 s: the buffer must wrap and keep only the last 11 s
      proc.setResampling(false);
      double cr = 0;
      auto* cap = proc.getCapture(cr);
      float pk = 0; bool nan = false;
      for (int c = 0; c < 2 && cap; ++c)
        for (int i = 0; i < cap->getNumSamples(); ++i) { float v = cap->getSample(c, i); nan |= !std::isfinite(v); pk = std::max(pk, std::abs(v)); }
      printf("resampler: captured %d frames (%.2f s at %.0f Hz), peak %.3f, NaN %s\n", cap ? cap->getNumSamples() : 0,
             cap ? cap->getNumSamples() / cr : 0.0, cr, pk, nan ? "YES" : "no");
      auto wf = proc.writeCapture(1000, 1000 + 44100);
      printf("resampler: wrote %s (%lld bytes)\n", wf.getFullPathName().toRawUTF8(), (long long)wf.getSize());
      wf.deleteFile();
    }
    feed(160);
    shot("ui_" + juce::String(m) + ".png");
  }
  printf("snapshots written\n");
  // Real desktop window: must be painted by the software renderer (Direct2D lost text).
  ed->addToDesktop(juce::ComponentPeer::windowHasTitleBar);
  juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
  if (auto* peer = ed->getPeer())
    printf("window renderer: %s\n", peer->getAvailableRenderingEngines()[peer->getCurrentRenderingEngine()].toRawUTF8());
  ed->removeFromDesktop();
  printf("text drop parse: %s\n", GrimoireView::audioFileFromText("file:///" + wav.getFullPathName().replaceCharacter('\\', '/')).existsAsFile() ? "ok" : "FAILED");
  ed.reset();
  proc.setPlayHead(nullptr);
  return 0;
}
