// Headless test of the plugin classes: processes audio + MIDI, checks state
// save/restore, and renders the editor to PNG files for a visual check.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "../../plugin/PluginProcessor.h"
#include "../../plugin/PluginEditor.h"
#include "../../plugin/SamplerPage.h"
#include "../../plugin/KeyCommandsWindow.h"
#include "sampler/tempo.h"
#include "modules/mi_modules.h"

// v1.0 checks shared by both editions.
static void commonChecks() {
  // Everything starts off.
  {
    auto pp = std::make_unique<GrimoireProcessor>();
    int on = 0;
    for (int m = 0; m < 5; ++m) on += pp->apvts.getParameter(juce::String(params::slotPrefix(m)) + "_on")->getValue() > 0.5f ? 1 : 0;
    printf("default state: %d modules on (expect 0)  %s\n", on, on == 0 ? "ok" : "FAILED");
  }
  // Modulation stands still while the DAW is stopped, runs while it plays, and runs with no transport at all.
  {
    struct Head : juce::AudioPlayHead {
      bool playing = false;
      double ppq = 0.0;
      juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo p; p.setIsPlaying(playing); p.setBpm(120.0); p.setPpqPosition(ppq); return p;
      }
    } head;
    auto pp = std::make_unique<GrimoireProcessor>();
    auto& p = *pp;
    p.setPlayConfigDetails(2, 2, 44100.0, 512);
    p.prepareToPlay(44100.0, 512);
    auto setP = [&](const juce::String& id, float plain) { auto* q = p.apvts.getParameter(id); q->setValueNotifyingHost(q->convertTo0to1(plain)); };
    const auto& dests = params::modDestinations();
    const int cut = int(std::find(dests.begin(), dests.end(), juce::String("flt_cutoff")) - dests.begin());
    setP("mod1_type", 1.0f); setP("mod1_sync", 0.0f); setP("mod1_rate", 3.0f);
    p.setModRow(0, 1, cut + 1, 0.8f, "test");
    juce::AudioBuffer<float> b(2, 512); juce::MidiBuffer mm;
    auto run = [&](int blocks) {
      float lo = 9.0f, hi = -9.0f;
      for (int i = 0; i < blocks; ++i) {
        b.clear();
        if (head.playing) head.ppq += 512.0 / 44100.0 * 2.0;
        p.processBlock(b, mm);
        const float v = p.rowShown[0].load();
        lo = std::min(lo, v); hi = std::max(hi, v);
      }
      return hi - lo;
    };
    const float free = run(60);
    p.setPlayHead(&head);
    run(2);
    const float stopped = run(60);
    head.playing = true;
    const float playing = run(60);
    p.setPlayHead(nullptr);
    printf("modulation: no transport moves %.3f, DAW stopped moves %.4f (expect 0), DAW playing moves %.3f  %s\n", free, stopped,
           playing, (free > 0.1f && stopped < 1e-4f && playing > 0.1f) ? "ok" : "FAILED");
    // Unipolar / Bipolar: unipolar never goes below the knob, bipolar swings both ways.
    {
      auto* cutP = p.apvts.getParameter("flt_cutoff");
      const float base = cutP->getValue();
      auto range = [&](bool bip) {
        p.apvts.getParameter("mod1_bip")->setValueNotifyingHost(bip ? 1.0f : 0.0f);
        float lo = 9.0f, hi = -9.0f;
        for (int i = 0; i < 120; ++i) {
          b.clear(); p.processBlock(b, mm);
          const float v = p.rowShown[0].load();
          lo = std::min(lo, v); hi = std::max(hi, v);
        }
        return std::make_pair(lo - base, hi - base);
      };
      setP("mm1_amt", 0.2f);
      const auto uni = range(false), bi = range(true);
      printf("polarity: knob at %.3f, unipolar moves %+.3f..%+.3f (expect >= 0), bipolar %+.3f..%+.3f (expect both sides)  %s\n",
             base, uni.first, uni.second, bi.first, bi.second,
             (uni.first > -0.002f && uni.second > 0.1f && bi.first < -0.1f && bi.second > 0.1f) ? "ok" : "FAILED");
      // A session from before the switch existed: its LFO loads as Bipolar (as it sounded then).
      p.apvts.getParameter("mod1_bip")->setValueNotifyingHost(0.0f);
      juce::MemoryBlock s0; p.getStateInformation(s0);
      auto xml = juce::AudioProcessor::getXmlFromBinary(s0.getData(), int(s0.getSize()));
      for (int m = 1; m <= 4; ++m)
        if (auto* e = xml->getChildByAttribute("id", "mod" + juce::String(m) + "_bip")) xml->removeChildElement(e, true);
      juce::MemoryBlock old; juce::AudioProcessor::copyXmlToBinary(*xml, old);
      auto op = std::make_unique<GrimoireProcessor>();
      op->setStateInformation(old.getData(), int(old.getSize()));
      const bool lfoBi = op->apvts.getRawParameterValue("mod1_bip")->load() > 0.5f;
      const bool offUni = op->apvts.getRawParameterValue("mod2_bip")->load() < 0.5f;
      printf("old session: LFO slot loads %s, empty slot %s  %s\n", lfoBi ? "Bipolar" : "Unipolar", offUni ? "Unipolar" : "Bipolar",
             lfoBi && offUni ? "ok" : "FAILED");
      setP("mm1_amt", 0.8f);
    }
    // 32 matrix rows: fill them all, then undo the last one.
    int filled = 0;
    for (int r = 0; r < GrimoireProcessor::kRows; ++r) {
      const int fr = p.freeModRow();
      if (fr < 0) break;
      p.setModRow(fr, 1 + r % 4, 1 + r % int(dests.size()), 0.25f, "fill");
      ++filled;
    }
    const int full = p.freeModRow();
    p.undo();
    const int back = p.freeModRow();
    printf("mod matrix: %d rows (expect 32), filled %d more (row 1 was used), full -> %d, undo frees row %d  %s\n",
           GrimoireProcessor::kRows, filled, full, back + 1,
           (GrimoireProcessor::kRows == 32 && filled == 31 && full == -1 && back == 31) ? "ok" : "FAILED");
    // The new rows are saved with the project.
    juce::MemoryBlock s; p.getStateInformation(s);
    auto rp = std::make_unique<GrimoireProcessor>();
    rp->setStateInformation(s.getData(), int(s.getSize()));
    const int src31 = juce::roundToInt(rp->apvts.getRawParameterValue(params::rowId(30, "src"))->load());
    printf("mod row 31 after save/reload: source %d (expect %d)  %s\n", src31, 1 + 29 % 4, src31 == 1 + 29 % 4 ? "ok" : "FAILED");
  }
}

static int coreTest();

// Plangent Modal Bank: every material as a filter (input) and struck (internal, by audio hits),
// plus a fast morph sweep. Sound comes out, no overload, no NaN; CPU per voice.
static void checkModalBank() {
  bool allOk = true;
  double worstCpu = 0.0;
  for (int ex : { 0, 1 })
    for (int mat = 0; mat < mmfx::ModalBank::kMaterials; ++mat) {
      mmfx::RingsModule m;
      m.params.model = mmfx::RingsModule::MODAL_BANK;
      m.params.exciter = ex;
      m.params.trigger = mmfx::RingsModule::TRIG_AUDIO;
      m.params.materialA = mat; m.params.materialB = (mat + 7) % mmfx::ModalBank::kMaterials;
      m.params.partials = 64.0f; m.params.polyphony = 4; m.params.followMidi = false; m.params.pitch = 43.0f;
      m.prepare(44100.0, 512);
      std::vector<float> l(512), r(512);
      double peak = 0, sum = 0; long cnt = 0; bool nan = false;
      mmfx::ProcessContext ctx{};
      const auto t0 = juce::Time::getHighResolutionTicks();
      for (int b = 0; b < 200; ++b) {
        m.params.morph = 0.5f + 0.5f * std::sin(b * 0.2f);  // fast morph sweep
        for (int i = 0; i < 512; ++i) {
          const float t = float(b * 512 + i) / 44100.0f;
          const float hit = std::fmod(t, 0.5f) < 0.01f ? 1.0f : 0.0f;  // a click every half second
          const float noise = (float(std::rand()) / RAND_MAX - 0.5f) * 0.3f;
          l[size_t(i)] = r[size_t(i)] = hit * 0.8f + noise * (std::fmod(t, 0.5f) < 0.08f ? 1.0f : 0.1f);
        }
        m.process(l.data(), r.data(), 512, ctx);
        for (int i = 0; i < 512; ++i) {
          if (!std::isfinite(l[size_t(i)]) || !std::isfinite(r[size_t(i)])) nan = true;
          if (b > 10) { peak = std::max(peak, double(std::fabs(l[size_t(i)]))); sum += l[size_t(i)] * l[size_t(i)]; ++cnt; }
        }
      }
      const double secs = juce::Time::highResolutionTicksToSeconds(juce::Time::getHighResolutionTicks() - t0);
      const double cpu = 100.0 * secs / (200.0 * 512.0 / 44100.0);
      worstCpu = std::max(worstCpu, cpu);
      const double rms = std::sqrt(sum / std::max(1L, cnt));
      const bool ok = !nan && peak <= 1.0 && rms > 0.003;
      allOk = allOk && ok;
      printf("plangent %s %-12s peak %.2f rms %.3f cpu %.1f%% %s\n", ex ? "struck" : "filter", mmfx::ModalBank::materialName(mat), peak, rms, cpu, ok ? "ok" : "FAILED");
    }
  printf("plangent modal bank: %s (worst cpu %.1f%%, 4 voices x 64 modes)\n", allOk ? "ok" : "FAILED", worstCpu);
}

// Every Morphic wave in Synth and Cross-mod: sound comes out, no overload, no NaN.
static void checkMorphicWaves() {
  bool allOk = true;
  for (int mode : { 1, 0 })
    for (int car = 0; car < mmfx::OSC_COUNT; ++car) {
      if (car == mmfx::OSC_SIDECHAIN) continue;
      mmfx::WarpsModule w;
      w.params.mode = mode; w.params.carrier = car; w.params.shape = 0.7f; w.params.followMidi = false;
      w.prepare(44100.0, 512);
      std::vector<float> l(512), r(512);
      double peak = 0, sum = 0; long cnt = 0; bool nan = false;
      mmfx::ProcessContext ctx{};
      for (int b = 0; b < 120; ++b) {
        for (int i = 0; i < 512; ++i) {
          const float t = float(b * 512 + i) / 44100.0f;
          l[size_t(i)] = r[size_t(i)] = 0.4f * std::sin(6.2831853f * 110.0f * t) * (std::fmod(t, 0.4f) < 0.2f ? 1.0f : 0.05f);
        }
        w.process(l.data(), r.data(), 512, ctx);
        for (int i = 0; i < 512; ++i) {
          if (!std::isfinite(l[size_t(i)])) nan = true;
          if (b > 20) { peak = std::max(peak, double(std::fabs(l[size_t(i)]))); sum += l[size_t(i)] * l[size_t(i)]; ++cnt; }
        }
      }
      const double rms = std::sqrt(sum / std::max(1L, cnt));
      const bool ok = !nan && peak < 1.6 && rms > 0.01;
      allOk = allOk && ok;
      printf("morphic %s wave %2d: peak %.2f rms %.3f %s\n", mode ? "synth" : "xmod ", car, peak, rms, ok ? "ok" : "FAILED");
    }
  printf("morphic waves: %s\n", allOk ? "ok" : "FAILED");
  // v1.3: the four FM waves x the three FM types (Algorithm knob in Synth): sound, no NaN, and the types differ.
  bool fmOk = true;
  for (int car : { mmfx::OSC_FM, mmfx::OSC_FM_STACK, mmfx::OSC_FM_BELL, mmfx::OSC_FM_DUO }) {
    double rmsOf[3] = {};
    std::vector<float> first[3];
    for (int law = 0; law < 3; ++law) {
      mmfx::WarpsModule w;
      w.params.mode = 1; w.params.carrier = car; w.params.shape = 0.8f; w.params.followMidi = false;
      w.params.algorithm = law / 3.0f + 0.15f;
      w.prepare(44100.0, 512);
      std::vector<float> l(512), r(512);
      double sum = 0, peak = 0; long cnt = 0; bool nan = false;
      mmfx::ProcessContext ctx{};
      for (int b = 0; b < 60; ++b) {
        for (int i = 0; i < 512; ++i) l[size_t(i)] = r[size_t(i)] = 0.4f * std::sin(6.2831853f * 110.0f * float(b * 512 + i) / 44100.0f);
        w.process(l.data(), r.data(), 512, ctx);
        for (int i = 0; i < 512; ++i) {
          if (!std::isfinite(l[size_t(i)])) nan = true;
          if (b > 20) { peak = std::max(peak, double(std::fabs(l[size_t(i)]))); sum += l[size_t(i)] * l[size_t(i)]; ++cnt; }
        }
        if (b == 40) first[law] = l;
      }
      rmsOf[law] = std::sqrt(sum / std::max(1L, cnt));
      const bool ok = !nan && peak < 1.6 && rmsOf[law] > 0.01;
      fmOk = fmOk && ok;
      static const char* laws[] = { "expo", "linear", "thru-zero" };
      printf("morphic fm wave %d %-9s: peak %.2f rms %.3f %s\n", car, laws[law], peak, rmsOf[law], ok ? "ok" : "FAILED");
    }
    double diff = 0;
    for (size_t i = 0; i < 512; ++i) diff += std::fabs(first[0][i] - first[2][i]);
    if (diff < 1.0) { fmOk = false; printf("morphic fm wave %d: expo and thru-zero sound the same  FAILED\n", car); }
  }
  printf("morphic fm types: %s\n", fmOk ? "ok" : "FAILED");

  // v1.4: Synth Sine at Timbre 0% is a pure sine (the fold used to flatten its tops).
  {
    mmfx::WarpsModule w;
    w.params.mode = 1; w.params.carrier = 0; w.params.timbre = 0.0f; w.params.followMidi = false; w.params.pitch = 45.0f;
    w.prepare(48000.0, 480);
    std::vector<float> l(480), r(480), out;
    mmfx::ProcessContext ctx{};
    for (int b = 0; b < 200; ++b) {
      for (int i = 0; i < 480; ++i) l[size_t(i)] = r[size_t(i)] = 0.5f * std::sin(6.2831853f * 220.0f * float(b * 480 + i) / 48000.0f);
      w.process(l.data(), r.data(), 480, ctx);
      if (b >= 150) out.insert(out.end(), l.begin(), l.end());
    }
    // Fit a sine at the note's pitch (110 Hz) and measure what is left over.
    const double f = 440.0 * std::pow(2.0, (45.0 - 69.0) / 12.0);
    double sc = 0, cc = 0, en = 0;
    for (size_t i = 0; i < out.size(); ++i) {
      const double ph = 6.283185307 * f * double(i) / 48000.0;
      sc += out[i] * std::sin(ph); cc += out[i] * std::cos(ph); en += out[i] * out[i];
    }
    const double fund = 2.0 * (sc * sc + cc * cc) / double(out.size());
    const double thd = std::sqrt(std::max(0.0, en - fund) / std::max(1e-12, fund));
    printf("synth sine at timbre 0: distortion %.2f%% (expect < 1%%)  %s\n", thd * 100.0, thd < 0.01 ? "ok" : "FAILED");
  }
  // v1.4: the Algorithm knob's job on the other waves (Synth): sound, no NaN, and it changes the sound.
  bool altOk = true;
  for (int car : { mmfx::OSC_SQUARE, mmfx::OSC_SUPERSAW, mmfx::OSC_FOLD, mmfx::OSC_FORMANT, mmfx::OSC_HARMONICS,
                   mmfx::OSC_CHORD, mmfx::OSC_PHASEDIST }) {
    std::vector<float> res[3];
    for (int k = 0; k < 3; ++k) {
      mmfx::WarpsModule w;
      w.params.mode = 1; w.params.carrier = car; w.params.shape = 0.6f; w.params.followMidi = false;
      w.params.algorithm = k == 0 ? 0.05f : k == 1 ? 0.5f : 0.95f;
      w.prepare(44100.0, 512);
      std::vector<float> l(512), r(512);
      double sum = 0, peak = 0; long cnt = 0; bool nan = false;
      mmfx::ProcessContext ctx{};
      for (int b = 0; b < 50; ++b) {
        for (int i = 0; i < 512; ++i) l[size_t(i)] = r[size_t(i)] = 0.4f * std::sin(6.2831853f * 110.0f * float(b * 512 + i) / 44100.0f);
        w.process(l.data(), r.data(), 512, ctx);
        for (int i = 0; i < 512; ++i) {
          if (!std::isfinite(l[size_t(i)])) nan = true;
          if (b > 20) { peak = std::max(peak, double(std::fabs(l[size_t(i)]))); sum += l[size_t(i)] * l[size_t(i)]; ++cnt; }
        }
        if (b == 40) res[k] = l;
      }
      const double rms = std::sqrt(sum / std::max(1L, cnt));
      const bool ok = !nan && peak < 1.6 && rms > 0.01;
      altOk = altOk && ok;
      printf("morphic wave %2d algorithm %.2f: peak %.2f rms %.3f %s\n", car, w.params.algorithm, peak, rms, ok ? "ok" : "FAILED");
    }
    double diff = 0;
    for (size_t i = 0; i < 512; ++i) diff += std::fabs(res[0][i] - res[2][i]);
    if (diff < 1.0) { altOk = false; printf("morphic wave %d: Algorithm changes nothing  FAILED\n", car); }
  }
  printf("morphic algorithm on other waves: %s\n", altOk ? "ok" : "FAILED");
}

// v1.3: synced modulators follow the sampler's tempo in the standalone (no DAW), whatever the input source,
// and keep following it when the tempo changes while playing.
static void checkModFollowsSamplerTempo(const juce::File& wav) {
  const char* typeNames[] = { "", "LFO", "", "", "AD", "Shape", "Step" };
  bool allOk = true;
  for (int source : { 1, 0 }) {     // Sample, Live input
    for (int type : { 1, 4, 5, 6 }) {  // LFO, AD, Shape, Step Mod
      auto pp = std::make_unique<GrimoireProcessor>();
      auto& p = *pp;
      p.setPlayConfigDetails(2, 2, 48000.0, 480);
      p.prepareToPlay(48000.0, 480);
      auto setP = [&p](const juce::String& id, float v) { auto* q = p.apvts.getParameter(id); q->setValueNotifyingHost(q->convertTo0to1(v)); };
      juce::String err;
      p.loadSample(wav, err, false);
      setP("in_src", float(source));
      setP("smp_sync", 1.0f);  // Free: the BPM box
      setP("smp_bpm", 120.0f);
      setP("mod1_type", float(type));
      setP("mod1_sync", 1.0f);
      auto* note = dynamic_cast<juce::AudioParameterChoice*>(p.apvts.getParameter("mod1_note"));
      const int q = note->choices.indexOf("1/4");
      note->setValueNotifyingHost(note->convertTo0to1(float(q)));
      p.setFreePlaying(true);
      juce::AudioBuffer<float> buf(2, 480);
      juce::MidiBuffer midi;
      // Counts phase wraps (cycles) over `secs` seconds.
      auto cycles = [&](double secs) {
        int wraps = 0; float prev = p.modulator(0).shownPhase.load();
        for (int b = 0; b < int(secs * 100); ++b) {
          buf.clear();
          p.processBlock(buf, midi);
          const float ph = p.modulator(0).shownPhase.load();
          if (ph < prev - 0.5f) ++wraps;
          prev = ph;
        }
        return wraps;
      };
      cycles(0.5);
      const int at120 = cycles(4.0);  // 1/4 at 120 BPM = 2 per second -> 8
      setP("smp_bpm", 60.0f);
      cycles(0.5);
      const int at60 = cycles(4.0);   // -> 4
      const bool ok = std::abs(at120 - 8) <= 1 && std::abs(at60 - 4) <= 1;
      allOk = allOk && ok;
      printf("synced %-5s (%s): 1/4 at 120 BPM %d cycles in 4 s (expect 8), at 60 BPM %d (expect 4)  %s\n", typeNames[type],
             source == 1 ? "sample" : "live", at120, at60, ok ? "ok" : "FAILED");
    }
  }
  printf("modulators follow the sampler tempo: %s\n", allOk ? "ok" : "FAILED");
}

// v1.5: Note retrig (mod<i>_retrig). Off: notes leave the cycle alone (free or synced). On: each note restarts it.
static void checkNoteRetrigger(const juce::File& wav) {
  bool allOk = true;
  for (int sync : { 0, 1 })
    for (int retrig : { 0, 1 }) {
      auto pp = std::make_unique<GrimoireProcessor>();
      auto& p = *pp;
      p.setPlayConfigDetails(2, 2, 48000.0, 480);
      p.prepareToPlay(48000.0, 480);
      auto setP = [&p](const juce::String& id, float v) { auto* q = p.apvts.getParameter(id); q->setValueNotifyingHost(q->convertTo0to1(v)); };
      juce::String err;
      p.loadSample(wav, err, false);
      setP("in_src", 1.0f);
      setP("smp_sync", 1.0f);
      setP("smp_bpm", 120.0f);
      setP("mod1_type", 1.0f);  // LFO
      setP("mod1_sync", float(sync));
      setP("mod1_rate", 0.1f);  // Free: 10 s per cycle
      auto* note = dynamic_cast<juce::AudioParameterChoice*>(p.apvts.getParameter("mod1_note"));
      note->setValueNotifyingHost(note->convertTo0to1(0.0f));  // 4/1: the slowest synced note value (8 s at 120)
      setP("mod1_retrig", float(retrig));
      p.setFreePlaying(true);
      juce::AudioBuffer<float> buf(2, 480);
      float lowest = 1.0f, last = 0.0f;
      for (int b = 0; b < 300; ++b) {  // 3 s, a short note every 100 ms
        juce::MidiBuffer midi;
        if (b % 10 == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 48, 0.8f), 0);
        if (b % 10 == 2) midi.addEvent(juce::MidiMessage::noteOff(1, 48), 0);
        buf.clear();
        p.processBlock(buf, midi);
        last = p.modulator(0).shownPhase.load();
        if (b > 150 && b % 10 == 1) lowest = std::min(lowest, last);
      }
      // Off: the slow cycle has moved on (~0.3 of a cycle in 3 s free, or along the slow synced note).
      // On: right after each note it is back at the start.
      const bool ok = retrig ? lowest < 0.02f : lowest > 0.05f;
      allOk = allOk && ok;
      printf("note retrig %s, %s: phase just after a note %.3f  %s\n", retrig ? "on " : "off", sync ? "synced" : "free  ", lowest, ok ? "ok" : "FAILED");
    }
  printf("note retrigger switch: %s\n", allOk ? "ok" : "FAILED");
}

// v1.2: user scales. Their notes come from usr1_notes / usr2_notes (12-bit masks) and follow edits at once.
static void checkUserScales() {
  using mmfx::Scales;
  auto pp = std::make_unique<GrimoireProcessor>();
  auto& p = *pp;
  auto setP = [&p](const juce::String& id, float v) { auto* q = p.apvts.getParameter(id); q->setValueNotifyingHost(q->convertTo0to1(v)); };
  const bool names = Scales::count() == 40 && juce::String(Scales::name(38)) == "User 1" && juce::String(Scales::name(39)) == "User 2";
  setP("usr1_notes", float((1 << 0) | (1 << 4) | (1 << 7)));  // root, major third, fifth
  mmfx::ScaleWalker w;
  w.reset();
  juce::String seq;
  for (int i = 0; i < 7; ++i) seq << int(w.next(mmfx::ScaleWalker::UP, p.resolveScale(Scales::kUser1), 0.0f, 2)) << " ";
  const bool walk = seq.trim() == "0 4 7 12 16 19 0";
  setP("usr2_notes", 0.0f);  // nothing picked: the root alone
  const auto empty = Scales::get(p.resolveScale(Scales::kUser2));
  const bool snap = Scales::snap(5, p.resolveScale(Scales::kUser1)) == 4 && Scales::snap(-4, p.resolveScale(Scales::kUser1)) == -5;
  const bool plain = p.resolveScale(3) == 3;
  printf("user scales: names %s, Scale Up over C E G: %s, empty = root only %s, snap %s  %s\n", names ? "ok" : "wrong",
         seq.trim().toRawUTF8(), empty.len == 1 && empty.deg[0] == 0 ? "yes" : "no", snap ? "ok" : "wrong",
         names && walk && empty.len == 1 && snap && plain ? "ok" : "FAILED");
}

// v1.1: any slot can hold any module type.
static void checkSlotTypes() {
  using mmfx::Chain;
  auto pp = std::make_unique<GrimoireProcessor>();
  auto& p = *pp;
  p.setPlayConfigDetails(2, 2, 44100.0, 512);
  p.prepareToPlay(44100.0, 512);
  const int lat0 = p.getLatencySamples();
  auto setP = [&p](const juce::String& id, float v) { auto* q = p.apvts.getParameter(id); q->setValueNotifyingHost(q->convertTo0to1(v)); };
  juce::AudioBuffer<float> buf(2, 512);
  long blk = 0;
  // Runs n blocks of a 220 Hz sine; returns the largest sample-to-sample step, rms and a NaN flag.
  auto run = [&](int n, double& rms, bool& nan) {
    double step = 0, sum = 0; long cnt = 0; float prev = 0; nan = false;
    for (int b = 0; b < n; ++b, ++blk) {
      for (int i = 0; i < 512; ++i) {
        const float v = 0.3f * std::sin(6.2831853f * 220.0f * float(blk * 512 + i) / 44100.0f);
        buf.setSample(0, i, v); buf.setSample(1, i, v);
      }
      juce::MidiBuffer midi;
      p.processBlock(buf, midi);
      for (int i = 0; i < 512; ++i) {
        const float v = buf.getSample(0, i);
        if (!std::isfinite(v)) { nan = true; continue; }
        step = std::max(step, double(std::fabs(v - prev))); prev = v; sum += v * v; ++cnt;
      }
    }
    rms = std::sqrt(sum / std::max(1L, cnt));
    return step;
  };
  double rms = 0; bool nan = false;
  // Slot 0 on (Erosion), the others off; switch it to Magma while playing: no click.
  for (int m = 0; m < 5; ++m) setP(juce::String(params::slotPrefix(m)) + "_on", m == 0 ? 1.0f : 0.0f);
  run(40, rms, nan);
  const double steady = run(40, rms, nan);
  p.changeType(0, mmfx::MODULE_FILTER);
  const double during = run(40, rms, nan);
  const bool switched = p.getChain().type(0) == mmfx::MODULE_FILTER;
  printf("slot type switch Erosion -> Magma: %s, max step %.4f steady, %.4f while switching, rms %.3f  %s\n",
         switched ? "switched" : "NOT switched", steady, during, rms,
         switched && !nan && during < steady * 2.0 + 0.02 && rms > 0.01 ? "ok" : "FAILED");
  // Undo / redo of a type change.
  p.undo();
  const bool undone = p.slotType(0) == mmfx::MODULE_DRIVE;
  p.redo();
  printf("slot type undo/redo: %s  %s\n", undone && p.slotType(0) == mmfx::MODULE_FILTER ? "back and forth" : "wrong",
         undone && p.slotType(0) == mmfx::MODULE_FILTER ? "ok" : "FAILED");
  // Five Morphics in Synth mode (and every other type x5): sound, no NaN, same latency.
  for (int t = 0; t < 5; ++t) {
    p.setTypes({ t, t, t, t, t });
    for (int sl = 0; sl < 5; ++sl) {
      setP(juce::String(params::slotPrefix(sl)) + "_on", 1.0f);
      if (t == mmfx::MODULE_WARPS) setP(p.slotParam(sl, "wrp_mode"), 1.0f);
    }
    run(60, rms, nan);
    const bool ok = !nan && rms > 0.001 && rms < 2.0 && p.getLatencySamples() == lat0;
    printf("5 x %-8s: rms %.3f, latency %d (expect %d)  %s\n", Chain::moduleName(t), rms, p.getLatencySamples(), lat0, ok ? "ok" : "FAILED");
  }
  // Mixed types survive save / reload.
  const std::array<int, Chain::kSlots> mix { mmfx::MODULE_WARPS, mmfx::MODULE_WARPS, mmfx::MODULE_FILTER, mmfx::MODULE_FILTER, mmfx::MODULE_GLITCH };
  p.setTypes(mix);
  setP(p.slotParam(0, "wrp_timbre"), 0.83f);
  juce::MemoryBlock st; p.getStateInformation(st);
  auto qq = std::make_unique<GrimoireProcessor>();
  qq->setStateInformation(st.getData(), int(st.getSize()));
  const float tim = qq->apvts.getRawParameterValue(qq->slotParam(0, "wrp_timbre"))->load();
  printf("slot types after save/reload: %d %d %d %d %d, slot 1 Morphic timbre %.2f  %s\n", qq->getTypes()[0], qq->getTypes()[1],
         qq->getTypes()[2], qq->getTypes()[3], qq->getTypes()[4], tim, qq->getTypes() == mix && std::abs(tim - 0.83f) < 0.01f ? "ok" : "FAILED");
  // A session without types loads with every slot holding its own module.
  {
    auto rr = std::make_unique<GrimoireProcessor>();
    auto xml = juce::AudioProcessor::getXmlFromBinary(st.getData(), int(st.getSize()));
    if (xml) xml->removeAttribute("types");
    juce::MemoryBlock old; juce::AudioProcessor::copyXmlToBinary(*xml, old);
    rr->setStateInformation(old.getData(), int(old.getSize()));
    printf("old session (no types): %s\n", rr->getTypes() == Chain::defaultTypes() ? "default types  ok" : "FAILED");
  }
  // A mod row on a cloned knob (slot 1 as Magma: its cutoff) moves that slot's filter.
  {
    p.setTypes({ mmfx::MODULE_FILTER, 1, 2, 3, 4 });
    for (int m = 0; m < 5; ++m) setP(juce::String(params::slotPrefix(m)) + "_on", m == 0 ? 1.0f : 0.0f);
    const auto& dests = params::modDestinations();
    const juce::String id = p.slotParam(0, "flt_cutoff");
    const int idx = int(std::find(dests.begin(), dests.end(), id) - dests.begin());
    setP("mod1_type", 1.0f); setP("mod1_sync", 0.0f); setP("mod1_rate", 4.0f);
    setP("mm1_src", 1.0f); setP("mm1_dst", float(idx + 1)); setP("mm1_amt", 0.8f);
    float lo = 1e9f, hi = -1e9f;
    for (int k = 0; k < 40; ++k) { run(2, rms, nan); const float c = p.getChain().filterAt[0].params.cutoffHz; lo = std::min(lo, c); hi = std::max(hi, c); }
    printf("mod row on %s (slot 1 as Magma): cutoff %.0f..%.0f Hz  %s\n", id.toRawUTF8(), lo, hi,
           idx < int(dests.size()) && hi > lo * 1.5f ? "ok" : "FAILED");
  }
}

// The matrix target menu must show and set the same target as the parameter (v1.0.1: the effect
// edition hides the sampler targets, which used to shift every later choice by one or more).
static void checkMatrixMenu(GrimoireProcessor& p, juce::Component& root) {
  juce::ComboBox* box = nullptr;
  std::function<void(juce::Component&)> find = [&](juce::Component& c) {
    if (box != nullptr) return;
    if (auto* cb = dynamic_cast<juce::ComboBox*>(&c); cb != nullptr && cb->getTooltip() == params::tooltip("mm_dst")) { box = cb; return; }
    for (auto* ch : c.getChildren()) find(*ch);
  };
  find(root);
  if (box == nullptr) { printf("matrix target menu: not found  FAILED\n"); return; }
  const auto& dests = params::modDestinations();
  auto* dstP = p.apvts.getParameter(params::rowId(0, "dst"));
  int shown = 0, picked = 0, tested = 0;
  for (size_t i = 0; i < dests.size(); ++i) {
    if (edition::kCore && dests[i].startsWith("smp")) continue;
    auto* prm = p.apvts.getParameter(dests[i]);
    if (prm == nullptr) continue;
    ++tested;
    dstP->setValueNotifyingHost(dstP->convertTo0to1(float(i + 1)));      // parameter -> menu
    juce::MessageManager::getInstance()->runDispatchLoopUntil(2);
    if (box->getSelectedId() == int(i) + 2 && box->getText().isNotEmpty()) ++shown;
    box->setSelectedId(int(i) + 2, juce::sendNotificationSync);           // menu -> parameter
    box->setSelectedId(1, juce::sendNotificationSync);
    box->setSelectedId(int(i) + 2, juce::sendNotificationSync);
    if (juce::roundToInt(p.apvts.getRawParameterValue(params::rowId(0, "dst"))->load()) == int(i) + 1) ++picked;
  }
  printf("matrix target menu: %d of %d targets shown right, %d of %d picked right  %s\n", shown, tested, picked, tested,
         (shown == tested && picked == tested && tested > 0) ? "ok" : "FAILED");
}

// Snapshot of a knob while its modulation amount is being dragged (the pale band).
static void snapAmountBand(juce::Component& editor, juce::Component& root, const juce::String& id, const juce::String& file) {
  juce::Slider* knob = nullptr;
  std::function<void(juce::Component&)> find = [&](juce::Component& c) {
    if (knob != nullptr) return;
    if (auto* s = dynamic_cast<juce::Slider*>(&c); s != nullptr && s->getComponentID() == id) { knob = s; return; }
    for (auto* ch : c.getChildren()) find(*ch);
  };
  find(root);
  if (knob == nullptr) { printf("amount band: knob %s not found\n", id.toRawUTF8()); return; }
  knob->getProperties().set("modRange", 0.3f);
  knob->getProperties().set("modRangeBi", true);
  knob->getProperties().set("modRangeCol", int(0xff7fe3a0));
  knob->repaint();
  auto img = editor.createComponentSnapshot(editor.getLocalBounds(), true, 1.0f);
  juce::File f(juce::File::getCurrentWorkingDirectory().getChildFile(file));
  f.deleteFile();
  juce::FileOutputStream os(f);
  juce::PNGImageFormat().writeImageToStream(img, os);
  knob->getProperties().remove("modRange");
  printf("amount band snapshot: %s\n", file.toRawUTF8());
}

// Key commands (Settings > My commands): table, key presses, reassigning, conflicts, XML, search.
static void checkKeyCommands(GrimoireView& v, GrimoireProcessor& p, juce::Component* snapRoot) {
  auto ok = [](bool b) { return b ? "ok" : "FAILED"; };
  auto& map = keycmd::userMap();
  map.resetToDefaults();
  const bool sa = false;  // the test app is not the standalone
  // 1. Every default key parses, survives the text round trip, and no key is used twice.
  {
    int bad = 0, dup = 0, n = 0;
    std::vector<std::pair<juce::KeyPress, juce::String>> seen;
    for (auto& c : keycmd::commands()) {
      const auto keys = keycmd::keysFromText(c.defaultKeys);
      if (juce::String(c.defaultKeys).isNotEmpty() &&
          keys.size() != juce::StringArray::fromTokens(c.defaultKeys, ";", "").size()) ++bad;
      if (!(keycmd::keysFromText(keycmd::keysToText(keys)) == keys)) ++bad;
      for (auto& k : keys) {
        ++n;
        for (auto& s : seen) if (s.first == k) { ++dup; printf("  key %s used by %s and %s\n", k.getTextDescription().toRawUTF8(), s.second.toRawUTF8(), c.id); }
        seen.push_back({ k, c.id });
      }
    }
    printf("key commands: %d commands, %d default keys, %d unreadable, %d used twice  %s\n", int(keycmd::commands().size()), n, bad,
           dup, ok(bad == 0 && dup == 0));
  }
  // 2. A key press runs its command.
  auto on = [&](int m) { return p.apvts.getRawParameterValue(juce::String(params::slotPrefix(m)) + "_on")->load() > 0.5f; };
  const bool e0 = on(0);
  const bool ran = v.keyPressed(juce::KeyPress('1', juce::ModifierKeys::shiftModifier, '!'));
  printf("key Shift+1 -> Erosion on/off: %s  %s\n", on(0) != e0 ? "switched" : "no change", ok(ran && on(0) != e0));
  v.keyPressed(juce::KeyPress('2', {}, '2'));
  printf("key 2 -> shows Magma: page %d  %s\n", v.selectedPage(), ok(v.selectedPage() == 1));
  {
    const bool undone = v.keyPressed(juce::KeyPress('z', juce::ModifierKeys::commandModifier, 0));
    printf("key Ctrl+Z -> undo: Erosion back %s  %s\n", on(0) == e0 ? "yes" : "no", ok(undone && on(0) == e0));
  }
  v.keyPressed(juce::KeyPress('0', {}, '0'));
  if (auto* sp = dynamic_cast<SamplerPage*>(v.getPage())) {
    v.keyPressed(juce::KeyPress('=', {}, '='));
    v.keyPressed(juce::KeyPress('=', {}, '='));
    const double z = sp->sliceView().getZoom();
    v.keyPressed(juce::KeyPress(juce::KeyPress::numberPadSubtract));
    printf("keys = = then Num - -> sampler zoom %.0fx then %.0fx (expect 4, 2)  %s\n", z, sp->sliceView().getZoom(),
           ok(std::abs(z - 4.0) < 1e-6 && std::abs(sp->sliceView().getZoom() - 2.0) < 1e-6));
    v.keyPressed(juce::KeyPress('0', {}, '0'));
  } else {
    printf("key 0 -> zoom: sampler page not shown  FAILED\n");
  }
  printf("unassigned key (F12) is passed on: %s\n", ok(!v.keyPressed(juce::KeyPress(juce::KeyPress::F12Key))));

  // 3. The window: reassign through Assign, then the new key works and the old one doesn't.
  v.openKeyCommands();
  auto* w = v.keyCommandsWindow();
  if (w == nullptr) { printf("My commands window: didn't open  FAILED\n"); return; }
  auto& panel = w->panel();
  juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
  if (auto* peer = w->getPeer())
    printf("My commands window renderer: %s\n", peer->getAvailableRenderingEngines()[peer->getCurrentRenderingEngine()].toRawUTF8());
  panel.selectCommand("module.erosion.power");
  panel.startAssign(false);
  panel.keyCaptured(juce::KeyPress('j', {}, 'j'));
  const bool e1 = on(0);
  const bool newRan = v.keyPressed(juce::KeyPress('j', {}, 'j'));
  const bool e2 = on(0);
  const bool oldRan = v.keyPressed(juce::KeyPress('1', juce::ModifierKeys::shiftModifier, '!'));
  printf("reassigned Erosion on/off to J: J %s, Shift+1 %s  %s\n", e2 != e1 ? "switches" : "does nothing",
         (oldRan || on(0) != e2) ? "still switches" : "does nothing", ok(newRan && e2 != e1 && !oldRan && on(0) == e2));
  // Conflict: give Magma's switch the same key; swap.
  panel.selectCommand("module.magma.power");
  panel.startAssign(false);
  panel.keyCaptured(juce::KeyPress('j', {}, 'j'));
  printf("conflict found: %s (\"%s\")  %s\n", panel.hasConflict() ? "yes" : "no", panel.message().toRawUTF8(),
         ok(panel.hasConflict() && panel.message().contains("Erosion on / off")));
  panel.resolveConflict(true);
  printf("swapped: Magma = %s, Erosion = %s  %s\n", keycmd::prettyKeys(map.keysFor("module.magma.power")).toRawUTF8(),
         keycmd::prettyKeys(map.keysFor("module.erosion.power")).toRawUTF8(),
         ok(keycmd::keysToText(map.keysFor("module.magma.power")).equalsIgnoreCase("J") &&
            keycmd::keysToText(map.keysFor("module.erosion.power")).equalsIgnoreCase("shift + 2")));
  // Conflict, then cancel: nothing changes.
  {
    const auto before = map;
    panel.selectCommand("view.sampler");
    panel.startAssign(false);
    panel.keyCaptured(juce::KeyPress('j', {}, 'j'));
    panel.resolveConflict(false);
    printf("conflict cancelled: keys unchanged  %s\n", ok(map == before && !panel.hasConflict()));
  }
  panel.selectCommand("sampler.tap");
  panel.removeKeys();
  printf("removed Tap tempo's key: %s  %s\n", map.keysFor("sampler.tap").isEmpty() ? "none" : "still has one",
         ok(map.keysFor("sampler.tap").isEmpty() && !v.keyPressed(juce::KeyPress('t', {}, 't'))));
  panel.selectCommand("edit.undo");
  panel.startAssign(true);  // add a key
  panel.keyCaptured(juce::KeyPress(juce::KeyPress::F5Key));
  printf("added F5 to Undo: %s  %s\n", keycmd::prettyKeys(map.keysFor("edit.undo")).toRawUTF8(), ok(map.keysFor("edit.undo").size() == 2));

  // 4. Export, reset, import = the same keys.
  {
    const auto mine = map;
    juce::File f = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("recursive_keys_test.xml");
    f.deleteFile();
    const bool exported = map.exportTo(f);
    panel.resetToDefaults();
    const bool isDefault = map == keycmd::KeyMap() && !(map == mine);
    juce::String err;
    const bool imported = map.importFrom(f, err);
    printf("export -> reset -> import: exported %s, reset to defaults %s, same keys back %s  %s\n", exported ? "yes" : "no",
           isDefault ? "yes" : "no", map == mine ? "yes" : "no", ok(exported && isDefault && imported && map == mine));
    auto xml = juce::XmlDocument::parse(f);
    const auto* play = xml ? xml->getChildByAttribute("id", "transport.play") : nullptr;
    printf("xml: <%s app=\"%s\" version=\"%s\">, transport.play keys=\"%s\", sampler.tap keys=\"%s\"  %s\n",
           xml ? xml->getTagName().toRawUTF8() : "?", xml ? xml->getStringAttribute("app").toRawUTF8() : "?",
           xml ? xml->getStringAttribute("version").toRawUTF8() : "?",
           play ? play->getStringAttribute("keys").toRawUTF8() : "?",
           xml && xml->getChildByAttribute("id", "sampler.tap") ? xml->getChildByAttribute("id", "sampler.tap")->getStringAttribute("keys").toRawUTF8() : "?",
           ok(xml && xml->hasTagName("KeyCommands") && xml->getStringAttribute("app") == "Recursive" &&
              xml->getStringAttribute("version") == "1" && play && play->getStringAttribute("keys") == "spacebar"));
    f.deleteFile();
    // Import rules: unknown ids are ignored, missing ones keep their defaults; another app only if its ids match.
    auto parse = [](const char* text, keycmd::KeyMap& m, juce::String& e) { auto x = juce::parseXML(text); return x && m.fromXml(*x, e); };
    keycmd::KeyMap m;
    juce::String e;
    const bool a = parse("<KeyCommands app=\"Recursive\" version=\"1\"><Command id=\"edit.undo\" keys=\"F1\"/><Command id=\"grid.nope\" keys=\"F2\"/></KeyCommands>", m, e);
    const bool aOk = a && keycmd::keysToText(m.keysFor("edit.undo")) == "F1" && m.keysFor("transport.play") == keycmd::KeyMap().keysFor("transport.play");
    keycmd::KeyMap m2;
    const bool b = parse("<KeyCommands app=\"Sourceweaver\" version=\"1\"><Command id=\"edit.undo\" keys=\"F1\"/><Command id=\"grid.clear\" keys=\"F2\"/></KeyCommands>", m2, e);
    keycmd::KeyMap m3;
    const bool c = parse("<KeyCommands app=\"Sourceweaver\" version=\"1\"><Command id=\"edit.undo\" keys=\"\"/></KeyCommands>", m3, e);
    printf("import rules: unknown id ignored %s, other app with other ids refused %s, other app with matching ids taken %s  %s\n",
           aOk ? "yes" : "no", !b ? "yes" : "no", (c && m3.keysFor("edit.undo").isEmpty()) ? "yes" : "no", ok(aOk && !b && c && m3.keysFor("edit.undo").isEmpty()));
  }

  // 5. Search.
  {
    int all = 0;
    for (auto& c : keycmd::commands()) all += keycmd::availableHere(c, sa) ? 1 : 0;
    panel.setSearch("");
    const int n0 = panel.visibleCount();
    panel.setSearch("slice");
    bool allSlice = panel.visibleCount() > 0;
    for (int i = 0; i < panel.visibleCount(); ++i) {
      auto* c = keycmd::find(panel.visibleId(i));
      allSlice = allSlice && (juce::String(c->name) + c->id).containsIgnoreCase("slice");
    }
    const int nSlice = panel.visibleCount();
    panel.setSearch("ctrl z");
    const bool undoFound = panel.visibleCount() >= 1 && panel.visibleId(0) == "edit.undo";
    panel.setSearch("modules");
    const int nMod = panel.visibleCount();
    panel.setSearch("xyzzy");
    const int none = panel.visibleCount();
    printf("search: all %d (expect %d), \"slice\" %d, \"ctrl z\" finds Undo %s, \"modules\" %d (expect 6), \"xyzzy\" %d  %s\n", n0, all, nSlice,
           undoFound ? "yes" : "no", nMod, none, ok(n0 == all && allSlice && nSlice >= 4 && undoFound && nMod == 6 && none == 0));
    panel.setSearch("");
  }
  // A picture of the window.
  panel.selectCommand("module.magma.power");
  panel.setSearch("");
  {
    auto img = panel.createComponentSnapshot(panel.getLocalBounds(), true, 1.0f);
    juce::File f(juce::File::getCurrentWorkingDirectory().getChildFile("ui_keycommands.png"));
    f.deleteFile();
    juce::FileOutputStream os(f);
    juce::PNGImageFormat().writeImageToStream(img, os);
    printf("snapshot: ui_keycommands.png\n");
  }
  juce::ignoreUnused(snapRoot);
  panel.resetToDefaults();
  w->closeButtonPressed();
  juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
  printf("My commands window closes: %s\n", ok(v.keyCommandsWindow() == nullptr));
}

int main() {
  setvbuf(stdout, nullptr, _IONBF, 0);  // every line reaches the log even if the test crashes
  juce::ScopedJuceInitialiser_GUI gui;
  keycmd::setPersistence(false);  // never touch the owner's saved keys
  printf("edition: %s\n", edition::productName());
  commonChecks();
  if (edition::kCore) return coreTest();
  checkMorphicWaves();
  checkModalBank();
  checkSlotTypes();
  checkUserScales();
  // On the heap, like a DAW does: two processors on main()'s stack overflowed it once there were 8 modulators.
  auto procOwner = std::make_unique<GrimoireProcessor>();
  auto& proc = *procOwner;
  proc.enableAllBuses();
  proc.setPlayConfigDetails(4, 2, 44100.0, 512);
  proc.prepareToPlay(44100.0, 512);
  printf("latency %d samples\n", proc.getLatencySamples());

  for (int m = 0; m < 5; ++m) proc.apvts.getParameter(juce::String(params::slotPrefix(m)) + "_on")->setValueNotifyingHost(1.0f);
  {  // default order: Erosion, Magma, Morphic, Plangent, Sediment
    const auto d = proc.getOrder();
    const bool ok = d == std::array<int, mmfx::Chain::kSlots> { mmfx::MODULE_DRIVE, mmfx::MODULE_FILTER, mmfx::MODULE_WARPS,
                                                                mmfx::MODULE_RINGS, mmfx::MODULE_GLITCH };
    printf("default order: %d %d %d %d %d (expect 0 1 2 3 4)  %s\n", d[0], d[1], d[2], d[3], d[4], ok ? "ok" : "FAILED");
  }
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
  auto proc2Owner = std::make_unique<GrimoireProcessor>();
  auto& proc2 = *proc2Owner;
  proc2.setStateInformation(state.getData(), int(state.getSize()));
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
  checkModFollowsSamplerTempo(wav);
  checkNoteRetrigger(wav);
  {
    auto spp = std::make_unique<GrimoireProcessor>();
    auto& sp = *spp;
    sp.setPlayConfigDetails(2, 2, 44100.0, 512);
    sp.prepareToPlay(44100.0, 512);
    for (int m = 0; m < 5; ++m) sp.apvts.getParameter(juce::String(params::slotPrefix(m)) + "_on")->setValueNotifyingHost(0.0f);
    juce::String err;
    bool ok = sp.loadSample(wav, err);
    printf("sample load: %s %s\n", ok ? "ok" : "FAILED", err.toRawUTF8());
    {
      // A long, high-rate FLAC (a friend's Linux machine froze when dropping one).
      auto flac = wav.getSiblingFile("recursive_test_long.flac");
      flac.deleteFile();
      const int fr = 96000, n = fr * 240;  // 4 minutes
      {
        juce::FlacAudioFormat ff;
        std::unique_ptr<juce::AudioFormatWriter> w(ff.createWriterFor(new juce::FileOutputStream(flac), fr, 2, 24, {}, 0));
        juce::AudioBuffer<float> chunk(2, fr);
        juce::Random rnd(1);
        for (int done = 0; done < n; done += fr) {
          for (int i = 0; i < fr; ++i) {
            const float env = std::exp(-std::fmod(i / float(fr), 0.25f) * 18.0f);
            const float v = 0.4f * env * (rnd.nextFloat() * 2.0f - 1.0f);
            chunk.setSample(0, i, v); chunk.setSample(1, i, v);
          }
          w->writeFromAudioSampleBuffer(chunk, 0, fr);
        }
      }
      juce::String fe;
      const auto t0 = juce::Time::getMillisecondCounterHiRes();
      const bool fok = sp.loadSample(flac, fe);
      const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
      printf("long FLAC load (4 min, 96 kHz, %.1f MB): %s in %.0f ms, %d slices %s\n",
             flac.getSize() / 1048576.0, fok ? "ok" : "FAILED", ms, sp.getSliceMap().count, fe.toRawUTF8());
      sp.loadSample(wav, err);
      flac.deleteFile();
    }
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
    pk = 0; st = 0; runBlocks(40, pk, st, bad);
    printf("source Sample, stopped: peak %.3f (expect 0: nothing plays until Play)\n", pk);
    sp.setFreePlaying(true);
    pk = 0; st = 0; runBlocks(200, pk, st, bad);
    printf("source Sample, Play: peak %.3f (expect ~0.5), max step %.4f, %s\n", pk, st, bad ? "NaN!" : "ok");
    // Loop speed: 1/2x moves through the loop half as fast as 1x, 2x twice as fast.
    {
      auto phaseAdvance = [&](int speedIndex) {
        auto* lp = sp.apvts.getParameter("smp_spd");
        lp->setValueNotifyingHost(lp->convertTo0to1(float(speedIndex)));
        sp.setFreePlaying(false); runBlocks(2, pk, st, bad);
        sp.setFreePlaying(true); runBlocks(1, pk, st, bad);
        const float a = sp.getPlayer().loopPhase.load();
        runBlocks(10, pk, st, bad);
        return sp.getPlayer().loopPhase.load() - a;
      };
      const float f1 = phaseAdvance(9), fHalf = phaseAdvance(6), f2 = phaseAdvance(12);
      printf("loop speed: 1x %.4f, 1/2x %.4f (expect %.4f), 2x %.4f (expect %.4f)  %s\n", f1, fHalf, f1 * 0.5f, f2, f1 * 2.0f,
             (std::abs(fHalf - f1 * 0.5f) < 0.003f && std::abs(f2 - f1 * 2.0f) < 0.004f) ? "ok" : "FAILED");
      auto* lp = sp.apvts.getParameter("smp_spd");
      lp->setValueNotifyingHost(lp->convertTo0to1(9.0f));
    }
    printf("slices right after load: %d (expect 1 = not sliced)\n", sp.getSliceMap().count);
    // Slicing tools.
    {
      auto* q = sp.apvts.getParameter("smp_slq");
      q->setValueNotifyingHost(q->convertTo0to1(11.0f));  // 1/16
      sp.sliceSample(true, {});
      const int n16 = sp.getSliceMap().count;
      sp.sliceSample(true, { 0 });  // the first 1/16 slot again: stays one slice (already 1/16)
      auto* qq = sp.apvts.getParameter("smp_slq");
      qq->setValueNotifyingHost(qq->convertTo0to1(5.0f));  // 1/4
      sp.sliceSample(true, {});
      const int n4 = sp.getSliceMap().count;
      sp.sliceSample(false, { 0 });  // hits inside the first beat only
      const int nHit = sp.getSliceMap().count;
      sp.apvts.getParameter("smp_scatter")->setValueNotifyingHost(1.0f);
      sp.sliceSample(true, {});
      const int nScat = sp.getSliceMap().count;
      int minL = 1 << 30, maxL = 0;
      for (int k = 0; k < nScat; ++k) {
        const int l = sp.getSliceMap().start[k + 1] - sp.getSliceMap().start[k];
        minL = std::min(minL, l); maxL = std::max(maxL, l);
      }
      sp.apvts.getParameter("smp_scatter")->setValueNotifyingHost(0.0f);
      printf("slice quantize: 1/16 -> %d (2-beat loop: expect 8), 1/4 -> %d (expect 2), + hits in slot 0 -> %d, scatter 100%% -> %d slices, "
             "lengths %d..%d frames\n", n16, n4, nHit, nScat, minL, maxL);
      sp.sliceSample(false, {});
      {  // v1.7: Slice at hits, Clear slices, Slice again: the same cuts every time (and a lower sensitivity = more cuts)
        auto setSens = [&](float v) { auto* q = sp.apvts.getParameter("smp_slsens"); q->setValueNotifyingHost(v); };
        setSens(0.5f);
        sp.sliceSample(false, {});
        const int first = sp.getSliceMap().count;
        double rate = 0.0;
        const auto* audio = sp.getSampleAudio(rate);
        sp.editSlices("Clear slices", [audio](mmfx::SliceMap& m) {
          const void* id = m.sampleId; m.initWhole(m.length); m.sampleId = id;
          mmfx::SamplePlayer::computeNorm(audio->getReadPointer(0), audio->getReadPointer(audio->getNumChannels() > 1 ? 1 : 0), m);
        });
        const int cleared = sp.getSliceMap().count;
        sp.sliceSample(false, {});
        const int second = sp.getSliceMap().count;
        sp.editSlices("Clear slices", [](mmfx::SliceMap& m) { const void* id = m.sampleId; m.initWhole(m.length); m.sampleId = id; });
        sp.sliceSample(false, { 0 });  // with the (only) slice selected, as after a click
        const int third = sp.getSliceMap().count;
        setSens(0.9f);
        sp.sliceSample(false, {});
        const int more = sp.getSliceMap().count;
        setSens(0.5f);
        printf("slice at hits, clear, again: %d, cleared %d, again %d, again with the slice selected %d, 90%% sensitivity %d  %s\n", first,
               cleared, second, third, more, (cleared == 1 && first == second && first == third && more >= first) ? "ok" : "FAILED");
        sp.sliceSample(false, {});
      }
      std::vector<int> all;
      for (int k = 0; k < sp.getSliceMap().count; ++k) all.push_back(k);
      const int silentN = sp.countSilent(all);
      sp.removeSilences(all);
      int muted = 0;
      for (int k = 0; k < sp.getSliceMap().count; ++k) muted += sp.getSliceMap().mute[k] ? 1 : 0;
      printf("remove silences: %d silent, %d removed\n", silentN, muted);
      sp.undo();
    }
    // Audition: plays straight to the output, even with Live input and silence.
    {
      sp.setFreePlaying(false);
      runBlocks(10, pk, st, bad);
      const bool ok2 = sp.auditionFile(wav);
      pk = 0; runBlocks(40, pk, st, bad);
      sp.stopAudition();
      double pk2 = 0; runBlocks(10, pk2, st, bad);
      printf("audition: %s, peak %.3f while playing, %.3f after stop (expect >0 then 0)\n", ok2 ? "ok" : "FAILED", pk, pk2);
      sp.setFreePlaying(true);
    }
    // Undo / redo a sample load.
    {
      const auto name0 = sp.getSampleName();
      auto wav2 = wav.getSiblingFile("recursive_test_loop2.wav");
      wav.copyFileTo(wav2);
      juce::String e2;
      sp.loadSample(wav2, e2);
      const auto name1 = sp.getSampleName();
      sp.undo();
      const auto name2 = sp.getSampleName();
      sp.redo();
      const auto name3 = sp.getSampleName();
      sp.undo();
      printf("undo sample load: '%s' -> '%s' -> undo '%s' -> redo '%s'  %s\n", name0.toRawUTF8(), name1.toRawUTF8(),
             name2.toRawUTF8(), name3.toRawUTF8(), (name2 == name0 && name3 == name1) ? "ok" : "FAILED");
      sp.clearSample();
      const bool gone = sp.getSampleName().isEmpty();
      sp.undo();
      printf("undo remove sample: %s\n", gone && sp.getSampleName() == name0 ? "ok" : "FAILED");
      pk = 0; runBlocks(20, pk, st, bad);  // the audio thread lets go of the replaced samples
    }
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
    sp.sliceSample(true, {});
    const int ord0 = sp.getSliceMap().src[0];
    sp.editSlices("test", [](mmfx::SliceMap& m) { m.moveSlot(0, 1); m.reverse[0] = true; });
    const int ord1 = sp.getSliceMap().src[0];
    sp.undo();
    printf("undo slices: src[0] %d -> %d -> %d (expect back to %d)  %s\n", ord0, ord1, sp.getSliceMap().src[0], ord0,
           ord0 != ord1 && sp.getSliceMap().src[0] == ord0 ? "ok" : "FAILED");
    for (int i = 0; i < 40; ++i) { drv->beginChangeGesture(); drv->setValueNotifyingHost(i / 40.0f); drv->endChangeGesture(); }
    int steps = 0;
    while (sp.undo()) ++steps;
    printf("undo depth:  %d steps undone (sample now '%s')\n", steps, sp.getSampleName().toRawUTF8());
    while (sp.redo()) {}  // back to where we were (the sample load is in the history now)
    printf("redo all:    sample '%s'\n", sp.getSampleName().toRawUTF8());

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
  {
    auto* q = proc.apvts.getParameter("smp_slq");
    q->setValueNotifyingHost(q->convertTo0to1(11.0f));  // 1/16
    proc.sliceSample(true, {});
  }
  proc.editSlices("demo", [](mmfx::SliceMap& m) {
    if (m.count > 3) { m.reverse[1] = true; m.pitch[2] = 7.0f; m.retrig[3] = 0.25f; m.moveSlot(0, 2); }
  });
  {  // loop region: the middle half
    proc.apvts.getParameter("smp_lstart")->setValueNotifyingHost(0.25f);
    proc.apvts.getParameter("smp_lend")->setValueNotifyingHost(0.75f);
  }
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
  ed->setSize(1300, 1300 * GrimoireView::kHeight / GrimoireView::kWidth);  // resized window: everything should scale
  // Show the new hybrid modes in the screenshots.
  proc.apvts.getParameter("wrp_mode")->setValueNotifyingHost(0.5f);   // Synth
  proc.apvts.getParameter("wrp_notes")->setValueNotifyingHost(1.0f);  // Scale Random
  proc.apvts.getParameter("rng_exciter")->setValueNotifyingHost(1.0f);
  proc.apvts.getParameter("rng_trig")->setValueNotifyingHost(0.0f);   // MIDI: Notes / Scale must still be live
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
      {
        proc.setResamplePaused(true);
        const int before = proc.getRecorder().recorded();
        feed(50);
        const int during = proc.getRecorder().recorded();
        proc.setResamplePaused(false);
        feed(10);
        printf("resampler pause: %d -> %d while paused (expect equal), then %d  %s\n", before, during,
               proc.getRecorder().recorded(), (before == during && proc.getRecorder().recorded() > during) ? "ok" : "FAILED");
      }
      feed(800);  // > 11 s: the buffer must wrap and keep only the last 11 s
      proc.setResampling(false);  // stops on the next bar line
      int waited = 0;
      // (The open Sampler page's timer may collect the finished take first: then the stop is no longer pending.)
      while (proc.isResampleStopping() && !proc.pollResampleStop() && waited < 400) { feed(1); ++waited; }
      {
        const double barFrames = 4.0 * 60.0 / 140.0 * 44100.0;  // the fake DAW plays 4/4 at 140 BPM
        double cr0 = 0;
        const auto* c0 = proc.getCapture(cr0);
        const double bars = c0 ? c0->getNumSamples() / barFrames : 0.0;
        printf("resampler stop on the bar: waited %d blocks, %.3f bars  %s\n", waited, bars,
               c0 && std::abs(bars - std::round(bars)) < 0.01 && waited < 400 ? "ok" : "FAILED");
      }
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
      // v1.7: Clear empties the rolling buffer while it keeps running; record modes; Wet with no modules is silent.
      {
        proc.setResampling(true);
        feed(100);
        const int had = proc.getRecorder().recorded();
        proc.clearRolling();
        feed(2);
        const int after = proc.getRecorder().recorded();
        printf("resampler clear: %d frames -> %d, still recording %s  %s\n", had, after, proc.isResampling() ? "yes" : "no",
               (had > 10000 && after < had / 4 && proc.isResampling()) ? "ok" : "FAILED");
        for (const char* on : { "drv_on", "flt_on", "wrp_on", "rng_on", "sed_on" })
          if (auto* pp = proc.apvts.getParameter(on)) pp->setValueNotifyingHost(0.0f);
        feed(20);
        auto* srcP = proc.apvts.getParameter("rs_src");
        srcP->setValueNotifyingHost(srcP->convertTo0to1(2.0f));  // sampler only
        proc.clearRolling();
        feed(40);
        const int dry = proc.getRecorder().recorded();
        srcP->setValueNotifyingHost(srcP->convertTo0to1(3.0f));  // wet
        proc.clearRolling();
        feed(40);
        proc.setResampling(false);
        int w2 = 0;
        while (proc.isResampleStopping() && !proc.pollResampleStop() && w2 < 400) { feed(1); ++w2; }
        double cr2 = 0;
        auto* c2 = proc.getCapture(cr2);
        float pk2 = 0;
        for (int c = 0; c < 2 && c2; ++c)
          for (int i = 0; i < c2->getNumSamples(); ++i) pk2 = std::max(pk2, std::abs(c2->getSample(c, i)));
        printf("resampler modes: sampler-only recorded %d frames; wet with the modules off peaks at %.6f (expect ~0)  %s\n", dry, pk2,
               (dry > 1000 && c2 && c2->getNumSamples() > 1000 && pk2 < 1e-4f) ? "ok" : "FAILED");
        srcP->setValueNotifyingHost(0.0f);
      }
    }
    feed(160);
    shot("ui_" + juce::String(m) + ".png");
    if (auto* spg = dynamic_cast<SamplerPage*>(se->getPage())) {  // retrigger lanes, zoomed in
      proc.editSlices("test lanes", [](mmfx::SliceMap& mm) {
        for (int k = 0; k < mm.count; ++k) mm.retrig[k] = SliceView::laneBeats(k % (SliceView::kLaneSteps + 1));
      });
      spg->showRetrigLanes(true);
      spg->sliceView().setZoom(2.0, 0.0);
      feed(20);
      shot("ui_5_lanes.png");
      spg->sliceView().setZoom(1.0, 0.0);
      spg->showRetrigLanes(false);
      // Freshly loaded = not sliced: only grid lines; grid spaces picked with clicks.
      { juce::String e; proc.loadSample(wav, e, false); }
      auto* gq = proc.apvts.getParameter("smp_gridq");
      gq->setValueNotifyingHost(gq->convertTo0to1(9.0f));
      spg->selection.clear();
      spg->gridSel = { 2, 3, 6 };
      spg->selectionChanged();
      feed(20);
      shot("ui_5_grid.png");
      printf("unsliced grid: %d cells, %d slices\n", spg->gridCells(), proc.getSliceMap().count);
      // Tap tempo: 6 slightly fast taps (121.5 BPM) on the 1-second test loop -> exactly 2 beats (120 BPM).
      {
        const double durS = proc.sampleBeats() * 60.0 / proc.ownTempo();
        proc.setSampleTempo(90.0);
        spg->testTap(6, 60000.0 / 121.5);
        const double beats = proc.sampleBeats();
        printf("tap tempo: loop %.3f s, tapped 121.5 -> %.2f BPM, %.3f beats (expect whole), source '%s'  %s\n", durS,
               proc.ownTempo(), beats, mmfx::tempoSourceName(proc.tempoSource()),
               std::abs(beats - 2.0) < 1e-6 && std::abs(proc.ownTempo() - 120.0) < 0.01 ? "ok" : "FAILED");
        proc.undo();
        proc.undo();
      }
      // v1.7: Crop to loop keeps only the loop part (undoable).
      {
        double rr = 0;
        const int n0 = proc.getSampleAudio(rr)->getNumSamples();
        proc.apvts.getParameter("smp_lstart")->setValueNotifyingHost(0.25f);
        proc.apvts.getParameter("smp_lend")->setValueNotifyingHost(0.75f);
        const bool did = proc.cropToLoop();
        const int n1 = proc.getSampleAudio(rr)->getNumSamples();
        proc.undo();
        const int n2 = proc.getSampleAudio(rr)->getNumSamples();
        printf("crop to loop: %d -> %d -> undo %d  %s\n", n0, n1, n2,
               (did && std::abs(n1 - n0 / 2) <= 2 && n2 == n0) ? "ok" : "FAILED");
        proc.apvts.getParameter("smp_lstart")->setValueNotifyingHost(0.0f);
        proc.apvts.getParameter("smp_lend")->setValueNotifyingHost(1.0f);
      }
    }
  }
  // Modulation sidebar: LFO on the filter cutoff, Shape and Step slots, window widens.
  {
    auto setP = [&](const juce::String& id, float plain) {
      auto* prm = proc.apvts.getParameter(id);
      prm->setValueNotifyingHost(prm->convertTo0to1(plain));
    };
    const auto& dests = params::modDestinations();
    const int cut = int(std::find(dests.begin(), dests.end(), juce::String("flt_cutoff")) - dests.begin());
    setP("mod1_type", 1.0f);  // LFO
    setP("mod1_sync", 0.0f);  // Free
    setP("mod1_rate", 2.0f);
    setP("mod2_type", 5.0f);  // Shape
    setP("mod3_type", 6.0f);  // Step
    setP("mod4_type", 2.0f);  // Envelope follower
    setP("mm1_src", 1.0f);
    setP("mm1_dst", float(cut + 1));
    setP("mm1_amt", 0.6f);
    const int w0 = ed->getWidth();
    se->setModPanelOpen(true);
    se->select(1);
    feed(120);
    printf("modulation sidebar: window %d -> %d wide (expect %.0f)  %s\n", w0, ed->getWidth(),
           w0 * double(GrimoireView::kWidth + GrimoireView::kSide) / GrimoireView::kWidth,
           std::abs(ed->getWidth() - w0 * double(GrimoireView::kWidth + GrimoireView::kSide) / GrimoireView::kWidth) < 3 ? "ok" : "FAILED");
    printf("mod row 1 live value: %.3f (expect 0..1, moving)\n", proc.rowShown[0].load());
    auto snap = [&](const juce::String& name) {
      auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
      juce::File f(juce::File::getCurrentWorkingDirectory().getChildFile(name));
      f.deleteFile();
      juce::FileOutputStream os(f);
      juce::PNGImageFormat().writeImageToStream(img, os);
    };
    snap("ui_mod_1.png");
    checkMatrixMenu(proc, *se);
    setP("mm1_dst", float(cut + 1));
    snapAmountBand(*ed, *se, "flt_cutoff", "ui_mod_band.png");
    // v1.0.7: 8 modulators. Mod 7 as a free LFO through matrix row 2 must move its target.
    {
      const int res = int(std::find(dests.begin(), dests.end(), juce::String("flt_res")) - dests.begin());
      const int m8rate = int(std::find(dests.begin(), dests.end(), juce::String("mod8_rate")) - dests.begin());
      auto* srcChoice = dynamic_cast<juce::AudioParameterChoice*>(proc.apvts.getParameter("mm2_src"));
      setP("mod7_type", 1.0f);
      setP("mod7_sync", 0.0f);
      setP("mod7_rate", 3.0f);
      setP("mm2_src", 7.0f);
      setP("mm2_dst", float(res + 1));
      setP("mm2_amt", 0.5f);
      float lo = 2.0f, hi = -2.0f;
      for (int k = 0; k < 40; ++k) { feed(4); const float v = proc.rowShown[1].load(); lo = std::min(lo, v); hi = std::max(hi, v); }
      const bool ok = proc.kMods == 8 && srcChoice != nullptr && srcChoice->choices.size() == 9 &&
                      srcChoice->choices[8] == "Mod 8" && m8rate < int(dests.size()) && hi - lo > 0.05f;
      printf("8 modulators: Mod 7 drives matrix row 2 (live %.3f..%.3f), sources %d, mod8_rate is a target  %s\n", lo, hi,
             srcChoice ? srcChoice->choices.size() : 0, ok ? "ok" : "FAILED");
      setP("mm2_src", 0.0f);
      setP("mod7_type", 0.0f);
    }
    // v1.7: bypass a modulation row, and several sources on one knob show small amount knobs.
    {
      setP("mod1_type", 1.0f); setP("mod1_sync", 0.0f); setP("mod1_rate", 2.0f);
      setP("mm1_src", 1.0f); setP("mm1_dst", float(cut + 1)); setP("mm1_amt", 0.6f); setP("mm1_byp", 0.0f);
      setP("mm3_src", 2.0f); setP("mm3_dst", float(cut + 1)); setP("mm3_amt", -0.4f); setP("mm3_byp", 0.0f);
      feed(20);
      const bool before = proc.rowShown[0].load() >= 0.0f && proc.rowShown[2].load() >= 0.0f;
      setP("mm1_byp", 1.0f);
      feed(20);
      const bool after = proc.rowShown[0].load() < 0.0f && proc.rowShown[2].load() >= 0.0f;
      setP("mm1_byp", 0.0f);
      feed(20);
      bool strip = false;
      std::function<void(juce::Component&)> findK = [&](juce::Component& c) {
        if (strip) return;
        if (auto* ms = dynamic_cast<ModSlider*>(&c); ms && ms->getComponentID() == "flt_cutoff" && ms->isVisible()) {
          se->forceAmountStripFor(ms);
          strip = se->amountStripShowing() == 2;
          if (strip) snap("ui_mod_amounts.png");
          se->forceAmountStripFor(nullptr);
        }
        for (auto* ch : c.getChildren()) findK(*ch);
      };
      se->select(1);
      feed(10);
      findK(*ed);
      printf("modulation bypass: both heard %s, Mod 1 bypassed %s; small knobs for 2 sources on Cutoff %s  %s\n",
             before ? "yes" : "no", after ? "yes" : "no", strip ? "shown" : "not shown", before && after && strip ? "ok" : "FAILED");
      setP("mm3_src", 0.0f); setP("mm3_dst", 0.0f); setP("mm3_amt", 0.5f);
    }
    for (int s = 1; s < GrimoireProcessor::kMods; ++s) {
      if (s == 6) setP("mod7_type", 4.0f);  // AD, so a second-row tab shows a type in the screenshot
      if (s == 1) { setP("mod2_type", 1.0f); setP("mod2_sync", 1.0f); }  // synced LFO: Rate knob steps through note values
      se->showModSlot(s);
      feed(40);
      snap("ui_mod_" + juce::String(s + 1) + ".png");
    }
    setP("mod2_type", 0.0f); setP("mod2_sync", 0.0f);
    setP("mod7_type", 0.0f);
    // Morphic with the Square and Wavetable waves.
    se->select(2);
    setP("wrp_carrier", 5.0f);
    { juce::String err; printf("wavetable from sample: %s %s\n", proc.wavetableFromSample(err) ? "ok" : "FAILED", err.toRawUTF8()); }
    feed(60);
    snap("ui_2_wavetable.png");
    // < > through a folder of wavetables (sorted by name, wraps round).
    {
      auto dir = juce::File::getCurrentWorkingDirectory().getChildFile("wt_folder");
      dir.deleteRecursively(); dir.createDirectory();
      for (int k = 0; k < 3; ++k) {
        juce::AudioBuffer<float> t(1, 2048 * 8);
        for (int i = 0; i < t.getNumSamples(); ++i)
          t.setSample(0, i, 0.8f * std::sin(6.2831853f * (i % 2048) / 2048.0f * float(1 + k + (i / 2048))));
        juce::WavAudioFormat fmt;
        std::unique_ptr<juce::AudioFormatWriter> w(fmt.createWriterFor(new juce::FileOutputStream(dir.getChildFile("wt " + juce::String(k + 1) + ".wav")), 44100.0, 1, 24, {}, 0));
        w->writeFromAudioSampleBuffer(t, 0, t.getNumSamples());
      }
      juce::String err;
      proc.loadWavetable(dir.getChildFile("wt 1.wav"), err);
      juce::String seq = proc.wavetableName();
      for (int d : { 1, 1, 1, -1 }) { proc.stepWavetable(d, err); seq << " > " << proc.wavetableName(); }
      printf("wavetable < >: %s  %s\n", seq.toRawUTF8(), seq == "wt 1 > wt 2 > wt 3 > wt 1 > wt 3" ? "ok" : "FAILED");
      setP("wrp_wtpos", 0.6f);
      feed(30);
      snap("ui_2_wavetable_folder.png");
    }
    // The new waves: Supersaw in Synth mode (Wave Shape knob, cycle shown).
    setP("wrp_mode", 1.0f);
    setP("wrp_carrier", 6.0f);
    feed(30);
    snap("ui_2_supersaw.png");
    setP("wrp_carrier", 12.0f);
    feed(30);
    snap("ui_2_chord.png");
    // v1.2: User 1 scale picked: the Notes button opens the keyboard.
    {
      setP("wrp_notes", 1.0f);
      setP("wrp_scale", float(mmfx::Scales::kUser1));
      setP("usr1_notes", float(0x891));  // C E G B
      feed(10);
      juce::TextButton* nb = nullptr;
      std::function<void(juce::Component&)> findB = [&](juce::Component& c) {
        if (auto* b = dynamic_cast<juce::TextButton*>(&c); b != nullptr && b->getButtonText() == "Notes" && b->isVisible()) nb = b;
        for (auto* ch : c.getChildren()) findB(*ch);
      };
      findB(*ed);
      if (nb != nullptr) nb->triggerClick();
      feed(20);
      snap("ui_2_user_scale.png");
      printf("user scale Notes button: %s\n", nb != nullptr ? "found  ok" : "missing  FAILED");
      std::function<void(juce::Component&)> closeBoxes = [&](juce::Component& c) {
        for (auto* ch : c.getChildren()) {
          if (auto* cb = dynamic_cast<juce::CallOutBox*>(ch)) { cb->dismiss(); continue; }
          closeBoxes(*ch);
        }
      };
      closeBoxes(*ed);
      feed(5);
      setP("wrp_notes", 0.0f);
      setP("wrp_scale", 3.0f);
    }
    // v1.3: Synth FM Bell with the Algorithm knob in its Thru-Zero third (label + caption show the FM type).
    setP("wrp_mode", 1.0f);
    setP("wrp_carrier", float(mmfx::OSC_FM_BELL));
    setP("wrp_algo", 0.9f);
    feed(30);
    snap("ui_2_fm_bell.png");
    {  // v1.4: the wave menu lists the FM family together, and picking an item sets the right value.
      juce::ComboBox* cb = nullptr;
      std::function<void(juce::Component&)> findC = [&](juce::Component& c) {
        if (auto* b = dynamic_cast<juce::ComboBox*>(&c); b != nullptr && b->isVisible() && b->getNumItems() == mmfx::OSC_COUNT) cb = b;
        for (auto* ch : c.getChildren()) findC(*ch);
      };
      findC(*ed);
      juce::String order;
      if (cb) for (int i = 7; i < 12; ++i) order << cb->getItemText(i) << (i < 11 ? ", " : "");
      bool picks = cb != nullptr;
      if (cb) {
        cb->setSelectedId(mmfx::OSC_FM_DUO + 1, juce::sendNotificationSync);
        picks = juce::roundToInt(proc.apvts.getRawParameterValue("wrp_carrier")->load()) == mmfx::OSC_FM_DUO;
        cb->setSelectedId(mmfx::OSC_FM_BELL + 1, juce::sendNotificationSync);
      }
      const bool ok = order == "FM, FM Stack, FM Bell, FM Duo, Sync" && picks;
      printf("wave menu order: %s; picking FM Duo sets it: %s  %s\n", order.toRawUTF8(), picks ? "yes" : "no", ok ? "ok" : "FAILED");
    }
    setP("wrp_carrier", float(mmfx::OSC_CHORD));
    setP("wrp_algo", 0.9f);
    feed(20);
    snap("ui_2_chord_open.png");
    // v1.6: Sediment Pitch / Pan Spread: Min / Max dial, small knobs on hover, one drag moves both ends.
    {
      se->select(4);
      setP("sed_pmin", -12.0f); setP("sed_pmax", 7.0f); setP("sed_panl", 0.0f); setP("sed_panr", 0.8f);
      feed(20);
      snap("ui_4_range.png");
      if (auto* mp = dynamic_cast<ModulePage*>(se->getPage())) mp->forceRangeHover(true);
      feed(10);
      snap("ui_4_range_hover.png");
      bool two = false;
      std::function<void(juce::Component&)> findR = [&](juce::Component& c) {
        if (auto* rc = dynamic_cast<RangeCell*>(&c)) {
          int knobs = 0;
          for (auto* ch : rc->getChildren()) if (dynamic_cast<juce::Slider*>(ch) && ch->isVisible()) ++knobs;
          two = two || knobs == 2;
        }
        for (auto* ch : c.getChildren()) findR(*ch);
      };
      findR(*ed);
      if (auto* mp = dynamic_cast<ModulePage*>(se->getPage())) mp->forceRangeHover(false);
      const float pMin = proc.apvts.getRawParameterValue("sed_pmin")->load(), pMax = proc.apvts.getRawParameterValue("sed_pmax")->load();
      printf("sediment range dial: %s small knobs on hover; saved Min %.1f Max %.1f  %s\n", two ? "two" : "no", pMin, pMax,
             two && pMin == -12.0f && pMax == 7.0f ? "ok" : "FAILED");
      setP("sed_pmin", 0.0f); setP("sed_pmax", 0.0f); setP("sed_panl", 0.2f); setP("sed_panr", 0.2f);
      se->select(2);
      feed(10);
    }
    setP("wrp_carrier", float(mmfx::OSC_FM_BELL));
    feed(20);
    {
      bool labelOk = false;
      std::function<void(juce::Component&)> findL = [&](juce::Component& c) {
        if (auto* l = dynamic_cast<juce::Label*>(&c); l != nullptr && l->getText() == "Thru-Zero FM" && l->isVisible()) labelOk = true;
        for (auto* ch : c.getChildren()) findL(*ch);
      };
      findL(*ed);
      printf("FM type label on the Algorithm knob: %s\n", labelOk ? "Thru-Zero FM  ok" : "missing  FAILED");
    }
    // v1.3: Step Mod Random button changes the steps (one undo step).
    {
      setP("mod3_type", 6.0f);
      se->setModPanelOpen(true);
      se->showModSlot(2);
      feed(40);
      juce::TextButton* rb = nullptr;
      std::function<void(juce::Component&)> findB = [&](juce::Component& c) {
        if (auto* b = dynamic_cast<juce::TextButton*>(&c); b != nullptr && b->getButtonText() == "Random" && b->isVisible() && b->getParentComponent()->isVisible()) rb = b;
        for (auto* ch : c.getChildren()) findB(*ch);
      };
      findB(*ed);
      const auto before = proc.getModData(2);
      if (rb) rb->triggerClick();
      feed(5);
      const auto after = proc.getModData(2);
      int changedSteps = 0;
      for (int i = 0; i < mmfx::ModData::kMaxSteps; ++i) changedSteps += std::abs(before.steps[i] - after.steps[i]) > 1e-4f;
      proc.undo();
      const auto undone = proc.getModData(2);
      int back = 0;
      for (int i = 0; i < mmfx::ModData::kMaxSteps; ++i) back += std::abs(before.steps[i] - undone.steps[i]) <= 1e-4f;
      snap("ui_mod_3_random.png");
      printf("step mod Random: %s, %d steps changed, undo restores %d / %d  %s\n", rb ? "found" : "missing", changedSteps, back,
             mmfx::ModData::kMaxSteps, rb && changedSteps > 2 && back == mmfx::ModData::kMaxSteps ? "ok" : "FAILED");
    }
    // v1.3: the footer tempo: scrolling changes the sampler's tempo and sets Sync to Free.
    {
      TempoBox* tb = nullptr;
      std::function<void(juce::Component&)> findT = [&](juce::Component& c) {
        if (auto* t = dynamic_cast<TempoBox*>(&c)) tb = t;
        for (auto* ch : c.getChildren()) findT(*ch);
      };
      findT(*ed);
      setP("smp_sync", 2.0f);  // Own
      feed(5);
      const juce::String shown0 = tb ? tb->getText() : "";
      if (tb) {
        juce::MouseWheelDetails w {}; w.deltaY = 0.2f;
        auto ev = juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), {}, {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                   tb, tb, juce::Time::getCurrentTime(), {}, juce::Time::getCurrentTime(), 1, false);
        for (int k = 0; k < 3; ++k) tb->mouseWheelMove(ev, w);
      }
      feed(40);  // the scroll gesture ends after 0.6 s
      const int sync = juce::roundToInt(proc.apvts.getRawParameterValue("smp_sync")->load());
      const float bpm = proc.apvts.getRawParameterValue("smp_bpm")->load();
      const bool ok = tb != nullptr && sync == 1 && shown0.endsWith("BPM") && tb->getText().startsWith(juce::String(bpm, 1));
      printf("footer tempo: '%s' -> scroll x3 -> '%s' (Sync %d, smp_bpm %.1f)  %s\n", shown0.toRawUTF8(),
             tb ? tb->getText().toRawUTF8() : "", sync, bpm, ok ? "ok" : "FAILED");
      // The Play button lit while playing.
      se->select(5);
      proc.setFreePlaying(true);
      feed(20);
      snap("ui_5_playing.png");
      proc.setFreePlaying(false);
      setP("smp_sync", 0.0f);
      feed(5);
    }
    setP("wrp_algo", 0.5f);
    setP("wrp_mode", 0.0f);
    setP("wrp_carrier", 0.0f);
    se->setModPanelOpen(false);
    // v1.1: slot 1 holding a second Morphic (its own knobs), and the cards showing the types.
    proc.changeType(0, mmfx::MODULE_WARPS);
    se->typesChanged();
    se->select(0);
    setP(proc.slotParam(0, "wrp_mode"), 1.0f);
    feed(40);
    snap("ui_0_as_morphic.png");
    se->select(0);
    feed(10);
    proc.undo();
    se->typesChanged();
    printf("sidebar closed: window %d wide (expect %d)\n", ed->getWidth(), w0);
  }
  printf("snapshots written\n");
  // Real desktop window: must be painted by the software renderer (Direct2D lost text).
  ed->addToDesktop(juce::ComponentPeer::windowHasTitleBar);
  juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
  if (auto* peer = ed->getPeer())
    printf("window renderer: %s\n", peer->getAvailableRenderingEngines()[peer->getCurrentRenderingEngine()].toRawUTF8());
  ed->removeFromDesktop();
  printf("text drop parse: %s\n", GrimoireView::audioFileFromText("file:///" + wav.getFullPathName().replaceCharacter('\\', '/')).existsAsFile() ? "ok" : "FAILED");
  checkKeyCommands(*se, proc, ed.get());
  ed.reset();
  proc.setPlayHead(nullptr);
  return 0;
}

// Recursive Core: no sampler. Live input through the five modules + modulation.
static int coreTest() {
  auto pp = std::make_unique<GrimoireProcessor>();
  auto& proc = *pp;
  proc.enableAllBuses();
  proc.setPlayConfigDetails(4, 2, 44100.0, 512);
  proc.prepareToPlay(44100.0, 512);
  printf("latency %d samples\n", proc.getLatencySamples());
  // Even a session saved with "Sample" as the source plays the live input.
  proc.apvts.getParameter("in_src")->setValueNotifyingHost(proc.apvts.getParameter("in_src")->convertTo0to1(1.0f));
  for (int m = 0; m < 5; ++m) proc.apvts.getParameter(juce::String(params::slotPrefix(m)) + "_on")->setValueNotifyingHost(1.0f);
  juce::AudioBuffer<float> buf(4, 512);
  double peak = 0; bool nan = false;
  auto feed = [&](int blocks, bool gui) {
    static int b0 = 0;
    for (int b = 0; b < blocks; ++b, ++b0) {
      for (int i = 0; i < 512; ++i) {
        float t = float(b0 * 512 + i) / 44100.0f;
        float s = 0.3f * std::sin(2.0f * 3.14159f * 220.0f * t) * (std::fmod(t, 0.5f) < 0.1f ? 1.0f : 0.3f);
        for (int ch = 0; ch < 4; ++ch) buf.setSample(ch, i, s);
      }
      juce::MidiBuffer midi;
      if (b0 % 20 == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 48 + (b0 / 20) % 12, 0.8f), 10);
      proc.processBlock(buf, midi);
      for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < 512; ++i) {
        float v = buf.getSample(ch, i); if (!std::isfinite(v)) nan = true; peak = std::max(peak, (double)std::fabs(v)); }
      if (gui) juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
    }
  };
  feed(300, false);
  printf("core, live input, all modules: peak %.3f %s (expect > 0)\n", peak, nan ? "NaN!" : "ok");
  printf("core name: %s\n", proc.getName().toRawUTF8());

  std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
  auto* se = &dynamic_cast<GrimoireEditor*>(ed.get())->getView();
  ed->setVisible(true);
  ed->setSize(1300, 1300 * GrimoireView::kHeight / GrimoireView::kWidth);
  auto shot = [&](const juce::String& name) {
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    juce::File f(juce::File::getCurrentWorkingDirectory().getChildFile(name));
    f.deleteFile();
    juce::FileOutputStream os(f);
    juce::PNGImageFormat().writeImageToStream(img, os);
  };
  se->select(5);  // the sampler page does not exist in Core
  printf("core: sampler page request shows %s  %s\n", dynamic_cast<SamplerPage*>(se->getPage()) ? "the SAMPLER" : "a module page",
         dynamic_cast<SamplerPage*>(se->getPage()) ? "FAILED" : "ok");
  printf("core: file drop accepted: %s (expect no)\n", se->isInterestedInFileDrag({ "C:\\x.wav" }) ? "yes" : "no");
  for (int m = 0; m < 5; ++m) { se->select(m); feed(60, true); shot("core_ui_" + juce::String(m) + ".png"); }
  se->setModPanelOpen(true);
  feed(60, true);
  shot("core_ui_mod.png");
  checkMatrixMenu(proc, *se);
  se->select(4);
  feed(5, true);
  snapAmountBand(*ed, *se, "sed_repeats", "core_ui_band.png");
  // Key commands: no sampler commands in the effect, module keys still work.
  {
    keycmd::userMap().resetToDefaults();
    const bool slice = se->keyPressed(juce::KeyPress('h', {}, 'h'));
    const bool e0 = proc.apvts.getRawParameterValue("drv_on")->load() > 0.5f;
    se->keyPressed(juce::KeyPress('1', juce::ModifierKeys::shiftModifier, '!'));
    const bool e1 = proc.apvts.getRawParameterValue("drv_on")->load() > 0.5f;
    printf("core keys: H (slice) ignored %s, Shift+1 switches Erosion %s  %s\n", slice ? "no" : "yes", e1 != e0 ? "yes" : "no",
           (!slice && e1 != e0) ? "ok" : "FAILED");
  }
  ed.reset();
  printf("snapshots written\n");
  return 0;
}