#include "SamplerPage.h"
#include "Theme.h"
#include "common/trigger.h"
#include "sampler/tempo.h"
#include "ModSlider.h"

namespace {
const int kSamplerId = 5;
juce::String quantLabel(float beats) {
  for (int i = 0; i < mmfx::Quantize::kCount; ++i)
    if (std::abs(mmfx::Quantize::beats(i) - beats) < 1e-4) return mmfx::Quantize::name(i);
  return juce::String(beats, 3) + " beats";
}
}  // namespace

// ---- Slice view -------------------------------------------------------------------

SliceView::SliceView(SamplerPage& p) : page(p) {
  zoomSlider.setSliderStyle(juce::Slider::LinearHorizontal);
  zoomSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
  zoomSlider.setRange(1.0, 64.0);
  zoomSlider.setSkewFactorFromMidPoint(6.0);
  zoomSlider.setValue(1.0, juce::dontSendNotification);
  zoomSlider.setDoubleClickReturnValue(true, 1.0);
  zoomSlider.setColour(juce::Slider::trackColourId, theme::accent(kSamplerId).withAlpha(0.55f));
  zoomSlider.setColour(juce::Slider::thumbColourId, theme::accent(kSamplerId));
  zoomSlider.setTooltip("Zoom into the waveform (or hold Ctrl and scroll over it). Scroll without Ctrl to move "
                        "along, or drag the bar at the bottom. Double-click = whole loop.");
  zoomSlider.onValueChange = [this] { setZoom(zoomSlider.getValue(), viewStart + 0.5 / zoom); };
  addAndMakeVisible(zoomSlider);
  startTimerHz(30);
}

void SliceView::resized() {
  peaksDirty = true;
  zoomSlider.setBounds(getWidth() - 112, getHeight() - 18, 104, 16);
}

float SliceView::laneBeats(int level) {
  static const float b[kLaneSteps + 1] = { 0.0f, 2.0f, 1.0f, 0.5f, 0.25f, 0.125f, 0.0625f };
  return b[juce::jlimit(0, kLaneSteps, level)];
}

float SliceView::laneLevel(float beats) {
  if (beats <= 0.0f) return 0.0f;
  return juce::jlimit(0.5f, float(kLaneSteps), std::log2(2.0f / beats) + 1.0f);
}

bool SliceView::recordingShown() const {
  const int rs = page.proc.recordState();
  return (rs == GrimoireProcessor::REC_RECORDING || rs == GrimoireProcessor::REC_STOPPING) && page.proc.recordData(0) != nullptr;
}

// While REC runs, the take is drawn as it comes in (instead of the sample): it grows from
// the left, and squeezes to fit once it is longer than 8 seconds.
void SliceView::paintRecording(juce::Graphics& g) {
  auto& p = page.proc;
  const float* L = p.recordData(0);
  const float* R = p.recordData(1);
  const int n = p.recordFrames();
  const double rate = std::max(1.0, p.recordRate());
  const int hop = std::max(1, int(rate / 400.0));  // one peak per 2.5 ms
  if (L != recFor || n < recUpTo) { recFor = L; recUpTo = 0; recHi.clear(); recLo.clear(); }
  while (recUpTo + hop <= n) {  // only the new part (the audio thread has written up to n)
    float lo = 0.0f, hi = 0.0f;
    for (int i = recUpTo; i < recUpTo + hop; ++i) {
      const float v = 0.5f * (L[i] + R[i]);
      lo = std::min(lo, v); hi = std::max(hi, v);
    }
    recLo.push_back(lo); recHi.push_back(hi);
    recUpTo += hop;
  }
  const auto r = getLocalBounds().toFloat();
  const auto wa = waveArea();
  g.setColour(theme::screen);
  g.fillRoundedRectangle(r, 6.0f);
  const double span = std::max(8.0 * rate, double(n));  // frames across the width
  const float mid = wa.getCentreY(), hh = wa.getHeight() * 0.46f;
  const auto red = juce::Colour(0xffe0443a);
  g.setColour(theme::grid);
  g.drawHorizontalLine(int(mid), wa.getX(), wa.getRight());
  // One line per second.
  g.setColour(theme::phosphor.withAlpha(0.18f));
  for (int s = 1; s < int(span / rate); ++s) g.drawVerticalLine(int(wa.getX() + wa.getWidth() * float(s * rate / span)), wa.getY(), wa.getBottom());
  g.setColour(red.withAlpha(0.85f));
  const int cols = int(recHi.size());
  const float perCol = float(wa.getWidth() * hop / span);
  for (int x = int(wa.getX()); x < int(wa.getRight()); ++x) {
    const int c0 = int((float(x) - wa.getX()) / perCol), c1 = std::max(c0 + 1, int((float(x + 1) - wa.getX()) / perCol));
    if (c0 >= cols) break;
    float lo = 0.0f, hi = 0.0f;
    for (int c = c0; c < std::min(c1, cols); ++c) { lo = std::min(lo, recLo[size_t(c)]); hi = std::max(hi, recHi[size_t(c)]); }
    g.drawVerticalLine(x, mid - hi * hh, mid - lo * hh + 1.0f);
  }
  // The write head.
  const float hx = wa.getX() + float(wa.getWidth() * n / span);
  g.setColour(red);
  g.fillRect(juce::Rectangle<float>(hx - 1.0f, wa.getY(), 2.0f, wa.getHeight()));
  g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
  g.drawText(juce::String(p.recordState() == GrimoireProcessor::REC_STOPPING ? "STOPPING ON THE GRID  " : "RECORDING  ") +
                 juce::String(double(n) / rate, 1) + " s",
             wa.reduced(8.0f, 4.0f), juce::Justification::topLeft);
  g.setColour(theme::brassDark);
  g.drawRoundedRectangle(r.reduced(0.5f), 6.0f, 1.0f);
}

void SliceView::timerCallback() {
  if (recordingShown()) { wasRecording = true; repaint(); return; }
  if (wasRecording) { wasRecording = false; recFor = nullptr; recHi.clear(); recLo.clear(); repaint(); }
  auto& pl = page.proc.getPlayer();
  const int pp = pl.playingPosition.load();
  const float ph = pl.loopPhase.load();
  const double sig = page.proc.currentBeats() * 1000.0 + page.proc.apvts.getRawParameterValue("smp_gridq")->load();
  double rate = 0;
  if (page.proc.getSampleAudio(rate) != peaksFor && zoom > 1.0) {  // a new sample: show all of it
    zoom = 1.0; viewStart = 0.0;
    zoomSlider.setValue(1.0, juce::dontSendNotification);
  }
  // Density: which slots sit out this pass (and the loop edges) change what is drawn.
  const auto& apv = page.proc.apvts;
  float ds = apv.getRawParameterValue("smp_density")->load() * 7.0f + apv.getRawParameterValue("smp_lstart")->load() * 3.0f +
             apv.getRawParameterValue("smp_lend")->load() * 5.0f + apv.getRawParameterValue("smp_norm")->load() * 11.0f;
  const auto& m = page.proc.getSliceMap();
  for (int k = 0; k < m.count; ++k) ds += pl.densityDraw[k].load(std::memory_order_relaxed) * float(k + 1);
  if (pp != playing || std::abs(ph - phase) > 0.0005f || sig != gridSig || ds != densSig) {
    playing = pp; phase = ph; gridSig = sig; densSig = ds; repaint();
  }
}

std::set<int>& SliceView::sel() { return page.sliced() ? page.selection : page.gridSel; }

int SliceView::itemCount() const { return page.sliced() ? page.proc.getSliceMap().count : page.gridCells(); }

juce::Rectangle<float> SliceView::itemBounds(int i) const {
  if (page.sliced()) return slotBounds(i);
  const auto& m = page.proc.getSliceMap();
  const auto [a, b] = page.cellRange(i);
  const auto wa = waveArea();
  const double L = std::max(1, m.length);
  const float x0 = xOfFrac(a / L), x1 = xOfFrac(b / L);
  return { x0, wa.getY(), std::max(1.0f, x1 - x0), wa.getHeight() };
}

int SliceView::itemAt(float x) const {
  if (page.sliced()) return slotAt(x);
  const int n = page.gridCells();
  const double f = fracAtX(x);
  if (f < 0.0 || f >= 1.0 || n <= 0) return -1;
  for (int i = 0; i < n; ++i) { auto b = itemBounds(i); if (x >= b.getX() && x < b.getRight()) return i; }
  return -1;
}

juce::Rectangle<float> SliceView::loopBarArea() const {
  const auto wa = waveArea();
  return { wa.getX(), 5.0f, wa.getWidth(), 12.0f };
}

int SliceView::loopHandleAt(juce::Point<float> p) const {
  auto& apv = page.proc.apvts;
  double rate = 0.0;
  if (page.proc.getSampleAudio(rate) == nullptr) return 0;
  const float xs = xOfFrac(apv.getRawParameterValue("smp_lstart")->load());
  const float xe = xOfFrac(apv.getRawParameterValue("smp_lend")->load());
  const auto bar = loopBarArea();
  const bool inBar = p.y >= bar.getY() - 2.0f && p.y <= bar.getBottom() + 2.0f;
  const bool inWave = waveArea().contains(p);
  if (!inBar && !inWave) return 0;
  // Edges: grab them in the bar, or anywhere along the edge line in the waveform.
  const float grab = inBar ? 7.0f : 4.0f;
  if (std::abs(p.x - xe) <= grab && (inBar || p.y < waveArea().getBottom())) return 2;
  if (std::abs(p.x - xs) <= grab && (inBar || p.y < waveArea().getBottom())) return 1;
  if (inBar && p.x > xs && p.x < xe) return 3;
  return 0;
}

bool SliceView::loopSnapOn() const {
  return bool(page.proc.apvts.state.getProperty("loopSnap", true));
}

double SliceView::snapFrac(double f, bool) const {
  if (!loopSnapOn()) return f;
  const double beats = page.proc.currentBeats();
  const double step = mmfx::Quantize::beats(juce::roundToInt(page.proc.apvts.getRawParameterValue("smp_gridq")->load()));
  if (beats <= 0.0 || step <= 0.0) return f;
  return juce::jlimit(0.0, 1.0, std::round(f * beats / step) * step / beats);
}

void SliceView::setLoop(double s, double e) {
  auto& apv = page.proc.apvts;
  s = juce::jlimit(0.0, 1.0, s);
  e = juce::jlimit(0.0, 1.0, e);
  if (e - s < 0.0005) e = std::min(1.0, s + 0.0005);
  if (auto* p = apv.getParameter("smp_lstart")) p->setValueNotifyingHost(p->convertTo0to1(float(s)));
  if (auto* p = apv.getParameter("smp_lend")) p->setValueNotifyingHost(p->convertTo0to1(float(e)));
  repaint();
}

void SliceView::buildPeaks() {
  double rate = 0;
  auto* audio = page.proc.getSampleAudio(rate);
  peaksFor = audio;
  peaksDirty = false;
  peakLo.clear(); peakHi.clear();
  audL = audR = nullptr; audLen = 0;
  if (!audio) return;
  const int cols = 4096, n = audio->getNumSamples();
  peakLo.assign(cols, 0.0f); peakHi.assign(cols, 0.0f);
  const float* l = audio->getReadPointer(0);
  const float* r = audio->getReadPointer(audio->getNumChannels() > 1 ? 1 : 0);
  audL = l; audR = r; audLen = n;
  for (int c = 0; c < cols; ++c) {
    const int a = int(juce::int64(c) * n / cols), b = std::max(a + 1, int(juce::int64(c + 1) * n / cols));
    float lo = 0, hi = 0;
    for (int i = a; i < std::min(b, n); ++i) { const float v = 0.5f * (l[i] + r[i]); lo = std::min(lo, v); hi = std::max(hi, v); }
    peakLo[size_t(c)] = lo; peakHi[size_t(c)] = hi;
  }
}

// Min / max of the frames [a, b): from the overview when zoomed out, from the audio when zoomed in.
void SliceView::peakRange(int a, int b, float& lo, float& hi) const {
  lo = hi = 0.0f;
  if (audLen <= 0 || peakLo.empty()) return;
  a = juce::jlimit(0, audLen - 1, a);
  b = juce::jlimit(a + 1, audLen, b);
  const int cols = int(peakLo.size());
  if (juce::int64(b - a) * cols >= juce::int64(audLen) * 2) {
    const int c0 = int(juce::int64(a) * cols / audLen);
    const int c1 = std::max(c0 + 1, int(juce::int64(b) * cols / audLen));
    for (int c = c0; c < std::min(c1, cols); ++c) { lo = std::min(lo, peakLo[size_t(c)]); hi = std::max(hi, peakHi[size_t(c)]); }
  } else {
    for (int i = a; i < b; ++i) { const float v = 0.5f * (audL[i] + audR[i]); lo = std::min(lo, v); hi = std::max(hi, v); }
  }
}

juce::Rectangle<float> SliceView::waveArea() const {
  return getLocalBounds().toFloat().withTrimmedLeft(6.0f).withTrimmedRight(6.0f).withTrimmedTop(20.0f).withTrimmedBottom(22.0f);
}

juce::Rectangle<float> SliceView::laneArea() const {
  auto a = waveArea();
  return a.removeFromBottom(46.0f);
}

float SliceView::xOfFrac(double f) const {
  const auto a = waveArea();
  return a.getX() + float(double(a.getWidth()) * (f - viewStart) * zoom);
}

double SliceView::fracAtX(float x) const {
  const auto a = waveArea();
  return viewStart + double(x - a.getX()) / (double(a.getWidth()) * zoom);
}

void SliceView::setZoom(double z, double anchorFrac) {
  z = juce::jlimit(1.0, 64.0, z);
  const double at = (anchorFrac - viewStart) * zoom;  // where the anchor sits in the view (0..1)
  zoom = z;
  viewStart = juce::jlimit(0.0, 1.0 - 1.0 / zoom, anchorFrac - at / zoom);
  if (std::abs(zoomSlider.getValue() - zoom) > 1e-6) zoomSlider.setValue(zoom, juce::dontSendNotification);
  repaint();
}

juce::Rectangle<float> SliceView::slotBounds(int k) const {
  const auto& m = page.proc.getSliceMap();
  auto a = waveArea();
  if (m.count <= 0 || m.length <= 0) return { xOfFrac(0.0), a.getY(), float(a.getWidth() * zoom), a.getHeight() };
  const float x0 = xOfFrac(double(m.start[k]) / double(m.length));
  const float x1 = xOfFrac(double(m.start[k + 1]) / double(m.length));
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
  if (recordingShown()) { paintRecording(g); return; }
  double rate = 0;
  auto* audio = page.proc.getSampleAudio(rate);
  if (peaksDirty || audio != peaksFor) buildPeaks();
  auto r = getLocalBounds().toFloat();
  const auto wa = waveArea();
  const bool lanes = page.retrigLanes();
  const auto la = laneArea();
  g.setColour(theme::screen);
  g.fillRoundedRectangle(r, 6.0f);
  {
    juce::Graphics::ScopedSaveState clip(g);
    g.reduceClipRegion(wa.toNearestInt());
    // Grid: one line per Grid step across the loop (bars brightest, then beats).
    {
      const double beats = page.proc.currentBeats();
      const double step = mmfx::Quantize::beats(juce::roundToInt(page.proc.apvts.getRawParameterValue("smp_gridq")->load()));
      const int lines = int(std::floor(beats / step + 1e-6));
      const bool fine = wa.getWidth() * zoom / std::max(1, lines) >= 3.0;  // too dense: bars and beats only
      for (int i = 1; i < lines; ++i) {
        const double b = i * step;
        const float x = xOfFrac(b / beats);
        if (x < wa.getX() || x > wa.getRight()) continue;
        const bool bar = std::fmod(b + 1e-6, 4.0) < 2e-6;
        const bool beat = std::fmod(b + 1e-6, 1.0) < 2e-6;
        if (!fine && !beat) continue;
        // Grid = thin dim green (one colour, stronger on beats and bars); slice edges are bright ivory.
        g.setColour(theme::phosphor.withAlpha(bar ? 0.6f : beat ? 0.42f : 0.28f));
        g.drawVerticalLine(int(x), wa.getY(), wa.getBottom());
      }
      g.setColour(theme::grid);
      g.drawHorizontalLine(int(wa.getCentreY()), wa.getX(), wa.getRight());
    }

    const auto& m = page.proc.getSliceMap();
    const auto acc = theme::accent(kSamplerId);
    if (!audio || peakLo.empty()) {
      g.setColour(theme::dim);
      g.setFont(juce::FontOptions(15.0f));
      g.drawText("Load a sample, or drop an audio file anywhere on the window", r, juce::Justification::centred);
    } else {
      const int count = std::max(1, m.count);
      const bool isSliced = m.count > 1;
      // With the lanes open the waveform sits above them.
      const float waveBottom = lanes ? la.getY() - 2.0f : wa.getBottom();
      const float mid = (wa.getY() + waveBottom) * 0.5f, hh = (waveBottom - wa.getY()) * 0.46f;
      const float density = page.proc.apvts.getRawParameterValue("smp_density")->load();
      const bool normOn = page.proc.apvts.getRawParameterValue("smp_norm")->load() > 0.5f;
      auto& pl = page.proc.getPlayer();
      // Grid cells picked before slicing.
      if (!isSliced)
        for (int c : page.gridSel) { g.setColour(theme::brass.withAlpha(0.16f)); g.fillRect(itemBounds(c)); }
      for (int k = 0; k < count; ++k) {
        auto b = slotBounds(k);
        if (b.getRight() < wa.getX() || b.getX() > wa.getRight()) continue;  // off-screen when zoomed
        const int s0 = m.count > 0 ? m.src[k] : 0, s1 = s0 + (m.count > 0 ? m.len(k) : m.length);
        const bool rev = m.count > 0 && m.reverse[k];
        const bool sel = isSliced && page.selection.count(k) > 0;
        const bool play = k == playing;
        // Density: this pass's draw says whether the slot sits out.
        const bool out = density < 0.999f && pl.densityDraw[k].load(std::memory_order_relaxed) >= density;
        if (sel) { g.setColour(theme::brass.withAlpha(0.13f)); g.fillRect(b); }
        if (k == dropTarget && dragging) { g.setColour(acc.withAlpha(0.18f)); g.fillRect(b); }
        const bool muted = m.count > 0 && m.mute[k];
        juce::Colour wc = play ? acc : (sel ? theme::brass : acc.withSaturation(0.35f).withBrightness(0.55f));
        g.setColour(wc.withAlpha(muted ? 0.18f : out ? 0.22f : play ? 1.0f : 0.85f));
        // Normalize: each slice is drawn at the level it plays at (brought up to full height).
        const float gk = normOn && m.count > 0 ? juce::jlimit(1.0f, 16.0f, m.norm[k]) : 1.0f;
        const int xa = int(std::max(b.getX(), wa.getX())), xb = int(std::min(b.getRight(), wa.getRight()));
        for (int x = xa; x < xb; ++x) {
          float f0 = (float(x) - b.getX()) / b.getWidth(), f1 = (float(x + 1) - b.getX()) / b.getWidth();
          if (rev) { f0 = 1.0f - f0; f1 = 1.0f - f1; std::swap(f0, f1); }
          float lo, hi;
          peakRange(int(s0 + f0 * (s1 - s0)), int(s0 + f1 * (s1 - s0)) + 1, lo, hi);
          hi = std::min(1.0f, hi * gk); lo = std::max(-1.0f, lo * gk);
          g.drawVerticalLine(x, mid - hi * hh, mid - lo * hh + 1.0f);
        }
        if (normOn && gk > 1.05f && b.getWidth() > 26.0f && !muted) {  // how much it was brought up
          g.setColour(acc.withAlpha(0.75f));
          g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
          g.drawText("+" + juce::String(juce::Decibels::gainToDecibels(gk), 1), b.withHeight(12.0f).translated(0.0f, 2.0f),
                     juce::Justification::centred);
        }
        if (out && !muted) {  // left out by Density this pass: shaded
          g.setColour(theme::screen.withAlpha(0.5f));
          g.fillRect(b.withBottom(waveBottom));
        }
        if (muted) {  // removed: a faint cross
          g.setColour(theme::warn.withAlpha(0.45f));
          g.drawLine(b.getX() + 3.0f, b.getY() + 4.0f, b.getRight() - 3.0f, waveBottom - 4.0f, 1.0f);
          g.drawLine(b.getX() + 3.0f, waveBottom - 4.0f, b.getRight() - 3.0f, b.getY() + 4.0f, 1.0f);
        }
        if (isSliced && k > 0) {  // slice edge: bright, never mistaken for a grid line
          g.setColour(theme::sliceLine);
          g.fillRect(juce::Rectangle<float>(b.getX() - 0.75f, wa.getY(), 1.5f, wa.getHeight()));
          juce::Path tick;  // a little flag at the top
          tick.addTriangle(b.getX(), wa.getY(), b.getX() + 6.0f, wa.getY(), b.getX(), wa.getY() + 6.0f);
          g.fillPath(tick);
        }
        if (m.count > 0 && b.getWidth() > 6.0f) {
          if (rev) {  // a small "reversed" bar at the top of the slot
            g.setColour(theme::warn.withAlpha(0.7f));
            g.fillRect(b.getX() + 2.0f, wa.getY() + 1.0f, b.getWidth() - 4.0f, 2.0f);
          }
          if (!lanes && m.retrig[k] > 0.0f) {  // retriggered: a thin line at the bottom
            g.setColour(acc.withAlpha(0.7f));
            g.fillRect(b.getX() + 2.0f, wa.getBottom() - 3.0f, b.getWidth() - 4.0f, 2.0f);
          }
        }
      }
      // Retrigger lanes: one bar per slice, higher = faster repeats.
      if (lanes && m.count > 0) {
        g.setColour(theme::screen.withAlpha(0.82f));
        g.fillRect(la);
        g.setColour(theme::grid.brighter(0.3f));
        for (int s = 1; s <= kLaneSteps; ++s)
          g.drawHorizontalLine(int(la.getBottom() - 2.0f - (la.getHeight() - 4.0f) * float(s) / kLaneSteps), la.getX(), la.getRight());
        g.setColour(acc.withAlpha(0.35f));
        g.drawHorizontalLine(int(la.getY()), la.getX(), la.getRight());
        for (int k = 0; k < m.count; ++k) {
          auto b = slotBounds(k);
          if (b.getRight() < wa.getX() || b.getX() > wa.getRight()) continue;
          const int slice = k;
          const float lv = laneLevel(m.retrig[slice]);
          const bool sel = page.selection.count(k) > 0;
          const float h = (la.getHeight() - 4.0f) * lv / kLaneSteps;
          auto bar = juce::Rectangle<float>(b.getX() + 1.5f, la.getBottom() - 2.0f - h, std::max(1.0f, b.getWidth() - 3.0f), h);
          g.setColour((sel ? theme::brass : acc).withAlpha(k == laneHover ? 0.95f : 0.7f));
          g.fillRect(bar);
          g.setColour((sel ? theme::brass : acc).brighter(0.4f));
          if (h > 0.0f) g.fillRect(bar.withHeight(1.5f));
          if (k == laneHover) {  // the value, only under the mouse
            g.setColour(theme::text);
            g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
            const juce::String t = m.retrig[slice] > 0.0f ? quantLabel(m.retrig[slice]) : juce::String("off");
            g.drawText(t, juce::Rectangle<float>(b.getCentreX() - 40.0f, la.getY() + 1.0f, 80.0f, 12.0f), juce::Justification::centred);
          }
        }
      }
      // The loop: outside it is shaded, its edges are brass lines.
      {
        auto& apv = page.proc.apvts;
        const float xs = xOfFrac(apv.getRawParameterValue("smp_lstart")->load());
        const float xe = xOfFrac(apv.getRawParameterValue("smp_lend")->load());
        if (xs > wa.getX() + 1.0f || xe < wa.getRight() - 1.0f) {  // the playing part looks selected
          g.setColour(theme::brass.withAlpha(0.07f));
          g.fillRect(juce::Rectangle<float>(xs, wa.getY(), xe - xs, wa.getHeight()));
        }
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        if (xs > wa.getX()) g.fillRect(juce::Rectangle<float>(wa.getX(), wa.getY(), xs - wa.getX(), wa.getHeight()));
        if (xe < wa.getRight()) g.fillRect(juce::Rectangle<float>(xe, wa.getY(), wa.getRight() - xe, wa.getHeight()));
        g.setColour(theme::brass.withAlpha(0.9f));
        if (xs > wa.getX() + 1.0f) g.drawVerticalLine(int(xs), wa.getY(), wa.getBottom());
        if (xe < wa.getRight() - 1.0f) g.drawVerticalLine(int(xe), wa.getY(), wa.getBottom());
      }
      // Selection box.
      if (boxing) {
        auto box = juce::Rectangle<float>(std::min(boxX0, boxX1), wa.getY(), std::abs(boxX1 - boxX0), wa.getHeight());
        g.setColour(theme::brass.withAlpha(0.12f));
        g.fillRect(box);
        g.setColour(theme::brass.withAlpha(0.7f));
        g.drawRect(box, 1.0f);
      }
      // Playhead.
      if (playing >= 0) {
        juce::Path ph;
        const float x = xOfFrac(phase);
        ph.startNewSubPath(x, wa.getY()); ph.lineTo(x, wa.getBottom());
        theme::glowStroke(g, ph, acc, 1.2f);
      }
    }
  }
  // Loop bar above the waveform: drag its edges to set the loop, drag the bar to move it.
  if (audio != nullptr) {
    auto& apv = page.proc.apvts;
    const auto bar = loopBarArea();
    g.setColour(theme::grid.withAlpha(0.8f));
    g.fillRoundedRectangle(bar, 3.0f);
    const float xs = juce::jlimit(bar.getX(), bar.getRight(), xOfFrac(apv.getRawParameterValue("smp_lstart")->load()));
    const float xe = juce::jlimit(bar.getX(), bar.getRight(), xOfFrac(apv.getRawParameterValue("smp_lend")->load()));
    auto lp = juce::Rectangle<float>(xs, bar.getY(), std::max(2.0f, xe - xs), bar.getHeight());
    g.setColour(theme::brass.withAlpha(loopDrag == 3 ? 0.75f : 0.55f));
    g.fillRoundedRectangle(lp, 3.0f);
    g.setColour(theme::brass.brighter(0.3f));
    g.fillRect(juce::Rectangle<float>(xs, bar.getY(), 3.0f, bar.getHeight()));
    g.fillRect(juce::Rectangle<float>(xe - 3.0f, bar.getY(), 3.0f, bar.getHeight()));
    if (lp.getWidth() > 40.0f) {
      g.setColour(theme::screen);
      g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
      g.drawText("LOOP", lp, juce::Justification::centred);
    }
  }
  // Bottom strip: where the view sits in the loop, and the zoom slider.
  {
    auto strip = juce::Rectangle<float>(wa.getX(), r.getBottom() - 13.0f, float(zoomSlider.getX()) - 44.0f - wa.getX(), 5.0f);
    g.setColour(theme::grid);
    g.fillRoundedRectangle(strip, 2.0f);
    if (zoom > 1.0001) {
      g.setColour(theme::accent(kSamplerId).withAlpha(0.6f));
      g.fillRoundedRectangle(strip.withX(strip.getX() + strip.getWidth() * float(viewStart)).withWidth(std::max(4.0f, strip.getWidth() / float(zoom))), 2.0f);
    }
    g.setColour(theme::dim);
    g.setFont(juce::FontOptions(10.5f));
    g.drawText("zoom", juce::Rectangle<float>(float(zoomSlider.getX()) - 40.0f, r.getBottom() - 19.0f, 36.0f, 16.0f),
               juce::Justification::centredRight);
  }
  g.setColour(theme::line);
  g.drawRoundedRectangle(r.reduced(0.5f), 6.0f, 1.0f);
  if (dragging && dragFrom >= 0) {
    g.setColour(theme::text);
    g.setFont(juce::FontOptions(12.0f));
    g.drawText("drop it on another slice to move it there (it keeps its length)  -  drag outside the window to export it",
               wa.withHeight(18.0f), juce::Justification::centred);
  }
}

void SliceView::mouseMove(const juce::MouseEvent& e) {
  const bool inLane = page.retrigLanes() && page.sliced() && laneArea().contains(e.position);
  int lh0 = loopHandleAt(e.position);
  if ((e.mods.isCtrlDown() || e.mods.isCommandDown()) && e.position.y >= loopBarArea().getY() - 3.0f &&
      e.position.y <= loopBarArea().getBottom() + 3.0f)
    lh0 = 3;
  setMouseCursor(lh0 == 1 || lh0 == 2 ? juce::MouseCursor::LeftRightResizeCursor
                 : lh0 == 3          ? juce::MouseCursor::DraggingHandCursor
                                     : juce::MouseCursor::NormalCursor);
  if (lh0 != 0) {
    setTooltip("Loop: drag its left or right edge to set where it starts and ends; drag the bar to move the loop "
               "(it keeps playing, so you can play it like a grain position). Ctrl + drag anywhere on the bar always moves it.");
    hoverSlot = -2;
    return;
  }
  const int k = slotAt(float(e.x));
  const int lh = inLane ? k : -1;
  if (lh != laneHover) { laneHover = lh; repaint(); }
  if (k != hoverSlot || inLane) {
    hoverSlot = k;
    setTooltip(inLane ? "Retrigger lane: drag a bar up to repeat that slice faster (1/2, 1/4 ... 1/64), all the way "
                        "down = off. Drag across several slices to draw them in one go."
               : !page.sliced() ? "Not sliced yet: click a grid space to select it (Ctrl adds, Shift selects up to it, drag or "
                                  "Ctrl + drag draws a box). The tools then cut and edit just those spaces. Grid sets their size."
               : k >= 0 ? "Click to select (Ctrl adds, Shift selects up to it, Ctrl + drag draws a box). Drag onto another "
                          "slice to move it there (it keeps its length). Right-click deletes the slice (merges it into the "
                          "one before). Drag out of the window to drop it into your DAW. Ctrl + scroll = zoom."
                        : juce::String());
  }
}

void SliceView::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
  if (e.mods.isCtrlDown() || e.mods.isCommandDown()) {
    const float d = std::abs(w.deltaY) > std::abs(w.deltaX) ? w.deltaY : w.deltaX;
    setZoom(zoom * std::pow(2.0, double(d) * 3.0), juce::jlimit(0.0, 1.0, fracAtX(float(e.x))));
    return;
  }
  if (zoom > 1.0001) {
    const float d = std::abs(w.deltaX) > std::abs(w.deltaY) ? w.deltaX : w.deltaY;
    viewStart = juce::jlimit(0.0, 1.0 - 1.0 / zoom, viewStart - double(d) * 0.6 / zoom);
    repaint();
    return;
  }
  juce::Component::mouseWheelMove(e, w);
}

void SliceView::laneSet(float x0, float x1, float y) {
  auto la = laneArea();
  const float v = juce::jlimit(0.0f, 1.0f, (la.getBottom() - 2.0f - y) / (la.getHeight() - 4.0f));
  const int level = juce::roundToInt(v * kLaneSteps);
  const float q = laneBeats(level);
  auto m = std::make_unique<mmfx::SliceMap>(page.proc.getSliceMap());
  const float lo = std::min(x0, x1), hi = std::max(x0, x1);
  bool changed = false;
  for (int k = 0; k < m->count; ++k) {
    auto b = slotBounds(k);
    if (b.getRight() <= lo || b.getX() > hi) continue;
    float& r = m->retrig[k];
    if (std::abs(r - q) > 1e-6f) { r = q; changed = true; }
  }
  if (changed) { page.proc.previewSliceMap(*m); repaint(); }
}

void SliceView::mouseDown(const juce::MouseEvent& e) {
  dragging = false; exported = false; dropTarget = -1; laneDrawing = false; boxing = false; scrubbing = false; loopDrag = 0;
  ctrlDown = e.mods.isCtrlDown() || e.mods.isCommandDown();
  const auto& map = page.proc.getSliceMap();
  // Loop bar / loop edges. Ctrl + click anywhere on the bar always moves the loop.
  int h = loopHandleAt(e.position);
  {
    const auto bar = loopBarArea();
    double rate = 0.0;
    if (ctrlDown && page.proc.getSampleAudio(rate) != nullptr && e.position.y >= bar.getY() - 3.0f &&
        e.position.y <= bar.getBottom() + 3.0f)
      h = 3;
  }
  if (h != 0 && !e.mods.isPopupMenu()) {
    auto& apv = page.proc.apvts;
    loopDrag = h;
    loopS0 = apv.getRawParameterValue("smp_lstart")->load();
    loopE0 = apv.getRawParameterValue("smp_lend")->load();
    loopGrab = fracAtX(e.position.x);
    for (const char* id : { "smp_lstart", "smp_lend" }) if (auto* p = apv.getParameter(id)) p->beginChangeGesture();
    dragFrom = -3;
    repaint();
    return;
  }
  // Right-click on the loop bar: Snap on/off, Crop.
  if (e.mods.isPopupMenu()) {
    const auto bar = loopBarArea();
    double rate = 0.0;
    if (page.proc.getSampleAudio(rate) != nullptr && e.position.y >= bar.getY() - 3.0f && e.position.y <= bar.getBottom() + 3.0f) {
      dragFrom = -1;
      juce::PopupMenu menu;
      menu.addItem(1, "Snap to grid", true, loopSnapOn());
      menu.addItem(2, "Crop to loop (delete the rest)");
      juce::Component::SafePointer<SliceView> self(this);
      menu.showMenuAsync(juce::PopupMenu::Options(), [self](int r) {
        if (self == nullptr) return;
        if (r == 1) self->page.proc.apvts.state.setProperty("loopSnap", !self->loopSnapOn(), nullptr);
        else if (r == 2) self->page.proc.cropToLoop();
        self->repaint();
      });
      return;
    }
  }
  // Right-click: delete the slice (its edge goes, the slice before grows over it).
  if (e.mods.isPopupMenu()) {
    dragFrom = -1;
    if (!page.sliced()) { page.gridSel.clear(); page.selectionChanged(); return; }
    const int k = slotAt(float(e.x));
    if (k < 0) return;
    std::vector<int> edges;
    if (page.selection.count(k)) for (int s : page.selection) edges.push_back(s == 0 ? 1 : s);
    else edges.push_back(k == 0 ? 1 : k);
    std::sort(edges.begin(), edges.end());
    edges.erase(std::unique(edges.begin(), edges.end()), edges.end());
    page.proc.editSlices(edges.size() > 1 ? "Delete slices" : "Delete slice", [edges](mmfx::SliceMap& m) {
      for (auto it = edges.rbegin(); it != edges.rend(); ++it) m.removeEdge(*it);
    });
    page.selection.clear();
    page.selectionChanged();
    return;
  }
  if (page.retrigLanes() && map.count > 1 && laneArea().contains(e.position)) {
    laneDrawing = true;
    laneBefore = std::make_unique<mmfx::SliceMap>(map);
    laneLastX = e.position.x;
    laneSet(laneLastX, laneLastX, e.position.y);
    return;
  }
  if (e.position.y > waveArea().getBottom()) {  // the position bar: jump there
    if (zoom > 1.0001) {
      const double f = double(e.position.x - waveArea().getX()) / double(float(zoomSlider.getX()) - 44.0f - waveArea().getX());
      viewStart = juce::jlimit(0.0, 1.0 - 1.0 / zoom, f - 0.5 / zoom);
      repaint();
    }
    dragFrom = -2;
    return;
  }
  const int k = itemAt(float(e.x));
  auto& s = sel();
  boxX0 = boxX1 = e.position.x;
  boxBase = ctrlDown ? s : std::set<int>();
  // Before slicing there is nothing to move: Ctrl + drag draws a selection box, a plain drag moves the playhead.
  dragFrom = page.sliced() && !ctrlDown ? k : (ctrlDown ? -4 : -5);
  if (k < 0) { s.clear(); page.selectionChanged(); repaint(); return; }
  if (e.mods.isShiftDown() && anchorItem >= 0) {  // everything from the last click up to here
    if (!ctrlDown) s.clear();
    for (int i = std::min(anchorItem, k); i <= std::max(anchorItem, k); ++i) s.insert(i);
  } else if (ctrlDown) {
    if (s.count(k)) s.erase(k); else s.insert(k);
    anchorItem = k;
  } else {
    if (!s.count(k) || s.size() > 1) s = { k };
    anchorItem = k;
  }
  page.selectionChanged();
  repaint();
}

void SliceView::mouseDrag(const juce::MouseEvent& e) {
  if (laneDrawing) {
    laneSet(laneLastX, e.position.x, e.position.y);
    laneLastX = e.position.x;
    laneHover = slotAt(e.position.x);
    return;
  }
  if (dragFrom == -2) {  // dragging the position bar
    if (zoom > 1.0001) {
      const double f = double(e.position.x - waveArea().getX()) / double(float(zoomSlider.getX()) - 44.0f - waveArea().getX());
      viewStart = juce::jlimit(0.0, 1.0 - 1.0 / zoom, f - 0.5 / zoom);
      repaint();
    }
    return;
  }
  if (dragFrom == -3) {  // the loop: edges or the whole bar (live, while it plays)
    const double f = juce::jlimit(0.0, 1.0, fracAtX(e.position.x));
    const bool snap = !e.mods.isAltDown();  // Alt = free for this drag
    auto sn = [&](double v) { return snap ? snapFrac(v) : v; };
    if (loopDrag == 1) setLoop(std::min(sn(f), loopE0 - 0.0005), loopE0);
    else if (loopDrag == 2) setLoop(loopS0, std::max(sn(f), loopS0 + 0.0005));
    else {
      const double w = loopE0 - loopS0;
      const double s = juce::jlimit(0.0, 1.0 - w, sn(loopS0 + (f - loopGrab)));
      setLoop(s, s + w);
    }
    return;
  }
  if (dragFrom == -5) {  // plain drag before slicing: scrub the playhead
    if (e.getDistanceFromDragStart() < 4 && !scrubbing) return;
    scrubbing = true;
    page.proc.seekPlayhead(float(juce::jlimit(0.0, 1.0, fracAtX(e.position.x))));
    repaint();
    return;
  }
  if (dragFrom == -4) {  // selection box
    if (e.getDistanceFromDragStart() < 4 && !boxing) return;
    boxing = true;
    boxX1 = e.position.x;
    auto& s = sel();
    s = boxBase;
    const float lo = std::min(boxX0, boxX1), hi = std::max(boxX0, boxX1);
    for (int i = 0; i < itemCount(); ++i) {
      auto b = itemBounds(i);
      if (b.getRight() > lo && b.getX() < hi) s.insert(i);
    }
    page.selectionChanged();
    repaint();
    return;
  }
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
  if (laneDrawing) {
    laneDrawing = false;
    if (laneBefore) {
      const auto& now = page.proc.getSliceMap();
      bool changed = false;
      for (int s = 0; s < now.count; ++s) changed = changed || std::abs(now.retrig[s] - laneBefore->retrig[s]) > 1e-6f;
      if (changed) page.proc.commitSliceEdit(*laneBefore, now, "Draw retrigger");
      laneBefore.reset();
    }
    repaint();
    return;
  }
  if (dragFrom == -3) {
    for (const char* id : { "smp_lstart", "smp_lend" })
      if (auto* p = page.proc.apvts.getParameter(id)) p->endChangeGesture();
    loopDrag = 0;
    dragFrom = -1;
    repaint();
    return;
  }
  if (scrubbing) { scrubbing = false; dragFrom = -1; repaint(); return; }
  if (boxing) { boxing = false; dragFrom = -1; repaint(); return; }
  if (dragging && dropTarget >= 0 && dropTarget != dragFrom) {
    const int a = dragFrom, b = dropTarget;
    const int target = page.proc.getSliceMap().start[b];
    bool moved = false;
    page.proc.editSlices("Move slice", [a, b, &moved](mmfx::SliceMap& m) { moved = m.moveSlot(a, b); });
    if (moved) page.selection = { page.proc.getSliceMap().slotAtFrame(target) };
    page.selectionChanged();
  }
  dragging = false; dropTarget = -1; dragFrom = -1;
  repaint();
}

void SliceView::mouseDoubleClick(const juce::MouseEvent& e) {
  double rate = 0.0;
  if (e.mods.isPopupMenu() || page.proc.getSampleAudio(rate) == nullptr) return;
  if (!waveArea().contains(e.position)) return;
  page.proc.seekPlayhead(float(juce::jlimit(0.0, 1.0, fracAtX(e.position.x))));
  repaint();
}

void PlayButton::paintButton(juce::Graphics& g, bool over, bool down) {
  auto r = getLocalBounds().toFloat().reduced(1.0f);
  const auto acc = theme::accent(5);
  const bool on = getToggleState();
  const bool en = isEnabled();
  const float a = en ? 1.0f : 0.35f;
  // Body: brightly lit while playing (v1.3: it used to look darker), a soft glow otherwise so it is easy to find.
  if (on) {  // v1.4: a lit body with a glow; the triangle and PLAY in a very bright green
    g.setColour(acc.withAlpha(0.3f * a));
    g.drawRoundedRectangle(r.expanded(1.0f), 7.0f, 4.0f);  // outer glow
    g.setColour(acc.withAlpha((over ? 0.5f : 0.42f) * a));
  } else {
    g.setColour(acc.withAlpha((down ? 0.3f : over ? 0.22f : 0.15f) * a));
  }
  g.fillRoundedRectangle(r, 5.0f);
  if (en && !on) {
    g.setColour(acc.withAlpha(0.22f));
    g.drawRoundedRectangle(r.expanded(1.5f), 6.5f, 2.0f);
  }
  g.setColour(acc.withAlpha((on || over ? 1.0f : 0.8f) * a));
  g.drawRoundedRectangle(r, 5.0f, 1.3f);
  // Triangle + PLAY.
  const float h = r.getHeight() * 0.42f;
  const float x0 = r.getX() + r.getWidth() * 0.5f - 34.0f, cy = r.getCentreY();
  juce::Path tri;
  tri.addTriangle(x0, cy - h * 0.5f, x0, cy + h * 0.5f, x0 + h * 0.85f, cy);
  g.setColour((on ? acc.interpolatedWith(juce::Colours::white, 0.62f) : acc.brighter(0.35f)).withAlpha(a));
  g.fillPath(tri);
  g.setFont(juce::FontOptions(17.0f, juce::Font::bold));
  g.drawText("PLAY", juce::Rectangle<float>(x0 + h + 6.0f, r.getY(), 90.0f, r.getHeight()),
             juce::Justification::centredLeft);
}

void RecButton::paintButton(juce::Graphics& g, bool over, bool down) {
  auto r = getLocalBounds().toFloat().reduced(0.5f);
  const juce::Colour red(0xffe8392f);
  const bool rec = state == 2 || state == 3;
  const bool armed = state == 1;
  g.setColour(rec ? red.withAlpha(0.22f) : down ? theme::panel2.brighter(0.15f) : over ? theme::panel2.brighter(0.08f) : theme::panel2);
  g.fillRoundedRectangle(r, 4.0f);
  g.setColour(rec || armed ? red : over ? theme::brass : theme::brassDark);
  g.drawRoundedRectangle(r, 4.0f, 1.0f);
  // The red light: dark when idle, blinking when waiting, lit (with a glow) when recording.
  const float d = r.getHeight() * 0.46f;
  auto dot = juce::Rectangle<float>(d, d).withCentre({ r.getX() + 8.0f + d * 0.5f, r.getCentreY() });
  const bool lit = rec || (armed && blink);
  if (lit) { g.setColour(red.withAlpha(0.3f)); g.fillEllipse(dot.expanded(3.0f)); }
  g.setColour(lit ? red : red.withAlpha(0.35f));
  g.fillEllipse(dot);
  g.setColour(theme::text);
  g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
  juce::String t = "REC";
  if (armed) t = "WAIT";
  if (state == 2) t = juce::String(seconds, 1) + " s";
  if (state == 3) t = "STOP...";
  g.drawText(t, r.withTrimmedLeft(d + 14.0f).withTrimmedRight(4.0f), juce::Justification::centredLeft);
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
  // v1.7: Output / Sampler only / Wet (item ids 1, 2, 3 = rs_src values 0, 2, 3; "Input" was dropped).
  srcBox.addItem("Records output", 1);
  srcBox.addItem("Records sampler only", 2);
  srcBox.addItem("Records wet (modules only)", 3);
  srcBox.setTooltip(params::tooltip("rs_src"));
  srcBox.onChange = [this] {
    static const int values[] = { 0, 0, 2, 3 };
    const int id = srcBox.getSelectedId();
    if (auto* prm = page.proc.apvts.getParameter("rs_src"))
      if (id >= 1 && id <= 3) {
        prm->beginChangeGesture();
        prm->setValueNotifyingHost(prm->convertTo0to1(float(values[id])));
        prm->endChangeGesture();
      }
  };
  syncSourceBox();
  aLen = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(apv, "rs_len", lenBox);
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

ResampleStrip::~ResampleStrip() { page.proc.stopScrub(); }

void ResampleStrip::syncSourceBox() {
  const int v = juce::roundToInt(page.proc.apvts.getRawParameterValue("rs_src")->load());
  const int id = v == 2 ? 2 : v == 3 ? 3 : 1;
  if (srcBox.getSelectedId() != id) srcBox.setSelectedId(id, juce::dontSendNotification);
}

void ResampleStrip::toggleRecord() {
  auto& proc = page.proc;
  if (proc.isResampleStopping()) return;  // already waiting for the bar line
  if (proc.isResampling()) {
    proc.setResampling(false);  // stops on the next bar line (timerCallback picks up the take)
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
  const int cols = std::max(300, wave.getWidth());
  capPeaks.assign(size_t(cols), 0.0f);
  const float* l = cap->getReadPointer(0);
  const float* r = cap->getReadPointer(cap->getNumChannels() > 1 ? 1 : 0);
  const double v0 = viewA * capLen, vl = (viewB - viewA) * capLen;
  for (int c = 0; c < cols; ++c) {
    const int a = int(v0 + vl * c / cols), b = std::max(a + 1, int(v0 + vl * (c + 1) / cols));
    const int stride = std::max(1, (b - a) / 2000);  // very wide columns: look at a sample of them
    float m = 0;
    for (int i = a; i < std::min(b, capLen); i += stride) m = std::max(m, std::max(std::abs(l[i]), std::abs(r[i])));
    capPeaks[size_t(c)] = m;
  }
}

void ResampleStrip::timerCallback() {
  auto& proc = page.proc;
  syncSourceBox();
  if (proc.pollResampleStop()) {  // the take ended on a bar line: show all of it
    capFor = nullptr;
    viewA = 0.0; viewB = 1.0;
    double r0 = 0;
    if (auto* c = proc.getCapture(r0)) { selA = 0; selB = c->getNumSamples(); }
  }
  const bool stopping = proc.isResampleStopping();
  const bool rec = proc.isResampling();
  // Length changed while recording: start a fresh buffer of the new length.
  if (rec && !stopping) {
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
    if (cap != capFor) { viewA = 0.0; viewB = 1.0; }
    buildCapturePeaks();
    if (cap) { selA = juce::jlimit(0, capLen, selA); selB = juce::jlimit(selA, capLen, selB == 0 ? capLen : selB); }
    else { selA = selB = 0; }
  }
  const bool haveCap = !rec && cap && cap->getNumSamples() > 0 && selB - selA > 16;
  saveBtn.setEnabled(haveCap);
  loadBtn.setEnabled(haveCap);
  if (rec) {
    auto& r = proc.getRecorder();
    liveValid = r.peaks(livePeaks.data());
    const double sr = proc.getSampleRate() > 0 ? proc.getSampleRate() : 44100.0;
    status = stopping ? "REC   " + mmss(r.recorded() / sr) + "   -  stopping on the next bar line..."
             : (r.isPaused() ? "PAUSED   " : "REC   ") + mmss(r.recorded() / sr) + " of " + mmss(r.capacity() / sr) +
                   (r.isPaused() ? "   -  press Resume to keep recording, or Stop to keep it"
                                 : "   -  keeps rolling; press Stop + keep to grab it (it stops on the bar, in time)");
  } else if (cap && cap->getNumSamples() > 0) {
    status = "captured " + mmss(cap->getNumSamples() / rate) + "  highlight " + mmss((selB - selA) / rate) +
             "  -  drag = listen, Ctrl+drag = highlight, Ctrl+scroll = zoom";
  } else {
    status = "Resampler off. Press Resample: it keeps the last " + lenBox.getText() + " of " +
             (srcBox.getSelectedId() == 2 ? "the sampler alone." : srcBox.getSelectedId() == 3 ? "what the modules add (wet only)." : "what Recursive plays.");
  }
  repaint(wave.expanded(2));
}

int ResampleStrip::frameAt(float x) const {
  if (capLen <= 0 || wave.getWidth() <= 0) return 0;
  const double f = juce::jlimit(0.0, 1.0, double(x - float(wave.getX())) / double(wave.getWidth()));
  return juce::jlimit(0, capLen, int((viewA + f * (viewB - viewA)) * capLen));
}

float ResampleStrip::xOf(int frame) const {
  if (capLen <= 0) return float(wave.getX());
  const double f = (double(frame) / capLen - viewA) / std::max(1e-9, viewB - viewA);
  return float(wave.getX() + wave.getWidth() * f);
}

bool ResampleStrip::overHighlight(float x) const { return x >= xOf(selA) && x <= xOf(selB) && selB > selA; }

void ResampleStrip::paint(juce::Graphics& g) {
  const bool rec = page.proc.isResampling();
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
    const float hx0 = juce::jlimit(w.getX(), w.getRight(), xOf(selA)), hx1 = juce::jlimit(w.getX(), w.getRight(), xOf(selB));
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
  auto left = r.removeFromLeft(270);
  auto row1 = left.removeFromTop(26), row2 = left.withTrimmedTop(left.getHeight() - 26);
  recBtn.setBounds(row1.removeFromLeft(kTransportW));
  row1.removeFromLeft(6);
  lenBox.setBounds(row1);
  srcBox.setBounds(row2.withTrimmedLeft(kTransportW + 6));  // Pause / Stop go under Resample
  auto right = r.removeFromRight(118);
  saveBtn.setBounds(right.removeFromTop(26));
  loadBtn.setBounds(right.withTrimmedTop(right.getHeight() - 26));
  wave = r.reduced(10, 0);
}

void ResampleStrip::mouseMove(const juce::MouseEvent& e) {
  const bool inWave = wave.contains(e.getPosition());
  const bool ready = !page.proc.isResampling() && capLen > 0;
  setMouseCursor(inWave && ready ? (e.mods.isCtrlDown() ? juce::MouseCursor::IBeamCursor : juce::MouseCursor::PointingHandCursor)
                                 : juce::MouseCursor::NormalCursor);
  setTooltip(inWave && ready ? "Press and drag to listen (it plays only while you hold). Ctrl + drag = highlight a part. "
                               "Drag the highlight out of the window into your DAW, or onto the slices above to load it. "
                               "Ctrl + scroll = zoom, Shift + scroll = move. Double-click = highlight everything."
                             : juce::String());
}

void ResampleStrip::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& d) {
  if (capLen <= 0 || page.proc.isResampling() || !wave.contains(e.getPosition())) {
    juce::Component::mouseWheelMove(e, d);
    return;
  }
  const bool ctrl = e.mods.isCtrlDown() || e.mods.isCommandDown();
  if (!ctrl && !e.mods.isShiftDown()) { juce::Component::mouseWheelMove(e, d); return; }
  const double span = viewB - viewA;
  if (ctrl) {
    const double at = viewA + span * juce::jlimit(0.0, 1.0, double(e.position.x - wave.getX()) / double(wave.getWidth()));
    const double ns = juce::jlimit(std::min(1.0, 400.0 / capLen), 1.0, span * std::pow(0.7, double(d.deltaY) * 4.0));
    const double rel = (at - viewA) / span;
    viewA = juce::jlimit(0.0, 1.0 - ns, at - rel * ns);
    viewB = viewA + ns;
  } else {
    const float amount = std::abs(d.deltaX) > std::abs(d.deltaY) ? d.deltaX : d.deltaY;
    const double move = -double(amount) * span * 0.5;
    viewA = juce::jlimit(0.0, 1.0 - span, viewA + move);
    viewB = viewA + span;
  }
  buildCapturePeaks();
  repaint();
}

void ResampleStrip::mouseDown(const juce::MouseEvent& e) {
  dragMode = 0;
  exported = false;
  lastScrubX = -100;
  if (page.proc.isResampling() || capLen <= 0 || !wave.contains(e.getPosition())) return;
  if (e.mods.isCtrlDown() || e.mods.isCommandDown()) {
    dragMode = 1;  // Ctrl + drag: highlight
    anchor = frameAt(float(e.x));
    selA = selB = anchor;
    repaint();
    return;
  }
  dragMode = (selB - selA > 16 && overHighlight(float(e.x))) ? 2 : 3;  // plain press: listen from here
  page.proc.startScrub(frameAt(float(e.x)));
  lastScrubX = e.x;
}

void ResampleStrip::mouseDrag(const juce::MouseEvent& e) {
  if (dragMode == 1) {
    const int f = frameAt(float(e.x));
    selA = std::min(anchor, f);
    selB = std::max(anchor, f);
    timerCallback();
    return;
  }
  if (dragMode != 2 && dragMode != 3) return;
  const bool inside = getLocalBounds().expanded(0, 6).contains(e.getPosition());
  if (inside) {
    if (!exported && std::abs(e.x - lastScrubX) >= 3) {
      page.proc.startScrub(frameAt(float(e.x)));  // scrub: listen from the new place
      lastScrubX = e.x;
    }
    return;
  }
  page.proc.stopScrub();  // left the strip: no more listening
  if (dragMode == 2 && !exported && e.getDistanceFromDragStart() > 6) {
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
  page.proc.stopScrub();
  if (dragMode == 1 && selB - selA < 64) { selA = 0; selB = capLen; }  // a Ctrl + click = everything
  if (dragMode == 2 && !exported && !getLocalBounds().expanded(0, 6).contains(e.getPosition())) {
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
  l->knob = std::make_unique<ModSlider>(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow);
  l->knob->setComponentID(id);  // modulation ring + right-click modulation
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
  g.drawText("PRE-LISTEN", r.withY(r.getY() + 62.0f).withHeight(18.0f), juce::Justification::centred);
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
                   &allBtn, &noneBtn, &reverseBtn, &retrigBtn, &clearBtn, &randomBtn, &stopBtn,
                   &rsPauseBtn, &rsStopBtn })
    addAndMakeVisible(*b);
  addAndMakeVisible(playBtn);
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

  // Loop speed (1/8x .. 8x), loop length (a part of the sample) and the Free tempo.
  for (auto* s : { &lenSlider, &loopLenSlider, &bpmSlider }) {
    s->setSliderStyle(juce::Slider::LinearBar);
    s->setColour(juce::Slider::trackColourId, theme::accent(kSamplerId).withAlpha(0.6f));
    s->setColour(juce::Slider::textBoxTextColourId, theme::text);
    s->setTextBoxIsEditable(false);  // clicking it never turns into a highlighted text field
    s->setColour(juce::Slider::textBoxHighlightColourId, juce::Colours::transparentBlack);
    s->setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    s->setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
    addAndMakeVisible(*s);
  }
  aLen = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, "smp_spd", lenSlider);
  lenSlider.setTooltip(params::tooltip("smp_spd"));
  lenSlider.setDoubleClickReturnValue(true, 9.0);
  aBpm = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, "smp_bpm", bpmSlider);
  bpmSlider.setTooltip(params::tooltip("smp_bpm"));
  bpmSlider.setDoubleClickReturnValue(true, 120.0);
  bpmSlider.textFromValueFunction = [](double v) { return juce::String(v, 1) + " BPM"; };
  bpmSlider.updateText();
  // Loop length: how much of the sample loops (from the loop start). Same as dragging the
  // loop's right edge above the waveform.
  loopLenSlider.setRange(0.002, 1.0, 0.0);
  loopLenSlider.setSkewFactorFromMidPoint(0.25);
  loopLenSlider.setDoubleClickReturnValue(true, 1.0);
  loopLenSlider.textFromValueFunction = [this](double v) {
    const double b = v * proc.currentBeats();
    if (b >= 1.0) return juce::String(b, b < 10 ? 2 : 1) + " beats";
    return "1/" + juce::String(juce::roundToInt(1.0 / std::max(1e-6, b))) + " beat";
  };
  loopLenSlider.setTooltip(params::tooltip("smp_lend"));
  loopLenSlider.onDragStart = [this] {
    loopLenDragging = true;
    for (const char* id : { "smp_lstart", "smp_lend" }) if (auto* p = proc.apvts.getParameter(id)) p->beginChangeGesture();
  };
  loopLenSlider.onDragEnd = [this] {
    loopLenDragging = false;
    for (const char* id : { "smp_lstart", "smp_lend" }) if (auto* p = proc.apvts.getParameter(id)) p->endChangeGesture();
  };
  loopLenSlider.onValueChange = [this] {
    auto& apv = proc.apvts;
    const double w = loopLenSlider.getValue();
    double s = apv.getRawParameterValue("smp_lstart")->load();
    if (s + w > 1.0) s = 1.0 - w;  // no room after the start: slide the loop back
    for (auto [id, v] : { std::pair<const char*, double>{ "smp_lstart", s }, { "smp_lend", s + w } })
      if (auto* p = apv.getParameter(id)) p->setValueNotifyingHost(p->convertTo0to1(float(v)));
    view.repaint();
  };
  for (auto* l : { &lenLabel, &loopLenLabel, &bpmLabel }) {
    l->setFont(juce::FontOptions(12.0f));
    l->setColour(juce::Label::textColourId, theme::dim);
    addAndMakeVisible(*l);
  }
  lenLabel.setText("Loop speed", juce::dontSendNotification);
  loopLenLabel.setText("Loop length (or drag the loop's edges)", juce::dontSendNotification);
  bpmLabel.setText("Tempo", juce::dontSendNotification);
  // The sample's own tempo (found in its name, heard in it, or recorded with it). A wrong
  // guess is fixed by typing the right one, or with x2 / /2.
  tempoBox.setJustificationType(juce::Justification::centred);
  tempoBox.setColour(juce::Label::textColourId, theme::phosphor.brighter(0.2f));
  tempoBox.setColour(juce::Label::backgroundColourId, theme::screen);
  tempoBox.setColour(juce::Label::outlineColourId, theme::brassDark);
  tempoBox.setColour(juce::Label::backgroundWhenEditingColourId, theme::screen);
  tempoBox.setColour(juce::Label::textWhenEditingColourId, theme::text);
  tempoBox.setFont(juce::FontOptions(16.0f, juce::Font::bold));
  tempoBox.setEditable(false, true, false);
  tempoBox.setTooltip("The sample's own tempo: read from its file name, heard in the audio, or the DAW's tempo when it was "
                      "recorded. Wrong? Double-click to type the right one, or use x2 / /2. (Undoable.)");
  tempoBox.onTextChange = [this] {
    const double v = tempoBox.getText().retainCharacters("0123456789.,").replaceCharacter(',', '.').getDoubleValue();
    if (v >= 20.0 && v <= 400.0) proc.setSampleTempo(v);
  };
  addAndMakeVisible(tempoBox);
  tapBtn.setColour(juce::TextButton::buttonColourId, theme::panel2);
  tapBtn.setTriggeredOnMouseDown(true);  // the tap counts when the button goes down, not up
  tapBtn.setTooltip("Tap along with the loop (4 taps or more) to set its tempo. It is applied when you stop tapping, "
                    "fitted to a whole number of beats when it is close.");
  tapBtn.onClick = [this] { tapped(); };
  addAndMakeVisible(tapBtn);
  bpmLabel.setColour(juce::Label::textColourId, theme::brass);
  bpmLabel.setFont(juce::FontOptions(12.0f, juce::Font::bold));
  bpmSlider.setColour(juce::Slider::textBoxTextColourId, theme::phosphor.brighter(0.2f));
  bpmSlider.setColour(juce::Slider::trackColourId, theme::accent(kSamplerId).withAlpha(0.3f));
  tempoBig.setJustificationType(juce::Justification::centredRight);
  tempoBig.setColour(juce::Label::textColourId, theme::phosphor.brighter(0.2f));
  tempoBig.setFont(juce::FontOptions(22.0f, juce::Font::bold));
  tempoBig.setTooltip("The tempo the sampler plays at right now (the DAW's, the Free BPM, or the sample's own).");
  addAndMakeVisible(tempoBig);

  for (auto* k : { &pitchKnob, &stretchKnob }) {
    k->setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    k->setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    k->setPopupDisplayEnabled(true, true, this);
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
    l->setFont(juce::FontOptions(11.5f));
    addAndMakeVisible(*l);
  }
  pitchLabel.setText("Pitch", juce::dontSendNotification);
  stretchLabel.setText("Stretch", juce::dontSendNotification);

  auto applyKnob = [this](juce::Slider& s, bool isPitch) {
    s.onDragStart = [this] { knobDragging = true; dragBefore = std::make_unique<mmfx::SliceMap>(proc.getSliceMap()); };
    s.onValueChange = [this, &s, isPitch] {
      if (proc.getSliceMap().count <= 0) return;
      auto m = std::make_unique<mmfx::SliceMap>(proc.getSliceMap());
      if (gridSel.size() > 0 && !sliced()) {  // first move on picked grid cells: cut them out (own undo step)
        materializeGrid();
        if (knobDragging) dragBefore = std::make_unique<mmfx::SliceMap>(proc.getSliceMap());
        m = std::make_unique<mmfx::SliceMap>(proc.getSliceMap());
      }
      for (int k : targets()) {
        if (k >= m->count) continue;
        if (isPitch) m->pitch[k] = float(s.getValue()); else m->stretch[k] = float(s.getValue());
      }
      if (knobDragging) proc.previewSliceMap(*m);
      else proc.commitSliceEdit(proc.getSliceMap(), *m, isPitch ? "Slice pitch" : "Slice stretch");
      updateEditLabels();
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
  addAndMakeVisible(recBtn);
  recBtn.onClick = [this] { proc.toggleSamplerRecord(); timerCallback(); };
  recBtn.setTooltip("Record your live input into the sampler, in time. Press it while stopped: recording starts "
                    "when you press Play (or the DAW starts). Press it while playing: it starts on the next grid "
                    "line (Grid). Press again to stop: it stops on the next grid line, and the take loads into the "
                    "sampler (saved in Documents\\Recursive\\Recordings). Up to 4 minutes.");
  addAndMakeVisible(clearSlicesBtn);
  clearSlicesBtn.onClick = [this] {
    double rate = 0.0;
    const auto* audio = proc.getSampleAudio(rate);
    if (audio == nullptr) return;
    proc.editSlices("Clear slices", [audio](mmfx::SliceMap& m) {
      const void* id = m.sampleId;
      m.initWhole(m.length);
      m.sampleId = id;
      mmfx::SamplePlayer::computeNorm(audio->getReadPointer(0), audio->getReadPointer(audio->getNumChannels() > 1 ? 1 : 0), m);
    });
    selection.clear(); gridSel.clear(); selectionChanged();
  };
  clearSlicesBtn.setTooltip("Remove all slices: the sample plays whole again (Undo brings them back).");
  auto doSlice = [this](bool quantized) {
    const auto ranges = sliced() ? std::vector<std::pair<int, int>>() : gridRanges();
    proc.sliceSample(quantized, sliced() ? selection : std::set<int>(), ranges);
    selection.clear(); gridSel.clear(); selectionChanged();
  };
  sliceHitsBtn.onClick = [doSlice] { doSlice(false); };
  sliceQuantBtn.onClick = [doSlice] { doSlice(true); };
  silenceBtn.onClick = [this] { proc.removeSilences(targets()); view.repaint(); };
  shuffleBtn.onClick = [this] { shuffle(); };
  resetOrderBtn.onClick = [this] {
    proc.editSlices("Reset order", [](mmfx::SliceMap& m) { m.resetPositions(); });
  };
  allBtn.onClick = [this] {
    auto& s = sliced() ? selection : gridSel;
    s.clear();
    for (int i = 0, n = sliced() ? proc.getSliceMap().count : gridCells(); i < n; ++i) s.insert(i);
    selectionChanged();
  };
  noneBtn.onClick = [this] { selection.clear(); gridSel.clear(); selectionChanged(); };
  reverseBtn.onClick = [this] {
    auto t = targets();
    proc.editSlices("Reverse", [t](mmfx::SliceMap& m) {
      bool all = true;
      for (int k : t) all = all && m.reverse[k];
      for (int k : t) m.reverse[k] = !all;
    });
  };
  // Retrigger = show the lanes under the slices (draw repeats like velocity). Turning it on
  // with slices selected also gives them the Quantize value.
  retrigBtn.setClickingTogglesState(true);
  retrigBtn.setColour(juce::TextButton::buttonOnColourId, theme::accent(kSamplerId).withAlpha(0.35f));
  retrigBtn.setColour(juce::TextButton::textColourOnId, theme::phosphor);
  retrigBtn.onClick = [this] {
    if (retrigBtn.getToggleState() && (!selection.empty() || !gridSel.empty())) applyRetrigToSelection();
    view.repaint();
  };
  // Picking a Quantize value with slices selected retriggers them at once.
  byId["smp_quant"]->combo->onChange = [this] {
    if (proc.undoManager.isPerformingUndoRedo() || (selection.empty() && gridSel.empty())) return;
    applyRetrigToSelection();
    if (!retrigBtn.getToggleState()) retrigBtn.setToggleState(true, juce::dontSendNotification);
    view.repaint();
  };
  clearBtn.onClick = [this] {
    auto t = targets();
    proc.editSlices("Clear edits", [t](mmfx::SliceMap& m) {
      for (int s : t) {
        if (s >= m.count) continue;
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
    const int scale = proc.resolveScale(juce::roundToInt(apv.getRawParameterValue("smp_scale")->load()));
    proc.editSlices("Randomize pitch", [t, chance, range, scale](mmfx::SliceMap& m) {
      auto& rng = juce::Random::getSystemRandom();
      for (int s : t) {
        if (s >= m.count) continue;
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
  rsStopBtn.onClick = [this] { proc.clearRolling(); timerCallback(); };

  loadBtn.setTooltip("Browse for an audio file (WAV, AIFF, FLAC, OGG, MP3). Click a file to hear it before loading.");
  removeBtn.setTooltip("Unload the sample (Undo brings it back).");
  sliceHitsBtn.setTooltip("Cut at the hits (Sensitivity = how quiet a hit may be and still cut). With slices selected, only those are cut further. Resets the slice edits.");
  sliceQuantBtn.setTooltip("Cut into equal Quantize steps (Scatter makes the lengths random). With slices selected, only those are cut further. Resets the slice edits.");
  silenceBtn.setTooltip("Remove (silence) the slices that are quieter than the Sensitivity threshold, among the selected slices or all. Clear edits brings them back.");
  shuffleBtn.setTooltip("Rearrange the selected slices (or all). Variation sets how many slices move and how far.");
  resetOrderBtn.setTooltip("Put every slice back in its original place (keeps reverse, pitch and the other edits).");
  allBtn.setTooltip("Select all slices.");
  noneBtn.setTooltip("Select nothing (the tools then act on all slices).");
  reverseBtn.setTooltip("Play the selected slices backwards (click again to undo).");
  retrigBtn.setTooltip("Shows the retrigger lanes under the slices: drag a bar up to repeat that slice "
                       "(higher = faster), like drawing velocity. With slices selected, turning it on (or picking a "
                       "Quantize value below) repeats them at that size: a 1-beat slice at 1/16 plays its first 16th 4 times.");
  clearBtn.setTooltip("Remove reverse, pitch, stretch, retrigger and 'removed' from the selected slices.");
  randomBtn.setTooltip("Give the selected slices (or all) random pitches from the scale, within Range. Chance = how many slices get a new pitch.");
  playBtn.setTooltip("Play the sample from the top. (Sync = DAW: your DAW's transport starts and stops it.)");
  stopBtn.setTooltip("Stop the sample.");
  rsPauseBtn.setTooltip("Pause / resume the rolling resampler without losing what it holds.");
  rsStopBtn.setTooltip("Empty the rolling resampler. It keeps running and starts filling again from now.");
  startTimerHz(10);
  timerCallback();
}

std::vector<int> SamplerPage::targets() {
  if (!gridSel.empty() && !sliced()) materializeGrid();
  std::vector<int> t;
  const int n = proc.getSliceMap().count;
  if (selection.empty()) for (int i = 0; i < n; ++i) t.push_back(i);
  else for (int k : selection) if (k < n) t.push_back(k);
  return t;
}

int SamplerPage::gridCells() const {
  const auto& m = proc.getSliceMap();
  if (m.length <= 0) return 0;
  const double beats = proc.currentBeats();
  const double q = mmfx::Quantize::beats(juce::roundToInt(proc.apvts.getRawParameterValue("smp_gridq")->load()));
  if (beats <= 0 || q <= 0) return 1;
  return juce::jlimit(1, mmfx::SliceMap::kMax, int(std::ceil(beats / q - 1e-6)));
}

std::pair<int, int> SamplerPage::cellRange(int i) const {
  const auto& m = proc.getSliceMap();
  const double beats = proc.currentBeats();
  const double q = mmfx::Quantize::beats(juce::roundToInt(proc.apvts.getRawParameterValue("smp_gridq")->load()));
  if (beats <= 0 || q <= 0 || m.length <= 0) return { 0, std::max(0, m.length) };
  const double fpb = double(m.length) / beats;  // frames per beat
  const int a = juce::jlimit(0, m.length, int(std::llround(i * q * fpb)));
  const int b = juce::jlimit(a, m.length, int(std::llround((i + 1) * q * fpb)));
  return { a, b };
}

std::vector<std::pair<int, int>> SamplerPage::gridRanges() const {
  std::vector<std::pair<int, int>> r;
  for (int i : gridSel) {
    auto c = cellRange(i);
    if (c.second - c.first < 16) continue;
    if (!r.empty() && r.back().second == c.first) r.back().second = c.second;  // join neighbours
    else r.push_back(c);
  }
  return r;
}

void SamplerPage::materializeGrid() {
  const auto ranges = gridRanges();
  gridSel.clear();
  if (ranges.empty()) return;
  std::vector<int> slots;
  proc.editSlices("Cut at grid", [&](mmfx::SliceMap& m) { slots = GrimoireProcessor::cutRanges(m, ranges); });
  selection = std::set<int>(slots.begin(), slots.end());
  view.repaint();
}

void SamplerPage::togglePlay() { proc.setFreePlaying(!proc.isFreePlaying()); timerCallback(); }

bool SamplerPage::runCommand(const juce::String& id) {
  // Buttons: run exactly what a click runs.
  const std::pair<const char*, juce::Button*> clicks[] = {
    { "sampler.load", &loadBtn },           { "sampler.remove", &removeBtn },
    { "sampler.sliceHits", &sliceHitsBtn }, { "sampler.sliceGrid", &sliceQuantBtn },
    { "sampler.clearSlices", &clearSlicesBtn }, { "sampler.removeSilences", &silenceBtn },
    { "sampler.selectAll", &allBtn },       { "sampler.selectNone", &noneBtn },
    { "sampler.shuffle", &shuffleBtn },     { "sampler.resetOrder", &resetOrderBtn },
    { "sampler.reverse", &reverseBtn },     { "sampler.clearEdits", &clearBtn },
    { "sampler.randomPitch", &randomBtn },  { "sampler.tap", &tapBtn },
    { "transport.resamplePause", &rsPauseBtn },
  };
  for (auto& [cid, b] : clicks)
    if (id == cid) {
      if (!b->isEnabled() || !b->onClick) return true;  // greyed out: the key does nothing (and isn't passed on)
      b->onClick();
      return true;
    }
  // On / off switches: one undo step each.
  auto flip = [this](const char* param) {
    if (auto* prm = proc.apvts.getParameter(param)) {
      prm->beginChangeGesture();
      prm->setValueNotifyingHost(prm->getValue() > 0.5f ? 0.0f : 1.0f);
      prm->endChangeGesture();
    }
    return true;
  };
  if (id == "sampler.normalize") return flip("smp_norm");
  if (id == "sampler.evolve") return flip("smp_evolve");
  if (id == "sampler.retrigger") {
    retrigBtn.setToggleState(!retrigBtn.getToggleState(), juce::dontSendNotification);
    retrigBtn.onClick();
    return true;
  }
  if (id == "transport.resample") { resampler.toggleRecord(); timerCallback(); return true; }
  if (id == "sampler.zoomIn") { view.zoomBy(2.0); return true; }
  if (id == "sampler.zoomOut") { view.zoomBy(0.5); return true; }
  if (id == "sampler.zoomAll") { view.setZoom(1.0, 0.5); return true; }
  return false;
}

void SamplerPage::applyRetrigToSelection() {
  if (!gridSel.empty() && !sliced()) materializeGrid();
  std::vector<int> t(selection.begin(), selection.end());
  const float q = float(mmfx::Quantize::beats(juce::roundToInt(proc.apvts.getRawParameterValue("smp_quant")->load())));
  proc.editSlices("Retrigger", [t, q](mmfx::SliceMap& m) {
    for (int k : t) if (k < m.count) m.retrig[k] = q;
  });
}

juce::Rectangle<int> SamplerPage::resamplerTransportArea() const {
  auto b = resampler.getBounds();
  return { b.getX(), b.getBottom() - 26, ResampleStrip::kTransportW, 26 };
}

void SamplerPage::selectionChanged() {
  refreshEditKnobs();
  view.repaint();
}

void SamplerPage::refreshEditKnobs() {
  const auto& m = proc.getSliceMap();
  if (m.count <= 0) return;
  // Don't cut grid cells just to show values: read the first selected slot (or slot 0).
  int s = selection.empty() ? 0 : *selection.begin();
  if (s >= m.count) s = 0;
  pitchKnob.setValue(m.pitch[s], juce::dontSendNotification);
  stretchKnob.setValue(m.stretch[s], juce::dontSendNotification);
  updateEditLabels();
}

void SamplerPage::updateEditLabels() {
  pitchLabel.setText("Pitch " + pitchKnob.getTextFromValue(pitchKnob.getValue()), juce::dontSendNotification);
  stretchLabel.setText("Stretch " + stretchKnob.getTextFromValue(stretchKnob.getValue()), juce::dontSendNotification);
}

void SamplerPage::shuffle() {
  auto t = targets();
  if (t.size() < 2) return;
  const float var = proc.apvts.getRawParameterValue("smp_var")->load();
  proc.editSlices("Shuffle", [t, var](mmfx::SliceMap& m) {
    auto& rng = juce::Random::getSystemRandom();
    // Slices only trade places with neighbours in the same selected run, each keeping its length.
    std::vector<std::vector<int>> runs;
    for (int k : t) {
      if (!runs.empty() && runs.back().back() == k - 1) runs.back().push_back(k);
      else runs.push_back({ k });
    }
    bool changed = false;
    for (int attempt = 0; attempt < 3 && !changed; ++attempt)
      for (auto& run : runs) {
        const int n = int(run.size());
        if (n < 2) continue;
        std::vector<int> perm(static_cast<size_t>(n), 0);
        for (int i = 0; i < n; ++i) perm[size_t(i)] = i;
        // How many slices take part and how far each may travel both grow with Variation.
        const int dist = std::max(1, juce::roundToInt(var * float(n)));
        const float chance = 0.15f + 0.85f * var;
        for (int i = 0; i < n; ++i) {
          if (rng.nextFloat() > chance) continue;
          const int j = juce::jlimit(0, n - 1, i + rng.nextInt(2 * dist + 1) - dist);
          std::swap(perm[size_t(i)], perm[size_t(j)]);
        }
        bool same = true;
        for (int i = 0; i < n; ++i) same = same && perm[size_t(i)] == i;
        if (same && attempt == 2) std::swap(perm[0], perm[1]);
        else if (same) continue;
        m.permuteRun(run.front(), perm);
        changed = true;
      }
    if (!changed && t.size() >= 2) {  // scattered single slices: swap two of them (each keeps its length)
      const int a = t[size_t(rng.nextInt(int(t.size())))];
      int b = a;
      while (b == a) b = t[size_t(rng.nextInt(int(t.size())))];
      m.moveSlot(std::min(a, b), std::max(a, b));
    }
  });
}

// The last 5 folders samples were loaded from (kept in the app settings, so they survive a restart).
namespace {
juce::StringArray recentSampleDirs() {
  juce::StringArray out;
  for (const auto& d : juce::StringArray::fromLines(GrimoireProcessor::appSettings().getValue("recentSampleDirs")))
    if (d.isNotEmpty() && juce::File(d).isDirectory()) out.addIfNotAlreadyThere(d, true);
  out.removeRange(5, out.size());
  return out;
}

void rememberSampleDir(const juce::File& dir) {
  if (!dir.isDirectory()) return;
  auto list = recentSampleDirs();
  list.removeString(dir.getFullPathName(), true);
  list.insert(0, dir.getFullPathName());
  list.removeRange(5, list.size());
  auto& s = GrimoireProcessor::appSettings();
  s.setValue("recentSampleDirs", list.joinIntoString("\n"));
  s.saveIfNeeded();
}

// JUCE's browser with the recent folders at the top of its folder menu.
class SampleBrowser : public juce::FileBrowserComponent {
 public:
  SampleBrowser(const juce::File& start, const juce::FileFilter* filter, juce::FilePreviewComponent* preview)
      : FileBrowserComponent(openMode | canSelectFiles, start, filter, preview) {
    resetRecentPaths();  // (the base constructor can't see our getRoots)
  }
  void getRoots(juce::StringArray& names, juce::StringArray& paths) override {
    const auto recent = recentSampleDirs();
    for (const auto& d : recent) { names.add("Recent:  " + d); paths.add(d); }
    if (!recent.isEmpty()) { names.add({}); paths.add({}); }  // a separator
    FileBrowserComponent::getRoots(names, paths);
  }
};
}  // namespace

SamplerPage::~SamplerPage() {
  browseBox.reset();
  browser.reset();
}

void SamplerPage::openChooser() {
  if (browseBox) { browseBox->toFront(true); return; }
  const auto recent = recentSampleDirs();
  const juce::File start = recent.isEmpty() ? juce::File::getSpecialLocation(juce::File::userMusicDirectory) : juce::File(recent[0]);
  // Recursive's own browser (not the system one), so a file can be heard before loading it.
  browseFilter = std::make_unique<juce::WildcardFileFilter>(GrimoireProcessor::sampleFormats(), juce::String(), "Audio files");
  preview = std::make_unique<AuditionPreview>(proc);
  preview->setSize(190, 220);
  browser = std::make_unique<SampleBrowser>(start, browseFilter.get(), preview.get());
  browseBox = std::make_unique<juce::FileChooserDialogBox>("Load a sample  (click a file to hear it)", juce::String(), *browser,
                                                           false, browser->findColour(juce::AlertWindow::backgroundColourId));
  browseBox->centreWithDefaultSize(nullptr);
  juce::Component::SafePointer<SamplerPage> safe(this);
  browseBox->enterModalState(true, juce::ModalCallbackFunction::create([safe](int result) {
    if (safe == nullptr) return;
    safe->proc.stopAudition();
    const juce::File f = (result != 0 && safe->browser) ? safe->browser->getSelectedFile(0) : juce::File();
    juce::MessageManager::callAsync([safe] {  // not inside the dialog's own callback
      if (safe == nullptr) return;
      safe->browseBox.reset();
      safe->browser.reset();
    });
    if (f.existsAsFile()) safe->loadFile(f);
  }), false);
}

void SamplerPage::loadFile(const juce::File& f) {
  juce::String err;
  if (proc.loadSample(f, err)) {
    rememberSampleDir(f.getParentDirectory());
    if (auto* sp = proc.apvts.getParameter("in_src"))
      if (juce::roundToInt(sp->convertFrom0to1(sp->getValue())) == 0)
        sp->setValueNotifyingHost(sp->convertTo0to1(1.0f));
  } else {
    proc.lastSampleError = err;
  }
  selection.clear();
  selectionChanged();
}

void SamplerPage::tapped() {
  const double now = juce::Time::getMillisecondCounterHiRes();
  if (!taps.empty() && now - taps.back() > 2000.0) taps.clear();  // a pause starts a new count
  taps.push_back(now);
  if (taps.size() > 16) taps.erase(taps.begin());
  const int n = int(taps.size());
  if (n >= 2) tapBpm = 60000.0 * (n - 1) / (taps.back() - taps.front());
  tapBtn.setButtonText(n < 4 ? juce::String(n) + "..." : "TAP " + juce::String(n));
  tempoBox.setText(n < 2 ? juce::String("tap") : juce::String(tapBpm, 1), juce::dontSendNotification);
}

void SamplerPage::finishTap() {
  const int n = int(taps.size());
  taps.clear();
  tapBtn.setButtonText("TAP");
  if (n < 4 || tapBpm <= 0.0 || proc.ownTempo() <= 0.0) return;  // too few taps: nothing changes
  // Fit the loop: a whole number of beats when the taps are close to one (taps wobble a little).
  const double dur = proc.sampleBeats() * 60.0 / proc.ownTempo();
  double bpm = tapBpm;
  const double beats = dur * bpm / 60.0, whole = std::round(beats);
  if (whole >= 1.0 && std::abs(beats - whole) <= 0.03 * beats + 0.05) bpm = whole * 60.0 / dur;
  proc.setSampleTempo(bpm);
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
  }
  const int syncMode = juce::roundToInt(proc.apvts.getRawParameterValue("smp_sync")->load());
  const double own = proc.ownTempo();
  if (audio) {
    const double beats = proc.currentBeats();
    const bool whole = std::abs(beats - std::round(beats)) < 0.01;
    t << name << "   |   " << juce::String(beats, whole ? 0 : 2) << " beats (tempo " << mmfx::tempoSourceName(proc.tempoSource())
      << ")   |   "
      << (synced ? "synced to DAW" : syncMode == 0 ? "no DAW tempo: Play / Stop" : syncMode == 2 ? "own tempo: Play / Stop" : "free: Play / Stop")
      << "   |   " << (m.count > 1 ? juce::String(m.count) + " slices" : juce::String("not sliced"));
  }
  info.setText(t, juce::dontSendNotification);
  // Tempo: an editable BPM in Free, a read-out of the DAW's or the sample's tempo otherwise.
  // Free: the Free BPM. DAW / Own: the sample's own tempo (what the loop is cut to).
  const bool freeMode = syncMode == 1;
  bpmSlider.setVisible(freeMode);
  for (juce::Component* c : { (juce::Component*)&tempoBox, (juce::Component*)&tapBtn })
    c->setVisible(!freeMode);
  tapBtn.setEnabled(audio != nullptr);
  if (!taps.empty() && juce::Time::getMillisecondCounterHiRes() - taps.back() > 1500.0) finishTap();
  bpmLabel.setText(freeMode ? "Tempo (Free)" : "Sample tempo", juce::dontSendNotification);
  if (!tempoBox.isBeingEdited() && taps.empty()) {
    const juce::String tr = audio ? juce::String(own, 2).trimCharactersAtEnd("0").trimCharactersAtEnd(".") : juce::String("-");
    if (tempoBox.getText() != tr) tempoBox.setText(tr, juce::dontSendNotification);
  }
  // Loop length slider follows the loop (dragged above the waveform, undo, automation).
  if (!loopLenDragging) {
    auto& apv = proc.apvts;
    const double w = apv.getRawParameterValue("smp_lend")->load() - apv.getRawParameterValue("smp_lstart")->load();
    loopLenSlider.setValue(juce::jlimit(0.002, 1.0, w), juce::dontSendNotification);
    loopLenSlider.updateText();
  }
  // Drop selections that no longer exist (e.g. after re-slicing or undo).
  for (auto it = selection.begin(); it != selection.end();) it = (*it >= m.count) ? selection.erase(it) : std::next(it);
  if (sliced()) gridSel.clear();
  else {
    const int nc = gridCells();
    for (auto it = gridSel.begin(); it != gridSel.end();) it = (*it >= nc) ? gridSel.erase(it) : std::next(it);
  }
  const int nSel = int(sliced() ? selection.size() : gridSel.size());
  selInfo.setText(nSel == 0 ? "Nothing selected: tools act on all"
                            : juce::String(nSel) + (sliced() ? " slice" : " grid space") + (nSel > 1 ? "s" : "") + " selected",
                  juce::dontSendNotification);
  removeBtn.setEnabled(audio != nullptr);
  for (auto* b : { &sliceHitsBtn, &sliceQuantBtn, &silenceBtn }) b->setEnabled(audio != nullptr);
  clearSlicesBtn.setEnabled(audio != nullptr && sliced());
  // Recording into the sampler.
  proc.pollSamplerRecord();
  {
    const int rs = proc.recordState();
    blinkCount = (blinkCount + 1) % 10;
    const bool blink = blinkCount < 5;
    if (rs != recBtn.state || blink != recBtn.blink || rs == GrimoireProcessor::REC_RECORDING) {
      recBtn.state = rs; recBtn.blink = blink; recBtn.seconds = proc.recordSeconds();
      recBtn.repaint();
    }
  }
  // The tempo it plays at, big in the header.
  {
    double bpm = 0.0;
    if (synced) bpm = proc.hostBpm.load();
    else if (syncMode == 1) bpm = proc.apvts.getRawParameterValue("smp_bpm")->load();
    else if (syncMode == 0 && proc.hostHasTempo.load()) bpm = proc.hostBpm.load();
    else bpm = own;  // Own (or no DAW tempo): the sample's own tempo
    tempoBig.setText(bpm > 0.0 ? juce::String(bpm, 1) + " BPM" : juce::String("--- BPM"), juce::dontSendNotification);
  }
  if (name != shownName) { shownName = name; view.repaint(); }
  // Transport: the DAW runs it when synced.
  const bool playing = proc.isFreePlaying();
  playBtn.setEnabled(!synced && audio != nullptr);
  stopBtn.setEnabled(!synced && audio != nullptr);
  playBtn.setToggleState(!synced && playing, juce::dontSendNotification);

  // Resampler transport.
  const bool rs = proc.isResampling();
  rsPauseBtn.setEnabled(rs);
  rsStopBtn.setEnabled(rs && !proc.isResampleStopping());
  rsPauseBtn.setButtonText(rs && proc.isResamplePaused() ? "Resume" : "Pause");
  rsPauseBtn.setToggleState(rs && proc.isResamplePaused(), juce::dontSendNotification);
  if (!knobDragging) refreshEditKnobs();
}

void SamplerPage::paint(juce::Graphics& g) {
  auto r = getLocalBounds().toFloat();
  g.setColour(theme::panel.withAlpha(0.86f));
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
  head.removeFromRight(8);
  recBtn.setBounds(head.removeFromRight(96).reduced(0, 2));
  head.removeFromRight(16);
  tempoBig.setBounds(head.removeFromRight(170));
  info.setBounds(r.removeFromTop(22).withTrimmedLeft(2));
  r.removeFromTop(4);
  view.setBounds(r.removeFromTop(176));
  r.removeFromTop(8);
  // The resampler sits at the bottom; the tool columns start right under the slices.
  resampler.setBounds(r.removeFromBottom(58));
  r.removeFromBottom(8);
  {
    auto t = resamplerTransportArea();
    rsPauseBtn.setBounds(t.removeFromLeft((t.getWidth() - 6) / 2));
    t.removeFromLeft(6);
    rsStopBtn.setBounds(t);
  }

  const int gap = 10;
  const int total = r.getWidth() - 3 * gap;
  const int widths[kCols] = { int(total * 0.26f), int(total * 0.30f), int(total * 0.255f), 0 };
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
  clearSlicesBtn.setBounds(colArea[1].getRight() - 8 - 96, colArea[1].getY() + 4, 96, 19);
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
    // [  PLAY  ] [Stop] [Sync]: Play first, big and lit, so it is the first thing you see.
    auto row = a.removeFromTop(40);
    playBtn.setBounds(row.removeFromLeft(row.getWidth() * 44 / 100));
    row.removeFromLeft(6);
    stopBtn.setBounds(row.removeFromLeft(row.getWidth() * 40 / 100).withTrimmedTop(15));
    row.removeFromLeft(6);
    placeCombo(byId["smp_sync"], row);
    a.removeFromTop(5);
    {  // Loop speed | Tempo
      auto [l1, l2] = halves(a.removeFromTop(39));
      lenLabel.setBounds(l1.removeFromTop(15));
      lenSlider.setBounds(l1);
      bpmLabel.setBounds(l2.removeFromTop(15));
      bpmSlider.setBounds(l2);
      {
        auto t = l2;
        tapBtn.setBounds(t.removeFromRight(50));
        t.removeFromRight(3);
        tempoBox.setBounds(t);
      }
    }
    a.removeFromTop(5);
    loopLenLabel.setBounds(a.removeFromTop(15));
    loopLenSlider.setBounds(a.removeFromTop(22));
    a.removeFromTop(5);
    auto [c1, c2] = halves(a.removeFromTop(40));
    placeCombo(byId["smp_gridq"], c1);
    placeCombo(byId["smp_algo"], c2);
    a.removeFromTop(2);
    auto [k1, k2] = halves(a);
    placeKnob(byId["smp_density"]->label, *byId["smp_density"]->knob, k1);
    placeKnob(byId["smp_level"]->label, *byId["smp_level"]->knob, k2);
  }
  auto body = [](juce::Rectangle<int> m) { return m.reduced(8, 4).withTrimmedTop(12); };
  auto knobCell = [](juce::Label& label, juce::Slider& knob, juce::Rectangle<int> c) {  // compact knob: "Name value" below
    label.setBounds(c.removeFromBottom(15));
    knob.setBounds(c);
  };
  // SLICE: three mini modules stacked.
  {
    auto a = inner(colArea[1]);
    const int mg = 6;
    const int mh = (a.getHeight() - 2 * mg) / 3;
    const char* mc[3] = { "HITPOINTS", "QUANTIZE", "PITCH & STRETCH" };
    for (int i = 0; i < 3; ++i) {
      miniArea[i] = a.removeFromTop(mh);
      miniCaption[i] = mc[i];
      a.removeFromTop(mg);
    }
    // Hitpoints: [Sensitivity] [Normalize / Remove silences] [Slice]
    {
      auto b = body(miniArea[0]);
      knobCell(byId["smp_slsens"]->label, *byId["smp_slsens"]->knob, b.removeFromLeft(72));
      b.removeFromLeft(6);
      auto sliceCol = b.removeFromRight(54);
      sliceHitsBtn.setBounds(sliceCol.withSizeKeepingCentre(54, 26));
      b.removeFromRight(6);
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
      knobCell(byId["smp_scatter"]->label, *byId["smp_scatter"]->knob, b.removeFromRight(80));
      b.removeFromRight(8);
      placeCombo(byId["smp_slq"], b.withSizeKeepingCentre(b.getWidth(), 40));
    }
    // Pitch & stretch of the selected slices.
    {
      auto b = body(miniArea[2]);
      auto [p1, p2] = halves(b, 8);
      knobCell(pitchLabel, pitchKnob, p1);
      knobCell(stretchLabel, stretchKnob, p2);
    }
  }
  // REARRANGE
  {
    auto a = inner(colArea[2]);
    auto [b1, b2] = halves(a.removeFromTop(24), 6);
    retrigBtn.setBounds(b1); reverseBtn.setBounds(b2);
    a.removeFromTop(6);
    clearBtn.setBounds(a.removeFromTop(24));
    a.removeFromTop(6);
    placeCombo(byId["smp_quant"], a.removeFromTop(40));
    a.removeFromTop(6);
    selInfo.setBounds(a.removeFromBottom(18));
    a.removeFromBottom(4);
    // Shuffle: [Variation] [Shuffle | Reset order] / [All | None]
    miniArea[3] = a;
    miniCaption[3] = "SHUFFLE";
    auto b = body(a);
    auto rows = b.removeFromBottom(24 * 2 + 6);
    b.removeFromBottom(4);
    knobCell(byId["smp_var"]->label, *byId["smp_var"]->knob, b.withSizeKeepingCentre(110, std::min(b.getHeight(), 90)));
    auto [s1, s2] = halves(rows.removeFromTop(24), 6);
    shuffleBtn.setBounds(s1); resetOrderBtn.setBounds(s2);
    rows.removeFromTop(6);
    auto [s3, s4] = halves(rows.removeFromTop(24), 6);
    allBtn.setBounds(s3); noneBtn.setBounds(s4);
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
