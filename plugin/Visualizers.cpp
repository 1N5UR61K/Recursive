#include "Visualizers.h"
#include "Theme.h"

namespace vis {

namespace {
// References, not copies (see PluginEditor.cpp).
const juce::Colour& kVisBg = theme::screen;
const juce::Colour& kGrid = theme::grid;
const juce::Colour& kCaption = theme::caption;
}  // namespace

void Visual::paint(juce::Graphics& g) {
  auto r = getLocalBounds().toFloat();
  g.setColour(kVisBg);
  g.fillRoundedRectangle(r, 6.0f);
  g.saveState();
  g.reduceClipRegion(getLocalBounds().reduced(1));
  draw(g, r.reduced(6.0f, 6.0f));
  g.restoreState();
  // CRT vignette + bezel.
  g.setGradientFill(juce::ColourGradient(juce::Colours::transparentBlack, r.getCentreX(), r.getCentreY(),
                                         juce::Colours::black.withAlpha(0.35f), r.getX(), r.getY(), true));
  g.fillRoundedRectangle(r, 6.0f);
  g.setColour(theme::brassDark.withAlpha(0.7f));
  g.drawRoundedRectangle(r.reduced(0.5f), 6.0f, 1.0f);
}

void Visual::drawCaption(juce::Graphics& g, juce::Rectangle<float> a, const juce::String& text) {
  g.setColour(kCaption);
  g.setFont(juce::FontOptions(10.5f));
  g.drawText(text.toUpperCase(), a.removeFromTop(14.0f), juce::Justification::topLeft);
}

// ---- Scope ------------------------------------------------------------------

ScopeView::ScopeView(const mmfx::ScopeTap& i, const mmfx::ScopeTap& o, juce::Colour c, juce::String cap)
    : Visual(c), in(i), out(o), caption(std::move(cap)), tmp(4096) {}

void ScopeView::trace(juce::Graphics& g, juce::Rectangle<float> a, const mmfx::ScopeTap& t,
                      juce::Colour c, float width) {
  const int total = 4096, shown = 1024;
  t.read(tmp.data(), total);
  // Trigger: last rising zero crossing that still leaves a full window.
  int start = total - shown;
  for (int i = total - shown - 1; i > total - shown - 2048 && i > 0; --i)
    if (tmp[size_t(i - 1)] <= 0.0f && tmp[size_t(i)] > 0.0f) { start = i; break; }
  float peak = 0.05f;
  for (int i = 0; i < shown; ++i) peak = std::max(peak, std::fabs(tmp[size_t(start + i)]));
  float scale = 1.0f / std::max(peak, 0.25f);  // gentle auto-gain, never zooms into noise
  juce::Path p;
  for (int i = 0; i < shown; ++i) {
    float x = a.getX() + a.getWidth() * float(i) / float(shown - 1);
    float y = a.getCentreY() - tmp[size_t(start + i)] * scale * a.getHeight() * 0.45f;
    if (i == 0) p.startNewSubPath(x, y); else p.lineTo(x, y);
  }
  if (width > 1.5f) theme::glowStroke(g, p, c, width * 0.8f);
  else { g.setColour(c); g.strokePath(p, juce::PathStrokeType(width, juce::PathStrokeType::curved)); }
}

void ScopeView::draw(juce::Graphics& g, juce::Rectangle<float> a) {
  g.setColour(kGrid);
  g.drawHorizontalLine(int(a.getCentreY()), a.getX(), a.getRight());
  for (int i = 1; i < 4; ++i) g.drawVerticalLine(int(a.getX() + a.getWidth() * i / 4.0f), a.getY(), a.getBottom());
  trace(g, a, in, juce::Colours::white.withAlpha(0.22f), 1.2f);
  trace(g, a, out, colour, 1.8f);
  drawCaption(g, a, caption + "   in / out");
}

// ---- Spectrum ---------------------------------------------------------------

SpectrumView::SpectrumView(const mmfx::ScopeTap& t, std::function<double()> sr, juce::Colour c, juce::String cap)
    : Visual(c), tap(t), sampleRate(std::move(sr)), caption(std::move(cap)),
      data(size_t(kN) * 2, 0.0f), smooth(size_t(kN) / 2, -120.0f) {}

void SpectrumView::update() {
  std::fill(data.begin(), data.end(), 0.0f);
  tap.read(data.data(), kN);
  window.multiplyWithWindowingTable(data.data(), size_t(kN));
  fft.performFrequencyOnlyForwardTransform(data.data());
  const float norm = 4.0f / float(kN);
  for (int i = 0; i < kN / 2; ++i) {
    float db = juce::Decibels::gainToDecibels(data[size_t(i)] * norm, -120.0f);
    float& s = smooth[size_t(i)];
    s = db > s ? db : s + (db - s) * 0.25f;  // fast attack, slow fall
  }
}

void SpectrumView::draw(juce::Graphics& g, juce::Rectangle<float> a) {
  const double sr = std::max(8000.0, sampleRate());
  const float lo = std::log(20.0f), hi = std::log(20000.0f);
  auto xOf = [&](float hz) { return a.getX() + a.getWidth() * (std::log(std::max(hz, 20.0f)) - lo) / (hi - lo); };
  auto yOf = [&](float db) { return a.getY() + a.getHeight() * juce::jlimit(0.0f, 1.0f, -db / 90.0f); };

  g.setColour(kGrid);
  for (float f : { 100.0f, 1000.0f, 10000.0f }) g.drawVerticalLine(int(xOf(f)), a.getY(), a.getBottom());
  for (float d : { -30.0f, -60.0f }) g.drawHorizontalLine(int(yOf(d)), a.getX(), a.getRight());
  g.setFont(juce::FontOptions(9.5f));
  g.setColour(kCaption);
  g.drawText("100", int(xOf(100)) + 3, int(a.getBottom()) - 12, 30, 12, juce::Justification::left);
  g.drawText("1k", int(xOf(1000)) + 3, int(a.getBottom()) - 12, 30, 12, juce::Justification::left);
  g.drawText("10k", int(xOf(10000)) + 3, int(a.getBottom()) - 12, 30, 12, juce::Justification::left);

  // One point per pixel column (max of the bins inside it).
  juce::Path p;
  const int cols = int(a.getWidth());
  bool started = false;
  for (int c = 0; c <= cols; c += 2) {
    float f0 = std::exp(lo + (hi - lo) * float(c) / float(cols));
    float f1 = std::exp(lo + (hi - lo) * float(c + 2) / float(cols));
    int b0 = juce::jlimit(1, kN / 2 - 1, int(f0 / sr * kN));
    int b1 = juce::jlimit(b0, kN / 2 - 1, int(f1 / sr * kN));
    float db = -120.0f;
    for (int b = b0; b <= b1; ++b) db = std::max(db, smooth[size_t(b)]);
    float x = a.getX() + float(c), y = yOf(db);
    if (!started) { p.startNewSubPath(x, a.getBottom()); started = true; }
    p.lineTo(x, y);
  }
  p.lineTo(a.getRight(), a.getBottom());
  p.closeSubPath();
  g.setGradientFill(juce::ColourGradient(colour.withAlpha(0.28f), 0.0f, a.getY(), colour.withAlpha(0.02f), 0.0f,
                                         a.getBottom(), false));
  g.fillPath(p);
  theme::glowStroke(g, p, colour.withAlpha(0.9f), 1.1f);

  if (overlay) {
    juce::Path o;
    for (int c = 0; c <= cols; c += 2) {
      float f = std::exp(lo + (hi - lo) * float(c) / float(cols));
      float y = a.getY() + a.getHeight() * juce::jlimit(0.0f, 1.0f, 0.35f - overlay(f) / 60.0f);
      if (c == 0) o.startNewSubPath(a.getX(), y); else o.lineTo(a.getX() + float(c), y);
    }
    theme::glowStroke(g, o, theme::brass, 1.6f);
  }
  if (marker) {
    float hz = marker();
    if (hz > 0.0f) {
      g.setColour(juce::Colours::white.withAlpha(0.35f));
      g.drawVerticalLine(int(xOf(hz)), a.getY(), a.getBottom());
    }
  }
  drawCaption(g, a, caption);
}

// ---- Transfer curve ---------------------------------------------------------

TransferView::TransferView(const mmfx::ScopeTap& i, juce::Colour c, std::function<float(float)> f)
    : Visual(c), in(i), curve(std::move(f)), tmp(1024) {}

void TransferView::update() {
  in.read(tmp.data(), 1024);
  float pk = 0.0f;
  for (float v : tmp) pk = std::max(pk, std::fabs(v));
  level += (pk > level ? 0.6f : 0.08f) * (pk - level);
}

void TransferView::draw(juce::Graphics& g, juce::Rectangle<float> a) {
  auto sq = a.withSizeKeepingCentre(std::min(a.getWidth(), a.getHeight()), std::min(a.getWidth(), a.getHeight()));
  g.setColour(kGrid);
  g.drawHorizontalLine(int(sq.getCentreY()), sq.getX(), sq.getRight());
  g.drawVerticalLine(int(sq.getCentreX()), sq.getY(), sq.getBottom());
  g.drawLine(sq.getX(), sq.getBottom(), sq.getRight(), sq.getY(), 1.0f);  // clean = diagonal

  auto px = [&](float x, float y) {
    return juce::Point<float>(sq.getCentreX() + x * sq.getWidth() * 0.5f,
                              sq.getCentreY() - juce::jlimit(-1.1f, 1.1f, y) * sq.getHeight() * 0.45f);
  };
  juce::Path p;
  const int steps = 160;
  for (int i = 0; i <= steps; ++i) {
    float x = -1.0f + 2.0f * float(i) / steps;
    auto pt = px(x, curve(x));
    if (i == 0) p.startNewSubPath(pt); else p.lineTo(pt);
  }
  theme::glowStroke(g, p, colour, 1.8f);
  // Current input level riding the curve.
  float x = juce::jlimit(0.0f, 1.0f, level);
  auto dot = px(x, curve(x));
  g.setColour(juce::Colours::white);
  g.fillEllipse(juce::Rectangle<float>(7.0f, 7.0f).withCentre(dot));
  drawCaption(g, a, "curve");
}

// ---- Waveform history -------------------------------------------------------

HistoryView::HistoryView(const mmfx::ScopeTap& t, std::function<double()> sr, juce::Colour c,
                         std::function<bool()> fr)
    : Visual(c), tap(t), sampleRate(std::move(sr)), frozen(std::move(fr)),
      lo(kColumns, 0.0f), hi(kColumns, 0.0f) {}

void HistoryView::update() {
  const int w = tap.writePosition();
  if (lastWrite < 0) { lastWrite = w; return; }
  int fresh = (w - lastWrite) & mmfx::ScopeTap::kMask;
  lastWrite = w;
  const int perColumn = std::max(1, int(sampleRate() * kSeconds / kColumns));
  for (int i = 0; i < fresh; ++i) {
    float s = tap.sampleAt(w - fresh + i);
    if (accCount == 0) { accLo = accHi = s; }
    accLo = std::min(accLo, s); accHi = std::max(accHi, s);
    if (++accCount >= perColumn) {
      lo[size_t(head)] = accLo; hi[size_t(head)] = accHi;
      head = (head + 1) % kColumns;
      accCount = 0;
    }
  }
}

void HistoryView::draw(juce::Graphics& g, juce::Rectangle<float> a) {
  const bool fz = frozen && frozen();
  g.setColour(kGrid);
  g.drawHorizontalLine(int(a.getCentreY()), a.getX(), a.getRight());
  const float cw = a.getWidth() / float(kColumns);
  for (int c = 0; c < kColumns; ++c) {
    int idx = (head + c) % kColumns;  // oldest on the left
    float l = lo[size_t(idx)], h = hi[size_t(idx)];
    float y0 = a.getCentreY() - juce::jlimit(-1.0f, 1.0f, h) * a.getHeight() * 0.48f;
    float y1 = a.getCentreY() - juce::jlimit(-1.0f, 1.0f, l) * a.getHeight() * 0.48f;
    float age = float(c) / float(kColumns);
    g.setColour((fz ? juce::Colour(0xff9fd3ff) : colour).withAlpha(0.25f + 0.75f * age));
    g.fillRect(a.getX() + c * cw, y0, std::max(1.0f, cw - 0.5f), std::max(1.0f, y1 - y0));
  }
  drawCaption(g, a, fz ? "last 6 s   -   FROZEN" : "last 6 s");
}

// ---- Cuts (Sediment) ---------------------------------------------------------

void CutView::draw(juce::Graphics& g, juce::Rectangle<float> a) {
  const bool active = disp.active.load();
  const int total = disp.totalUnits.load(), done = disp.unitsDone.load();
  const int sub = std::max(1, disp.subdivision.load());
  const int n = disp.numCuts.load(), cur = disp.currentCut.load();
  drawCaption(g, a, active ? "phrase / cuts" : "waiting for the next bar...");
  a.removeFromTop(18.0f);

  // Phrase: one cell per unit, bar lines brighter.
  auto phrase = a.removeFromTop(a.getHeight() * 0.35f).reduced(0.0f, 4.0f);
  if (total > 0) {
    const float w = phrase.getWidth() / float(total);
    for (int u = 0; u < total; ++u) {
      auto cell = juce::Rectangle<float>(phrase.getX() + u * w, phrase.getY(), std::max(1.0f, w - 1.0f), phrase.getHeight());
      g.setColour(u < done ? colour.withAlpha(active ? 0.8f : 0.3f) : kGrid);
      g.fillRect(cell);
      if (u % sub == 0) { g.setColour(colour.interpolatedWith(juce::Colours::white, 0.4f).withAlpha(0.45f)); g.fillRect(cell.withWidth(1.5f)); }
    }
  }
  a.removeFromTop(8.0f);

  // Current block: each cut's width = its length, height = its volume.
  auto cuts = a.reduced(0.0f, 2.0f);
  float x = cuts.getX();
  for (int i = 0; i < n; ++i) {
    float w = cuts.getWidth() * disp.cutSize[i];
    float h = cuts.getHeight() * juce::jlimit(0.15f, 1.0f, disp.cutAmp[i]);
    auto r = juce::Rectangle<float>(x, cuts.getBottom() - h, std::max(1.0f, w - 1.5f), h);
    // Playing cut: a lighter, softer shade of the module colour (plain white flashed too hard).
    g.setColour(i == cur && active ? colour.interpolatedWith(juce::Colours::white, 0.3f).withMultipliedSaturation(0.85f)
                                   : colour.withAlpha(i < cur ? 0.35f : 0.75f));
    g.fillRect(r);
    x += w;
  }
}

// ---- Morphic oscillator ------------------------------------------------------

OscView::OscView(const mmfx::ScopeTap& t, std::function<double()> sr, juce::Colour c)
    : SpectrumView(t, std::move(sr), c, "spectrum  (click: wave)"), buf(512) {
  setMouseCursor(juce::MouseCursor::PointingHandCursor);
  setTooltip("Click to switch between the oscillator's wave and the output spectrum.");
}

void OscView::draw(juce::Graphics& g, juce::Rectangle<float> a) {
  const int car = carrier ? carrier() : 0;
  if (spectrum || car == mmfx::OSC_SIDECHAIN) { SpectrumView::draw(g, a); return; }
  static const char* names[] = { "sine", "triangle", "saw", "sine", "square", "wavetable", "supersaw", "fm",
                                 "sync", "fold", "formant", "harmonics", "chord", "noise", "phase dist",
                                 "fm stack", "fm bell", "fm duo" };
  const juce::String name = car >= 0 && car < mmfx::OSC_COUNT ? names[car] : "wave";
  const mmfx::Wavetable* wt = car == mmfx::OSC_WAVETABLE && table ? table() : nullptr;
  const float pos = juce::jlimit(0.0f, 1.0f, wtPos ? wtPos() : 0.0f);

  if (wt != nullptr && wt->frames() > 1) {
    // The table in depth: back frames dim, the playing frame bright.
    const int frames = wt->frames();
    const int shown = std::min(frames, 40);
    const auto body = a.withTrimmedTop(14.0f).reduced(2.0f, 4.0f);
    const float dx = body.getWidth() * 0.22f, dy = body.getHeight() * 0.42f;
    const float w = body.getWidth() - dx, amp = (body.getHeight() - dy) * 0.46f;
    const int pts = 128;
    auto framePath = [&](float depth, std::function<float(float)> value) {
      juce::Path p;
      const float x0 = body.getX() + depth * dx, yMid = body.getBottom() - amp - depth * dy;
      for (int i = 0; i <= pts; ++i) {
        const float x = x0 + w * float(i) / pts;
        const float y = yMid - amp * juce::jlimit(-1.2f, 1.2f, value(float(i) / pts));
        if (i == 0) p.startNewSubPath(x, y); else p.lineTo(x, y);
      }
      return p;
    };
    for (int k = shown - 1; k >= 0; --k) {
      const int f = shown > 1 ? juce::roundToInt(float(k) * float(frames - 1) / float(shown - 1)) : 0;
      const float depth = shown > 1 ? float(k) / float(shown - 1) : 0.0f;
      const float* t = wt->table(f, 0);
      const float near = 1.0f - std::min(1.0f, std::abs(depth - pos) * 6.0f);
      g.setColour(colour.withAlpha(0.10f + 0.25f * (1.0f - depth) + 0.3f * near));
      g.strokePath(framePath(depth, [t](float x) { return t[int(x * (mmfx::Wavetable::kSize - 1))]; }), juce::PathStrokeType(1.0f));
    }
    auto live = framePath(pos, [wt, pos](float x) { return wt->sample(double(x), pos, 1.0 / 2048.0); });
    g.setColour(colour.withAlpha(0.25f));
    g.strokePath(live, juce::PathStrokeType(5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(colour.brighter(0.4f));
    g.strokePath(live, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    const int cur = juce::roundToInt(pos * float(frames - 1)) + 1;
    drawCaption(g, a, "wavetable  " + (tableName ? tableName() : juce::String()) + "   wave " + juce::String(cur) + " / " +
                          juce::String(frames) + "   (click: spectrum)");
    return;
  }

  // One cycle of the wave.
  const int n = 256;
  mmfx::OscVoice::cycle(car, shape ? shape() : 0.5f, pw ? pw() : 0.5f, pos, wt, buf.data(), n, fmLaw ? fmLaw() : mmfx::FM_LEGACY, alt ? alt() : -1.0f);
  float peak = 0.2f;
  for (int i = 0; i < n; ++i) peak = std::max(peak, std::fabs(buf[size_t(i)]));
  const auto body = a.withTrimmedTop(14.0f).reduced(4.0f, 6.0f);
  const float mid = body.getCentreY(), amp = body.getHeight() * 0.48f / peak;
  g.setColour(kGrid);
  g.drawHorizontalLine(int(mid), body.getX(), body.getRight());
  juce::Path p;
  for (int i = 0; i < n; ++i) {
    const float x = body.getX() + body.getWidth() * float(i) / float(n - 1);
    const float y = mid - amp * buf[size_t(i)];
    if (i == 0) p.startNewSubPath(x, y); else p.lineTo(x, y);
  }
  g.setColour(colour.withAlpha(0.22f));
  g.strokePath(p, juce::PathStrokeType(5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
  g.setColour(colour.brighter(0.3f));
  g.strokePath(p, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
  juce::String cap = "wave  " + name;
  if (car == mmfx::OSC_CHORD) {
    static const char* chords[] = { "fifths", "minor", "major", "sus4", "minor 7", "major 7", "minor add 9" };
    cap << "  " << chords[std::min(6, int((shape ? shape() : 0.5f) * 7.0f))];
  }
  if (car == mmfx::OSC_WAVETABLE) cap << "  (no table loaded: plays a sine)";
  if (mmfx::oscIsFm(car) && fmLaw) {
    static const char* laws[] = { "expo", "linear", "through-zero" };
    const int law = fmLaw();
    if (law >= 0 && law < 3) cap << "  " << laws[law];
  }
  drawCaption(g, a, cap + "   (click: spectrum)");
}
// ---- Plangent modes -------------------------------------------------------------

void ModesView::draw(juce::Graphics& g, juce::Rectangle<float> a) {
  SpectrumView::draw(g, a);
  if (!active || !active() || !modes) return;
  float hz[64], gain[64];
  const int n = modes(hz, gain, 64);
  const float lo = std::log(20.0f), hi = std::log(20000.0f);
  const auto body = a.withTrimmedTop(14.0f);
  for (int k = 0; k < n; ++k) {
    if (hz[k] <= 20.0f || gain[k] <= 0.0f) continue;
    const float x = body.getX() + body.getWidth() * (std::log(hz[k]) - lo) / (hi - lo);
    const float h = body.getHeight() * juce::jlimit(0.04f, 1.0f, 0.15f + 0.85f * std::sqrt(gain[k]));
    g.setColour(colour.withAlpha(0.18f));
    g.fillRect(x - 1.5f, body.getBottom() - h, 3.0f, h);
    g.setColour(colour.brighter(0.5f).withAlpha(0.85f));
    g.fillRect(x - 0.5f, body.getBottom() - h, 1.0f, h);
  }
  if (label) {
    g.setColour(colour.brighter(0.3f));
    g.setFont(juce::FontOptions(10.5f));
    g.drawText(label().toUpperCase(), a.removeFromTop(14.0f), juce::Justification::topRight);
  }
}
}  // namespace vis
