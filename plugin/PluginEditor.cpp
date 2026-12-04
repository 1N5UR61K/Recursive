#include "PluginEditor.h"
#include "SamplerPage.h"
#include "Theme.h"

using mmfx::Chain;

namespace {
// References, not copies: a copy made at start-up can run before the theme
// colours exist and come out empty (invisible text, black panels).
const juce::Colour& kBg = theme::bg;
const juce::Colour& kPanel = theme::panel;
const juce::Colour& kPanel2 = theme::panel2;
const juce::Colour& kText = theme::text;
const juce::Colour& kDim = theme::dim;
juce::Colour accent(int moduleId) { return theme::accent(moduleId); }

const char* blurb(int moduleId) {
  switch (moduleId) {
    case 0: return "DRIVE  -  Saturation and destruction. Tube and Tape are smooth and warm, the digital types are not. Env Amount pushes the drive harder (or softer, below 0) when the input rises above the threshold.";
    case 1: return "FILTER  -  MS-20 (screams), Polivoks (gritty), Ladder (creamy 24 dB), Diode (rubbery, 303-ish) or Comb (pitched). Env Amount opens the filter when the input rises above the threshold.";
    case 2: return "CROSS-MODULATION / SYNTH  -  Cross-mod combines your sound with an oscillator or the sidechain (crossfade > fold > ring mod > XOR > compare > spectral > vocoder). Synth mode turns the oscillator into a voice played by your audio's loudness.";
    case 3: return "RESONATOR  -  Whatever comes in rings like strings, bells or plates. Exciter = Internal makes it a synth voice: play it with MIDI, or set Played By = Audio and your beat plays it (Notes = Scale for melodies).";
    case 4: return "GLITCH SLICER  -  Chops the input into tempo-synced cuts: Stutter (repeats and end-of-phrase bursts), Warp (speeding/slowing rolls) or Pusher (drum'n'bass fills). Tempo: DAW follows your project, Free uses the Free BPM knob, Own follows the sampler's clock.";
    default: return "";
  }
}
}  // namespace

// ---- Look and feel ---------------------------------------------------------

GrimoireLook::GrimoireLook() {
  // Default system sans font (Verdana on Windows): Bahnschrift rendered blank in
  // the real window on the owner's PC.
  setColour(juce::ResizableWindow::backgroundColourId, kBg);
  setColour(juce::Label::textColourId, kText);
  setColour(juce::Slider::textBoxTextColourId, kText);
  setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
  setColour(juce::Slider::rotarySliderOutlineColourId, theme::line);
  setColour(juce::ComboBox::backgroundColourId, kPanel2);
  setColour(juce::ComboBox::outlineColourId, theme::brassDark);
  setColour(juce::ComboBox::textColourId, kText);
  setColour(juce::ComboBox::arrowColourId, theme::brass);
  setColour(juce::PopupMenu::backgroundColourId, juce::Colour(0xff161a18));
  setColour(juce::PopupMenu::textColourId, kText);
  setColour(juce::PopupMenu::highlightedBackgroundColourId, theme::phosphorDim);
  setColour(juce::PopupMenu::highlightedTextColourId, theme::phosphor.brighter(0.4f));
  setColour(juce::TextButton::buttonColourId, kPanel2);
  setColour(juce::TextButton::buttonOnColourId, theme::phosphorDim);
  setColour(juce::TextButton::textColourOffId, kText);
  setColour(juce::TextButton::textColourOnId, theme::phosphor);
  setColour(juce::ToggleButton::textColourId, kText);
  setColour(juce::TooltipWindow::backgroundColourId, juce::Colour(0xff1b1f1d));
  setColour(juce::TooltipWindow::textColourId, kText);
  setColour(juce::TooltipWindow::outlineColourId, theme::brassDark);
}

void GrimoireLook::drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos,
                                  float start, float end, juce::Slider& s) {
  auto bounds = juce::Rectangle<float>(float(x), float(y), float(w), float(h)).reduced(5.0f);
  float radius = std::min(bounds.getWidth(), bounds.getHeight()) * 0.5f;
  auto centre = bounds.getCentre();
  float angle = start + pos * (end - start);
  const float lw = 2.6f;
  const auto col = s.findColour(juce::Slider::rotarySliderFillColourId);

  // Engraved tick ring.
  g.setColour(theme::line);
  for (int i = 0; i <= 10; ++i) {
    const float a = start + (end - start) * float(i) / 10.0f;
    g.drawLine(juce::Line<float>(centre.getPointOnCircumference(radius + 1.0f, a),
                                 centre.getPointOnCircumference(radius - 2.0f, a)), 1.0f);
  }
  juce::Path track;
  track.addCentredArc(centre.x, centre.y, radius - lw - 2.0f, radius - lw - 2.0f, 0.0f, start, end, true);
  g.setColour(theme::screen);
  g.strokePath(track, juce::PathStrokeType(lw + 1.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

  // Bipolar parameters fill from the centre; the value arc glows.
  bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
  float from = bipolar ? (start + end) * 0.5f : start;
  juce::Path fill;
  fill.addCentredArc(centre.x, centre.y, radius - lw - 2.0f, radius - lw - 2.0f, 0.0f,
                     std::min(from, angle), std::max(from, angle), true);
  if (std::abs(angle - from) > 0.01f) theme::glowStroke(g, fill, col, lw);

  // Brass-rimmed knob body.
  auto body = juce::Rectangle<float>(radius * 1.22f, radius * 1.22f).withCentre(centre);
  g.setGradientFill(juce::ColourGradient(juce::Colour(0xff2e3431), body.getX(), body.getY(),
                                         juce::Colour(0xff121513), body.getRight(), body.getBottom(), false));
  g.fillEllipse(body);
  g.setGradientFill(juce::ColourGradient(theme::brass, body.getX(), body.getY(), theme::brassDark,
                                         body.getRight(), body.getBottom(), false));
  g.drawEllipse(body, 1.4f);
  juce::Point<float> tip = centre.getPointOnCircumference(radius * 0.52f, angle);
  g.setColour(kText);
  g.drawLine({ centre.getPointOnCircumference(radius * 0.12f, angle), tip }, 2.0f);
}

void GrimoireLook::drawToggleButton(juce::Graphics& g, juce::ToggleButton& b, bool hi, bool) {
  auto r = b.getLocalBounds().toFloat().reduced(1.0f);
  bool on = b.getToggleState();
  auto col = b.findColour(juce::ToggleButton::tickColourId);
  if (b.getButtonText().isEmpty()) {  // power button: a glowing LED in a brass bezel
    auto d = std::min(r.getWidth(), r.getHeight()) - 2.0f;
    auto led = juce::Rectangle<float>(d, d).withCentre(r.getCentre());
    if (on) {
      g.setColour(col.withAlpha(0.18f));
      g.fillEllipse(led.expanded(4.0f));
    }
    g.setColour(on ? col : juce::Colour(0xff1a1d1b));
    g.fillEllipse(led.reduced(2.0f));
    g.setColour(on ? col.brighter(0.6f).withAlpha(0.8f) : theme::line);
    g.fillEllipse(led.reduced(d * 0.32f).translated(-d * 0.1f, -d * 0.1f).withSize(d * 0.18f, d * 0.18f));
    g.setColour(theme::brassDark.brighter(0.2f));
    g.drawEllipse(led, 1.2f);
    return;
  }
  g.setColour(on ? col.withAlpha(0.22f) : (hi ? kPanel2.brighter(0.08f) : kPanel2));
  g.fillRoundedRectangle(r, 4.0f);
  g.setColour(on ? col : theme::brassDark);
  g.drawRoundedRectangle(r.reduced(0.5f), 4.0f, 1.0f);
  // A little "lamp" on the left.
  auto lamp = r.withWidth(r.getHeight()).reduced(r.getHeight() * 0.33f);
  g.setColour(on ? col : theme::line);
  g.fillEllipse(lamp.translated(4.0f, 0.0f));
  g.setColour(on ? col.brighter(0.3f) : kText);
  g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
  g.drawText(b.getButtonText().toUpperCase(), r.withTrimmedLeft(r.getHeight() * 0.7f), juce::Justification::centred);
}

void GrimoireLook::drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour&, bool hi, bool down) {
  auto r = b.getLocalBounds().toFloat().reduced(0.5f);
  const bool on = b.getToggleState();
  g.setColour(down ? theme::phosphorDim.withAlpha(0.6f) : on ? theme::phosphorDim.withAlpha(0.45f)
                                                            : hi ? kPanel2.brighter(0.1f) : kPanel2);
  g.fillRoundedRectangle(r, 4.0f);
  g.setColour(hi || on ? theme::brass : theme::brassDark);
  g.drawRoundedRectangle(r, 4.0f, 1.0f);
}

juce::Font GrimoireLook::getTextButtonFont(juce::TextButton&, int h) {
  return juce::Font(juce::FontOptions(std::min(14.5f, float(h) * 0.58f), juce::Font::bold));
}

void GrimoireLook::drawComboBox(juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) {
  auto r = juce::Rectangle<float>(0, 0, float(w), float(h)).reduced(0.5f);
  g.setColour(kPanel2);
  g.fillRoundedRectangle(r, 4.0f);
  g.setColour(box.isMouseOver(true) ? theme::brass : theme::brassDark);
  g.drawRoundedRectangle(r, 4.0f, 1.0f);
  juce::Path arrow;
  const float ax = float(w) - 16.0f, ay = float(h) * 0.5f;
  arrow.addTriangle(ax - 4.0f, ay - 2.0f, ax + 4.0f, ay - 2.0f, ax, ay + 3.0f);
  g.setColour(theme::brass);
  g.fillPath(arrow);
}

juce::Font GrimoireLook::getComboBoxFont(juce::ComboBox& b) {
  return juce::Font(juce::FontOptions(std::min(15.0f, float(b.getHeight()) * 0.6f)));
}

juce::Font GrimoireLook::getPopupMenuFont() { return juce::Font(juce::FontOptions(15.0f)); }

void GrimoireLook::drawLinearSlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                                    juce::Slider::SliderStyle style, juce::Slider& s) {
  if (style != juce::Slider::LinearBar) {
    LookAndFeel_V4::drawLinearSlider(g, x, y, w, h, pos, 0, 0, style, s);
    return;
  }
  auto r = juce::Rectangle<float>(float(x), float(y), float(w), float(h));
  g.setColour(theme::screen);
  g.fillRoundedRectangle(r, 3.0f);
  const auto col = s.findColour(juce::Slider::trackColourId);
  g.setColour(col.withAlpha(0.35f));
  g.fillRoundedRectangle(r.withWidth(std::max(2.0f, pos - float(x))), 3.0f);
  g.setColour(col);
  g.fillRect(juce::Rectangle<float>(std::max(r.getX(), pos - 1.5f), r.getY() + 2.0f, 1.5f, r.getHeight() - 4.0f));
  g.setColour(theme::brassDark);
  g.drawRoundedRectangle(r.reduced(0.5f), 3.0f, 1.0f);
}
// ---- Slot card -------------------------------------------------------------

SlotCard::SlotCard(GrimoireView& e, GrimoireProcessor& p, int id) : moduleId(id), editor(e) {
  juce::String pre = params::slotPrefix(id);
  power.setColour(juce::ToggleButton::tickColourId, accent(id));
  power.setTooltip("On / off");
  addAndMakeVisible(power);
  aPower = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.apvts, pre + "_on", power);

  mix.setSliderStyle(juce::Slider::LinearBar);
  mix.setColour(juce::Slider::trackColourId, accent(id).withAlpha(0.55f));
  mix.setColour(juce::Slider::backgroundColourId, kPanel2);
  mix.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
  mix.setTooltip("Dry / wet");
  addAndMakeVisible(mix);
  aMix = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.apvts, pre + "_mix", mix);
  mix.textFromValueFunction = [](double v) { return "mix " + juce::String(juce::roundToInt(v * 100)) + "%"; };
  mix.updateText();

  for (auto* b : { &left, &right }) {
    b->setColour(juce::TextButton::buttonColourId, kPanel2);
    addAndMakeVisible(*b);
  }
  left.setTooltip("Move earlier in the chain");
  right.setTooltip("Move later in the chain");
  left.onClick = [this] { editor.moveModule(moduleId, position - 1); };
  right.onClick = [this] { editor.moveModule(moduleId, position + 1); };
}

void SlotCard::paint(juce::Graphics& g) {
  auto r = getLocalBounds().toFloat().reduced(1.0f);
  auto col = accent(moduleId);
  g.setColour((selected ? kPanel2 : kPanel).withAlpha(0.94f));
  g.fillRoundedRectangle(r, 6.0f);
  g.setColour(hover ? kText : (selected ? theme::brass : theme::brassDark.withAlpha(0.6f)));
  g.drawRoundedRectangle(r, 6.0f, selected || hover ? 1.6f : 1.0f);
  // Glowing accent line on top.
  juce::Path top;
  top.startNewSubPath(r.getX() + 10.0f, r.getY() + 3.0f);
  top.lineTo(r.getRight() - 10.0f, r.getY() + 3.0f);
  if (selected) theme::glowStroke(g, top, col, 1.6f);
  else { g.setColour(col.withAlpha(0.6f)); g.strokePath(top, juce::PathStrokeType(1.4f)); }

  theme::moduleGlyph(g, moduleId, { 20.0f, 20.0f }, 8.0f, selected ? col : col.withAlpha(0.8f), 1.1f);
  g.setColour(kText);
  g.setFont(juce::FontOptions(19.0f, juce::Font::bold).withHorizontalScale(1.0f));
  g.drawText(juce::String(Chain::moduleName(moduleId)).toUpperCase(), 10, 28, getWidth() - 20, 22,
             juce::Justification::left);

  // Output level meter (a phosphor bar).
  auto meter = juce::Rectangle<float>(10.0f, 56.0f, float(getWidth()) - 20.0f, 3.0f);
  g.setColour(theme::screen);
  g.fillRoundedRectangle(meter, 1.5f);
  float lv = juce::jlimit(0.0f, 1.0f, level);
  g.setColour(lv > 0.95f ? theme::warn : col);
  g.fillRoundedRectangle(meter.withWidth(meter.getWidth() * lv), 1.5f);
}
void SlotCard::resized() {
  power.setBounds(getWidth() - 32, 12, 22, 22);
  auto b = getLocalBounds().reduced(8);
  auto bottom = b.removeFromBottom(24);
  left.setBounds(bottom.removeFromLeft(24));
  right.setBounds(bottom.removeFromRight(24));
  mix.setBounds(bottom.reduced(4, 0));
}

void SlotCard::mouseDown(const juce::MouseEvent&) { editor.select(moduleId); }

void SlotCard::mouseDrag(const juce::MouseEvent& e) {
  if (e.getDistanceFromDragStart() > 6)
    if (auto* c = juce::DragAndDropContainer::findParentDragContainerFor(this))
      if (!c->isDragAndDropActive()) c->startDragging(moduleId, this);
}

void SlotCard::itemDropped(const SourceDetails& d) {
  hover = false;
  repaint();
  int src = int(d.description);
  if (src != moduleId) editor.moveModule(src, position);
}

// ---- Sampler card (header button) ------------------------------------------

void SamplerCard::paintButton(juce::Graphics& g, bool over, bool down) {
  constexpr int kId = 5;  // the sampler's accent / sigil
  const bool on = getToggleState();
  auto r = getLocalBounds().toFloat().reduced(1.0f);
  auto col = accent(kId);
  g.setColour((on || down ? kPanel2 : kPanel).withAlpha(0.94f));
  g.fillRoundedRectangle(r, 6.0f);
  if (on || over) { g.setColour(col.withAlpha(on ? 0.10f : 0.05f)); g.fillRoundedRectangle(r, 6.0f); }
  g.setColour(dropHover ? col : over ? kText : (on ? theme::brass : theme::brassDark.withAlpha(0.6f)));
  g.drawRoundedRectangle(r, 6.0f, on || over || dropHover ? 1.6f : 1.0f);

  // Accent light on the left edge (glows when the page is open).
  juce::Path light;
  light.startNewSubPath(r.getX() + 5.0f, r.getY() + 7.0f);
  light.lineTo(r.getX() + 5.0f, r.getBottom() - 7.0f);
  if (on || dropHover) theme::glowStroke(g, light, col, 2.0f);
  else { g.setColour(col.withAlpha(0.7f)); g.strokePath(light, juce::PathStrokeType(2.0f)); }

  const float cy = r.getCentreY() - 1.0f;
  theme::moduleGlyph(g, kId, { r.getX() + 30.0f, cy }, 11.0f, on ? col : col.withAlpha(0.85f), on ? 1.4f : 1.2f);
  g.setColour(error ? theme::warn : kText);
  g.setFont(juce::FontOptions(20.0f, juce::Font::bold).withKerningFactor(0.12f));
  const juce::String title = dropHover ? "DROP TO LOAD" : "SAMPLER";
  auto text = r.withTrimmedLeft(52.0f).withTrimmedRight(14.0f);
  g.drawText(title, text.removeFromLeft(dropHover ? 200.0f : 128.0f), juce::Justification::centredLeft);
  if (!dropHover) {
    g.setColour(sampleName.isEmpty() ? kDim.withAlpha(0.7f) : kDim);
    g.setFont(juce::FontOptions(13.0f));
    g.drawText(sampleName.isEmpty() ? "no sample - drop audio anywhere" : sampleName, text,
               juce::Justification::centredRight, true);
  }
  // Playback position of the loop, along the bottom edge.
  if (playPos >= 0.0f) {
    auto bar = juce::Rectangle<float>(r.getX() + 14.0f, r.getBottom() - 6.0f, r.getWidth() - 28.0f, 2.0f);
    g.setColour(theme::screen);
    g.fillRect(bar);
    g.setColour(col);
    g.fillRect(bar.withWidth(juce::jmax(1.0f, bar.getWidth() * juce::jlimit(0.0f, 1.0f, playPos))));
  }
}

// ---- Module page -----------------------------------------------------------

ModulePage::ModulePage(GrimoireProcessor& p, int id) : proc(p), moduleId(id), blurb(::blurb(id)) {
  auto col = accent(id);
  for (const auto& item : params::pageItems(id)) {
    auto c = std::make_unique<Control>();
    c->kind = item.ctl;
    if (item.ctl == params::Ctl::Knob) {
      c->id = item.id;
      c->label = std::make_unique<juce::Label>("", item.label);
      c->label->setJustificationType(juce::Justification::centred);
      c->label->setFont(juce::FontOptions(13.0f));
      addAndMakeVisible(*c->label);
      c->slider = std::make_unique<juce::Slider>(juce::Slider::RotaryHorizontalVerticalDrag,
                                                 juce::Slider::TextBoxBelow);
      c->slider->setTextBoxStyle(juce::Slider::TextBoxBelow, false, 80, 16);
      c->slider->setColour(juce::Slider::rotarySliderFillColourId, col);
      c->slider->setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
      addAndMakeVisible(*c->slider);
      c->aS = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.apvts, item.id, *c->slider);
      if (auto* prm = p.apvts.getParameter(item.id))
        c->slider->setDoubleClickReturnValue(true, prm->convertFrom0to1(prm->getDefaultValue()));
    } else if (item.ctl == params::Ctl::Choice) {
      c->label = std::make_unique<juce::Label>("", item.label);
      c->label->setFont(juce::FontOptions(12.0f));
      c->label->setColour(juce::Label::textColourId, kDim);
      addAndMakeVisible(*c->label);
      c->id = item.id;
      c->combo = std::make_unique<juce::ComboBox>();
      if (auto* prm = dynamic_cast<juce::AudioParameterChoice*>(p.apvts.getParameter(item.id)))
        c->combo->addItemList(prm->choices, 1);
      addAndMakeVisible(*c->combo);
      c->aC = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.apvts, item.id, *c->combo);
    } else {
      c->toggle = std::make_unique<juce::ToggleButton>(item.label);
      c->toggle->setColour(juce::ToggleButton::tickColourId, col);
      addAndMakeVisible(*c->toggle);
      c->aB = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.apvts, item.id, *c->toggle);
    }
    const juce::String tip = params::tooltip(item.id);
    if (c->slider) c->slider->setTooltip(tip);
    if (c->combo) c->combo->setTooltip(tip);
    if (c->toggle) c->toggle->setTooltip(tip);
    if (c->label) c->label->setTooltip(tip);
    controls.push_back(std::move(c));
  }
  // Visual feedback.
  auto& chain = p.getChain();
  auto sr = [&p] { return p.getSampleRate() > 0 ? p.getSampleRate() : 48000.0; };
  auto& apv = p.apvts;
  auto add = [this](vis::Visual* v, float weight) {
    visuals.emplace_back(v); visualWeights.push_back(weight); addAndMakeVisible(*v);
  };
  switch (id) {
    case mmfx::MODULE_DRIVE:
      add(new vis::TransferView(chain.tapIn[id], col, [&apv](float x) {
            int algo = juce::roundToInt(apv.getRawParameterValue("drv_algo")->load());
            float k = apv.getRawParameterValue("drv_char")->load();
            float gdb = apv.getRawParameterValue("drv_drive")->load();
            float g = juce::Decibels::decibelsToGain(gdb);
            float y = mmfx::DriveModule::transfer(algo, x * g, k);
            float ref = std::fabs(mmfx::DriveModule::transfer(algo, g, k));
            if (algo >= 2) ref = 1.0f;  // digital types: show real clipping levels
            return y / std::max(ref, 0.2f);
          }), 1.0f);
      add(new vis::ScopeView(chain.tapIn[id], chain.tapOut[id], col), 3.0f);
      break;
    case mmfx::MODULE_FILTER: {
      auto* s = new vis::SpectrumView(chain.tapOut[id], sr, col, "spectrum + filter response");
      auto& flt = chain.filter;
      s->marker = [&flt] { return flt.displayCutoff.load(); };
      s->overlay = [&apv, &flt](float hz) {
        return mmfx::FilterModule::responseDb(
            juce::roundToInt(apv.getRawParameterValue("flt_model")->load()),
            juce::roundToInt(apv.getRawParameterValue("flt_mode")->load()),
            flt.displayCutoff.load(), apv.getRawParameterValue("flt_res")->load(), hz);
      };
      add(s, 1.0f);
      break;
    }
    case mmfx::MODULE_WARPS:
      add(new vis::ScopeView(chain.tapIn[id], chain.tapOut[id], col), 1.0f);
      add(new vis::SpectrumView(chain.tapOut[id], sr, col), 1.0f);
      break;
    case mmfx::MODULE_RINGS:
      add(new vis::SpectrumView(chain.tapOut[id], sr, col, "spectrum  -  resonant partials"), 2.0f);
      add(new vis::ScopeView(chain.tapIn[id], chain.tapOut[id], col), 1.0f);
      break;
    case mmfx::MODULE_GLITCH:
      add(new vis::CutView(chain.glitch.display, col), 1.0f);
      add(new vis::HistoryView(chain.tapOut[id], sr, col, nullptr), 2.0f);
      break;
    default: break;
  }

  if (id == mmfx::MODULE_GLITCH) {
    tempoInfo.setFont(juce::FontOptions(14.0f, juce::Font::bold));
    tempoInfo.setColour(juce::Label::textColourId, col);
    tempoInfo.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(tempoInfo);
  }

  if (id == mmfx::MODULE_RINGS) detector = &chain.rings.detector;
  if (id == mmfx::MODULE_WARPS) detector = &chain.warps.detector;
  if (detector) lastHits = detector->hits.load();

  startTimerHz(20);
  timerCallback();
}

void ModulePage::timerCallback() {
  auto& apv = proc.apvts;
  auto val = [&apv](const char* id) { return juce::roundToInt(apv.getRawParameterValue(id)->load()); };
  auto dim = [this](std::function<bool(const juce::String&)> active) {
    for (auto& c : controls) {
      float a = active(c->id) ? 1.0f : 0.3f;
      if (c->slider) c->slider->setAlpha(a);
      if (c->combo) c->combo->setAlpha(a);
      if (c->label) c->label->setAlpha(a);
    }
  };
  if (moduleId == mmfx::MODULE_RINGS) {
    const int trig = val("rng_trig"), notes = val("rng_notes");
    hitActive = trig != 0 || notes != 0;
    dim([&](const juce::String& id) {
      if (id == "rng_notes") return true;
      if (id == "rng_scale") return notes != 0;
      return params::crystalKnobActive(id, trig, notes);
    });
  }
  if (moduleId == mmfx::MODULE_WARPS) {
    const int mode = val("wrp_mode"), notes = val("wrp_notes"), carrier = val("wrp_carrier");
    hitActive = mode != 0;
    dim([&](const juce::String& id) { return params::metamorphActive(id, mode, notes, carrier); });
  }
  if (detector != nullptr) {
    const int h = detector->hits.load();
    if (h != lastHits) { lastHits = h; hitGlow = 1.0f; }
    else hitGlow *= 0.7f;
    repaint(hitLightArea());
  }
  if (moduleId == mmfx::MODULE_FILTER) {
    int model = juce::roundToInt(apv.getRawParameterValue("flt_model")->load());
    if (model != shownModel) {
      shownModel = model;
      for (auto& c : controls)
        if (c->id == "flt_mode") {
          for (int m = 0; m < 4; ++m) c->combo->changeItemText(m + 1, mmfx::FilterModule::modeName(model, m));
          // changeItemText doesn't refresh the closed menu's text: reselect to show the new name.
          const int id = c->combo->getSelectedId();
          c->combo->setSelectedId(0, juce::dontSendNotification);
          c->combo->setSelectedId(id, juce::dontSendNotification);
        }
      for (auto& c : controls)
        if (c->id == "flt_cutoff") c->label->setText(model == mmfx::FilterModule::COMB ? "Pitch" : "Cutoff", juce::dontSendNotification);
    }
  }
  if (moduleId == mmfx::MODULE_GLITCH) {
    int style = juce::roundToInt(apv.getRawParameterValue("sed_style")->load());
    const int mode = juce::roundToInt(apv.getRawParameterValue("sed_sync")->load());
    const bool free = mode == 1, own = mode == 2;
    const bool host = proc.hostHasTempo.load();
    const bool usingFreeKnob = free || (!host && !own);
    for (auto& c : controls)
      if (c->kind == params::Ctl::Knob) {
        bool on = c->id == "sed_bpm" ? usingFreeKnob : params::sedimentKnobActive(c->id, style);
        float a = on ? 1.0f : 0.3f;
        c->slider->setAlpha(a); c->label->setAlpha(a);
      }
    shownStyle = style;
    juce::String t;
    if (own) t = "Own: follows the sampler, " + juce::String(proc.activeBpm.load(), 1) + " BPM";
    else if (!free && host) t = "Synced to DAW: " + juce::String(proc.hostBpm.load(), 1) + " BPM";
    else if (free) t = "Free tempo: " + juce::String(proc.activeBpm.load(), 1) + " BPM";
    else t = "No DAW tempo - using Free BPM: " + juce::String(apv.getRawParameterValue("sed_bpm")->load(), 1) + " BPM";
    tempoInfo.setText(t, juce::dontSendNotification);
  }
}

void ModulePage::paint(juce::Graphics& g) {
  auto r = getLocalBounds().toFloat();
  g.setColour(kPanel.withAlpha(0.86f));  // lets a trace of the concrete and ink through
  g.fillRoundedRectangle(r, 10.0f);
  g.setColour(theme::brass.withAlpha(0.25f));
  g.drawRoundedRectangle(r.reduced(0.5f), 10.0f, 1.0f);
  g.setColour(accent(moduleId));
  g.fillRoundedRectangle(r.withWidth(3.0f).reduced(0.0f, 12.0f), 1.5f);
  theme::moduleGlyph(g, moduleId, { 34.0f, 24.0f }, 12.0f, accent(moduleId), 1.1f);
  g.setColour(kText);
  g.setFont(juce::FontOptions(22.0f, juce::Font::bold));
  g.drawText(juce::String(Chain::moduleName(moduleId)).toUpperCase(), 54, 10, 300, 28, juce::Justification::left);
  if (detector != nullptr) {  // HIT light: flashes on every detected audio hit
    auto light = hitLightArea().toFloat();
    auto col = accent(moduleId);
    auto dot = light.removeFromLeft(14.0f).withSizeKeepingCentre(12.0f, 12.0f);
    g.setColour(kPanel2.interpolatedWith(col.interpolatedWith(juce::Colours::white, 0.25f), hitGlow));
    g.fillEllipse(dot);
    g.setColour(col.withAlpha(0.6f));
    g.drawEllipse(dot, 1.0f);
    g.setColour(hitActive ? kText : kDim.withAlpha(0.5f));
    g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    g.drawText(hitActive ? "AUDIO HIT" : "AUDIO HIT (off)", light.withTrimmedLeft(6.0f), juce::Justification::centredLeft);
  }
  g.setColour(kDim);
  g.setFont(juce::FontOptions(12.5f));
  g.drawFittedText(blurb, 22, 38, getWidth() - 44, 32, juce::Justification::topLeft, 2);
}

void ModulePage::resized() {
  auto area = getLocalBounds().reduced(22, 0).withTrimmedTop(76).withTrimmedBottom(14);

  int nChoices = 0;
  for (auto& c : controls) if (c->kind == params::Ctl::Choice) ++nChoices;
  const int choiceRows = nChoices > 4 ? 2 : 1;

  // Visual strip (a bit shorter on busy pages).
  auto strip = area.removeFromTop(choiceRows > 1 ? 118 : 150);
  area.removeFromTop(12);
  float totalW = 0.0f;
  for (float w : visualWeights) totalW += w;
  const int gap = 10;
  int avail = strip.getWidth() - gap * int(std::max<size_t>(1, visuals.size()) - 1);
  for (size_t i = 0; i < visuals.size(); ++i) {
    int w = (i + 1 == visuals.size()) ? strip.getWidth() : int(float(avail) * visualWeights[i] / totalW);
    visuals[i]->setBounds(strip.removeFromLeft(w));
    strip.removeFromLeft(gap);
  }

  // Choice boxes: up to 4 per row.
  auto row = area.removeFromTop(48);
  int ci = 0;
  for (auto& c : controls) {
    if (c->kind != params::Ctl::Choice) continue;
    if (ci == 4) { area.removeFromTop(4); row = area.removeFromTop(48); }
    auto cell = row.removeFromLeft(200).reduced(0, 0);
    row.removeFromLeft(14);
    c->label->setBounds(cell.removeFromTop(18));
    c->combo->setBounds(cell.removeFromTop(26));
    ++ci;
  }
  if (moduleId == mmfx::MODULE_GLITCH) tempoInfo.setBounds(row.withTrimmedTop(18).withHeight(26));
  area.removeFromTop(8);

  // Bottom row: toggles.
  auto bottom = area.removeFromBottom(30);
  for (auto& c : controls) {
    if (c->kind != params::Ctl::Toggle) continue;
    c->toggle->setBounds(bottom.removeFromLeft(140));
    bottom.removeFromLeft(10);
  }
  area.removeFromBottom(8);

  // Knob grid.
  int nKnobs = 0;
  for (auto& c : controls) if (c->kind == params::Ctl::Knob) ++nKnobs;
  if (nKnobs == 0) return;
  const int perRow = std::min(nKnobs, nKnobs > 12 ? 9 : 6);
  const int rows = (nKnobs + perRow - 1) / perRow;
  const int cw = area.getWidth() / perRow;
  const int ch = std::min(area.getHeight() / rows, 130);
  int i = 0;
  for (auto& c : controls) {
    if (c->kind != params::Ctl::Knob) continue;
    int rr = i / perRow, cc = i % perRow;
    juce::Rectangle<int> cell(area.getX() + cc * cw, area.getY() + rr * ch, cw, ch);
    cell = cell.reduced(6, 2);
    c->label->setBounds(cell.removeFromTop(18));
    c->slider->setBounds(cell);
    ++i;
  }
}

// ---- Editor ----------------------------------------------------------------

static constexpr int kSamplerPage = 5;

GrimoireView::GrimoireView(GrimoireProcessor& p) : proc(p) {
  setLookAndFeel(&look);
  for (int id = 0; id < Chain::kSlots; ++id) {
    cards.push_back(std::make_unique<SlotCard>(*this, p, id));
    addAndMakeVisible(*cards.back());
  }

  auto setupGain = [&](juce::Slider& s, juce::Label& l, const char* id, const char* text) {
    s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    s.setPopupDisplayEnabled(true, true, this);  // the dB value shows while you hover / turn it
    s.setColour(juce::Slider::rotarySliderFillColourId, theme::brass);
    s.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    addAndMakeVisible(s);
    l.setText(text, juce::dontSendNotification);
    l.setColour(juce::Label::textColourId, theme::brass);
    l.setFont(juce::FontOptions(13.0f, juce::Font::bold));
    addAndMakeVisible(l);
    return std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.apvts, id, s);
  };
  aIn = setupGain(inGain, inLabel, "in_gain", "IN");
  aOut = setupGain(outGain, outLabel, "out_gain", "OUT");
  inGain.setDoubleClickReturnValue(true, 0.0);
  outGain.setDoubleClickReturnValue(true, 0.0);
  inGain.setTooltip(params::tooltip("in_gain"));
  outGain.setTooltip(params::tooltip("out_gain"));
  resetOrder.setTooltip("Put the modules back in the default order: Erosion > Magma > Morphic > Plangent > Sediment.");

  info.setColour(juce::Label::textColourId, kDim);
  info.setJustificationType(juce::Justification::centred);
  info.setTooltip("Recursive's processing delay. Your DAW compensates for it automatically.");
  addAndMakeVisible(info);

  resetOrder.onClick = [this] { proc.changeOrder(Chain::defaultOrder()); layoutCards(); };
  addAndMakeVisible(resetOrder);

  sizeBox.addItem("Size: Auto", 1);
  for (int pct : { 75, 100, 125, 150, 175, 200 }) sizeBox.addItem("Size: " + juce::String(pct) + "%", pct);
  sizeBox.setTooltip("Window size (Auto fits your screen). Saved with the project.");
  sizeBox.onChange = [this] {
    const int id = sizeBox.getSelectedId();
    if (id != 0 && onSizeChoice) onSizeChoice(id == 1 ? 0 : id);
  };
  addAndMakeVisible(sizeBox);

  // Undo / redo.
  undoBtn.onClick = [this] { proc.undo(); afterUndo(); };
  redoBtn.onClick = [this] { proc.redo(); afterUndo(); };
  addAndMakeVisible(undoBtn);
  addAndMakeVisible(redoBtn);
  setWantsKeyboardFocus(true);

  // Standalone: our own window buttons in the top strip (the system title bar is removed).
  standalone = p.wrapperType == juce::AudioProcessor::wrapperType_Standalone;
  if (standalone) {
    for (auto* b : { &winMenuBtn, &winMinBtn, &winCloseBtn }) {
      b->setColour(juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
      b->setColour(juce::TextButton::textColourOffId, kDim);
      b->setWantsKeyboardFocus(false);
      addAndMakeVisible(*b);
    }
    winMenuBtn.setTooltip("Audio / MIDI settings, save or load the state, reset.");
    winMinBtn.setTooltip("Minimise the window.");
    winCloseBtn.setTooltip("Close Recursive.");
    winMenuBtn.setTriggeredOnMouseDown(true);
    winMenuBtn.onClick = [this] {
      // JUCE's own Options menu (audio settings, save/load, reset): click its hidden button.
      if (auto* w = findParentComponentOfClass<juce::DocumentWindow>())
        for (auto* c : w->getChildren())
          if (auto* tb = dynamic_cast<juce::TextButton*>(c); tb != nullptr && tb->getButtonText() == "Options") tb->triggerClick();
    };
    winMinBtn.onClick = [this] {
      if (auto* w = findParentComponentOfClass<juce::DocumentWindow>()) w->setMinimised(true);
    };
    winCloseBtn.onClick = [this] {
      if (auto* w = findParentComponentOfClass<juce::DocumentWindow>()) w->closeButtonPressed();
    };
  }

  // Input source + sampler.
  if (auto* srcParam = dynamic_cast<juce::AudioParameterChoice*>(p.apvts.getParameter("in_src")))
    sourceBox.addItemList(srcParam->choices, 1);
  sourceBox.setTooltip(params::tooltip("in_src"));
  aSource = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.apvts, "in_src", sourceBox);
  addAndMakeVisible(sourceBox);
  sampleButton.onClick = [this] { select(kSamplerPage); };
  sampleButton.setClickingTogglesState(false);
  addAndMakeVisible(sampleButton);
  updateSampleButton();

  setSize(kWidth, kHeight);
  select(selected);
  startTimerHz(30);
}

GrimoireView::~GrimoireView() { setLookAndFeel(nullptr); }

void GrimoireView::afterUndo() {
  layoutCards();
  if (page) page->repaint();
  updateUndoButtons();
}

void GrimoireView::updateUndoButtons() {
  auto& um = proc.undoManager;
  undoBtn.setEnabled(um.canUndo());
  redoBtn.setEnabled(um.canRedo());
  undoBtn.setTooltip(um.canUndo() ? "Undo: " + um.getUndoDescription() + "   (Ctrl+Z)" : "Nothing to undo");
  redoBtn.setTooltip(um.canRedo() ? "Redo: " + um.getRedoDescription() + "   (Ctrl+Y / Ctrl+Shift+Z)" : "Nothing to redo");
}

void GrimoireView::setupStandaloneWindow() {
  if (!standalone || windowDone) return;
  auto* w = findParentComponentOfClass<juce::DocumentWindow>();
  if (w == nullptr) return;
  windowDone = true;
  w->setTitleBarHeight(0);  // our own header replaces it
  for (auto* c : w->getChildren())
    if (auto* tb = dynamic_cast<juce::TextButton*>(c); tb != nullptr && tb->getButtonText() == "Options") tb->setVisible(false);
}

void GrimoireView::mouseDown(const juce::MouseEvent& e) {
  draggingWindow = false;
  if (!standalone || e.eventComponent != this || e.y > stripArea.getY()) return;  // only the empty header
  if (auto* w = findParentComponentOfClass<juce::DocumentWindow>()) {
    windowDragger.startDraggingComponent(w, e.getEventRelativeTo(w));
    draggingWindow = true;
  }
}

void GrimoireView::mouseDrag(const juce::MouseEvent& e) {
  if (!draggingWindow) return;
  if (auto* w = findParentComponentOfClass<juce::DocumentWindow>()) windowDragger.dragComponent(w, e.getEventRelativeTo(w), nullptr);
}

bool GrimoireView::keyPressed(const juce::KeyPress& k) {
  // Space = play / stop the sampler (when the DAW isn't running it; then the DAW gets the key).
  if (k == juce::KeyPress::spaceKey) {
    if (proc.samplerSynced.load()) return false;
    proc.setFreePlaying(!proc.isFreePlaying());
    return true;
  }
  const bool cmd = k.getModifiers().isCommandDown() || k.getModifiers().isCtrlDown();
  if (!cmd) return false;
  const int c = k.getKeyCode();
  if ((c == 'Z' || c == 'z') && k.getModifiers().isShiftDown()) { proc.redo(); afterUndo(); return true; }
  if (c == 'Z' || c == 'z') { proc.undo(); afterUndo(); return true; }
  if (c == 'Y' || c == 'y') { proc.redo(); afterUndo(); return true; }
  return false;
}

void GrimoireView::paint(juce::Graphics& g) {
  if (backdrop.getWidth() != getWidth() || backdrop.getHeight() != getHeight())
    backdrop = theme::backdrop(getWidth(), getHeight());
  g.drawImageAt(backdrop, 0, 0);

  // Faint brass geometry behind the header.
  {
    juce::Path geo;
    const juce::Point<float> c(float(getWidth()) * 0.5f, -40.0f);
    for (int i = 1; i <= 4; ++i) geo.addEllipse(c.x - 90.0f * i, c.y - 90.0f * i, 180.0f * i, 180.0f * i);
    g.setColour(theme::brass.withAlpha(0.035f));
    g.strokePath(geo, juce::PathStrokeType(1.0f));
  }

  // Title: logo mark + letter-spaced name.
  theme::logoMark(g, { 44.0f, 27.0f + kTop }, 36.0f, theme::phosphor, 1.6f);
  g.setColour(kText);
  g.setFont(juce::FontOptions(26.0f, juce::Font::plain).withKerningFactor(0.32f));
  g.drawText("RECURSIVE", 70, 12 + kTop, 320, 30, juce::Justification::left);
  // A faint brass rule under the top strip (standalone: where the window buttons sit).
  if (standalone) {
    g.setColour(theme::brassDark.withAlpha(0.35f));
    g.drawHorizontalLine(kTop - 2, 24.0f, float(getWidth() - 24));
  }

  // Tooltip of the last hovered control (instead of pop-ups next to the mouse).
  g.setColour(tipText.isEmpty() ? kDim.withAlpha(0.6f) : kText.withAlpha(0.85f));
  g.setFont(juce::FontOptions(11.5f));
  g.drawFittedText(tipText.isEmpty() ? juce::String("hover over anything to see what it does") : tipText,
                   hintArea, juce::Justification::centredLeft, 3, 0.85f);

  // Signal flow arrows between the cards.
  g.setColour(theme::brass);
  g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
  g.drawText("IN", stripArea.getX() - 30, stripArea.getCentreY() - 8, 26, 16, juce::Justification::centred);
  g.drawText("OUT", stripArea.getRight() + 2, stripArea.getCentreY() - 8, 34, 16, juce::Justification::centred);
  auto order = proc.getOrder();
  for (int pos = 0; pos + 1 < Chain::kSlots; ++pos) {
    auto a = cards[size_t(order[size_t(pos)])]->getBounds();
    float x0 = float(a.getRight()) + 2.0f, x1 = x0 + 10.0f, y = float(a.getCentreY());
    juce::Path arrow;
    arrow.addArrow({ x0, y, x1, y }, 1.2f, 6.0f, 5.0f);
    g.fillPath(arrow);
  }

  // Footer rule.
  g.setColour(theme::brassDark.withAlpha(0.5f));
  g.drawHorizontalLine(getHeight() - 56, 24.0f, float(getWidth() - 24));

  if (dropHover) {
    g.setColour(theme::phosphor.withAlpha(0.8f));
    g.drawRect(getLocalBounds().reduced(3), 2);
  }
}

void GrimoireView::updateTip() {
  auto* c = juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse();
  if (c == nullptr || !(c == this || isParentOf(c))) return;  // keep the last tip
  juce::String t;
  for (; c != nullptr && c != this && t.isEmpty(); c = c->getParentComponent())
    if (auto* tc = dynamic_cast<juce::TooltipClient*>(c)) t = tc->getTooltip();
  if (t.isEmpty() || t == tipText) return;
  tipText = t;
  repaint(hintArea);
}

void GrimoireView::updateSampleButton() {
  shownSample = proc.getSampleName();
  sampleButton.sampleName = shownSample;
  sampleButton.error = proc.lastSampleError.isNotEmpty();
  sampleButton.playPos = shownSample.isEmpty() ? -1.0f : juce::jmax(0.0f, shownSamplePos);
  juce::String tip = "Open the sampler: load a loop, slice it, rearrange, reverse, repitch, stretch and retrigger "
                     "the slices. Set the source menu to Sample to hear it.";
  if (proc.lastSampleError.isNotEmpty()) tip = proc.lastSampleError + "\n" + tip;
  sampleButton.setTooltip(tip);
  sampleButton.repaint();
  repaint();
}

void GrimoireView::loadSampleFile(const juce::File& f) {
  select(kSamplerPage);
  if (auto* sp = dynamic_cast<SamplerPage*>(page.get())) sp->loadFile(f);
  updateSampleButton();
}

bool GrimoireView::isInterestedInFileDrag(const juce::StringArray& files) {
  for (auto& f : files)
    if (juce::File(f).hasFileExtension(GrimoireProcessor::sampleFormats().removeCharacters("*"))) return true;
  return false;
}

void GrimoireView::filesDropped(const juce::StringArray& files, int, int) {
  dropHover = false;
  for (auto& f : files) {
    juce::File file(f);
    if (file.hasFileExtension(GrimoireProcessor::sampleFormats().removeCharacters("*"))) { loadSampleFile(file); break; }
  }
  repaint();
}

juce::File GrimoireView::audioFileFromText(const juce::String& text) {
  for (auto line : juce::StringArray::fromLines(text)) {
    line = line.trim().unquoted();
    if (line.startsWithIgnoreCase("file:")) line = juce::URL(line).getLocalFile().getFullPathName();
    if (!juce::File::isAbsolutePath(line)) continue;
    juce::File f(line);
    if (f.existsAsFile() && f.hasFileExtension(GrimoireProcessor::sampleFormats().removeCharacters("*"))) return f;
  }
  return {};
}

void GrimoireView::textDropped(const juce::String& text, int, int) {
  dropHover = false;
  auto f = audioFileFromText(text);
  if (f.existsAsFile()) loadSampleFile(f);
  repaint();
}

void GrimoireView::resized() {
  auto r = getLocalBounds();
  // Top strip (standalone): Settings ... minimise, close.
  if (standalone) {
    winCloseBtn.setBounds(getWidth() - 24 - 30, 2, 30, 22);
    winMinBtn.setBounds(winCloseBtn.getX() - 32, 2, 30, 22);
    winMenuBtn.setBounds(20, 2, 80, 22);
  }
  // Header: logo | SAMPLER card (centred) | Undo Redo | Default order.
  const int hy = kTop;
  resetOrder.setBounds(getWidth() - 24 - 120, hy + 14, 120, 26);
  redoBtn.setBounds(resetOrder.getX() - 12 - 54, hy + 14, 54, 26);
  undoBtn.setBounds(redoBtn.getX() - 4 - 54, hy + 14, 54, 26);
  r.removeFromTop(52 + kTop);
  stripArea = r.removeFromTop(118).reduced(48, 4);
  {
    // Centred in the window, clear of the RECURSIVE title on the left and Undo on the right.
    const juce::Font titleFont(juce::FontOptions(26.0f, juce::Font::plain).withKerningFactor(0.32f));
    const int titleRight = 70 + juce::roundToInt(juce::GlyphArrangement::getStringWidth(titleFont, "RECURSIVE"));
    const int margin = juce::jmax(titleRight + 24, getWidth() - undoBtn.getX() + 24);
    sampleButton.setBounds(margin, hy + 6, getWidth() - 2 * margin, 42);
  }
  r.removeFromTop(10);
  auto footer = r.removeFromBottom(56).reduced(24, 6);
  pageArea = r.reduced(24, 4);
  if (page) page->setBounds(pageArea);

  // Footer: IN OUT | input menu | Undo Redo | tooltip text | latency | Size.
  auto row = [&footer](int w) { return footer.removeFromLeft(w); };
  inLabel.setBounds(row(24));
  inGain.setBounds(row(40));
  footer.removeFromLeft(6);
  outLabel.setBounds(row(34));
  outGain.setBounds(row(40));
  footer.removeFromLeft(14);
  sourceBox.setBounds(row(160).withSizeKeepingCentre(160, 26));
  footer.removeFromLeft(18);
  sizeBox.setBounds(footer.removeFromRight(132).withSizeKeepingCentre(132, 26));
  footer.removeFromRight(6);
  info.setBounds(footer.removeFromRight(104));
  footer.removeFromRight(10);
  hintArea = footer;
  layoutCards();
}

void GrimoireView::layoutCards() {
  auto order = proc.getOrder();
  shownOrder = order;
  const int gap = 14;
  const int w = (stripArea.getWidth() - gap * (Chain::kSlots - 1)) / Chain::kSlots;
  for (int pos = 0; pos < Chain::kSlots; ++pos) {
    auto& c = cards[size_t(order[size_t(pos)])];
    c->position = pos;
    c->setBounds(stripArea.getX() + pos * (w + gap), stripArea.getY(), w, stripArea.getHeight());
    c->repaint();
  }
  repaint();
}

void GrimoireView::select(int moduleId) {
  if (moduleId == selected && page != nullptr) return;
  selected = moduleId;
  for (auto& c : cards) { c->selected = c->moduleId == moduleId; c->repaint(); }
  sampleButton.setToggleState(moduleId == kSamplerPage, juce::dontSendNotification);
  page.reset();
  if (moduleId == kSamplerPage) page = std::make_unique<SamplerPage>(proc);
  else page = std::make_unique<ModulePage>(proc, moduleId);
  addAndMakeVisible(*page);
  page->setBounds(pageArea);
}

void GrimoireView::moveModule(int moduleId, int newPosition) {
  auto order = proc.getOrder();
  newPosition = juce::jlimit(0, Chain::kSlots - 1, newPosition);
  std::vector<int> v(order.begin(), order.end());
  auto it = std::find(v.begin(), v.end(), moduleId);
  if (it == v.end()) return;
  v.erase(it);
  v.insert(v.begin() + newPosition, moduleId);
  std::array<int, Chain::kSlots> o;
  std::copy(v.begin(), v.end(), o.begin());
  proc.changeOrder(o);
  layoutCards();
}

void GrimoireView::showSize(int chosenPercent, int actualPercent) {
  if (chosenPercent <= 0) {
    sizeBox.setText("Size: Auto (" + juce::String(actualPercent) + "%)", juce::dontSendNotification);
    return;
  }
  for (int i = 0; i < sizeBox.getNumItems(); ++i)
    if (sizeBox.getItemId(i) == chosenPercent) { sizeBox.setSelectedId(chosenPercent, juce::dontSendNotification); return; }
  sizeBox.setText("Size: " + juce::String(chosenPercent) + "%", juce::dontSendNotification);
}

void GrimoireView::timerCallback() {
  for (auto& card : cards) {
    float pk = proc.getChain().tapOut[card->moduleId].takePeak();
    float lv = juce::jlimit(0.0f, 1.0f, std::sqrt(pk));  // rough perceptual scale
    card->level = lv > card->level ? lv : card->level * 0.85f;
    card->repaint();
  }
  if (proc.getOrder() != shownOrder) layoutCards();  // e.g. state restored by the host, or undo
  float ms = 1000.0f * float(proc.latencySamples.load()) / float(std::max(1.0, proc.getSampleRate()));
  info.setText("latency " + juce::String(ms, 1) + " ms", juce::dontSendNotification);
  if (proc.getSampleName() != shownSample) updateSampleButton();  // e.g. a project was loaded
  const float sp = proc.getPlayer().loopPhase.load();
  if (!shownSample.isEmpty() && std::abs(sp - shownSamplePos) > 0.001f) {
    shownSamplePos = sp;
    sampleButton.playPos = sp;
    sampleButton.repaint();
  }
  if (sampleButton.dropHover != dropHover) { sampleButton.dropHover = dropHover; sampleButton.repaint(); }
  updateUndoButtons();
  updateTip();
  setupStandaloneWindow();
}
// ---- Resizable window ------------------------------------------------------

// The window size is stored as "uiScale" (percent of the 1000x880 design) in the
// plugin state. 0 / missing = "Auto": fit about 78% of the usable screen height.
// (The old "uiWidth" property is ignored on purpose: v0.5 saved a wrong, too
// small value there, see GrimoireEditor::resized.)
static constexpr int kMinPct = 60, kMaxPct = 300;

int GrimoireEditor::autoPercent() {
  auto& displays = juce::Desktop::getInstance().getDisplays();
  const auto* d = displays.getDisplayForPoint(juce::Desktop::getMousePosition());
  if (d == nullptr) d = displays.getPrimaryDisplay();
  if (d == nullptr) return 100;
  const auto area = d->userArea;  // logical pixels (Windows display scaling already applied)
  double byH = area.getHeight() * 0.78 / GrimoireView::kHeight;
  double byW = area.getWidth() * 0.90 / GrimoireView::kWidth;
  return juce::jlimit(kMinPct, kMaxPct, int(std::min(byH, byW) * 100.0));
}

GrimoireEditor::GrimoireEditor(GrimoireProcessor& p) : AudioProcessorEditor(p), proc(p), view(p) {
  addAndMakeVisible(view);
  view.onSizeChoice = [this](int pct) { applySizeChoice(pct); };

  // Pick the size BEFORE setting limits: setResizeLimits() immediately clamps the
  // current (still empty) window, which used to shrink it to the minimum.
  int pct = int(p.apvts.state.getProperty("uiScale", 0));
  if (pct <= 0) pct = autoPercent();
  pct = juce::jlimit(kMinPct, kMaxPct, pct);
  setSize(GrimoireView::kWidth * pct / 100, GrimoireView::kHeight * pct / 100);

  setResizable(true, true);
  setResizeLimits(GrimoireView::kWidth * kMinPct / 100, GrimoireView::kHeight * kMinPct / 100,
                  GrimoireView::kWidth * kMaxPct / 100, GrimoireView::kHeight * kMaxPct / 100);
  if (auto* c = getConstrainer())
    c->setFixedAspectRatio(double(GrimoireView::kWidth) / double(GrimoireView::kHeight));
  setSize(GrimoireView::kWidth * pct / 100, GrimoireView::kHeight * pct / 100);
  ready = true;
  view.showSize(int(p.apvts.state.getProperty("uiScale", 0)) > 0 ? currentPercent() : 0, currentPercent());
}

int GrimoireEditor::currentPercent() const {
  return juce::roundToInt(100.0 * getWidth() / GrimoireView::kWidth);
}

void GrimoireEditor::applySizeChoice(int pct) {
  const bool isAuto = pct <= 0;
  if (isAuto) pct = autoPercent();
  pct = juce::jlimit(kMinPct, kMaxPct, pct);
  choosing = true;
  setSize(GrimoireView::kWidth * pct / 100, GrimoireView::kHeight * pct / 100);
  choosing = false;
  if (isAuto) proc.apvts.state.removeProperty("uiScale", nullptr);
  else proc.apvts.state.setProperty("uiScale", currentPercent(), nullptr);
  view.showSize(isAuto ? 0 : currentPercent(), currentPercent());
}

// JUCE 8 paints Windows windows with Direct2D by default. With our look (text on
// semi-transparent panels inside a scaled view) that dropped most text and turned
// panels black on the owner's PC, so the window always uses the software painter:
// exactly the renderer our test screenshots use.
void GrimoireEditor::useSoftwareRenderer() {
  if (auto* peer = getPeer()) {
    const int idx = peer->getAvailableRenderingEngines().indexOf("Software Renderer");
    if (idx >= 0 && peer->getCurrentRenderingEngine() != idx) peer->setCurrentRenderingEngine(idx);
  }
}

void GrimoireEditor::resized() {
  useSoftwareRenderer();
  const float s = float(getWidth()) / float(GrimoireView::kWidth);
  view.setTransform(juce::AffineTransform::scale(s));
  // Remember sizes the user drags to (not the ones we set while opening).
  if (ready && !choosing && getWidth() > 0) {
    proc.apvts.state.setProperty("uiScale", currentPercent(), nullptr);
    view.showSize(currentPercent(), currentPercent());
  }
}
