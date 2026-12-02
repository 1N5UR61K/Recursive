#include "SamplerPage.h"
#include "Theme.h"
#include "common/trigger.h"

namespace {
const int kSamplerId = 5;
juce::String quantLabel(float beats) {
  for (int i = 0; i < mmfx::Quantize::kCount; ++i)
    if (std::abs(mmfx::Quantize::beats(i) - beats) < 1e-4) return mmfx::Quantize::name(i);
  return juce::String(beats, 3) + " beats";
}
}  // namespace

// ---- Slice view -------------------------------------------------------------------

SliceView::SliceView(SamplerPage& p) : page(p) { startTimerHz(30); }

void SliceView::timerCallback() {
  auto& pl = page.proc.getPlayer();
  const int pp = pl.playingPosition.load();
  const float ph = pl.loopPhase.load();
  const double sig = page.proc.currentBeats() * 1000.0 + page.proc.apvts.getRawParameterValue("smp_gridq")->load();
  if (pp != playing || std::abs(ph - phase) > 0.0005f || sig != gridSig) { playing = pp; phase = ph; gridSig = sig; repaint(); }
}

void SliceView::buildPeaks() {
  double rate = 0;
  auto* audio = page.proc.getSampleAudio(rate);
  peaksFor = audio;
  peaksDirty = false;
  peakLo.clear(); peakHi.clear();
  if (!audio) return;
  const int cols = 4096, n = audio->getNumSamples();
  peakLo.assign(cols, 0.0f); peakHi.assign(cols, 0.0f);
  const float* l = audio->getReadPointer(0);
  const float* r = audio->getReadPointer(audio->getNumChannels() > 1 ? 1 : 0);
  for (int c = 0; c < cols; ++c) {
    const int a = int(juce::int64(c) * n / cols), b = std::max(a + 1, int(juce::int64(c + 1) * n / cols));
    float lo = 0, hi = 0;
    for (int i = a; i < std::min(b, n); ++i) { const float v = 0.5f * (l[i] + r[i]); lo = std::min(lo, v); hi = std::max(hi, v); }
    peakLo[size_t(c)] = lo; peakHi[size_t(c)] = hi;
  }
}

juce::Rectangle<float> SliceView::slotBounds(int k) const {
  const auto& m = page.proc.getSliceMap();
  auto a = getLocalBounds().toFloat().reduced(6.0f, 22.0f);
  a.setY(22.0f);
  if (m.count <= 0 || m.length <= 0) return a;
  const float x0 = a.getX() + a.getWidth() * float(m.start[k]) / float(m.length);
  const float x1 = a.getX() + a.getWidth() * float(m.start[k + 1]) / float(m.length);
  return { x0, a.getY(), std::max(1.0f, x1 - x0), a.getHeight() };
}

int SliceView::slotAt(float x) const {
  const auto& m = page.proc.getSliceMap();
  for (int k = 0; k < m.count; ++k) {
    auto b = slotBounds(k);
    if (x >= b.getX() && x < b.getRight()) return k;
  }
  return -1;
}

void SliceView::paint(juce::Graphics& g) {
  double rate = 0;
  auto* audio = page.proc.getSampleAudio(rate);
  if (peaksDirty || audio != peaksFor) buildPeaks();
  auto r = getLocalBounds().toFloat();
  g.setColour(theme::screen);
  g.fillRoundedRectangle(r, 6.0f);
  // Grid: one line per Grid step across the loop (bars brightest, then beats).
  {
    const double beats = page.proc.currentBeats();
    const double step = mmfx::Quantize::beats(juce::roundToInt(page.proc.apvts.getRawParameterValue("smp_gridq")->load()));
    auto a = r.reduced(6.0f, 0.0f);
    const int lines = int(std::floor(beats / step + 1e-6));
    const bool fine = a.getWidth() / std::max(1, lines) >= 3.0f;  // too dense: bars and beats only
    for (int i = 1; i < lines; ++i) {
      const double b = i * step;
      const bool bar = std::fmod(b + 1e-6, 4.0) < 2e-6;
      const bool beat = std::fmod(b + 1e-6, 1.0) < 2e-6;
      if (!fine && !beat) continue;
      g.setColour(bar ? theme::brassDark.withAlpha(0.75f) : beat ? theme::grid.brighter(0.5f) : theme::grid);
      g.drawVerticalLine(int(a.getX() + a.getWidth() * float(b / beats)), bar ? 14.0f : 20.0f, r.getBottom() - 4.0f);
    }
    g.setColour(theme::grid);
    g.drawHorizontalLine(int(r.getCentreY() + 9.0f), r.getX(), r.getRight());
  }

  const auto& m = page.proc.getSliceMap();
  const auto acc = theme::accent(kSamplerId);
  if (!audio || peakLo.empty()) {
    g.setColour(theme::dim);
    g.setFont(juce::FontOptions(15.0f));
    g.drawText("Load a sample, or drop an audio file anywhere on the window", r, juce::Justification::centred);
  } else {
    const int count = std::max(1, m.count);
    const int total = audio->getNumSamples();
    for (int k = 0; k < count; ++k) {
      auto b = m.count > 0 ? slotBounds(k) : getLocalBounds().toFloat().reduced(6.0f, 22.0f).withY(22.0f);
      const int slice = m.count > 0 ? m.order[k] : 0;
      const int s0 = m.count > 0 ? m.start[slice] : 0, s1 = m.count > 0 ? m.start[slice + 1] : total;
      const bool rev = m.count > 0 && m.reverse[slice];
      const bool sel = page.selection.count(k) > 0;
      const bool play = k == playing;
      if (sel) { g.setColour(theme::brass.withAlpha(0.13f)); g.fillRect(b); }
      if (k == dropTarget && dragging) { g.setColour(acc.withAlpha(0.18f)); g.fillRect(b); }
      const bool muted = m.count > 0 && m.mute[slice];
      juce::Colour wc = play ? acc : (sel ? theme::brass : acc.withSaturation(0.35f).withBrightness(0.55f));
      g.setColour(wc.withAlpha(muted ? 0.18f : play ? 1.0f : 0.85f));
      const float mid = b.getCentreY() + 4.0f, hh = b.getHeight() * 0.42f;
      for (int x = int(b.getX()); x < int(b.getRight()); ++x) {
        float f0 = (float(x) - b.getX()) / b.getWidth(), f1 = (float(x + 1) - b.getX()) / b.getWidth();
        if (rev) { f0 = 1.0f - f0; f1 = 1.0f - f1; std::swap(f0, f1); }
        int c0 = int((s0 + f0 * (s1 - s0)) / double(total) * peakLo.size());
        int c1 = std::max(c0 + 1, int((s0 + f1 * (s1 - s0)) / double(total) * peakLo.size()));
        float lo = 0, hi = 0;
        for (int c = c0; c < std::min(c1, int(peakLo.size())); ++c) { lo = std::min(lo, peakLo[size_t(c)]); hi = std::max(hi, peakHi[size_t(c)]); }
        g.drawVerticalLine(x, mid - hi * hh, mid - lo * hh + 1.0f);
      }
      if (muted) {  // removed: a faint cross
        g.setColour(theme::warn.withAlpha(0.45f));
        g.drawLine(b.getX() + 3.0f, b.getY() + 4.0f, b.getRight() - 3.0f, b.getBottom() - 4.0f, 1.0f);
        g.drawLine(b.getX() + 3.0f, b.getBottom() - 4.0f, b.getRight() - 3.0f, b.getY() + 4.0f, 1.0f);
      }
      // Slot edge + badges.
      g.setColour(theme::line);
      g.drawVerticalLine(int(b.getX()), 18.0f, r.getBottom() - 2.0f);
      if (m.count > 0 && b.getWidth() > 14.0f) {
        juce::String badge = juce::String(slice + 1);
        if (rev) badge << " R";
        if (std::abs(m.pitch[slice]) > 0.01f) badge << " " << (m.pitch[slice] > 0 ? "+" : "") << juce::String(juce::roundToInt(m.pitch[slice]));
        if (m.retrig[slice] > 0.0f) badge << " " << quantLabel(m.retrig[slice]).upToFirstOccurrenceOf(" ", false, false)
                                         << (quantLabel(m.retrig[slice]).contains("dotted") ? "." : quantLabel(m.retrig[slice]).contains("triplet") ? "t" : "");
        if (std::abs(m.stretch[slice] - 1.0f) > 0.01f) badge << " x" << juce::String(m.stretch[slice], 2);
        g.setColour(play ? acc : (sel ? theme::brass : theme::dim));
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawText(badge, b.withHeight(16.0f).withY(3.0f).reduced(2.0f, 0.0f), juce::Justification::centredLeft, true);
        if (rev) {  // a small "reversed" bar under the slot
          g.setColour(theme::warn.withAlpha(0.7f));
          g.fillRect(b.getX() + 2.0f, b.getBottom() + 4.0f, b.getWidth() - 4.0f, 2.0f);
        }
        if (m.retrig[slice] > 0.0f) {
          g.setColour(acc.withAlpha(0.7f));
          g.fillRect(b.getX() + 2.0f, b.getBottom() + 8.0f, b.getWidth() - 4.0f, 2.0f);
        }
      }
    }
    // Playhead.
    if (playing >= 0) {
      auto a = getLocalBounds().toFloat().reduced(6.0f, 0.0f);
      juce::Path ph;
      const float x = a.getX() + a.getWidth() * phase;
      ph.startNewSubPath(x, 18.0f); ph.lineTo(x, r.getBottom() - 4.0f);
      theme::glowStroke(g, ph, acc, 1.2f);
    }
  }
  g.setColour(theme::line);
  g.drawRoundedRectangle(r.reduced(0.5f), 6.0f, 1.0f);
  if (dragging && dragFrom >= 0) {
    g.setColour(theme::text);
    g.setFont(juce::FontOptions(12.0f));
    g.drawText("drop on another slice to swap  -  drag outside the window to export it to your DAW",
               r.removeFromBottom(18.0f), juce::Justification::centred);
  }
}

void SliceView::mouseMove(const juce::MouseEvent& e) {
  const int k = slotAt(float(e.x));
  if (k != hoverSlot) {
    hoverSlot = k;
    setTooltip(k >= 0 ? "Click to select (Shift/Ctrl adds), drag onto another slice to swap them, "
                        "drag out of the plugin window to drop the slice into your DAW as audio."
                      : juce::String());
  }
}

void SliceView::mouseDown(const juce::MouseEvent& e) {
  dragging = false; exported = false; dropTarget = -1;
  const int k = slotAt(float(e.x));
  dragFrom = k;
  auto& sel = page.selection;
  if (k < 0) { sel.clear(); page.selectionChanged(); repaint(); return; }
  if (e.mods.isShiftDown() || e.mods.isCommandDown() || e.mods.isCtrlDown()) {
    if (sel.count(k)) sel.erase(k); else sel.insert(k);
  } else if (!sel.count(k) || sel.size() > 1) {
    sel = { k };
  }
  page.selectionChanged();
  repaint();
}

void SliceView::mouseDrag(const juce::MouseEvent& e) {
  if (dragFrom < 0 || exported || e.getDistanceFromDragStart() < 6) return;
  dragging = true;
  // Outside the plugin window: hand the slice to the DAW / desktop as a WAV file.
  if (auto* top = getTopLevelComponent()) {
    const auto pt = e.getEventRelativeTo(top).getPosition();
    if (!top->getLocalBounds().contains(pt)) {
      exported = true;
      dragging = false;
      repaint();
      auto file = page.proc.exportSlot(dragFrom);
      if (file.existsAsFile())
        juce::DragAndDropContainer::performExternalDragDropOfFiles({ file.getFullPathName() }, false, this);
      return;
    }
  }
  const int k = (e.y >= 0 && e.y < getHeight()) ? slotAt(float(e.x)) : -1;
  if (k != dropTarget) { dropTarget = k; }
  repaint();
}

void SliceView::mouseUp(const juce::MouseEvent&) {
  if (dragging && dropTarget >= 0 && dropTarget != dragFrom) {
    const int a = dragFrom, b = dropTarget;
    page.proc.editSlices("Move slice", [a, b](mmfx::SliceMap& m) { std::swap(m.order[a], m.order[b]); });
    page.selection = { b };
    page.selectionChanged();
  }
  dragging = false; dropTarget = -1; dragFrom = -1;
  repaint();
}

// ---- Rolling resampler strip --------------------------------------------------------

namespace {
juce::String mmss(double seconds) {
  const int s = juce::roundToInt(std::floor(seconds));
  return juce::String(s / 60) + ":" + juce::String(s % 60).paddedLeft('0', 2);
}
}  // namespace

ResampleStrip::ResampleStrip(SamplerPage& p) : page(p) {
  auto& apv = page.proc.apvts;
  auto fill = [&apv](juce::ComboBox& b, const char* id) {
    if (auto* prm = dynamic_cast<juce::AudioParameterChoice*>(apv.getParameter(id))) b.addItemList(prm->choices, 1);
    b.setTooltip(params::tooltip(id));
  };
  fill(lenBox, "rs_len");
  fill(srcBox, "rs_src");
  aLen = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(apv, "rs_len", lenBox);
  aSrc = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(apv, "rs_src", srcBox);
  for (juce::Component* c : { (juce::Component*)&recBtn, (juce::Component*)&saveBtn, (juce::Component*)&loadBtn,
                              (juce::Component*)&lenBox, (juce::Component*)&srcBox })
    addAndMakeVisible(*c);
  recBtn.setClickingTogglesState(false);
  recBtn.onClick = [this] { toggleRecord(); };
  saveBtn.onClick = [this] { saveAs(); };
  loadBtn.onClick = [this] { loadIntoSampler(); };
  recBtn.setTooltip("Rolling resampler. ON: Recursive keeps recording the last stretch of audio (length menu), "
                    "so you can grab something that already happened. OFF: the recording is kept and highlighted, "
                    "ready to drag out, save or load into the sampler.");
  saveBtn.setTooltip("Save the highlighted part of the recording as a WAV file.");
  loadBtn.setTooltip("Load the highlighted part into the sampler (also saved in Documents\\Recursive\\Resamples).");
  livePeaks.assign(mmfx::RetroRecorder::kBins, 0.0f);
  startTimerHz(20);
  timerCallback();
}

ResampleStrip::~ResampleStrip() = default;

void ResampleStrip::toggleRecord() {
  auto& proc = page.proc;
  if (proc.isResampling()) {
    proc.setResampling(false);
    capFor = nullptr;  // rebuild the overview
    double rate = 0;
    if (auto* cap = proc.getCapture(rate)) { selA = 0; selB = cap->getNumSamples(); }
  } else {
    proc.setResampling(true);
  }
  timerCallback();
  repaint();
}

void ResampleStrip::buildCapturePeaks() {
  double rate = 0;
  auto* cap = page.proc.getCapture(rate);
  capFor = cap;
  capLen = cap ? cap->getNumSamples() : 0;
  capPeaks.clear();
  if (!cap || capLen <= 0) return;
  const int cols = 1200;
  capPeaks.assign(cols, 0.0f);
  const float* l = cap->getReadPointer(0);
  const float* r = cap->getReadPointer(1);
  for (int c = 0; c < cols; ++c) {
    const int a = int(juce::int64(c) * capLen / cols), b = std::max(a + 1, int(juce::int64(c + 1) * capLen / cols));
    float m = 0;
    for (int i = a; i < std::min(b, capLen); ++i) m = std::max(m, std::max(std::abs(l[i]), std::abs(r[i])));
    capPeaks[size_t(c)] = m;
  }
}

void ResampleStrip::timerCallback() {
  auto& proc = page.proc;
  const bool rec = proc.isResampling();
  // Length changed while recording: start a fresh buffer of the new length.
  if (rec) {
    const double sr = proc.getSampleRate() > 0 ? proc.getSampleRate() : 44100.0;
    if (proc.getRecorder().capacity() != int(sr * proc.resampleSeconds())) proc.setResampling(true);
  }
  recBtn.setToggleState(rec, juce::dontSendNotification);
  recBtn.setButtonText(rec ? "Stop + keep" : "Resample");
  recBtn.setColour(juce::TextButton::textColourOffId, rec ? theme::warn : theme::text);
  recBtn.setColour(juce::TextButton::textColourOnId, theme::warn.brighter(0.3f));
  double rate = 0;
  auto* cap = proc.getCapture(rate);
  if (cap != capFor || (cap && cap->getNumSamples() != capLen)) {
    buildCapturePeaks();
    if (cap) { selA = juce::jlimit(0, capLen, selA); selB = juce::jlimit(selA, capLen, selB == 0 ? capLen : selB); }
  }
  const bool haveCap = !rec && cap && cap->getNumSamples() > 0 && selB - selA > 16;
  saveBtn.setEnabled(haveCap);
  loadBtn.setEnabled(haveCap);
  if (rec) {
    auto& r = proc.getRecorder();
    liveValid = r.peaks(livePeaks.data());
    const double sr = proc.getSampleRate() > 0 ? proc.getSampleRate() : 44100.0;
    status = (r.isPaused() ? "PAUSED   " : "REC   ") + mmss(r.recorded() / sr) + " of " + mmss(r.capacity() / sr) +
             (r.isPaused() ? "   -  press Resume to keep recording, or Stop to keep it"
                           : "   -  keeps rolling; press Stop + keep to grab it");
  } else if (cap && cap->getNumSamples() > 0) {
    status = "captured " + mmss(cap->getNumSamples() / rate) + "   -  highlight " + mmss((selB - selA) / rate) +
             "   -  drag the highlight out, onto the slices, or drag across to choose a part";
  } else {
    status = "Resampler off. Press Resample: it keeps the last " + lenBox.getText() + " of " +
             (srcBox.getSelectedItemIndex() == 1 ? "the input." : "what Recursive plays.");
  }
  repaint(wave.expanded(2));
}

int ResampleStrip::frameAt(float x) const {
  if (capLen <= 0 || wave.getWidth() <= 0) return 0;
  const float f = juce::jlimit(0.0f, 1.0f, (x - float(wave.getX())) / float(wave.getWidth()));
  return int(f * float(capLen));
}

float ResampleStrip::xOf(int frame) const {
  if (capLen <= 0) return float(wave.getX());
  return float(wave.getX()) + float(wave.getWidth()) * float(frame) / float(capLen);
}

bool ResampleStrip::overHighlight(float x) const { return x >= xOf(selA) && x <= xOf(selB) && selB > selA; }

void ResampleStrip::paint(juce::Graphics& g) {
  const bool rec = page.proc.isResampling();
  g.setColour(theme::brass);
  g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
  g.drawText("RECORDS", juce::Rectangle<int>(0, srcBox.getY(), 108, srcBox.getHeight()), juce::Justification::centredRight);
  auto w = wave.toFloat();
  g.setColour(theme::screen);
  g.fillRoundedRectangle(w, 5.0f);
  const float mid = w.getCentreY() + 6.0f, hh = w.getHeight() * 0.36f;
  if (rec) {
    const auto col = theme::warn;
    const int n = int(livePeaks.size());
    for (int i = 0; i < n; ++i) {
      const float x0 = w.getX() + w.getWidth() * float(i) / float(n);
      const float x1 = w.getX() + w.getWidth() * float(i + 1) / float(n);
      const float v = std::min(1.0f, std::sqrt(livePeaks[size_t(i)])) * hh;
      g.setColour(col.withAlpha(i >= n - liveValid ? 0.85f : 0.2f));
      g.fillRect(juce::Rectangle<float>(x0, mid - v, std::max(1.0f, x1 - x0 - 0.3f), v * 2.0f + 1.0f));
    }
    // Pulsing record light.
    const float pulse = 0.55f + 0.45f * std::sin(float(juce::Time::getMillisecondCounter()) * 0.006f);
    g.setColour(col.withAlpha(pulse));
    g.fillEllipse(w.getRight() - 16.0f, w.getY() + 5.0f, 9.0f, 9.0f);
  } else if (!capPeaks.empty()) {
    const auto acc = theme::accent(5);
    const float hx0 = xOf(selA), hx1 = xOf(selB);
    g.setColour(theme::brass.withAlpha(0.16f));
    g.fillRect(juce::Rectangle<float>(hx0, w.getY() + 1.0f, std::max(1.0f, hx1 - hx0), w.getHeight() - 2.0f));
    const int n = int(capPeaks.size());
    for (int x = int(w.getX()); x < int(w.getRight()); ++x) {
      const int c0 = int((float(x) - w.getX()) / w.getWidth() * n);
      const int c1 = std::max(c0 + 1, int((float(x + 1) - w.getX()) / w.getWidth() * n));
      float m = 0;
      for (int c = c0; c < std::min(c1, n); ++c) m = std::max(m, capPeaks[size_t(c)]);
      const float v = std::min(1.0f, std::sqrt(m)) * hh;
      const bool in = float(x) >= hx0 && float(x) < hx1;
      g.setColour(in ? acc : theme::phosphorDim);
      g.drawVerticalLine(x, mid - v, mid + v + 1.0f);
    }
    g.setColour(theme::brass);
    g.drawVerticalLine(int(hx0), w.getY() + 1.0f, w.getBottom() - 1.0f);
    g.drawVerticalLine(int(hx1) - 1, w.getY() + 1.0f, w.getBottom() - 1.0f);
  }
  g.setColour(rec ? theme::warn : theme::dim);
  g.setFont(juce::FontOptions(11.5f));
  g.drawText(status, w.reduced(8.0f, 3.0f).removeFromTop(14.0f), juce::Justification::left, true);
  g.setColour(rec ? theme::warn.withAlpha(0.7f) : theme::line);
  g.drawRoundedRectangle(w.reduced(0.5f), 5.0f, 1.0f);
}

void ResampleStrip::resized() {
  auto r = getLocalBounds();
  auto left = r.removeFromLeft(220);
  auto row1 = left.removeFromTop(26), row2 = left.withTrimmedTop(left.getHeight() - 26);
  recBtn.setBounds(row1.removeFromLeft(112));
  row1.removeFromLeft(6);
  lenBox.setBounds(row1);
  srcBox.setBounds(row2.withTrimmedLeft(118));
  auto right = r.removeFromRight(118);
  saveBtn.setBounds(right.removeFromTop(26));
  loadBtn.setBounds(right.withTrimmedTop(right.getHeight() - 26));
  wave = r.reduced(10, 0);
}

void ResampleStrip::mouseMove(const juce::MouseEvent& e) {
  const bool inWave = wave.contains(e.getPosition());
  const bool ready = !page.proc.isResampling() && capLen > 0;
  setMouseCursor(inWave && ready ? (overHighlight(float(e.x)) ? juce::MouseCursor::DraggingHandCursor
                                                               : juce::MouseCursor::IBeamCursor)
                                 : juce::MouseCursor::NormalCursor);
  setTooltip(inWave && ready ? "Drag across to highlight a part. Drag the highlight out of the window into your DAW, "
                               "or onto the slices above to load it into the sampler. Double-click = highlight everything."
                             : juce::String());
}

void ResampleStrip::mouseDown(const juce::MouseEvent& e) {
  dragMode = 0;
  exported = false;
  if (page.proc.isResampling() || capLen <= 0 || !wave.contains(e.getPosition())) return;
  if (overHighlight(float(e.x))) {
    dragMode = 2;
  } else {
    dragMode = 1;
    anchor = frameAt(float(e.x));
    selA = selB = anchor;
    repaint();
  }
}

void ResampleStrip::mouseDrag(const juce::MouseEvent& e) {
  if (dragMode == 1) {
    const int f = frameAt(float(e.x));
    selA = std::min(anchor, f);
    selB = std::max(anchor, f);
    timerCallback();
  } else if (dragMode == 2 && !exported && e.getDistanceFromDragStart() > 6) {
    if (auto* top = getTopLevelComponent()) {
      const auto pt = e.getEventRelativeTo(top).getPosition();
      if (!top->getLocalBounds().contains(pt)) {
        exported = true;
        auto file = page.proc.writeCapture(selA, selB);
        if (file.existsAsFile())
          juce::DragAndDropContainer::performExternalDragDropOfFiles({ file.getFullPathName() }, false, this);
      }
    }
  }
}

void ResampleStrip::mouseUp(const juce::MouseEvent& e) {
  if (dragMode == 1 && selB - selA < 64) { selA = 0; selB = capLen; }  // a click = everything
  if (dragMode == 2 && !exported && e.getDistanceFromDragStart() > 6) {
    auto& sv = page.sliceView();
    const auto pt = e.getEventRelativeTo(&sv).getPosition();
    if (sv.getLocalBounds().contains(pt)) loadIntoSampler();
  }
  dragMode = 0;
  timerCallback();
}

void ResampleStrip::mouseDoubleClick(const juce::MouseEvent&) {
  if (capLen > 0) { selA = 0; selB = capLen; timerCallback(); }
}

void ResampleStrip::loadIntoSampler() {
  auto file = page.proc.writeCapture(selA, selB);
  if (file.existsAsFile()) page.loadFile(file);
}

void ResampleStrip::saveAs() {
  const auto start = GrimoireProcessor::resampleFolder();
  start.createDirectory();
  chooser = std::make_unique<juce::FileChooser>("Save the resample", start.getChildFile("Resample.wav"), "*.wav");
  chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                       [this](const juce::FileChooser& fc) {
                         auto f = fc.getResult();
                         if (f == juce::File()) return;
                         page.proc.writeCapture(selA, selB, f.withFileExtension(".wav"));
                       });
}

// ---- Page ------------------------------------------------------------------------

SamplerPage::Labeled* SamplerPage::combo(const char* id, const char* label) {
  auto l = std::make_unique<Labeled>();
  l->label.setText(label, juce::dontSendNotification);
  l->label.setFont(juce::FontOptions(12.0f));
  l->label.setColour(juce::Label::textColourId, theme::dim);
  l->combo = std::make_unique<juce::ComboBox>();
  if (auto* prm = dynamic_cast<juce::AudioParameterChoice*>(proc.apvts.getParameter(id)))
    l->combo->addItemList(prm->choices, 1);
  l->combo->setScrollWheelEnabled(true);
  l->aC = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc.apvts, id, *l->combo);
  l->combo->setTooltip(params::tooltip(id));
  l->label.setTooltip(params::tooltip(id));
  addAndMakeVisible(l->label);
  addAndMakeVisible(*l->combo);
  byId[id] = l.get();
  ctrls.push_back(std::move(l));
  return ctrls.back().get();
}

SamplerPage::Labeled* SamplerPage::knob(const char* id, const char* label) {
  auto l = std::make_unique<Labeled>();
  l->label.setText(label, juce::dontSendNotification);
  l->label.setJustificationType(juce::Justification::centred);
  l->label.setFont(juce::FontOptions(12.5f));
  l->knob = std::make_unique<juce::Slider>(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow);
  l->knob->setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 15);
  l->knob->setColour(juce::Slider::rotarySliderFillColourId, theme::accent(kSamplerId));
  l->knob->setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
  l->aS = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, id, *l->knob);
  if (auto* prm = proc.apvts.getParameter(id))
    l->knob->setDoubleClickReturnValue(true, prm->convertFrom0to1(prm->getDefaultValue()));
  l->knob->setTooltip(params::tooltip(id));
  l->label.setTooltip(params::tooltip(id));
  addAndMakeVisible(l->label);
  addAndMakeVisible(*l->knob);
  byId[id] = l.get();
  ctrls.push_back(std::move(l));
  return ctrls.back().get();
}

// ---- Audition preview (file browser) -------------------------------------------------

AuditionPreview::AuditionPreview(GrimoireProcessor& p) : proc(p) {
  autoPlay.setToggleState(true, juce::dontSendNotification);
  autoPlay.setTooltip("Play every file as soon as you click it in the list.");
  playBtn.onClick = [this] { if (file.existsAsFile()) proc.auditionFile(file); };
  stopBtn.onClick = [this] { proc.stopAudition(); };
  for (auto* c : { (juce::Component*)&autoPlay, (juce::Component*)&playBtn, (juce::Component*)&stopBtn })
    addAndMakeVisible(*c);
  startTimerHz(20);
}

AuditionPreview::~AuditionPreview() { proc.stopAudition(); }

void AuditionPreview::selectedFileChanged(const juce::File& f) {
  file = f;
  const bool audio = f.existsAsFile() && f.hasFileExtension(GrimoireProcessor::sampleFormats().removeCharacters("*"));
  playBtn.setEnabled(audio);
  if (audio && autoPlay.getToggleState()) proc.auditionFile(f);
  else if (!audio) proc.stopAudition();
  repaint();
}

void AuditionPreview::paint(juce::Graphics& g) {
  auto r = getLocalBounds().toFloat().reduced(6.0f);
  g.setColour(theme::screen);
  g.fillRoundedRectangle(r, 6.0f);
  g.setColour(theme::accent(5));
  theme::moduleGlyph(g, 5, { r.getCentreX(), r.getY() + 34.0f }, 20.0f, theme::accent(5), 1.2f);
  g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
  g.drawText("AUDITION", r.withY(r.getY() + 62.0f).withHeight(18.0f), juce::Justification::centred);
  g.setColour(theme::text);
  g.setFont(juce::FontOptions(12.5f));
  g.drawFittedText(file.existsAsFile() ? file.getFileName() : "Click a file to hear it",
                   r.withY(r.getY() + 84.0f).withHeight(36.0f).reduced(6.0f, 0.0f).toNearestInt(),
                   juce::Justification::centredTop, 2);
  if (proc.isAuditioning()) {
    auto bar = r.withY(r.getY() + 124.0f).withHeight(4.0f).reduced(12.0f, 0.0f);
    g.setColour(theme::line);
    g.fillRect(bar);
    g.setColour(theme::accent(5));
    g.fillRect(bar.withWidth(bar.getWidth() * juce::jlimit(0.0f, 1.0f, proc.auditionPos.load())));
  }
}

void AuditionPreview::resized() {
  auto r = getLocalBounds().reduced(16, 0).withTrimmedTop(140);
  auto row = r.removeFromTop(26);
  playBtn.setBounds(row.removeFromLeft((row.getWidth() - 6) / 2));
  row.removeFromLeft(6);
  stopBtn.setBounds(row);
  r.removeFromTop(8);
  autoPlay.setBounds(r.removeFromTop(26));
}

// ---- Page ----------------------------------------------------------------------------

SamplerPage::SamplerPage(GrimoireProcessor& p) : proc(p), view(*this) {
  addAndMakeVisible(view);
  addAndMakeVisible(resampler);
  for (auto* b : { &loadBtn, &removeBtn, &sliceHitsBtn, &sliceQuantBtn, &silenceBtn, &shuffleBtn, &resetOrderBtn,
                   &allBtn, &noneBtn, &reverseBtn, &retrigBtn, &clearBtn, &randomBtn, &playBtn, &stopBtn,
                   &rsPauseBtn, &rsStopBtn })
    addAndMakeVisible(*b);
  // Playback & grid
  combo("smp_sync", "Sync");
  combo("smp_gridq", "Grid");
  combo("smp_algo", "Stretch");
  knob("smp_density", "Density");
  knob("smp_level", "Level");
  // Slice
  knob("smp_slsens", "Sensitivity");
  combo("smp_slq", "Quantize");
  knob("smp_scatter", "Scatter");
  knob("smp_var", "Variation");
  // Rearrange
  combo("smp_quant", "Quantize (retrigger)");
  // Generate pitch
  combo("smp_scale", "Scale");
  knob("smp_genrng", "Range");
  knob("smp_genamt", "Chance");
  addAndMakeVisible(evolveBtn);
  evolveBtn.setColour(juce::ToggleButton::tickColourId, theme::accent(kSamplerId));
  aEvolve = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.apvts, "smp_evolve", evolveBtn);
  evolveBtn.setTooltip(params::tooltip("smp_evolve"));
  addAndMakeVisible(normBtn);
  normBtn.setColour(juce::ToggleButton::tickColourId, theme::accent(kSamplerId));
  aNorm = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.apvts, "smp_norm", normBtn);
  normBtn.setTooltip(params::tooltip("smp_norm"));

  // Small knobs inside the SLICE mini modules: the value goes in the label under them.
  for (const char* id : { "smp_slsens", "smp_scatter", "smp_var" }) {
    auto* l = byId[id];
    const juce::String name = l->label.getText();
    l->knob->setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    l->knob->setPopupDisplayEnabled(true, true, this);
    l->label.setJustificationType(juce::Justification::centred);
    l->label.setFont(juce::FontOptions(11.5f));
    auto update = [l, name] { l->label.setText(name + " " + l->knob->getTextFromValue(l->knob->getValue()), juce::dontSendNotification); };
    l->knob->onValueChange = update;
    update();
  }

  // Loop length: a slider through the musical lengths. Longer = slower.
  lenSlider.setSliderStyle(juce::Slider::LinearBar);
  lenSlider.setColour(juce::Slider::trackColourId, theme::accent(kSamplerId).withAlpha(0.6f));
  lenSlider.setColour(juce::Slider::textBoxTextColourId, theme::text);
  aLen = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, "smp_len", lenSlider);
  lenSlider.setTooltip(params::tooltip("smp_len"));
  lenSlider.setDoubleClickReturnValue(true, 0.0);
  addAndMakeVisible(lenSlider);
  for (auto* l : { &lenLabel, &rsLabel }) {
    l->setFont(juce::FontOptions(12.0f));
    l->setColour(juce::Label::textColourId, theme::dim);
    addAndMakeVisible(*l);
  }
  lenLabel.setText("Loop length (sets the speed)", juce::dontSendNotification);
  rsLabel.setText("Resampler", juce::dontSendNotification);

  for (auto* k : { &pitchKnob, &stretchKnob }) {
    k->setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    k->setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 15);
    k->setColour(juce::Slider::rotarySliderFillColourId, theme::brass);
    k->setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    addAndMakeVisible(*k);
  }
  pitchKnob.setRange(-24.0, 24.0, 1.0);
  pitchKnob.textFromValueFunction = [](double v) { return (v > 0 ? "+" : "") + juce::String(juce::roundToInt(v)) + " st"; };
  pitchKnob.setDoubleClickReturnValue(true, 0.0);
  stretchKnob.setRange(0.25, 4.0, 0.01);
  stretchKnob.setSkewFactorFromMidPoint(1.0);
  stretchKnob.textFromValueFunction = [](double v) { return "x" + juce::String(v, 2); };
  stretchKnob.setDoubleClickReturnValue(true, 1.0);
  pitchKnob.setTooltip("Pitch of the selected slices, -24..+24 semitones. Tape and Off change the speed too; Granular and Elastic keep the timing.");
  stretchKnob.setTooltip("Time-stretch of the selected slices: x2 plays them at half speed (only the start fits in the slot), x0.5 at double speed.");
  for (auto* l : { &pitchLabel, &stretchLabel }) {
    l->setJustificationType(juce::Justification::centred);
    l->setFont(juce::FontOptions(12.5f));
    addAndMakeVisible(*l);
  }
  pitchLabel.setText("Pitch", juce::dontSendNotification);
  stretchLabel.setText("Stretch", juce::dontSendNotification);

  auto applyKnob = [this](juce::Slider& s, bool isPitch) {
    s.onDragStart = [this] { knobDragging = true; dragBefore = std::make_unique<mmfx::SliceMap>(proc.getSliceMap()); };
    s.onValueChange = [this, &s, isPitch] {
      if (proc.getSliceMap().count <= 0) return;
      auto m = std::make_unique<mmfx::SliceMap>(proc.getSliceMap());
      for (int k : targets()) {
        const int slice = m->order[k];
        if (isPitch) m->pitch[slice] = float(s.getValue()); else m->stretch[slice] = float(s.getValue());
      }
      if (knobDragging) proc.previewSliceMap(*m);
      else proc.commitSliceEdit(proc.getSliceMap(), *m, isPitch ? "Slice pitch" : "Slice stretch");
      view.repaint();
    };
    s.onDragEnd = [this, isPitch] {
      knobDragging = false;
      if (dragBefore) proc.commitSliceEdit(*dragBefore, proc.getSliceMap(), isPitch ? "Slice pitch" : "Slice stretch");
      dragBefore.reset();
    };
  };
  applyKnob(pitchKnob, true);
  applyKnob(stretchKnob, false);

  info.setFont(juce::FontOptions(13.0f));
  info.setColour(juce::Label::textColourId, theme::dim);
  addAndMakeVisible(info);
  selInfo.setFont(juce::FontOptions(12.0f));
  selInfo.setColour(juce::Label::textColourId, theme::dim);
  selInfo.setJustificationType(juce::Justification::centredLeft);
  addAndMakeVisible(selInfo);

  loadBtn.onClick = [this] { openChooser(); };
  removeBtn.onClick = [this] { proc.clearSample(); selection.clear(); selectionChanged(); };
  sliceHitsBtn.onClick = [this] { proc.sliceSample(false, selection); selection.clear(); selectionChanged(); };
  sliceQuantBtn.onClick = [this] { proc.sliceSample(true, selection); selection.clear(); selectionChanged(); };
  silenceBtn.onClick = [this] { proc.removeSilences(targets()); view.repaint(); };
  shuffleBtn.onClick = [this] { shuffle(); };
  resetOrderBtn.onClick = [this] {
    proc.editSlices("Reset order", [](mmfx::SliceMap& m) { for (int i = 0; i < m.count; ++i) m.order[i] = i; });
  };
  allBtn.onClick = [this] { selection.clear(); for (int i = 0; i < proc.getSliceMap().count; ++i) selection.insert(i); selectionChanged(); };
  noneBtn.onClick = [this] { selection.clear(); selectionChanged(); };
  reverseBtn.onClick = [this] {
    auto t = targets();
    proc.editSlices("Reverse", [t](mmfx::SliceMap& m) {
      bool all = true;
      for (int k : t) all = all && m.reverse[m.order[k]];
      for (int k : t) m.reverse[m.order[k]] = !all;
    });
  };
  retrigBtn.onClick = [this] {
    auto t = targets();
    const float q = float(mmfx::Quantize::beats(juce::roundToInt(proc.apvts.getRawParameterValue("smp_quant")->load())));
    proc.editSlices("Retrigger", [t, q](mmfx::SliceMap& m) {
      bool all = true;
      for (int k : t) all = all && std::abs(m.retrig[m.order[k]] - q) < 1e-5f;
      for (int k : t) m.retrig[m.order[k]] = all ? 0.0f : q;
    });
  };
  clearBtn.onClick = [this] {
    auto t = targets();
    proc.editSlices("Clear edits", [t](mmfx::SliceMap& m) {
      for (int k : t) {
        const int s = m.order[k];
        m.reverse[s] = false; m.pitch[s] = 0; m.stretch[s] = 1; m.retrig[s] = 0; m.mute[s] = false;
      }
    });
    refreshEditKnobs();
  };
  randomBtn.onClick = [this] {
    auto t = targets();
    auto& apv = proc.apvts;
    const float chance = apv.getRawParameterValue("smp_genamt")->load();
    const int range = juce::roundToInt(apv.getRawParameterValue("smp_genrng")->load());
    const int scale = juce::roundToInt(apv.getRawParameterValue("smp_scale")->load());
    proc.editSlices("Randomize pitch", [t, chance, range, scale](mmfx::SliceMap& m) {
      auto& rng = juce::Random::getSystemRandom();
      for (int k : t) {
        const int s = m.order[k];
        if (rng.nextFloat() < chance) {
          const int semis = juce::roundToInt((rng.nextFloat() * 2.0f - 1.0f) * float(range));
          m.pitch[s] = float(juce::jlimit(-24, 24, mmfx::Scales::snap(semis, scale)));
        } else {
          m.pitch[s] = 0.0f;
        }
      }
    });
    refreshEditKnobs();
  };
  playBtn.onClick = [this] { proc.setFreePlaying(true); timerCallback(); };
  stopBtn.onClick = [this] { proc.setFreePlaying(false); timerCallback(); };
  rsPauseBtn.onClick = [this] { proc.setResamplePaused(!proc.isResamplePaused()); timerCallback(); };
  rsStopBtn.onClick = [this] { if (proc.isResampling()) resampler.toggleRecord(); timerCallback(); };

  loadBtn.setTooltip("Browse for an audio file (WAV, AIFF, FLAC, OGG, MP3). Click a file to hear it before loading.");
  removeBtn.setTooltip("Unload the sample (Undo brings it back).");
  sliceHitsBtn.setTooltip("Cut at the hits (Sensitivity sets how many). With slices selected, only those are cut further. Resets the slice edits.");
  sliceQuantBtn.setTooltip("Cut into equal Quantize steps (Scatter makes the lengths random). With slices selected, only those are cut further. Resets the slice edits.");
  silenceBtn.setTooltip("Remove (silence) the slices that are quieter than the Sensitivity threshold, among the selected slices or all. Clear edits brings them back.");
  shuffleBtn.setTooltip("Rearrange the selected slices (or all). Variation sets how many slices move and how far.");
  resetOrderBtn.setTooltip("Put every slice back in its original place (keeps reverse, pitch and the other edits).");
  allBtn.setTooltip("Select all slices.");
  noneBtn.setTooltip("Select nothing (the tools then act on all slices).");
  reverseBtn.setTooltip("Play the selected slices backwards (click again to undo).");
  retrigBtn.setTooltip("Beat-repeat the selected slices at the Quantize value above (e.g. 1/16 = the slice's first 16th, over and over). Click again to clear.");
  clearBtn.setTooltip("Remove reverse, pitch, stretch, retrigger and 'removed' from the selected slices.");
  randomBtn.setTooltip("Give the selected slices (or all) random pitches from the scale, within Range. Chance = how many slices get a new pitch.");
  playBtn.setTooltip("Play the sample from the top. (Sync = DAW: your DAW's transport starts and stops it.)");
  stopBtn.setTooltip("Stop the sample.");
  rsPauseBtn.setTooltip("Pause / resume the rolling resampler without losing what it holds.");
  rsStopBtn.setTooltip("Stop the resampler and keep its recording (same as Stop + keep).");
  startTimerHz(10);
  timerCallback();
}

std::vector<int> SamplerPage::targets() const {
  std::vector<int> t;
  const int n = proc.getSliceMap().count;
  if (selection.empty()) for (int i = 0; i < n; ++i) t.push_back(i);
  else for (int k : selection) if (k < n) t.push_back(k);
  return t;
}

void SamplerPage::selectionChanged() {
  refreshEditKnobs();
  view.repaint();
}

void SamplerPage::refreshEditKnobs() {
  const auto& m = proc.getSliceMap();
  auto t = targets();
  if (t.empty() || m.count <= 0) return;
  const int s = m.order[t.front()];
  pitchKnob.setValue(m.pitch[s], juce::dontSendNotification);
  stretchKnob.setValue(m.stretch[s], juce::dontSendNotification);
}

void SamplerPage::shuffle() {
  auto t = targets();
  if (t.size() < 2) return;
  const float var = proc.apvts.getRawParameterValue("smp_var")->load();
  proc.editSlices("Shuffle", [t, var](mmfx::SliceMap& m) {
    auto& rng = juce::Random::getSystemRandom();
    std::vector<int> pool = t;
    // How many slices take part, and how far each may travel, both grow with Variation.
    const int n = juce::jlimit(2, int(pool.size()), juce::roundToInt(0.15f * pool.size() + var * 0.85f * pool.size()));
    for (int i = int(pool.size()) - 1; i > 0; --i) std::swap(pool[size_t(i)], pool[size_t(rng.nextInt(i + 1))]);
    pool.resize(size_t(n));
    std::sort(pool.begin(), pool.end());
    std::vector<int> ids;
    for (int k : pool) ids.push_back(m.order[k]);
    const auto before = ids;
    const int dist = std::max(1, juce::roundToInt(var * float(n)));
    for (int pass = 0; pass < 3 && ids == before; ++pass)
      for (int i = 0; i < n; ++i) {
        const int j = juce::jlimit(0, n - 1, i + rng.nextInt(2 * dist + 1) - dist);
        std::swap(ids[size_t(i)], ids[size_t(j)]);
      }
    if (ids == before) std::swap(ids[0], ids[1]);
    for (int i = 0; i < n; ++i) m.order[pool[size_t(i)]] = ids[size_t(i)];
  });
}

void SamplerPage::openChooser() {
  static juce::File lastDir;
  // Recursive's own browser (not the system one), so a file can be heard before loading it.
  chooser = std::make_unique<juce::FileChooser>("Load a sample  (click a file to hear it)", lastDir,
                                                GrimoireProcessor::sampleFormats(), false);
  preview = std::make_unique<AuditionPreview>(proc);
  preview->setSize(190, 220);
  chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                       [this](const juce::FileChooser& fc) {
                         proc.stopAudition();
                         auto f = fc.getResult();
                         if (f.existsAsFile()) { lastDir = f.getParentDirectory(); loadFile(f); }
                       },
                       preview.get());
}

void SamplerPage::loadFile(const juce::File& f) {
  juce::String err;
  if (proc.loadSample(f, err)) {
    if (auto* sp = proc.apvts.getParameter("in_src"))
      if (juce::roundToInt(sp->convertFrom0to1(sp->getValue())) == 0)
        sp->setValueNotifyingHost(sp->convertTo0to1(1.0f));
  } else {
    proc.lastSampleError = err;
  }
  selection.clear();
  selectionChanged();
}

void SamplerPage::timerCallback() {
  const auto name = proc.getSampleName();
  const auto& m = proc.getSliceMap();
  double rate = 0;
  auto* audio = proc.getSampleAudio(rate);
  const bool synced = proc.samplerSynced.load();
  juce::String t;
  if (!audio) {
    t = proc.lastSampleError.isNotEmpty() ? proc.lastSampleError : "No sample loaded.";
  } else {
    const double beats = proc.currentBeats();
    const double own = mmfx::SamplePlayer::naturalTempo(audio->getNumSamples(), rate);
    const double ownBeats = mmfx::SamplePlayer::autoBeats(audio->getNumSamples(), rate);
    const double speed = ownBeats / beats;  // loop length vs the sample's own length
    const bool syncWanted = juce::roundToInt(proc.apvts.getRawParameterValue("smp_sync")->load()) == 0;
    t << name << "   |   own tempo " << juce::String(own, 1) << " BPM   |   loop " << juce::String(beats, beats < 1 ? 2 : 0)
      << " beats = x" << juce::String(speed * (synced ? proc.hostBpm.load() / own : 1.0), 2) << " speed   |   "
      << (synced ? "synced to DAW" : syncWanted ? "no DAW tempo: Play / Stop" : "free: Play / Stop")
      << "   |   " << m.count << " slices";
  }
  info.setText(t, juce::dontSendNotification);
  selInfo.setText(selection.empty() ? "Nothing selected: tools act on all"
                                    : juce::String(int(selection.size())) + " slice" + (selection.size() > 1 ? "s" : "") + " selected",
                  juce::dontSendNotification);
  // Drop selections that no longer exist (e.g. after re-slicing or undo).
  for (auto it = selection.begin(); it != selection.end();) it = (*it >= m.count) ? selection.erase(it) : std::next(it);
  removeBtn.setEnabled(audio != nullptr);
  for (auto* b : { &sliceHitsBtn, &sliceQuantBtn, &silenceBtn }) b->setEnabled(audio != nullptr);
  if (name != shownName) { shownName = name; view.repaint(); }
  // Transport: the DAW runs it when synced.
  const bool playing = proc.isFreePlaying();
  playBtn.setEnabled(!synced && audio != nullptr);
  stopBtn.setEnabled(!synced && audio != nullptr);
  playBtn.setToggleState(!synced && playing, juce::dontSendNotification);

  // Resampler transport.
  const bool rs = proc.isResampling();
  rsPauseBtn.setEnabled(rs);
  rsStopBtn.setEnabled(rs);
  rsPauseBtn.setButtonText(rs && proc.isResamplePaused() ? "Resume" : "Pause");
  rsPauseBtn.setToggleState(rs && proc.isResamplePaused(), juce::dontSendNotification);
  if (!knobDragging) refreshEditKnobs();
}

void SamplerPage::paint(juce::Graphics& g) {
  auto r = getLocalBounds().toFloat();
  g.setColour(theme::panel.withAlpha(0.92f));
  g.fillRoundedRectangle(r, 10.0f);
  g.setColour(theme::brass.withAlpha(0.25f));
  g.drawRoundedRectangle(r.reduced(0.5f), 10.0f, 1.0f);
  const auto acc = theme::accent(kSamplerId);
  g.setColour(acc);
  g.fillRoundedRectangle(r.withWidth(3.0f).reduced(0.0f, 12.0f), 1.5f);
  theme::moduleGlyph(g, kSamplerId, { 34.0f, 25.0f }, 12.0f, acc, 1.1f);
  g.setFont(juce::FontOptions(22.0f, juce::Font::bold));
  g.setColour(theme::text);
  g.drawText("SAMPLER", 54, 10, 200, 30, juce::Justification::left);
  for (int c = 0; c < kCols; ++c) {
    auto a = colArea[c].toFloat();
    g.setColour(theme::screen.withAlpha(0.35f));
    g.fillRoundedRectangle(a, 6.0f);
    g.setColour(theme::line);
    g.drawRoundedRectangle(a.reduced(0.5f), 6.0f, 1.0f);
    g.setColour(theme::brass);
    g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
    g.drawText(colCaption[c], a.reduced(10.0f, 6.0f).removeFromTop(14.0f), juce::Justification::left);
  }
  for (int i = 0; i < kMinis; ++i) {  // the three small modules inside SLICE
    auto a = miniArea[i].toFloat();
    g.setColour(theme::panel2.withAlpha(0.55f));
    g.fillRoundedRectangle(a, 5.0f);
    g.setColour(acc.withAlpha(0.3f));
    g.drawRoundedRectangle(a.reduced(0.5f), 5.0f, 1.0f);
    g.setColour(acc.withAlpha(0.9f));
    g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
    g.drawText(miniCaption[i], a.reduced(8.0f, 4.0f).removeFromTop(12.0f), juce::Justification::left);
  }
}

void SamplerPage::resized() {
  auto r = getLocalBounds().reduced(18, 10);
  auto head = r.removeFromTop(30);
  removeBtn.setBounds(head.removeFromRight(90).reduced(0, 2));
  head.removeFromRight(8);
  loadBtn.setBounds(head.removeFromRight(140).reduced(0, 2));
  info.setBounds(r.removeFromTop(22).withTrimmedLeft(2));
  r.removeFromTop(4);
  view.setBounds(r.removeFromTop(176));
  r.removeFromTop(8);
  resampler.setBounds(r.removeFromTop(58));
  r.removeFromTop(8);

  const int gap = 10;
  const int total = r.getWidth() - 3 * gap;
  const int widths[kCols] = { int(total * 0.255f), int(total * 0.355f), int(total * 0.195f), 0 };
  const char* caps[kCols] = { "PLAYBACK & GRID", "SLICE", "REARRANGE", "GENERATE PITCH" };
  {
    int x = r.getX();
    for (int c = 0; c < kCols; ++c) {
      const int w = c == kCols - 1 ? r.getRight() - x : widths[c];
      colArea[c] = juce::Rectangle<int>(x, r.getY(), w, r.getHeight());
      colCaption[c] = caps[c];
      x += w + gap;
    }
  }
  auto inner = [](juce::Rectangle<int> a) { return a.reduced(10, 6).withTrimmedTop(18); };
  auto placeCombo = [](Labeled* l, juce::Rectangle<int> a) {
    l->label.setBounds(a.removeFromTop(15));
    l->combo->setBounds(a.removeFromTop(24));
  };
  auto placeKnob = [](juce::Label& label, juce::Slider& s, juce::Rectangle<int> a) {
    a = a.withSizeKeepingCentre(a.getWidth(), std::min(a.getHeight(), 112));
    label.setBounds(a.removeFromTop(15));
    s.setBounds(a);
  };
  auto halves = [](juce::Rectangle<int> a, int gapW = 8) {
    auto left = a.removeFromLeft((a.getWidth() - gapW) / 2);
    a.removeFromLeft(gapW);
    return std::pair<juce::Rectangle<int>, juce::Rectangle<int>>(left, a);
  };

  // PLAYBACK & GRID
  {
    auto a = inner(colArea[0]);
    auto row = a.removeFromTop(40);
    placeCombo(byId["smp_sync"], row.removeFromLeft(row.getWidth() * 38 / 100));
    row.removeFromLeft(8);
    auto btns = row.withTrimmedTop(15).withHeight(24);
    playBtn.setBounds(btns.removeFromLeft((btns.getWidth() - 6) / 2));
    btns.removeFromLeft(6);
    stopBtn.setBounds(btns);
    a.removeFromTop(6);
    lenLabel.setBounds(a.removeFromTop(15));
    lenSlider.setBounds(a.removeFromTop(24));
    a.removeFromTop(6);
    auto [c1, c2] = halves(a.removeFromTop(40));
    placeCombo(byId["smp_gridq"], c1);
    placeCombo(byId["smp_algo"], c2);
    a.removeFromTop(8);
    auto rs = a.removeFromTop(24);
    rsLabel.setBounds(rs.removeFromLeft(rs.getWidth() * 38 / 100));
    rs.removeFromLeft(8);
    rsPauseBtn.setBounds(rs.removeFromLeft((rs.getWidth() - 6) / 2));
    rs.removeFromLeft(6);
    rsStopBtn.setBounds(rs);
    a.removeFromTop(4);
    auto [k1, k2] = halves(a);
    placeKnob(byId["smp_density"]->label, *byId["smp_density"]->knob, k1);
    placeKnob(byId["smp_level"]->label, *byId["smp_level"]->knob, k2);
  }
  // SLICE: three mini modules stacked.
  {
    auto a = inner(colArea[1]);
    const int mg = 6;
    const int mh = (a.getHeight() - 2 * mg) / 3;
    const char* mc[kMinis] = { "HITPOINTS", "QUANTIZE", "SHUFFLE" };
    for (int i = 0; i < kMinis; ++i) {
      miniArea[i] = a.removeFromTop(mh);
      miniCaption[i] = mc[i];
      a.removeFromTop(mg);
    }
    auto body = [](juce::Rectangle<int> m) { return m.reduced(8, 4).withTrimmedTop(12); };
    auto knobCell = [&](Labeled* l, juce::Rectangle<int> c) {  // compact knob: no text box, "Name value" below
      l->label.setBounds(c.removeFromBottom(15));
      l->knob->setBounds(c);
    };
    // Hitpoints: [Sensitivity] [Normalize / Remove silences] [Slice]
    {
      auto b = body(miniArea[0]);
      knobCell(byId["smp_slsens"], b.removeFromLeft(80));
      b.removeFromLeft(8);
      auto sliceCol = b.removeFromRight(60);
      sliceHitsBtn.setBounds(sliceCol.withSizeKeepingCentre(60, 26));
      b.removeFromRight(8);
      const int h = 24;
      auto col = b.withSizeKeepingCentre(b.getWidth(), 2 * h + 6);
      normBtn.setBounds(col.removeFromTop(h));
      col.removeFromTop(6);
      silenceBtn.setBounds(col.removeFromTop(h));
    }
    // Quantize: [Quantize menu] [Scatter] [Slice]
    {
      auto b = body(miniArea[1]);
      auto sliceCol = b.removeFromRight(60);
      sliceQuantBtn.setBounds(sliceCol.withSizeKeepingCentre(60, 26));
      b.removeFromRight(8);
      knobCell(byId["smp_scatter"], b.removeFromRight(80));
      b.removeFromRight(8);
      placeCombo(byId["smp_slq"], b.withSizeKeepingCentre(b.getWidth(), 40));
    }
    // Shuffle: [Variation] [Shuffle | Reset order] / [All | None]
    {
      auto b = body(miniArea[2]);
      knobCell(byId["smp_var"], b.removeFromLeft(80));
      b.removeFromLeft(8);
      auto col = b.withSizeKeepingCentre(b.getWidth(), 24 * 2 + 6);
      auto [s1, s2] = halves(col.removeFromTop(24), 6);
      shuffleBtn.setBounds(s1); resetOrderBtn.setBounds(s2);
      col.removeFromTop(6);
      auto [s3, s4] = halves(col.removeFromTop(24), 6);
      allBtn.setBounds(s3); noneBtn.setBounds(s4);
    }
  }
  // REARRANGE
  {
    auto a = inner(colArea[2]);
    auto [b1, b2] = halves(a.removeFromTop(24), 6);
    reverseBtn.setBounds(b1); retrigBtn.setBounds(b2);
    a.removeFromTop(6);
    clearBtn.setBounds(a.removeFromTop(24));
    a.removeFromTop(6);
    placeCombo(byId["smp_quant"], a.removeFromTop(40));
    a.removeFromTop(4);
    selInfo.setBounds(a.removeFromBottom(18));
    auto [k1, k2] = halves(a);
    placeKnob(pitchLabel, pitchKnob, k1);
    placeKnob(stretchLabel, stretchKnob, k2);
  }
  // GENERATE PITCH
  {
    auto a = inner(colArea[3]);
    placeCombo(byId["smp_scale"], a.removeFromTop(40));
    a.removeFromTop(4);
    evolveBtn.setBounds(a.removeFromBottom(24));
    a.removeFromBottom(6);
    randomBtn.setBounds(a.removeFromBottom(24));
    a.removeFromBottom(4);
    auto [k1, k2] = halves(a);
    placeKnob(byId["smp_genrng"]->label, *byId["smp_genrng"]->knob, k1);
    placeKnob(byId["smp_genamt"]->label, *byId["smp_genamt"]->knob, k2);
  }
}
