#include "ModPanel.h"
#include "PluginEditor.h"
#include "Theme.h"

using mmfx::ModData;
using mmfx::Modulator;
using mmfx::Chain;

namespace {
int typeOf(GrimoireProcessor& p, int slot) {
  return juce::roundToInt(p.apvts.getRawParameterValue(params::modId(slot, "type"))->load());
}
float valOf(GrimoireProcessor& p, int slot, const char* w) {
  return p.apvts.getRawParameterValue(params::modId(slot, w))->load();
}
// Destination menu groups, by parameter id.
juce::String groupOf(const juce::String& id) {
  if (id == "in_gain" || id == "out_gain") return "Main";
  if (id.endsWith("_mix")) return "Module mix";
  if (id.startsWith("drv")) return "Erosion";
  if (id.startsWith("flt")) return "Magma";
  if (id.startsWith("wrp")) return "Morphic";
  if (id.startsWith("rng")) return "Plangent";
  if (id.startsWith("sed")) return "Sediment";
  if (id.startsWith("smp")) return "Sampler";
  if (id.startsWith("mod")) return "Mod " + id.substring(3, 4);
  return "Other";
}
}  // namespace

juce::Colour ModPanel::slotColour(int s) {
  // The first four, then four more around the colour wheel (same as Recursive Mod).
  static const juce::uint32 c[] = { 0xff7fe3a0, 0xff5fd3e8, 0xffb59aff, 0xffffa64d,
                                    0xffff6b6b, 0xffe8d75a, 0xffff7fc8, 0xff6f9bff };
  return juce::Colour(c[juce::jlimit(0, 7, s)]);
}

// ---- Scope ------------------------------------------------------------------------

double ModScope::windowSeconds(GrimoireProcessor& p) {
  static const double w[] = { 0.5, 1.0, 2.0, 4.0, 8.0, 16.0 };
  return w[juce::jlimit(0, 5, int(p.apvts.state.getProperty("modView", 2)))];
}

void ModScope::mouseDown(const juce::MouseEvent&) {
  const int v = (int(proc.apvts.state.getProperty("modView", 2)) + 1) % 6;
  proc.apvts.state.setProperty("modView", v, nullptr);
  if (auto* parent = getParentComponent()) parent->repaint();
}

void ModScope::paint(juce::Graphics& g) {
  auto r = getLocalBounds().toFloat();
  g.setColour(theme::screen);
  g.fillRoundedRectangle(r, 4.0f);
  const int type = typeOf(proc, slot);
  const bool bip = Modulator::bipolar(type);           // how the history is stored
  const bool bipOut = valOf(proc, slot, "bip") > 0.5f;  // the Unipolar / Bipolar switch: where "no change" sits
  auto pr = r.reduced(4.0f, 5.0f);
  g.setColour(theme::grid);
  g.drawHorizontalLine(int(bipOut ? pr.getCentreY() : pr.getBottom()), pr.getX(), pr.getRight());
  if (bipOut) { g.drawHorizontalLine(int(pr.getY()), pr.getX(), pr.getRight()); g.drawHorizontalLine(int(pr.getBottom()), pr.getX(), pr.getRight()); }
  auto& mod = proc.modulator(slot);
  const double secs = windowSeconds(proc);
  const int count = std::min(Modulator::kHist - 1, int(secs / Modulator::kHistStep));
  const int end = mod.histPos.load(std::memory_order_acquire);
  juce::Path path;
  for (int i = 0; i < count; ++i) {
    const int idx = (end - count + i + Modulator::kHist * 4) % Modulator::kHist;
    float v = mod.hist[idx].load(std::memory_order_relaxed);
    if (bip) v = 0.5f + 0.5f * v;
    const float x = pr.getX() + pr.getWidth() * float(i) / float(std::max(1, count - 1));
    const float y = pr.getBottom() - pr.getHeight() * juce::jlimit(0.0f, 1.0f, v);
    if (i == 0) path.startNewSubPath(x, y); else path.lineTo(x, y);
  }
  if (type != Modulator::OFF) theme::glowStroke(g, path, ModPanel::slotColour(slot), 1.4f);
  g.setColour(theme::dim);
  g.setFont(juce::FontOptions(10.0f));
  g.drawText(juce::String(secs, secs < 1.0 ? 1 : 0) + " s", r.reduced(6.0f, 3.0f), juce::Justification::topRight);
  if (type == Modulator::OFF) {
    g.setFont(juce::FontOptions(13.0f));
    g.drawText("Empty slot: pick a type above", r, juce::Justification::centred);
  }
}

// ---- Shape editor -----------------------------------------------------------------------

ShapeEditor::ShapeEditor(GrimoireProcessor& p, int s) : proc(p), slot(s) {
  setTooltip("Draw the curve: double-click to add a point (or delete one), drag points to move them (Shift = fine, "
             "Ctrl = only sideways, Alt = only up/down). Drag a line between points up or down to bend it; "
             "Ctrl-click a line to make it straight. The first and last points share their level (a seamless loop).");
}

int ShapeEditor::gridLines() const {
  static const int n[] = { 2, 4, 8, 16, 32 };
  return n[juce::jlimit(0, 4, juce::roundToInt(valOf(proc, slot, "grid")))];
}
bool ShapeEditor::snapOn() const { return valOf(proc, slot, "snap") > 0.5f; }

juce::Point<float> ShapeEditor::toScreen(float x, float y) const {
  auto p = plot();
  return { p.getX() + x * p.getWidth(), p.getBottom() - y * p.getHeight() };
}
juce::Point<float> ShapeEditor::toModel(juce::Point<float> s) const {
  auto p = plot();
  return { (s.x - p.getX()) / p.getWidth(), (p.getBottom() - s.y) / p.getHeight() };
}

int ShapeEditor::nodeAt(juce::Point<float> s) const {
  const auto& d = proc.getModData(slot);
  for (int i = d.nodeCount - 1; i >= 0; --i)
    if (toScreen(d.nodes[i].x, d.nodes[i].y).getDistanceFrom(s) <= 7.0f) return i;
  return -1;
}

int ShapeEditor::segmentAt(juce::Point<float> s) const {
  const auto& d = proc.getModData(slot);
  const auto m = toModel(s);
  for (int i = 0; i + 1 < d.nodeCount; ++i)
    if (m.x >= d.nodes[i].x && m.x <= d.nodes[i + 1].x) {
      const float y = d.shapeAt(m.x);
      if (std::abs(toScreen(m.x, y).y - s.y) <= 10.0f) return i;
      return -1;
    }
  return -1;
}

void ShapeEditor::paint(juce::Graphics& g) {
  auto r = getLocalBounds().toFloat();
  g.setColour(theme::screen);
  g.fillRoundedRectangle(r, 4.0f);
  auto p = plot();
  const int gl = gridLines();
  g.setColour(theme::grid);
  for (int i = 1; i < gl; ++i) g.drawVerticalLine(int(p.getX() + p.getWidth() * float(i) / float(gl)), p.getY(), p.getBottom());
  for (int i = 1; i < 4; ++i) g.drawHorizontalLine(int(p.getY() + p.getHeight() * float(i) / 4.0f), p.getX(), p.getRight());
  const auto& d = proc.getModData(slot);
  const auto col = ModPanel::slotColour(slot);
  juce::Path curve, fill;
  const int steps = int(p.getWidth());
  for (int i = 0; i <= steps; ++i) {
    const float x = float(i) / float(steps);
    const auto pt = toScreen(x, d.shapeAt(x));
    if (i == 0) { curve.startNewSubPath(pt); fill.startNewSubPath(p.getX(), p.getBottom()); }
    else curve.lineTo(pt);
    fill.lineTo(pt);
  }
  fill.lineTo(p.getRight(), p.getBottom());
  fill.closeSubPath();
  g.setColour(col.withAlpha(0.10f));
  g.fillPath(fill);
  theme::glowStroke(g, curve, col, 1.5f);
  for (int i = 0; i < d.nodeCount; ++i) {
    const auto pt = toScreen(d.nodes[i].x, d.nodes[i].y);
    g.setColour(i == dragNode ? theme::text : col);
    g.fillEllipse(juce::Rectangle<float>(8.0f, 8.0f).withCentre(pt));
    g.setColour(theme::screen);
    g.fillEllipse(juce::Rectangle<float>(3.0f, 3.0f).withCentre(pt));
  }
  // Where it plays now.
  if (typeOf(proc, slot) == Modulator::SHAPE) {
    const float ph = proc.modulator(slot).shownPhase.load();
    const auto pt = toScreen(ph, d.shapeAt(ph));
    g.setColour(theme::text.withAlpha(0.35f));
    g.drawVerticalLine(int(pt.x), p.getY(), p.getBottom());
    g.setColour(theme::text);
    g.fillEllipse(juce::Rectangle<float>(6.0f, 6.0f).withCentre(pt));
  }
}

void ShapeEditor::mouseDown(const juce::MouseEvent& e) {
  before = proc.getModData(slot);
  start = before;
  changed = false;
  grab = e.position;
  dragNode = nodeAt(e.position);
  dragSeg = dragNode < 0 ? segmentAt(e.position) : -1;
  if (dragSeg >= 0 && (e.mods.isCtrlDown() || e.mods.isCommandDown())) {  // straighten
    auto d = start;
    d.nodes[dragSeg].curve = 0.0f;
    proc.setModData(slot, d);
    proc.commitModData(slot, before, "Straighten curve");
    dragSeg = -1;
  }
  repaint();
}

void ShapeEditor::mouseDrag(const juce::MouseEvent& e) {
  auto d = start;
  if (dragNode >= 0) {
    const bool fine = e.mods.isShiftDown();
    const bool onlyX = e.mods.isCtrlDown() || e.mods.isCommandDown();
    const bool onlyY = e.mods.isAltDown();
    auto delta = toModel(e.position) - toModel(grab);
    if (fine) delta *= 0.2f;
    auto& n = d.nodes[dragNode];
    const bool first = dragNode == 0, last = dragNode == d.nodeCount - 1;
    if (!onlyY && !first && !last) {
      float x = start.nodes[dragNode].x + delta.x;
      const float lo = d.nodes[dragNode - 1].x, hi = d.nodes[dragNode + 1].x;
      if (snapOn() && !fine) {  // pulled onto nearby grid lines
        const float gx = std::round(x * float(gridLines())) / float(gridLines());
        if (std::abs((gx - x) * plot().getWidth()) < 6.0f) x = gx;
      }
      n.x = juce::jlimit(lo, hi, x);
    }
    if (!onlyX) {
      n.y = juce::jlimit(0.0f, 1.0f, start.nodes[dragNode].y + delta.y);
      if (first) d.nodes[d.nodeCount - 1].y = n.y;  // the ends share their level
      if (last) d.nodes[0].y = n.y;
    }
  } else if (dragSeg >= 0) {
    const float up = (grab.y - e.position.y) / plot().getHeight();
    const bool rising = d.nodes[dragSeg + 1].y >= d.nodes[dragSeg].y;
    d.nodes[dragSeg].curve = juce::jlimit(-1.0f, 1.0f, start.nodes[dragSeg].curve + (rising ? -2.0f : 2.0f) * up);
  } else {
    return;
  }
  changed = true;
  proc.previewModData(slot, d);
  repaint();
}

void ShapeEditor::mouseUp(const juce::MouseEvent&) {
  if (changed) proc.commitModData(slot, before, dragNode >= 0 ? "Move point" : "Bend curve");
  dragNode = dragSeg = -1;
  changed = false;
  repaint();
}

void ShapeEditor::mouseDoubleClick(const juce::MouseEvent& e) {
  auto d = proc.getModData(slot);
  const auto bef = d;
  const int n = nodeAt(e.position);
  if (n > 0 && n < d.nodeCount - 1) {  // delete (not the ends)
    for (int i = n; i + 1 < d.nodeCount; ++i) d.nodes[i] = d.nodes[i + 1];
    --d.nodeCount;
    proc.setModData(slot, d);
    proc.commitModData(slot, bef, "Delete point");
  } else if (n < 0 && d.nodeCount < ModData::kMaxNodes) {
    auto m = toModel(e.position);
    m.x = juce::jlimit(0.001f, 0.999f, m.x);
    m.y = juce::jlimit(0.0f, 1.0f, m.y);
    if (snapOn()) {
      m.x = juce::jlimit(0.001f, 0.999f, std::round(m.x * float(gridLines())) / float(gridLines()));
      m.y = std::round(m.y * 8.0f) / 8.0f;
    }
    d.nodes[d.nodeCount++] = { m.x, m.y, 0.0f };
    d.sortNodes();
    proc.setModData(slot, d);
    proc.commitModData(slot, bef, "Add point");
  }
  dragNode = dragSeg = -1;
  changed = false;
  repaint();
}

// ---- Step editor --------------------------------------------------------------------------

StepEditor::StepEditor(GrimoireProcessor& p, int s) : proc(p), slot(s) {
  setTooltip("Click or drag to set the steps. Ctrl-click = 0%. Shift + Ctrl-click = reset all. Shift-drag = move all "
             "steps up/down together. Alt-drag = draw a ramp; Shift + Alt-drag = mirrored ramps at both ends.");
}

int StepEditor::steps() const { return juce::jlimit(1, ModData::kMaxSteps, juce::roundToInt(valOf(proc, slot, "steps"))); }

int StepEditor::stepAt(float x) const {
  auto p = plot();
  return juce::jlimit(0, steps() - 1, int((x - p.getX()) / p.getWidth() * float(steps())));
}

float StepEditor::levelAt(float y) const {
  auto p = plot();
  float v = juce::jlimit(0.0f, 1.0f, (p.getBottom() - y) / p.getHeight());
  if (valOf(proc, slot, "snap") > 0.5f) v = std::round(v * 12.0f) / 12.0f;
  return v;
}

void StepEditor::paint(juce::Graphics& g) {
  auto r = getLocalBounds().toFloat();
  g.setColour(theme::screen);
  g.fillRoundedRectangle(r, 4.0f);
  auto p = plot();
  const int n = steps();
  const auto& d = proc.getModData(slot);
  const auto col = ModPanel::slotColour(slot);
  const bool live = typeOf(proc, slot) == Modulator::STEP;
  const int now = live ? juce::jlimit(0, n - 1, int(proc.modulator(slot).shownPhase.load() * float(n))) : -1;
  g.setColour(theme::grid);
  for (int i = 1; i < 4; ++i) g.drawHorizontalLine(int(p.getY() + p.getHeight() * float(i) / 4.0f), p.getX(), p.getRight());
  const float w = p.getWidth() / float(n);
  for (int i = 0; i < n; ++i) {
    const float h = p.getHeight() * juce::jlimit(0.0f, 1.0f, d.steps[i]);
    auto bar = juce::Rectangle<float>(p.getX() + float(i) * w + 1.0f, p.getBottom() - h, std::max(1.0f, w - 2.0f), h);
    g.setColour(col.withAlpha(i == now ? 0.95f : (i % 4 == 0 ? 0.6f : 0.45f)));
    g.fillRect(bar);
    g.setColour(col.brighter(0.4f));
    g.fillRect(bar.withHeight(std::min(2.0f, h)));
  }
}

void StepEditor::mouseDown(const juce::MouseEvent& e) {
  before = proc.getModData(slot);
  start = before;
  changed = false;
  from = e.position;
  lastStep = -1;
  const bool ctrl = e.mods.isCtrlDown() || e.mods.isCommandDown();
  if (ctrl && e.mods.isShiftDown()) {  // reset all
    auto d = start;
    for (auto& v : d.steps) v = 0.0f;
    proc.setModData(slot, d);
    proc.commitModData(slot, before, "Reset steps");
    mode = -1;
    repaint();
    return;
  }
  if (ctrl) {
    auto d = start;
    d.steps[stepAt(e.position.x)] = 0.0f;
    proc.setModData(slot, d);
    proc.commitModData(slot, before, "Step to 0");
    mode = -1;
    repaint();
    return;
  }
  mode = e.mods.isAltDown() ? (e.mods.isShiftDown() ? 3 : 2) : (e.mods.isShiftDown() ? 1 : 0);
  apply(e);
}

void StepEditor::mouseDrag(const juce::MouseEvent& e) { if (mode >= 0) apply(e); }

void StepEditor::apply(const juce::MouseEvent& e) {
  const int n = steps();
  auto d = (mode == 0) ? proc.getModData(slot) : start;
  if (mode == 0) {  // paint: every step the mouse passed over gets the level
    const int s = stepAt(e.position.x);
    const int a = lastStep < 0 ? s : std::min(lastStep, s), b = lastStep < 0 ? s : std::max(lastStep, s);
    for (int i = a; i <= b; ++i) d.steps[i] = levelAt(e.position.y);
    lastStep = s;
  } else if (mode == 1) {  // move all
    const float dv = (from.y - e.position.y) / plot().getHeight();
    for (int i = 0; i < n; ++i) d.steps[i] = juce::jlimit(0.0f, 1.0f, start.steps[i] + dv);
  } else {  // ramp (2) / mirrored ramps (3)
    const int s0 = stepAt(from.x), s1 = stepAt(e.position.x);
    const float v0 = levelAt(from.y), v1 = levelAt(e.position.y);
    const int a = std::min(s0, s1), b = std::max(s0, s1);
    for (int i = a; i <= b; ++i) {
      const float t = s1 == s0 ? 1.0f : float(i - s0) / float(s1 - s0);
      const float v = v0 + (v1 - v0) * t;
      d.steps[i] = v;
      if (mode == 3) d.steps[n - 1 - i] = v;
    }
  }
  changed = true;
  proc.previewModData(slot, d);
  repaint();
}

void StepEditor::mouseUp(const juce::MouseEvent&) {
  if (changed) proc.commitModData(slot, before, "Edit steps");
  changed = false;
}

// ---- One slot's editor ---------------------------------------------------------------------

ModKnob* ModSlotEditor::knob(const char* what, const char* name, bool bipolar) {
  auto k = std::make_unique<ModKnob>();
  const juce::String id = params::modId(slot, what);
  k->name = name;
  k->slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
  k->slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
  k->slider.setColour(juce::Slider::rotarySliderFillColourId, ModPanel::slotColour(slot));
  k->slider.setComponentID(id);
  k->att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, id, k->slider);
  if (auto* prm = proc.apvts.getParameter(id)) k->slider.setDoubleClickReturnValue(true, prm->convertFrom0to1(prm->getDefaultValue()));
  k->label.setJustificationType(juce::Justification::centredTop);
  k->label.setFont(juce::FontOptions(11.0f));
  k->label.setColour(juce::Label::textColourId, theme::text);
  k->label.setMinimumHorizontalScale(0.7f);
  auto* kp = k.get();
  k->slider.onValueChange = [kp] {
    kp->label.setText(kp->name + "\n" + kp->slider.getTextFromValue(kp->slider.getValue()), juce::dontSendNotification);
  };
  k->slider.onValueChange();
  const juce::String tip = params::tooltip(id);
  k->slider.setTooltip(tip);
  k->label.setTooltip(tip);
  juce::ignoreUnused(bipolar);
  addChildComponent(k->slider);
  addChildComponent(k->label);
  byWhat[what] = &k->slider;
  knobs.push_back(std::move(k));
  return knobs.back().get();
}

ModChoice* ModSlotEditor::choice(const char* what, const char* name) {
  auto c = std::make_unique<ModChoice>();
  const juce::String id = params::modId(slot, what);
  if (auto* prm = dynamic_cast<juce::AudioParameterChoice*>(proc.apvts.getParameter(id))) c->box.addItemList(prm->choices, 1);
  c->att = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc.apvts, id, c->box);
  c->label.setText(name, juce::dontSendNotification);
  c->label.setFont(juce::FontOptions(11.0f));
  c->label.setColour(juce::Label::textColourId, theme::dim);
  c->box.setTooltip(params::tooltip(id));
  addChildComponent(c->box);
  addChildComponent(c->label);
  byWhat[what] = &c->box;
  choices.push_back(std::move(c));
  return choices.back().get();
}

ModSlotEditor::ModSlotEditor(GrimoireProcessor& p, int s) : proc(p), slot(s), scope(p, s), shape(p, s), step(p, s) {
  choice("type", "Type");
  choice("sync", "Timing");
  choice("wave", "Waveform");
  choice("model", "Model");
  choice("oneshot", "Mode");
  choice("grid", "Grid");
  choice("slope", "Slope");
  knob("rate", "Rate");
  knob("note", "Rate");  // synced Rate: the same knob, stepping through note values
  knob("shape", "Shape");
  knob("phase", "Phase");
  knob("atk", "Attack");
  knob("rel", "Release");
  knob("thresh", "Threshold");
  knob("gain", "Gain", true);
  knob("speed", "Speed");
  knob("curve", "Curve", true);
  knob("skew", "Skew", true);
  knob("steps", "Steps");
  knob("slamt", "Slope amt");
  knob("macro", "Macro");
  scope.setTooltip("The modulator's output. Click to show more or less time (all modulators follow).");
  addChildComponent(scope);
  addChildComponent(shape);
  addChildComponent(step);
  for (auto* t : { &rndph, &snap, &retrig }) {
    t->setColour(juce::ToggleButton::tickColourId, ModPanel::slotColour(slot));
    addChildComponent(*t);
  }
  aRnd = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.apvts, params::modId(slot, "rndph"), rndph);
  aSnap = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.apvts, params::modId(slot, "snap"), snap);
  rndph.setTooltip(params::tooltip("mod_rndph"));
  aRetrig = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.apvts, params::modId(slot, "retrig"), retrig);
  retrig.setTooltip(params::tooltip("mod_retrig"));
  polBtn.setClickingTogglesState(true);
  polBtn.setTooltip(params::tooltip("mod_bip"));
  polBtn.setColour(juce::TextButton::buttonColourId, theme::screen);
  polBtn.setColour(juce::TextButton::buttonOnColourId, theme::screen);
  polBtn.setColour(juce::TextButton::textColourOffId, ModPanel::slotColour(slot));
  polBtn.setColour(juce::TextButton::textColourOnId, ModPanel::slotColour(slot));
  polBtn.onStateChange = [this] {
    const juce::String t = polBtn.getToggleState() ? "BIPOLAR" : "UNIPOLAR";
    if (polBtn.getButtonText() != t) polBtn.setButtonText(t);
  };
  aPol = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.apvts, params::modId(slot, "bip"), polBtn);
  polBtn.setButtonText(polBtn.getToggleState() ? "BIPOLAR" : "UNIPOLAR");
  addChildComponent(polBtn);
  snap.setTooltip(params::tooltip("mod_snap"));
  for (auto* b : { &presetBtn, &revBtn, &leftBtn, &rightBtn }) addChildComponent(*b);
  presetBtn.setTooltip("Start from a ready-made curve: ADSR, Ramp Down, Ramp Up, Ducker, Swell, Sweep, Bowl or Flat.");
  presetBtn.onClick = [this] {
    juce::PopupMenu m;
    for (int i = 0; i < ModData::kPresets; ++i) m.addItem(i + 1, ModData::presetName(i));
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&presetBtn), [this](int r) {
      if (r <= 0) return;
      auto d = proc.getModData(slot);
      const auto bef = d;
      d.setPreset(r - 1);
      proc.setModData(slot, d);
      proc.commitModData(slot, bef, juce::String("Curve: ") + ModData::presetName(r - 1));
      shape.repaint();
    });
  };
  auto stepEdit = [this](const char* name, std::function<void(ModData&, int)> fn) {
    auto d = proc.getModData(slot);
    const auto bef = d;
    fn(d, juce::jlimit(1, ModData::kMaxSteps, juce::roundToInt(valOf(proc, slot, "steps"))));
    proc.setModData(slot, d);
    proc.commitModData(slot, bef, name);
    step.repaint();
  };
  revBtn.setTooltip("Reverse the order of the steps.");
  leftBtn.setTooltip("Shift the pattern one step to the left.");
  rightBtn.setTooltip("Shift the pattern one step to the right.");
  revBtn.onClick = [stepEdit] { stepEdit("Reverse steps", [](ModData& d, int n) { std::reverse(d.steps, d.steps + n); }); };
  leftBtn.onClick = [stepEdit] { stepEdit("Shift steps", [](ModData& d, int n) { std::rotate(d.steps, d.steps + 1, d.steps + n); }); };
  rightBtn.onClick = [stepEdit] { stepEdit("Shift steps", [](ModData& d, int n) { std::rotate(d.steps, d.steps + n - 1, d.steps + n); }); };
  // v1.3: randomize the steps. Free = any level; Walk = each step wanders from the last; Gates = on / off with
  // accents; Melodic = 12 levels (like notes), mostly small moves with the odd leap and repeat. Snap rounds all to 12.
  rndAlgo.addItemList({ "Free", "Walk", "Gates", "Melodic" }, 1);
  rndAlgo.setSelectedId(1, juce::dontSendNotification);
  rndAlgo.setTooltip("How Random picks the steps: Free = any level, Walk = wanders from step to step, Gates = on / off "
                     "with accents, Melodic = 12 note-like levels with small moves and the odd leap.");
  rndBtn.setTooltip("Randomize the steps (one undo step). The menu below picks how.");
  addChildComponent(rndBtn);
  addChildComponent(rndAlgo);
  rndBtn.onClick = [this, stepEdit] {
    const int algo = rndAlgo.getSelectedId() - 1;
    const bool snapOn = valOf(proc, slot, "snap") > 0.5f;
    stepEdit("Randomize steps", [algo, snapOn](ModData& d, int n) {
      auto& rnd = juce::Random::getSystemRandom();
      float v = rnd.nextFloat();
      int note = rnd.nextInt(13);
      for (int i = 0; i < n; ++i) {
        switch (algo) {
          case 1: v = juce::jlimit(0.0f, 1.0f, v + (rnd.nextFloat() * 2.0f - 1.0f) * 0.28f); break;
          case 2: v = rnd.nextFloat() < 0.5f ? 0.0f : (rnd.nextFloat() < 0.3f ? 1.0f : 0.6f); break;
          case 3: {
            const float r = rnd.nextFloat();
            if (r < 0.2f) {}                                                   // repeat
            else if (r < 0.8f) note += rnd.nextBool() ? (1 + rnd.nextInt(2)) : -(1 + rnd.nextInt(2));  // step
            else note = rnd.nextInt(13);                                        // leap
            note = juce::jlimit(0, 12, note);
            v = float(note) / 12.0f;
            break;
          }
          default: v = rnd.nextFloat(); break;
        }
        d.steps[i] = snapOn ? std::round(v * 12.0f) / 12.0f : v;
      }
    });
  };
  startTimerHz(30);
}

void ModSlotEditor::paint(juce::Graphics& g) {
  if (shownType == Modulator::MACRO) {
    g.setColour(theme::dim);
    g.setFont(juce::FontOptions(12.0f));
    g.drawFittedText("Route the Macro to as many targets as you like: right-click any knob and pick this Mod, or use the "
                     "matrix below. Then this one knob moves them all.",
                     getLocalBounds().withTrimmedTop(getHeight() - 60).reduced(8, 0), juce::Justification::centred, 3);
  }
}

void ModSlotEditor::timerCallback() {
  const int t = typeOf(proc, slot);
  const int sy = juce::roundToInt(valOf(proc, slot, "sync"));
  if (t != shownType || sy != shownSync) { shownType = t; shownSync = sy; layoutForType(); repaint(); }
  if (scope.isVisible()) scope.repaint();
  if (shape.isVisible() && t == Modulator::SHAPE) shape.repaint();
  if (step.isVisible() && t == Modulator::STEP) step.repaint();
}

void ModSlotEditor::resized() { layoutForType(); }

void ModSlotEditor::layoutForType() {
  for (auto* c : visibleNow) c->setVisible(false);
  visibleNow.clear();
  auto show = [this](juce::Component& c, juce::Rectangle<int> b) { c.setBounds(b); c.setVisible(true); visibleNow.push_back(&c); };
  auto showChoice = [&](const char* what, juce::Rectangle<int> b) {
    for (auto& c : choices)
      if (&c->box == byWhat[what]) { show(c->label, b.removeFromTop(14)); show(c->box, b.removeFromTop(24)); }
  };
  auto showKnob = [&](const char* what, juce::Rectangle<int> b) {
    for (auto& k : knobs)
      if (&k->slider == byWhat[what]) {
        show(k->label, b.removeFromBottom(28));
        show(k->slider, b.withSizeKeepingCentre(std::min(b.getWidth(), b.getHeight()), std::min(b.getWidth(), b.getHeight())));
      }
  };
  const int type = shownType < 0 ? typeOf(proc, slot) : shownType;
  const bool sync = juce::roundToInt(valOf(proc, slot, "sync")) == 1;
  auto r = getLocalBounds();
  // Type | Timing. When synced, the Rate knob steps through note values instead (same place).
  const char* rateKnob = sync ? "note" : "rate";
  {
    auto row = r.removeFromTop(40);
    const bool timed = type == Modulator::LFO || type == Modulator::AD || type == Modulator::SHAPE || type == Modulator::STEP;
    showChoice("type", row.removeFromLeft(timed ? 158 : 196));
    row.removeFromLeft(10);
    if (timed) showChoice("sync", row.removeFromLeft(90));
    if (timed) { row.removeFromLeft(8); show(retrig, row.withTrimmedTop(14).withHeight(24)); }
  }
  r.removeFromTop(6);
  // The picture: a drawn curve / steps (with the output under it), or the output.
  if (type == Modulator::SHAPE || type == Modulator::STEP) {
    show(type == Modulator::SHAPE ? (juce::Component&)shape : (juce::Component&)step, r.removeFromTop(150));
    r.removeFromTop(4);
    show(scope, r.removeFromTop(42));
  } else {
    show(scope, r.removeFromTop(type == Modulator::MACRO ? 110 : 160));
  }
  if (type != Modulator::OFF) {  // Unipolar / Bipolar, in the corner of the picture
    const auto sb = scope.getBounds();
    show(polBtn, juce::Rectangle<int>(sb.getX() + 5, sb.getY() + 5, 76, 18));
    polBtn.toFront(false);
  }
  r.removeFromTop(8);
  if (type == Modulator::OFF) return;
  const int kw = r.getWidth() / 5;
  auto knobRow = [&](std::initializer_list<const char*> list, juce::Rectangle<int> row) {
    for (const char* w : list) { showKnob(w, row.removeFromLeft(kw).reduced(2, 0)); }
  };
  const int kh = 86;
  switch (type) {
    case Modulator::LFO: {
      auto row = r.removeFromTop(40);
      showChoice("wave", row.removeFromLeft(150));
      r.removeFromTop(6);
      knobRow({ rateKnob, "shape", "phase" }, r.removeFromTop(kh));
      break;
    }
    case Modulator::ENV: knobRow({ "atk", "rel", "thresh", "gain" }, r.removeFromTop(kh)); break;
    case Modulator::RANDOM: {
      auto row = r.removeFromTop(40);
      showChoice("model", row.removeFromLeft(150));
      r.removeFromTop(6);
      knobRow({ "speed" }, r.removeFromTop(kh));
      break;
    }
    case Modulator::AD:
      knobRow({ rateKnob, "curve", "skew", "phase" }, r.removeFromTop(kh));
      break;
    case Modulator::SHAPE: {
      auto row = r.removeFromTop(40);
      showChoice("oneshot", row.removeFromLeft(110));
      row.removeFromLeft(8);
      showChoice("grid", row.removeFromLeft(70));
      row.removeFromLeft(8);
      show(presetBtn, row.withTrimmedTop(14).withHeight(24));
      r.removeFromTop(4);
      auto t = r.removeFromTop(24);
      show(snap, t.removeFromLeft(100));
      t.removeFromLeft(8);
      show(rndph, t.removeFromLeft(150));
      r.removeFromTop(4);
      knobRow({ rateKnob, "phase" }, r.removeFromTop(kh));
      break;
    }
    case Modulator::STEP: {
      auto row = r.removeFromTop(40);
      showChoice("slope", row.removeFromLeft(140));
      r.removeFromTop(4);
      auto t = r.removeFromTop(24);
      const int bw = (t.getWidth() - 3 * 6) / 4;
      show(revBtn, t.removeFromLeft(bw)); t.removeFromLeft(6);
      show(leftBtn, t.removeFromLeft(bw)); t.removeFromLeft(6);
      show(rightBtn, t.removeFromLeft(bw)); t.removeFromLeft(6);
      show(snap, t);
      r.removeFromTop(4);
      {
        auto kr = r.removeFromTop(kh);
        knobRow({ "steps", rateKnob, "slamt" }, kr);
        auto col = kr.removeFromLeft(3 * kw) , rest = kr;  // the 4th column: Random + its algorithm
        juce::ignoreUnused(col);
        rest = rest.reduced(4, 0).withTrimmedTop(10);
        show(rndBtn, rest.removeFromTop(26));
        rest.removeFromTop(6);
        show(rndAlgo, rest.removeFromTop(24));
      }
      break;
    }
    case Modulator::MACRO: {
      auto b = r.removeFromTop(150).withSizeKeepingCentre(130, 150);
      showKnob("macro", b);
      break;
    }
    default: break;
  }
}

// ---- Panel ----------------------------------------------------------------------------------

// Targets in sub-menus: Main, Module mix, then one per slot in chain order ("2  Morphic"), then the
// sampler and the modulators. A slot shows the knobs of the module it holds now (its own copy).
void ModPanel::buildTargetMenu(juce::ComboBox& box, int row, int selectedId) {
  const auto& dests = params::modDestinations();
  // The caller may pass the id (a parameter listener can run before the raw value is updated).
  if (selectedId < 0) selectedId = juce::roundToInt(proc.apvts.getRawParameterValue(params::rowId(row, "dst"))->load()) + 1;
  auto* root = box.getRootMenu();
  root->clear();
  root->addItem(1, "None");
  const auto order = proc.getOrder();
  auto posOf = [&order](int slot) { return int(std::find(order.begin(), order.end(), slot) - order.begin()); };
  juce::StringArray groups;
  std::vector<juce::PopupMenu> subs;
  auto add = [&](const juce::String& g, int itemId, const juce::String& text) {
    if (!groups.contains(g)) { groups.add(g); subs.emplace_back(); }
    subs[size_t(groups.indexOf(g))].addItem(itemId, text, true, itemId == selectedId);
  };
  // Fixed group order: Main, Module mix, the 5 slots by position, then the rest as they come.
  groups.add("Main"); subs.emplace_back();
  groups.add("Module mix"); subs.emplace_back();
  for (int pos = 0; pos < Chain::kSlots; ++pos) {
    groups.add(juce::String(pos + 1) + "  " + Chain::moduleName(proc.slotType(order[size_t(pos)])));
    subs.emplace_back();
  }
  for (size_t i = 0; i < dests.size(); ++i) {
    const juce::String& d = dests[i];
    const int itemId = int(i) + 2;
    const juce::String base = params::baseParamId(d);
    const int type = params::typeOfParam(base);
    if (d.endsWith("_mix") && type >= 0) {  // a slot's dry/wet (slot = the prefix's own slot)
      const int slot = type, pos = posOf(slot);
      add("Module mix", itemId, juce::String(pos + 1) + "  " + Chain::moduleName(proc.slotType(slot)) + " mix");
      continue;
    }
    if (type >= 0) {
      // Which slot owns this id, and is that slot holding this type now?
      int owner = -1;
      for (int sl = 0; sl < Chain::kSlots; ++sl)
        if (params::slotParamId(sl, type, base) == d && proc.slotType(sl) == type) { owner = sl; break; }
      if (owner < 0) {
        if (itemId == selectedId) {  // keep showing an old choice
          auto* prm = proc.apvts.getParameter(d);
          add("Not in the chain", itemId, prm ? prm->getName(64) : d);
        }
        continue;
      }
      auto* prm = proc.apvts.getParameter(d);
      juce::String text = prm ? prm->getName(64) : d;
      if (text.startsWith("Slot ")) text = text.fromFirstOccurrenceOf(" ", false, false).fromFirstOccurrenceOf(" ", false, false);
      const juce::String typeName = Chain::moduleName(type);
      if (text.startsWith(typeName + " ")) text = text.substring(typeName.length() + 1);
      add(juce::String(posOf(owner) + 1) + "  " + typeName, itemId, text);
      continue;
    }
    const juce::String g = groupOf(d);
    if (edition::kCore && g == "Sampler") continue;  // Recursive Core has no sampler
    auto* prm = proc.apvts.getParameter(d);
    add(g, itemId, prm ? prm->getName(64) : d);
  }
  for (int gi = 0; gi < groups.size(); ++gi)
    if (subs[size_t(gi)].getNumItems() > 0) root->addSubMenu(groups[gi], subs[size_t(gi)]);
  box.setSelectedId(selectedId, juce::dontSendNotification);
}

ModPanel::ModPanel(GrimoireProcessor& p) : proc(p) {
  menuTypesVersion = p.typesVersion.load();
  menuOrder = p.getOrder();
  for (int r = 0; r < GrimoireProcessor::kRows; ++r) {
    auto row = std::make_unique<Row>();
    const juce::String src = params::rowId(r, "src"), dst = params::rowId(r, "dst"), amt = params::rowId(r, "amt");
    row->src.addItem("-", 1);
    for (int m = 0; m < GrimoireProcessor::kMods; ++m) row->src.addItem("Mod " + juce::String(m + 1), m + 2);
    buildTargetMenu(row->dst, r);
    row->dst.setTextWhenNothingSelected("None");
    row->amt.setSliderStyle(juce::Slider::LinearBar);
    row->amt.setColour(juce::Slider::textBoxTextColourId, theme::text);
    row->amt.setTextBoxIsEditable(false);
    row->amt.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    row->amt.setDoubleClickReturnValue(true, 0.5);
    row->amt.setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
    row->aSrc = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc.apvts, src, row->src);
    {
      auto* box = &row->dst;
      row->aDst = std::make_unique<juce::ParameterAttachment>(
          *proc.apvts.getParameter(dst),
          [this, box, r](float v) {
            const int id = juce::roundToInt(v) + 1;
            if (box->indexOfItemId(id) < 0) buildTargetMenu(*box, r, id);  // e.g. a target in a slot that changed type
            else box->setSelectedId(id, juce::dontSendNotification);
          }, nullptr);
      auto* att = row->aDst.get();
      box->onChange = [box, att] {
        if (box->getSelectedId() > 0) att->setValueAsCompleteGesture(float(box->getSelectedId() - 1));
      };
      att->sendInitialUpdate();
    }
    row->aAmt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, amt, row->amt);
    row->src.setTooltip(params::tooltip("mm_src"));
    row->dst.setTooltip(params::tooltip("mm_dst"));
    row->amt.setTooltip(params::tooltip("mm_amt"));
    for (juce::Component* c : { (juce::Component*)&row->src, (juce::Component*)&row->dst, (juce::Component*)&row->amt })
      matrixList.addAndMakeVisible(*c);
    rows[size_t(r)] = std::move(row);
  }
  matrixView.setViewedComponent(&matrixList, false);
  matrixView.setScrollBarsShown(true, false);
  matrixView.setScrollBarThickness(8);
  matrixView.getVerticalScrollBar().setColour(juce::ScrollBar::thumbColourId, theme::accent(5));  // the sampler's green
  matrixView.setSingleStepSizes(0, 28);
  addAndMakeVisible(matrixView);
  selectSlot(int(proc.apvts.state.getProperty("modSlot", 0)));
  startTimerHz(30);
}

void ModPanel::selectSlot(int s) {
  current = juce::jlimit(0, GrimoireProcessor::kMods - 1, s);
  proc.apvts.state.setProperty("modSlot", current, nullptr);
  editor = std::make_unique<ModSlotEditor>(proc, current);
  addAndMakeVisible(*editor);
  resized();
  repaint();
}

juce::Rectangle<int> ModPanel::tabArea(int s) const {
  // Two rows of four (Mod 1-4 on top, 5-8 below).
  constexpr int perRow = 4, gap = 6, vgap = 5;
  const int w = (tabsArea.getWidth() - (perRow - 1) * gap) / perRow;
  const int h = (tabsArea.getHeight() - vgap) / 2;
  return { tabsArea.getX() + (s % perRow) * (w + gap), tabsArea.getY() + (s / perRow) * (h + vgap), w, h };
}

void ModPanel::mouseDown(const juce::MouseEvent& e) {
  for (int s = 0; s < GrimoireProcessor::kMods; ++s)
    if (tabArea(s).contains(e.getPosition())) { if (s != current) selectSlot(s); return; }
}

void ModPanel::timerCallback() {
  if (proc.typesVersion.load() != menuTypesVersion || proc.getOrder() != menuOrder) {
    menuTypesVersion = proc.typesVersion.load();
    menuOrder = proc.getOrder();
    for (int r = 0; r < GrimoireProcessor::kRows; ++r) buildTargetMenu(rows[size_t(r)]->dst, r);
  }
  for (int s = 0; s < GrimoireProcessor::kMods; ++s) {
    float v = proc.modulator(s).value();
    if (Modulator::bipolar(typeOf(proc, s))) v = 0.5f + 0.5f * v;
    if (typeOf(proc, s) == Modulator::OFF) v = 0.0f;
    meter[size_t(s)] = v;
  }
  repaint(tabsArea);
  for (int r = 0; r < GrimoireProcessor::kRows; ++r) {  // amount bar in the colour of its source
    auto& row = *rows[size_t(r)];
    const int src = row.src.getSelectedId() - 1;
    const auto c = src >= 1 ? slotColour(src - 1) : theme::dim;
    if (row.amt.findColour(juce::Slider::trackColourId) != c.withAlpha(0.7f)) {
      row.amt.setColour(juce::Slider::trackColourId, c.withAlpha(0.7f));
      row.amt.repaint();
    }
  }
}

void ModPanel::paint(juce::Graphics& g) {
  auto r = getLocalBounds().toFloat();
  g.setColour(theme::panel.withAlpha(0.9f));
  g.fillRoundedRectangle(r, 10.0f);
  g.setColour(theme::brass.withAlpha(0.3f));
  g.drawRoundedRectangle(r.reduced(0.5f), 10.0f, 1.0f);
  g.setColour(theme::brass);
  g.fillRoundedRectangle(r.withWidth(3.0f).reduced(0.0f, 12.0f), 1.5f);
  g.setColour(theme::text);
  g.setFont(juce::FontOptions(20.0f, juce::Font::bold));
  g.drawText("MODULATION", 20, 10, 300, 26, juce::Justification::left);
  // Slot tabs: number, type and a live level bar.
  for (int s = 0; s < GrimoireProcessor::kMods; ++s) {
    auto a = tabArea(s).toFloat();
    const auto col = slotColour(s);
    const bool sel = s == current;
    const int type = typeOf(proc, s);
    g.setColour((sel ? theme::panel2 : theme::screen).withAlpha(0.95f));
    g.fillRoundedRectangle(a, 5.0f);
    g.setColour(sel ? col : theme::brassDark.withAlpha(0.6f));
    g.drawRoundedRectangle(a.reduced(0.5f), 5.0f, sel ? 1.6f : 1.0f);
    g.setColour(type == Modulator::OFF ? theme::dim : col);
    g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
    // One line: "MOD 1" on the left, the type on the right (two rows of tabs since v1.0.7).
    auto line = a.reduced(6.0f, 4.0f).removeFromTop(16.0f);
    g.drawText("MOD " + juce::String(s + 1), line, juce::Justification::left);
    g.setColour(type == Modulator::OFF ? theme::dim.withAlpha(0.6f) : theme::text);
    g.setFont(juce::FontOptions(10.0f));
    const juce::String tn = type == Modulator::ENV ? "Env" : type == Modulator::OFF ? "off" : juce::String(Modulator::typeName(type));
    g.drawFittedText(tn, line.withTrimmedLeft(40.0f).toNearestInt(), juce::Justification::right, 1, 0.8f);
    auto bar = juce::Rectangle<float>(a.getX() + 6.0f, a.getBottom() - 7.0f, a.getWidth() - 12.0f, 3.0f);
    g.setColour(theme::screen.brighter(0.1f));
    g.fillRoundedRectangle(bar, 1.5f);
    g.setColour(col);
    g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * juce::jlimit(0.0f, 1.0f, meter[size_t(s)])), 1.5f);
  }
  // Matrix header.
  g.setColour(theme::brass);
  g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
  auto h = matrixArea.toFloat().removeFromTop(18.0f);
  g.drawText("MOD MATRIX  (" + juce::String(GrimoireProcessor::kRows) + " rows, scroll)", h, juce::Justification::left);
  g.setColour(theme::dim);
  g.setFont(juce::FontOptions(10.5f));
  g.drawText("or right-click any knob", h, juce::Justification::right);
}

void ModPanel::MatrixList::paint(juce::Graphics& g) {
  g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
  for (int r = 0; r < GrimoireProcessor::kRows; ++r) {
    const auto line = juce::Rectangle<int>(0, r * (rowH + gap), numW, rowH);
    g.setColour(theme::dim);
    g.drawText(juce::String(r + 1), line, juce::Justification::centredRight);
  }
}

void ModPanel::resized() {
  auto r = getLocalBounds().reduced(14, 10);
  r.removeFromTop(32);
  tabsArea = r.removeFromTop(2 * 30 + 5);  // two rows of four tabs
  r.removeFromTop(10);
  const int rowH = matrixList.rowH, gap = matrixList.gap, shown = 8;  // 8 rows visible, the rest scroll
  matrixArea = r.removeFromBottom(18 + 6 + shown * (rowH + gap));
  r.removeFromBottom(10);
  if (editor) editor->setBounds(r);
  matrixView.setBounds(matrixArea.withTrimmedTop(24));
  matrixList.setSize(matrixView.getWidth() - matrixView.getScrollBarThickness() - 2, GrimoireProcessor::kRows * (rowH + gap));
  auto m = matrixList.getLocalBounds();
  for (auto& row : rows) {
    auto line = m.removeFromTop(rowH);
    m.removeFromTop(gap);
    line.removeFromLeft(matrixList.numW + 5);
    row->src.setBounds(line.removeFromLeft(70));
    line.removeFromLeft(5);
    row->amt.setBounds(line.removeFromRight(84));
    line.removeFromRight(5);
    row->dst.setBounds(line);
  }
}

// ---- Right-click modulation on any knob ---------------------------------------------------

GrimoireProcessor* ModSlider::processor() const {
  if (auto* v = findParentComponentOfClass<GrimoireView>()) return &v->processor();
  return nullptr;
}

int ModSlider::targetIndex() const {
  const auto& d = params::modDestinations();
  const auto id = getComponentID();
  if (id.isEmpty()) return -1;
  for (size_t i = 0; i < d.size(); ++i)
    if (d[i] == id) return int(i);
  return -1;
}

void ModSlider::hint(const juce::String& text) {
  if (auto* v = findParentComponentOfClass<GrimoireView>()) v->showHint(text);
}

// While right-dragging: the span the amount covers, drawn around the knob (see drawRotarySlider).
void ModSlider::showRange(GrimoireProcessor& p, int row, float amount) {
  const int src = juce::roundToInt(p.apvts.getRawParameterValue(params::rowId(row, "src"))->load());
  const int type = src >= 1 ? juce::roundToInt(p.apvts.getRawParameterValue(params::modId(src - 1, "type"))->load()) : 0;
  auto& props = getProperties();
  props.set("modRange", amount);
  props.set("modRangeBi", src >= 1 && p.apvts.getRawParameterValue(params::modId(src - 1, "bip"))->load() > 0.5f);
  juce::ignoreUnused(type);
  props.set("modRangeCol", int(ModPanel::slotColour(juce::jlimit(0, GrimoireProcessor::kMods - 1, src - 1)).getARGB()));
  repaint();
}

void ModSlider::mouseDown(const juce::MouseEvent& e) {
  if (e.mods.isPopupMenu() && isEnabled() && targetIndex() >= 0 && processor() != nullptr) {
    rightDown = true;
    amountDrag = false;
    dragRow = -1;
    return;
  }
  juce::Slider::mouseDown(e);
}

void ModSlider::mouseDrag(const juce::MouseEvent& e) {
  if (!rightDown) { juce::Slider::mouseDrag(e); return; }
  auto* p = processor();
  const int dest = targetIndex();
  if (p == nullptr || dest < 0) return;
  auto& apv = p->apvts;
  auto raw = [&](int r, const char* w) { return juce::roundToInt(apv.getRawParameterValue(params::rowId(r, w))->load()); };
  const juce::String name = apv.getParameter(getComponentID())->getName(64);
  if (!amountDrag) {
    if (e.getDistanceFromDragStart() < 4) return;
    amountDrag = true;
    // The row to set: the selected modulator's (the sidebar's tab) on this knob, else the
    // last one on it; with none, a new row for the selected modulator.
    const int sel = juce::jlimit(1, GrimoireProcessor::kMods, int(apv.state.getProperty("modSlot", 0)) + 1);
    int mine = -1, any = -1;
    for (int r = 0; r < GrimoireProcessor::kRows; ++r)
      if (raw(r, "dst") == dest + 1 && raw(r, "src") >= 1) { any = r; if (raw(r, "src") == sel) mine = r; }
    dragRow = mine >= 0 ? mine : any;
    if (dragRow < 0) {
      dragRow = p->freeModRow();
      if (dragRow < 0) { hint("The mod matrix is full (32 rows): remove a row first."); return; }
      p->setModRow(dragRow, sel, dest + 1, 0.0f, "Modulate " + name);
    }
    if (auto* a = apv.getParameter(params::rowId(dragRow, "amt"))) {
      dragStart = a->convertFrom0to1(a->getValue());
      a->beginChangeGesture();
    }
  }
  if (dragRow < 0) return;
  if (auto* a = apv.getParameter(params::rowId(dragRow, "amt"))) {
    const float fine = e.mods.isShiftDown() ? 0.2f : 1.0f;
    const float v = juce::jlimit(-1.0f, 1.0f, dragStart - fine * float(e.getDistanceFromDragStartY()) / 150.0f);
    a->setValueNotifyingHost(a->convertTo0to1(v));
    showRange(*p, dragRow, v);
    hint("Mod " + juce::String(raw(dragRow, "src")) + "  >  " + name + "   amount " + juce::String(juce::roundToInt(v * 100.0f)) +
         "%   (row " + juce::String(dragRow + 1) + ")");
  }
}

void ModSlider::mouseUp(const juce::MouseEvent& e) {
  if (!rightDown) { juce::Slider::mouseUp(e); return; }
  rightDown = false;
  auto* p = processor();
  if (p == nullptr) return;
  if (amountDrag) {
    amountDrag = false;
    getProperties().remove("modRange");
    repaint();
    if (dragRow >= 0)
      if (auto* a = p->apvts.getParameter(params::rowId(dragRow, "amt"))) a->endChangeGesture();
    return;
  }
  showMenu(*p, targetIndex());
}

void ModSlider::showMenu(GrimoireProcessor& p, int dest) {
  if (dest < 0) return;
  auto& apv = p.apvts;
  auto raw = [&](int r, const char* w) { return juce::roundToInt(apv.getRawParameterValue(params::rowId(r, w))->load()); };
  const juce::String name = apv.getParameter(getComponentID())->getName(64);
  juce::PopupMenu m;
  m.addSectionHeader("Modulate " + name + " with");
  juce::Component::SafePointer<ModSlider> safe(this);
  int used = 0;
  for (int s = 0; s < GrimoireProcessor::kMods; ++s) {
    int row = -1;
    for (int r = 0; r < GrimoireProcessor::kRows; ++r)
      if (raw(r, "src") == s + 1 && raw(r, "dst") == dest + 1) { row = r; break; }
    if (row >= 0) ++used;
    const int type = juce::roundToInt(apv.getRawParameterValue(params::modId(s, "type"))->load());
    juce::String label = "Mod " + juce::String(s + 1) + "   (" + (type == 0 ? juce::String("off") : juce::String(Modulator::typeName(type))) + ")";
    if (row >= 0) label << "   " << juce::roundToInt(apv.getRawParameterValue(params::rowId(row, "amt"))->load() * 100.0f) << "%";
    juce::PopupMenu::Item item(label);
    item.setColour(ModPanel::slotColour(s)).setTicked(row >= 0);
    item.setAction([safe, s, row, dest, name] {
      if (safe == nullptr) return;
      auto* pp = safe->processor();
      if (pp == nullptr) return;
      if (row >= 0) { pp->setModRow(row, 0, 0, 0.5f, "Remove modulation"); safe->hint("Removed Mod " + juce::String(s + 1) + " from " + name + "."); return; }
      const int fr = pp->freeModRow();
      if (fr < 0) { safe->hint("The mod matrix is full (32 rows): remove a row first."); return; }
      pp->setModRow(fr, s + 1, dest + 1, 0.5f, "Modulate " + name);
      safe->hint("Mod " + juce::String(s + 1) + " > " + name + " at 50% (row " + juce::String(fr + 1) +
                 "). Right-click + drag the knob to set how much.");
    });
    m.addItem(item);
  }
  if (used > 0) {
    m.addSeparator();
    m.addItem("Remove all modulation from this knob", [safe, dest] {
      if (safe == nullptr) return;
      auto* pp = safe->processor();
      if (pp == nullptr) return;
      for (int r = 0; r < GrimoireProcessor::kRows; ++r)
        if (juce::roundToInt(pp->apvts.getRawParameterValue(params::rowId(r, "dst"))->load()) == dest + 1)
          pp->setModRow(r, 0, 0, 0.5f, "Remove modulation");
    });
  }
  if (used > 0) {
    // Bypass: the row stays (and its amount) but is not heard. Tick = bypassed.
    auto bypassed = [&](int r) { return apv.getRawParameterValue(params::rowId(r, "byp"))->load() > 0.5f; };
    std::vector<int> rowsHere;
    for (int r = 0; r < GrimoireProcessor::kRows; ++r)
      if (raw(r, "dst") == dest + 1 && raw(r, "src") > 0) rowsHere.push_back(r);
    bool allBypassed = !rowsHere.empty();
    for (int r : rowsHere) allBypassed = allBypassed && bypassed(r);
    auto setByp = [&apv](int r, bool on) {
      if (auto* prm = apv.getParameter(params::rowId(r, "byp"))) {
        prm->beginChangeGesture();
        prm->setValueNotifyingHost(on ? 1.0f : 0.0f);
        prm->endChangeGesture();
      }
    };
    m.addSeparator();
    if (rowsHere.size() > 1)
      m.addItem("Bypass all modulation on this knob", true, allBypassed, [rowsHere, allBypassed, setByp] {
        for (int r : rowsHere) setByp(r, !allBypassed);
      });
    for (int r : rowsHere) {
      const int src = raw(r, "src");
      const bool on = bypassed(r);
      juce::PopupMenu::Item bi("Bypass Mod " + juce::String(src));
      bi.setColour(ModPanel::slotColour(src - 1)).setTicked(on);
      bi.setAction([r, on, setByp] { setByp(r, !on); });
      m.addItem(bi);
    }
  }
  m.addSeparator();
  m.addItem("Right-click + drag up / down on the knob sets the amount", false, false, nullptr);
  m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this));
}