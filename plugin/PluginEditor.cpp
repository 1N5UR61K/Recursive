#include "PluginEditor.h"
#include "SamplerPage.h"
#include "ModPanel.h"
#include "Theme.h"
#include "KeyCommandsWindow.h"
#if JucePlugin_Build_Standalone
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#endif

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
    case 1: return "FILTER  -  MS-20 (screams), Polivoks (gritty), Ladder (creamy 24 dB), Diode (rubbery, 303-ish) or Comb (pitched). The Envelope opens it on every note (or audio hit with no MIDI); the follower opens it as the input gets louder.";
    case 2: return "CROSS-MODULATION / SYNTH  -  Cross-mod combines your sound with an oscillator or the sidechain (crossfade > fold > ring mod > XOR > compare > spectral > vocoder). Synth mode turns the oscillator into a voice played by your audio's loudness.";
    case 3: return "MODAL RESONATOR  -  Whatever comes in rings through up to 64 tuned modes: 29 materials from wood, glass and bells to chords, vowels and noise, morphing A > B. Exciter = Internal makes it a synth voice: play it with MIDI, or set Played By = Audio and your beat plays it.";
    case 4: return "GLITCH SLICER  -  Chops the input into tempo-synced cuts: Stutter (repeats and end-of-phrase bursts), Warp (speeding/slowing rolls) or Pusher (drum'n'bass fills). Tempo: DAW follows your project, Free uses the Free BPM knob, Own follows the sampler's clock.";
    default: return "";
  }
}

// v1.2: the notes of a user scale as a one-octave keyboard (C = the Root note). Click a key to add or remove it.
// Each click is one undo step (a parameter gesture on usr1_notes / usr2_notes).
class ScaleKeys : public juce::Component, private juce::Timer {
 public:
  ScaleKeys(GrimoireProcessor& p, int user, juce::Colour acc) : proc(p), which(user), accentCol(acc) {
    param = dynamic_cast<juce::RangedAudioParameter*>(proc.apvts.getParameter(user == 1 ? "usr1_notes" : "usr2_notes"));
    from.setTextWhenNothingSelected("Copy a scale...");
    for (int i = 0; i < mmfx::Scales::kTable; ++i) from.addItem(mmfx::Scales::name(i), i + 1);
    from.onChange = [this] {
      const int i = from.getSelectedId() - 1;
      if (i < 0) return;
      const auto d = mmfx::Scales::get(i);
      int m = 0;
      for (int k = 0; k < d.len; ++k) m |= 1 << d.deg[k];
      setMask(m);
      from.setSelectedId(0, juce::dontSendNotification);
    };
    from.setTooltip("Start from one of the built-in scales, then change single notes.");
    addAndMakeVisible(from);
    clear.onClick = [this] { setMask(1); };
    clear.setTooltip("Keep only the root note.");
    addAndMakeVisible(clear);
    setSize(372, 196);
    startTimerHz(15);  // follows undo / redo and the other page
  }
  int mask() const { return param ? juce::roundToInt(param->convertFrom0to1(param->getValue())) : 0; }
  void setMask(int m) {
    if (param == nullptr) return;
    param->beginChangeGesture();
    param->setValueNotifyingHost(param->convertTo0to1(float(m & 0xFFF)));
    param->endChangeGesture();
    repaint();
  }
  void resized() override {
    auto r = getLocalBounds().reduced(12);
    auto bottom = r.removeFromBottom(26);
    clear.setBounds(bottom.removeFromRight(70));
    bottom.removeFromRight(8);
    from.setBounds(bottom);
  }
  // Key k (0..11) and its rectangle on a 7-white-key keyboard.
  juce::Rectangle<float> keyRect(int k) const {
    auto area = keyArea();
    const float ww = area.getWidth() / 7.0f;
    static const int white[] = { 0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6 };  // white index of each semitone
    static const float black[] = { 0, 0.68f, 0, 1.72f, 0, 0, 3.66f, 0, 4.7f, 0, 5.74f, 0 };
    if (white[k] >= 0) return { area.getX() + ww * float(white[k]), area.getY(), ww, area.getHeight() };
    return { area.getX() + ww * black[k], area.getY(), ww * 0.6f, area.getHeight() * 0.6f };
  }
  juce::Rectangle<float> keyArea() const { return getLocalBounds().reduced(12).withTrimmedTop(40).withTrimmedBottom(36).toFloat(); }
  int keyAt(juce::Point<float> pt) const {
    for (int k : { 1, 3, 6, 8, 10 }) if (keyRect(k).contains(pt)) return k;  // black keys sit on top
    for (int k : { 0, 2, 4, 5, 7, 9, 11 }) if (keyRect(k).contains(pt)) return k;
    return -1;
  }
  void mouseDown(const juce::MouseEvent& e) override {
    const int k = keyAt(e.position);
    if (k >= 0) setMask(mask() ^ (1 << k));
  }
  void paint(juce::Graphics& g) override {
    g.fillAll(kPanel);
    g.setColour(kText);
    g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
    g.drawText("USER " + juce::String(which) + "  NOTES", 12, 8, getWidth() - 24, 18, juce::Justification::left);
    g.setColour(kDim);
    g.setFont(juce::FontOptions(11.5f));
    g.drawText("C = the Pitch / Root note. Lit keys are in the scale; click to change.", 12, 24, getWidth() - 24, 14,
               juce::Justification::left);
    const int m = mask();
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    auto drawKey = [&](int k, bool isBlack) {
      auto r = keyRect(k).reduced(1.0f);
      const bool on = (m >> k) & 1;
      g.setColour(on ? accentCol : (isBlack ? kBg : kPanel2.brighter(0.25f)));
      g.fillRoundedRectangle(r, 3.0f);
      g.setColour(on ? accentCol.brighter(0.5f) : theme::line);
      g.drawRoundedRectangle(r, 3.0f, 1.0f);
      g.setColour(on ? kBg : kDim);
      g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
      g.drawText(names[k], r.removeFromBottom(18.0f), juce::Justification::centred);
    };
    for (int k : { 0, 2, 4, 5, 7, 9, 11 }) drawKey(k, false);
    for (int k : { 1, 3, 6, 8, 10 }) drawKey(k, true);
  }

 private:
  void timerCallback() override {
    if (mask() != shown) { shown = mask(); repaint(); }
  }
  GrimoireProcessor& proc;
  int which;
  juce::Colour accentCol;
  juce::RangedAudioParameter* param = nullptr;
  juce::ComboBox from;
  juce::TextButton clear { "Root only" };
  int shown = -1;
};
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

  // Right-click + drag (setting a modulation amount): the whole span the modulator can
  // reach, as a wide pale band in the modulator's colour with bright ends.
  const auto& rv = s.getProperties()["modRange"];
  if (!rv.isVoid()) {
    const float amt = float(double(rv));
    const bool bi = bool(s.getProperties()["modRangeBi"]);
    const auto rc = juce::Colour(juce::uint32(int(s.getProperties()["modRangeCol"])));
    const float lo = juce::jlimit(0.0f, 1.0f, bi ? pos - std::abs(amt) : std::min(pos, pos + amt));
    const float hi = juce::jlimit(0.0f, 1.0f, bi ? pos + std::abs(amt) : std::max(pos, pos + amt));
    const float rr = radius + 3.5f;
    const float a0 = start + lo * (end - start), a1 = start + hi * (end - start);
    if (a1 - a0 > 0.005f) {
      juce::Path band;
      band.addCentredArc(centre.x, centre.y, rr, rr, 0.0f, a0, a1, true);
      g.setColour(rc.brighter(0.5f).withAlpha(0.45f));
      g.strokePath(band, juce::PathStrokeType(5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
      g.setColour(rc.brighter(0.6f));
      for (float a : { a0, a1 })
        g.drawLine(juce::Line<float>(centre.getPointOnCircumference(rr - 4.0f, a), centre.getPointOnCircumference(rr + 4.0f, a)), 1.6f);
    }
  }

  // Modulation: a thin ring from the knob's own setting to where the modulators
  // push it right now, plus a dot at the live value.
  const auto& mv = s.getProperties()["modPos"];
  if (!mv.isVoid()) {
    const float mp = juce::jlimit(0.0f, 1.0f, float(double(mv)));
    const auto mc = s.getProperties()["modCol"].isVoid() ? theme::phosphor
                                                         : juce::Colour(juce::uint32(int(s.getProperties()["modCol"])));
    const float ma = start + mp * (end - start);
    const float rr = radius + 3.5f;
    juce::Path ring;
    ring.addCentredArc(centre.x, centre.y, rr, rr, 0.0f, std::min(angle, ma), std::max(angle, ma), true);
    g.setColour(mc.withAlpha(0.85f));
    g.strokePath(ring, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(mc.brighter(0.4f));
    g.fillEllipse(juce::Rectangle<float>(4.0f, 4.0f).withCentre(centre.getPointOnCircumference(rr, ma)));
  }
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
  if (s.getMinimum() < 0.0 && s.getMaximum() > 0.0) {  // bipolar (mod amounts): fill from the centre
    const float c = r.getCentreX();
    g.fillRect(juce::Rectangle<float>(std::min(c, pos), r.getY() + 1.0f, std::max(1.0f, std::abs(pos - c)), r.getHeight() - 2.0f));
    g.setColour(theme::line);
    g.fillRect(juce::Rectangle<float>(c - 0.5f, r.getY() + 2.0f, 1.0f, r.getHeight() - 4.0f));
  } else {
    g.fillRoundedRectangle(r.withWidth(std::max(2.0f, pos - float(x))), 3.0f);
  }
  g.setColour(col);
  g.fillRect(juce::Rectangle<float>(std::max(r.getX(), pos - 1.5f), r.getY() + 2.0f, 1.5f, r.getHeight() - 4.0f));
  g.setColour(theme::brassDark);
  g.drawRoundedRectangle(r.reduced(0.5f), 3.0f, 1.0f);
}
// ---- Slot card -------------------------------------------------------------

SlotCard::SlotCard(GrimoireView& e, GrimoireProcessor& p, int id) : moduleId(id), editor(e), proc(p) {
  juce::String pre = params::slotPrefix(id);
  setTooltip("Click to edit. Click the name to change the module (any slot can be any module). Drag to reorder.");
  power.setTooltip("On / off");
  addAndMakeVisible(power);
  aPower = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.apvts, pre + "_on", power);

  mix.setSliderStyle(juce::Slider::LinearBar);
  mix.setColour(juce::Slider::backgroundColourId, kPanel2);
  mix.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
  mix.setTooltip("Dry / wet. (Right-click: modulate it.)");
  mix.setComponentID(pre + "_mix");  // modulation ring + right-click modulation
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
  refreshType();
}

int SlotCard::type() const { return proc.slotType(moduleId); }

void SlotCard::refreshType() {
  power.setColour(juce::ToggleButton::tickColourId, accent(type()));
  mix.setColour(juce::Slider::trackColourId, accent(type()).withAlpha(0.55f));
  repaint();
}

// The module type menu (click on the name): any slot can hold any of the five modules.
void SlotCard::showTypeMenu() {
  juce::PopupMenu m;
  m.addSectionHeader("Module in this slot");
  for (int t = 0; t < mmfx::MODULE_COUNT; ++t) m.addItem(t + 1, Chain::moduleName(t), true, t == type());
  juce::Component::SafePointer<SlotCard> safe(this);
  m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(localAreaToGlobal(nameArea())),
                  [safe](int r) {
                    if (safe == nullptr || r <= 0) return;
                    safe->proc.changeType(safe->moduleId, r - 1);
                    safe->editor.typesChanged();
                  });
}

void SlotCard::paint(juce::Graphics& g) {
  auto r = getLocalBounds().toFloat().reduced(1.0f);
  const int t = type();
  auto col = accent(t);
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

  theme::moduleGlyph(g, t, { 20.0f, 20.0f }, 8.0f, selected ? col : col.withAlpha(0.8f), 1.1f);
  g.setColour(kText);
  const juce::FontOptions nameFont(19.0f, juce::Font::bold);
  g.setFont(nameFont);
  const juce::String name = juce::String(Chain::moduleName(t)).toUpperCase();
  g.drawText(name, 10, 28, getWidth() - 20, 22, juce::Justification::left);
  // A small arrow after the name: click the name to change the module type.
  const float nx = 10.0f + std::min(float(getWidth() - 34), juce::GlyphArrangement::getStringWidth(juce::Font(nameFont), name)) + 7.0f;
  juce::Path arrow;
  arrow.addTriangle(nx, 36.0f, nx + 8.0f, 36.0f, nx + 4.0f, 41.0f);
  g.setColour(hover || selected ? kText.withAlpha(0.8f) : kDim.withAlpha(0.7f));
  g.fillPath(arrow);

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

void SlotCard::mouseDown(const juce::MouseEvent& e) {
  editor.select(moduleId);
  if (nameArea().contains(e.getPosition()) && e.mods.isLeftButtonDown()) showTypeMenu();
}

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

// ---- Range cell (Sediment Pitch / Pan Spread) ----------------------------------------------------

RangeCell::RangeCell(GrimoireProcessor& p, const juce::String& minId_, const juce::String& maxId_, float minR, float maxR,
                     bool semitones, juce::Colour c)
    : proc(p), minId(minId_), maxId(maxId_), minRange(minR), maxRange(maxR), semis(semitones), col(c) {
  for (auto* k : { &mn, &mx }) {
    k->setColour(juce::Slider::rotarySliderFillColourId, col);
    k->setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    k->setPopupDisplayEnabled(true, true, nullptr);
    addChildComponent(*k);
  }
  mn.setComponentID(minId);
  mx.setComponentID(maxId);
  aMn = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.apvts, minId, mn);
  aMx = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.apvts, maxId, mx);
  for (auto* pr : { p.apvts.getParameter(minId), p.apvts.getParameter(maxId) })
    if (pr != nullptr) { (pr == p.apvts.getParameter(minId) ? mn : mx).setDoubleClickReturnValue(true, pr->convertFrom0to1(pr->getDefaultValue())); }
  startTimerHz(20);
}

void RangeCell::setTips(const juce::String& big, const juce::String& a, const juce::String& b) {
  setTooltip(big);
  mn.setTooltip(a);
  mx.setTooltip(b);
}

juce::Rectangle<int> RangeCell::dialArea() const {
  auto r = getLocalBounds().withTrimmedBottom(18);
  const int s = std::min(r.getWidth(), r.getHeight());
  return r.withSizeKeepingCentre(s, s);
}

void RangeCell::resized() {
  const auto d = dialArea();
  const int k = std::max(26, d.getWidth() * 5 / 11);
  mn.setBounds(juce::Rectangle<int>(d.getX() - k / 4, d.getBottom() - k, k, k));
  mx.setBounds(juce::Rectangle<int>(d.getRight() - k * 3 / 4, d.getBottom() - k, k, k));
}

float RangeCell::frac(const juce::String& id, float range) const {
  return juce::jlimit(0.0f, 1.0f, std::abs(proc.apvts.getRawParameterValue(id)->load()) / std::max(0.0001f, range));
}

void RangeCell::timerCallback() {
  const bool over = isShowing() && getScreenBounds().contains(juce::Desktop::getMousePosition());
  const bool busy = mn.isMouseButtonDown() || mx.isMouseButtonDown() || dragging;
  const bool show = over || busy || forced;
  if (show != hover) { hover = show; mn.setVisible(show); mx.setVisible(show); }
  repaint();
}

void RangeCell::paint(juce::Graphics& g) {
  const auto d = dialArea().toFloat().reduced(hover ? 10.0f : 6.0f);
  const float cx = d.getCentreX(), cy = d.getCentreY(), r = d.getWidth() * 0.5f;
  const float a0 = 0.75f * juce::MathConstants<float>::pi;  // sweep per side: 135 degrees from the top centre
  const float up = 0.0f;
  const float fMin = frac(minId, minRange), fMax = frac(maxId, maxRange);
  auto arc = [&](float from, float to, float rad, float w, juce::Colour c) {
    juce::Path p;
    p.addCentredArc(cx, cy, rad, rad, 0.0f, from, to, true);
    g.setColour(c);
    g.strokePath(p, juce::PathStrokeType(w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
  };
  const float rr = r - 2.0f;
  arc(-a0, a0, rr, 3.0f, theme::screen.brighter(0.25f));                 // the track
  if (fMin > 0.001f) arc(-a0 * fMin, up, rr, 3.5f, col);                // Min: from the centre to the left
  if (fMax > 0.001f) arc(up, a0 * fMax, rr, 3.5f, col);                 // Max: from the centre to the right
  // body
  g.setColour(theme::screen.brighter(0.12f));
  g.fillEllipse(juce::Rectangle<float>(r * 1.36f, r * 1.36f).withCentre({ cx, cy }));
  g.setColour(theme::brass.withAlpha(0.55f));
  g.drawEllipse(juce::Rectangle<float>(r * 1.36f, r * 1.36f).withCentre({ cx, cy }), 1.2f);
  // the two ends as pointers, and a centre tick
  auto tick = [&](float ang, juce::Colour c, float len) {
    const float sx = std::sin(ang), sy = -std::cos(ang);
    g.setColour(c);
    g.drawLine(cx + sx * r * 0.25f, cy + sy * r * 0.25f, cx + sx * r * len, cy + sy * r * len, 2.0f);
  };
  tick(0.0f, theme::brass.withAlpha(0.5f), 0.6f);
  if (fMin > 0.001f) tick(-a0 * fMin, juce::Colours::white.withAlpha(0.9f), 0.62f);
  if (fMax > 0.001f) tick(a0 * fMax, juce::Colours::white.withAlpha(0.9f), 0.62f);
  // numbers
  const float vMin = proc.apvts.getRawParameterValue(minId)->load(), vMax = proc.apvts.getRawParameterValue(maxId)->load();
  juce::String t = semis ? juce::String(juce::roundToInt(vMin)) + " / +" + juce::String(juce::roundToInt(vMax)) + " st"
                         : juce::String(juce::roundToInt(vMin * 100.0f)) + "% / " + juce::String(juce::roundToInt(vMax * 100.0f)) + "%";
  if (!semis) t = "L " + juce::String(juce::roundToInt(vMin * 100.0f)) + "%  R " + juce::String(juce::roundToInt(vMax * 100.0f)) + "%";
  g.setColour(theme::text);
  g.setFont(juce::FontOptions(12.5f));
  g.drawText(t, getLocalBounds().removeFromBottom(16), juce::Justification::centred);
}


void RangeCell::setBoth(float v) {
  v = juce::jlimit(0.0f, 1.0f, v);
  auto* pm = proc.apvts.getParameter(minId);
  auto* px = proc.apvts.getParameter(maxId);
  if (pm != nullptr) pm->setValueNotifyingHost(pm->convertTo0to1((semis ? -1.0f : 1.0f) * v * minRange));
  if (px != nullptr) px->setValueNotifyingHost(px->convertTo0to1(v * maxRange));
}

void RangeCell::mouseDown(const juce::MouseEvent& e) {
  if (!dialArea().contains(e.getPosition())) return;
  dragging = true;
  dragY = e.y;
  dragStart = std::max(frac(minId, minRange), frac(maxId, maxRange));
  for (auto* id : { &minId, &maxId })
    if (auto* pr = proc.apvts.getParameter(*id)) pr->beginChangeGesture();
}

void RangeCell::mouseDrag(const juce::MouseEvent& e) {
  if (!dragging) return;
  setBoth(dragStart + float(dragY - e.y) / (e.mods.isShiftDown() ? 800.0f : 160.0f));
}

void RangeCell::mouseUp(const juce::MouseEvent&) {
  if (!dragging) return;
  dragging = false;
  for (auto* id : { &minId, &maxId })
    if (auto* pr = proc.apvts.getParameter(*id)) pr->endChangeGesture();
}

void RangeCell::mouseDoubleClick(const juce::MouseEvent& e) {
  if (!dialArea().contains(e.getPosition())) return;
  for (auto* id : { &minId, &maxId })
    if (auto* pr = proc.apvts.getParameter(*id)) {
      pr->beginChangeGesture();
      pr->setValueNotifyingHost(pr->getDefaultValue());
      pr->endChangeGesture();
    }
}

// ---- Module page -----------------------------------------------------------

ModulePage::ModulePage(GrimoireProcessor& p, int slotIndex)
    : proc(p), slot(slotIndex), moduleId(p.slotType(slotIndex)), blurb(::blurb(moduleId)) {
  const int id = moduleId;  // the module type this slot holds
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
      c->slider = std::make_unique<ModSlider>(juce::Slider::RotaryHorizontalVerticalDrag,
                                              juce::Slider::TextBoxBelow);
      c->slider->setTextBoxStyle(juce::Slider::TextBoxBelow, false, 80, 16);
      c->slider->setColour(juce::Slider::rotarySliderFillColourId, col);
      c->slider->setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
      c->slider->setComponentID(P(item.id));  // lets the modulation ring (and right-click menu) find it
      addAndMakeVisible(*c->slider);
      c->aS = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.apvts, P(item.id), *c->slider);
      if (auto* prm = p.apvts.getParameter(P(item.id)))
        c->slider->setDoubleClickReturnValue(true, prm->convertFrom0to1(prm->getDefaultValue()));
    } else if (item.ctl == params::Ctl::Choice) {
      c->label = std::make_unique<juce::Label>("", item.label);
      c->label->setFont(juce::FontOptions(12.0f));
      c->label->setColour(juce::Label::textColourId, kDim);
      addAndMakeVisible(*c->label);
      c->id = item.id;
      c->combo = std::make_unique<juce::ComboBox>();
      auto* prm = dynamic_cast<juce::AudioParameterChoice*>(p.apvts.getParameter(P(item.id)));
      addAndMakeVisible(*c->combo);
      if (item.id == "wrp_carrier" && prm != nullptr) {
        // v1.4: the menu shows the waves in a musical order (the FM family together) while the saved values keep
        // their append-only order: items are linked by id (= value + 1), never by position.
        for (int v : params::carrierMenuOrder())
          if (v < prm->choices.size()) c->combo->addItem(prm->choices[v], v + 1);
        auto* box = c->combo.get();
        c->aP = std::make_unique<juce::ParameterAttachment>(
            *prm, [box](float v) { box->setSelectedId(juce::roundToInt(v) + 1, juce::dontSendNotification); }, nullptr);
        auto* att = c->aP.get();
        box->onChange = [box, att] { if (box->getSelectedId() > 0) att->setValueAsCompleteGesture(float(box->getSelectedId() - 1)); };
        att->sendInitialUpdate();
      } else {
        if (prm != nullptr) c->combo->addItemList(prm->choices, 1);
        c->aC = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.apvts, P(item.id), *c->combo);
      }
    } else {
      c->toggle = std::make_unique<juce::ToggleButton>(item.label);
      c->toggle->setColour(juce::ToggleButton::tickColourId, col);
      addAndMakeVisible(*c->toggle);
      c->id = item.id;
      c->aB = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.apvts, P(item.id), *c->toggle);
    }
    const juce::String tip = params::tooltip(item.id);
    if (c->slider) c->slider->setTooltip(tip);
    if (c->combo) c->combo->setTooltip(tip);
    if (c->toggle) c->toggle->setTooltip(tip);
    if (c->label) c->label->setTooltip(tip);
    controls.push_back(std::move(c));
  }
  // v1.6: Sediment's Pitch and Pan Spread get a Min / Max dial in place of their plain knobs.
  if (id == mmfx::MODULE_GLITCH)
    for (auto& c : controls)
      if (c->id == "sed_pitch" || c->id == "sed_pan") {
        const bool pitch = c->id == "sed_pitch";
        c->slider->setVisible(false);
        auto cell = std::make_unique<RangeCell>(p, P(pitch ? "sed_pmin" : "sed_panl"), P(pitch ? "sed_pmax" : "sed_panr"),
                                                pitch ? 24.0f : 1.0f, pitch ? 24.0f : 1.0f, pitch, col);
        cell->setTips(params::tooltip(c->id.toRawUTF8()), params::tooltip(pitch ? "sed_pmin" : "sed_panl"), params::tooltip(pitch ? "sed_pmax" : "sed_panr"));
        addAndMakeVisible(*cell);
        rangeCells.push_back(std::move(cell));
        rangeOwner.push_back(c->id);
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
      add(new vis::TransferView(chain.tapIn[slot], col, [this, &apv](float x) {
            int algo = juce::roundToInt(apv.getRawParameterValue(P("drv_algo"))->load());
            float k = apv.getRawParameterValue(P("drv_char"))->load();
            float gdb = apv.getRawParameterValue(P("drv_drive"))->load();
            float g = juce::Decibels::decibelsToGain(gdb);
            float y = mmfx::DriveModule::transfer(algo, x * g, k);
            float ref = std::fabs(mmfx::DriveModule::transfer(algo, g, k));
            if (algo >= 2) ref = 1.0f;  // digital types: show real clipping levels
            return y / std::max(ref, 0.2f);
          }), 1.0f);
      add(new vis::ScopeView(chain.tapIn[slot], chain.tapOut[slot], col), 3.0f);
      break;
    case mmfx::MODULE_FILTER: {
      auto* s = new vis::SpectrumView(chain.tapOut[slot], sr, col, "spectrum + filter response");
      auto& flt = chain.filterAt[slot];
      s->marker = [&flt] { return flt.displayCutoff.load(); };
      s->overlay = [this, &apv, &flt](float hz) {
        return mmfx::FilterModule::responseDb(
            juce::roundToInt(apv.getRawParameterValue(P("flt_model"))->load()),
            juce::roundToInt(apv.getRawParameterValue(P("flt_mode"))->load()),
            flt.displayCutoff.load(), apv.getRawParameterValue(P("flt_res"))->load(), hz);
      };
      add(s, 1.0f);
      break;
    }
    case mmfx::MODULE_WARPS:
      add(new vis::ScopeView(chain.tapIn[slot], chain.tapOut[slot], col), 1.0f);
      {
        auto* ov = new vis::OscView(chain.tapOut[slot], sr, col);
        auto& wm = chain.warpsAt[slot];
        // Live values (after modulation) while Morphic runs; the knobs while it is off.
        auto live = [this, &apv, &wm](std::atomic<float>& v, const char* id) {
          return [this, &apv, &v, id] { return apv.getRawParameterValue(onId())->load() > 0.5f ? v.load() : apv.getRawParameterValue(P(id))->load(); };
        };
        ov->carrier = [this, &apv] { return juce::roundToInt(apv.getRawParameterValue(P("wrp_carrier"))->load()); };
        ov->alt = [this, &apv] {
          if (juce::roundToInt(apv.getRawParameterValue(P("wrp_mode"))->load()) != 1) return -1.0f;
          return apv.getRawParameterValue(P("wrp_algo"))->load();
        };
        ov->fmLaw = [this, &apv] {
          if (juce::roundToInt(apv.getRawParameterValue(P("wrp_mode"))->load()) != 1) return int(mmfx::FM_LEGACY);
          return mmfx::fmLawFromKnob(apv.getRawParameterValue(P("wrp_algo"))->load());
        };
        ov->pw = live(wm.livePw, "wrp_pw");
        ov->wtPos = live(wm.liveWtPos, "wrp_wtpos");
        ov->shape = live(wm.liveShape, "wrp_shape");
        ov->table = [this, &p] { return p.getWavetable(slot); };
        ov->tableName = [this, &p] { return p.wavetableName(slot); };
        add(ov, 1.0f);
      }
      break;
    case mmfx::MODULE_RINGS:
      {
        auto* mv = new vis::ModesView(chain.tapOut[slot], sr, col, "spectrum  -  resonant partials");
        auto& rm = chain.ringsAt[slot];
        mv->active = [&rm] { return rm.bankShown.load(); };
        mv->modes = [&rm](float* hz, float* gain, int max) {
          const int n = std::min(max, rm.bank.shownCount.load());
          for (int k = 0; k < n; ++k) { hz[k] = rm.bank.shownHz[k].load(); gain[k] = rm.bank.shownGain[k].load(); }
          return n;
        };
        mv->label = [this, &apv] {
          const int a = juce::roundToInt(apv.getRawParameterValue(P("rng_mata"))->load());
          const int b = juce::roundToInt(apv.getRawParameterValue(P("rng_matb"))->load());
          const int m = juce::roundToInt(100.0f * apv.getRawParameterValue(P("rng_morph"))->load());
          return juce::String(mmfx::ModalBank::materialName(a)) + "  >  " + mmfx::ModalBank::materialName(b) + "   " + juce::String(m) + "%";
        };
        add(mv, 2.0f);
      }
      add(new vis::ScopeView(chain.tapIn[slot], chain.tapOut[slot], col), 1.0f);
      break;
    case mmfx::MODULE_GLITCH:
      add(new vis::CutView(chain.glitchAt[slot].display, col), 1.0f);
      add(new vis::HistoryView(chain.tapOut[slot], sr, col, nullptr), 2.0f);
      break;
    default: break;
  }

  if (id == mmfx::MODULE_GLITCH) {
    tempoInfo.setFont(juce::FontOptions(14.0f, juce::Font::bold));
    tempoInfo.setColour(juce::Label::textColourId, col);
    tempoInfo.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(tempoInfo);
  }

  if (id == mmfx::MODULE_WARPS) {
    for (auto* b : { &wtLoad, &wtFromSample, &wtPrev, &wtNext }) { b->setColour(juce::TextButton::buttonColourId, kPanel2); addChildComponent(*b); }
    wtPrev.setTooltip("Previous wavetable in the same folder.");
    wtNext.setTooltip("Next wavetable in the same folder.");
    auto step = [this](int dir) {
      juce::String err;
      if (!proc.stepWavetable(dir, err, slot)) wtName.setText(err, juce::dontSendNotification);
    };
    wtPrev.onClick = [step] { step(-1); };
    wtNext.onClick = [step] { step(1); };
    wtName.setFont(juce::FontOptions(12.5f));
    wtName.setColour(juce::Label::textColourId, kDim);
    addChildComponent(wtName);
    wtLoad.setTooltip("Load a wavetable (a WAV file of single-cycle waves, e.g. 2048 samples each; any other sound is cut into 64 waves).");
    wtFromSample.setTooltip("Make a wavetable from the sampler's sample (its loop region, cut into 64 waves). Also saved to Documents\\Recursive\\Wavetables.");
    wtLoad.onClick = [this] {
      chooser = std::make_unique<juce::FileChooser>("Load a wavetable", juce::File(), "*.wav;*.aif;*.aiff;*.flac");
      chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                           [this](const juce::FileChooser& fc) {
                             const auto f = fc.getResult();
                             if (!f.existsAsFile()) return;
                             juce::String err;
                             if (!proc.loadWavetable(f, err, slot)) wtName.setText(err, juce::dontSendNotification);
                           });
    };
    wtFromSample.onClick = [this] {
      juce::String err;
      if (!proc.wavetableFromSample(err, slot)) wtName.setText(err, juce::dontSendNotification);
    };
  }
  if (id == mmfx::MODULE_RINGS) detector = &chain.ringsAt[slot].detector;
  if (id == mmfx::MODULE_WARPS) detector = &chain.warpsAt[slot].detector;
  if (detector) lastHits = detector->hits.load();

  scaleNotes.setTooltip("Pick the notes of this user scale (shared by every Morphic and Plangent, and the sampler).");
  scaleNotes.onClick = [this] {
    const int sc = juce::roundToInt(proc.apvts.getRawParameterValue(P(moduleId == mmfx::MODULE_WARPS ? "wrp_scale" : "rng_scale"))->load());
    auto keys = std::make_unique<ScaleKeys>(proc, sc == mmfx::Scales::kUser2 ? 2 : 1, accent(moduleId));
    auto* top = getTopLevelComponent();
    juce::CallOutBox::launchAsynchronously(std::move(keys), top->getLocalArea(this, scaleNotes.getBounds()), top);
  };
  addChildComponent(scaleNotes);

  startTimerHz(20);
  timerCallback();
}

void ModulePage::timerCallback() {
  auto& apv = proc.apvts;
  auto val = [this, &apv](const char* id) { return juce::roundToInt(apv.getRawParameterValue(P(id))->load()); };
  if (scaleCombo != nullptr) {
    const int sc = val(moduleId == mmfx::MODULE_WARPS ? "wrp_scale" : "rng_scale");
    if (sc != shownScale) {
      shownScale = sc;
      const bool user = sc == mmfx::Scales::kUser1 || sc == mmfx::Scales::kUser2;
      auto cell = scaleCell;
      scaleNotes.setVisible(user);
      if (user) scaleNotes.setBounds(cell.removeFromRight(62));
      scaleCombo->setBounds(user ? cell.withTrimmedRight(6) : scaleCell);
    }
  }
  auto dim = [this](std::function<bool(const juce::String&)> active) {
    for (auto& c : controls) {
      float a = active(c->id) ? 1.0f : 0.3f;
      if (c->slider) c->slider->setAlpha(a);
      if (c->combo) c->combo->setAlpha(a);
      if (c->label) c->label->setAlpha(a);
    }
  };
  if (moduleId == mmfx::MODULE_RINGS) {
    const int trig = val("rng_trig"), notes = val("rng_notes"), model = val("rng_model");
    hitActive = trig != 0 || notes != 0;
    dim([&](const juce::String& id) {
      if (id == "rng_notes") return true;
      if (id == "rng_scale") return notes != 0;
      return params::crystalKnobActive(id, trig, notes, model);
    });
  }
  if (moduleId == mmfx::MODULE_WARPS) {
    const int mode = val("wrp_mode"), notes = val("wrp_notes"), carrier = val("wrp_carrier");
    hitActive = mode != 0;
    dim([&](const juce::String& id) { return params::metamorphActive(id, mode, notes, carrier); });
    {  // v1.3: in Synth with an FM wave the Algorithm knob picks the FM type: its label says which.
      juce::String algoLabel = "Algorithm";
      const float algo = apv.getRawParameterValue(P("wrp_algo"))->load();
      if (mode == 1 && mmfx::oscIsFm(carrier)) {
        static const char* laws[] = { "Expo FM", "Linear FM", "Thru-Zero FM" };
        algoLabel = laws[mmfx::fmLawFromKnob(algo)];
      } else if (mode == 1 && mmfx::oscHasAltKnob(carrier)) {  // v1.4: the knob's job on this wave
        static const char* pd[] = { "PD Saw", "PD Pulse", "PD Reso" };
        static const char* voicing[] = { "Close", "1st Inversion", "2nd Inversion", "Open" };
        switch (carrier) {
          case mmfx::OSC_SQUARE: algoLabel = "Sub"; break;
          case mmfx::OSC_SUPERSAW: algoLabel = "Mix"; break;
          case mmfx::OSC_FOLD: algoLabel = "Symmetry"; break;
          case mmfx::OSC_FORMANT: algoLabel = "Width"; break;
          case mmfx::OSC_HARMONICS: algoLabel = "Odd / Even"; break;
          case mmfx::OSC_CHORD: algoLabel = voicing[std::min(3, int(algo * 4.0f))]; break;
          case mmfx::OSC_PHASEDIST: algoLabel = pd[mmfx::pdTypeFromKnob(algo)]; break;
          default: break;
        }
      }
      for (auto& c : controls)
        if (c->id == "wrp_algo" && c->label->getText() != algoLabel) c->label->setText(algoLabel, juce::dontSendNotification);
    }
    if (carrier * 10 + mode != shownCarrier) {
      shownCarrier = carrier * 10 + mode;
      for (auto& c : controls) {  // v1.3: tips that follow the mode and the wave
        juce::String tip = params::morphicTip(c->id, mode, carrier);
        if (tip.isEmpty() && (c->id == "wrp_shape" || c->id == "wrp_timbre" || c->id == "wrp_algo")) tip = params::tooltip(c->id);
        if (tip.isEmpty()) continue;
        if (c->slider) c->slider->setTooltip(tip);
        if (c->label) c->label->setTooltip(tip);
      }
      const bool wt = carrier == 5;
      // Wave Shape, Pulse Width and WT Position share one place: the one this wave uses shows.
      const juce::String shown = carrier == 4 ? "wrp_pw" : wt ? "wrp_wtpos" : "wrp_shape";
      for (auto& c : controls)
        if (c->id == "wrp_shape" || c->id == "wrp_pw" || c->id == "wrp_wtpos") {
          c->slider->setVisible(c->id == shown);
          c->label->setVisible(c->id == shown);
        }
      wtLoad.setVisible(wt);
      wtPrev.setVisible(wt);
      wtNext.setVisible(wt);
      wtFromSample.setVisible(wt && !edition::kCore);  // Core has no sampler
      wtName.setVisible(wt);
    }
    if (carrier == 5) {
      const auto n = proc.wavetableName(slot);
      const auto t = n.isEmpty() ? juce::String("no wavetable yet (plays a sine)") : "wavetable: " + n;
      if (!wtName.getText().startsWith("wavetable") && !wtName.getText().startsWith("no wavetable") && wtName.getText().isNotEmpty()
          && n == lastWtName) {
        // keep showing the last error until something changes
      } else if (wtName.getText() != t) {
        wtName.setText(t, juce::dontSendNotification);
      }
      lastWtName = n;
    }
  }
  if (detector != nullptr) {
    const int h = detector->hits.load();
    if (h != lastHits) { lastHits = h; hitGlow = 1.0f; }
    else hitGlow *= 0.7f;
    repaint(hitLightArea());
  }
  if (moduleId == mmfx::MODULE_FILTER) {
    int model = juce::roundToInt(apv.getRawParameterValue(P("flt_model"))->load());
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
    int style = juce::roundToInt(apv.getRawParameterValue(P("sed_style"))->load());
    const int mode = juce::roundToInt(apv.getRawParameterValue(P("sed_sync"))->load());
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
    else t = "No DAW tempo - using Free BPM: " + juce::String(apv.getRawParameterValue(P("sed_bpm"))->load(), 1) + " BPM";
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
  // Knob group headings (Magma): small caps name with a hairline either side.
  for (const auto& gb : groupBoxes) {
    auto b = gb.first.toFloat();
    g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
    const float tw = juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), gb.second) + 16.0f;
    const float y = b.getCentreY();
    g.setColour(accent(moduleId).withAlpha(0.45f));
    g.drawHorizontalLine(int(y), b.getX(), b.getCentreX() - tw * 0.5f);
    g.drawHorizontalLine(int(y), b.getCentreX() + tw * 0.5f, b.getRight());
    g.setColour(accent(moduleId).interpolatedWith(kText, 0.35f));
    g.drawText(gb.second, b, juce::Justification::centred);
  }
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
    if (c->id == "wrp_scale" || c->id == "rng_scale") { scaleCell = c->combo->getBounds(); scaleCombo = c->combo.get(); shownScale = -1; }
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
  if (moduleId == mmfx::MODULE_WARPS) {
    bottom.removeFromLeft(10);
    wtLoad.setBounds(bottom.removeFromLeft(140));
    bottom.removeFromLeft(4);
    wtPrev.setBounds(bottom.removeFromLeft(30));
    bottom.removeFromLeft(2);
    wtNext.setBounds(bottom.removeFromLeft(30));
    bottom.removeFromLeft(8);
    wtFromSample.setBounds(bottom.removeFromLeft(110));
    bottom.removeFromLeft(10);
    wtName.setBounds(bottom);
  }
  area.removeFromBottom(8);

  // v1.5 Magma: two rows in groups. Cutoff Resonance Drive | ENVELOPE FOLLOWER Amount Threshold Release,
  // then ENVELOPE Attack Decay Sustain Release Env Amount.
  groupBoxes.clear();
  if (moduleId == mmfx::MODULE_FILTER) {
    const int cw = area.getWidth() / 6;
    const int head = 18;
    const int ch = std::min((area.getHeight() - 2 * head) / 2, 124);
    auto rowArea = [&](int r) { return juce::Rectangle<int>(area.getX(), area.getY() + r * (ch + head) + head, area.getWidth(), ch); };
    auto place = [&](const char* id, int r, int col) {
      for (auto& c : controls)
        if (c->id == id) {
          auto row = rowArea(r);
          auto cell = juce::Rectangle<int>(row.getX() + col * cw, row.getY(), cw, ch).reduced(6, 2);
          c->label->setBounds(cell.removeFromTop(18));
          c->slider->setBounds(cell);
        }
    };
    place("flt_cutoff", 0, 0); place("flt_res", 0, 1); place("flt_drive", 0, 2);
    place("flt_env", 0, 3); place("flt_thresh", 0, 4); place("flt_release", 0, 5);
    place("flt_eatk", 1, 0); place("flt_edec", 1, 1); place("flt_esus", 1, 2); place("flt_erel", 1, 3); place("flt_eamt", 1, 4);
    groupBoxes.push_back({ juce::Rectangle<int>(area.getX() + 3 * cw + 6, rowArea(0).getY() - head, 3 * cw - 12, head), "ENVELOPE FOLLOWER" });
    groupBoxes.push_back({ juce::Rectangle<int>(area.getX() + 6, rowArea(1).getY() - head, 5 * cw - 12, head), "ENVELOPE" });
    repaint();
    return;
  }

  // Knob grid (Pulse Width and WT Position sit in Wave Shape's place).
  auto shared = [this](const Control& c) { return moduleId == mmfx::MODULE_WARPS && (c.id == "wrp_wtpos" || c.id == "wrp_pw"); };
  int nKnobs = 0;
  for (auto& c : controls) if (c->kind == params::Ctl::Knob && !shared(*c)) ++nKnobs;
  if (nKnobs == 0) return;
  const int perRow = std::min(nKnobs, nKnobs > 14 ? 9 : nKnobs > 12 ? 7 : 6);
  const int rows = (nKnobs + perRow - 1) / perRow;
  const int cw = area.getWidth() / perRow;
  const int ch = std::min(area.getHeight() / rows, 130);
  int i = 0;
  juce::Rectangle<int> pwLabel, pwSlider;
  for (auto& c : controls) {
    if (c->kind != params::Ctl::Knob) continue;
    if (shared(*c)) { c->label->setBounds(pwLabel); c->slider->setBounds(pwSlider); continue; }
    if (c->id == "wrp_shape") {
      int rr = i / perRow, cc = i % perRow;
      juce::Rectangle<int> cell(area.getX() + cc * cw, area.getY() + rr * ch, cw, ch);
      cell = cell.reduced(6, 2);
      pwLabel = cell.removeFromTop(18);
      pwSlider = cell;
    }
    int rr = i / perRow, cc = i % perRow;
    juce::Rectangle<int> cell(area.getX() + cc * cw, area.getY() + rr * ch, cw, ch);
    cell = cell.reduced(6, 2);
    c->label->setBounds(cell.removeFromTop(18));
    c->slider->setBounds(cell);
    for (size_t k = 0; k < rangeOwner.size(); ++k)
      if (rangeOwner[k] == c->id) rangeCells[k]->setBounds(cell);
    ++i;
  }
}

// ---- Editor ----------------------------------------------------------------

static constexpr int kSamplerPage = 5;

GrimoireView::GrimoireView(GrimoireProcessor& p) : proc(p), info(p) {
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
  inGain.setComponentID("in_gain");
  outGain.setComponentID("out_gain");
  inGain.setTooltip(params::tooltip("in_gain"));
  outGain.setTooltip(params::tooltip("out_gain"));
  resetOrder.setTooltip("Put the modules back in the default order: Erosion > Magma > Morphic > Plangent > Sediment.");

  addAndMakeVisible(info);

  resetOrder.onClick = [this] { proc.changeOrder(Chain::defaultOrder()); layoutCards(); };
  addAndMakeVisible(resetOrder);

  // Settings (footer, far right): window size, start-up state, standalone audio settings.
  settingsBtn.setTooltip(p.wrapperType == juce::AudioProcessor::wrapperType_Standalone
                             ? "Settings: window size, My commands (key commands), load the last state at start-up, "
                               "audio / MIDI settings, save or load the state, reset."
                             : "Settings: window size, My commands (key commands).");
  settingsBtn.setTriggeredOnMouseDown(true);
  settingsBtn.onClick = [this] { showSettingsMenu(); };
  addAndMakeVisible(settingsBtn);

  // Undo / redo, Modulation.
  undoBtn.onClick = [this] { proc.undo(); afterUndo(); };
  redoBtn.onClick = [this] { proc.redo(); afterUndo(); };
  addAndMakeVisible(undoBtn);
  addAndMakeVisible(redoBtn);
  modBtn.setClickingTogglesState(false);
  modBtn.setTooltip("Modulation: opens a sidebar with 4 modulators (LFO, envelope follower, random, AD, drawn shape, "
                    "step sequencer, macro) and the mod matrix that sends them to any knob.");
  modBtn.onClick = [this] { setModPanelOpen(!sideOpen); };
  addAndMakeVisible(modBtn);
  setWantsKeyboardFocus(true);

  // Standalone: our own window buttons in the top strip (the system title bar is removed).
  standalone = p.wrapperType == juce::AudioProcessor::wrapperType_Standalone;
  if (standalone) {
    for (auto* b : { &winMinBtn, &winCloseBtn }) {
      b->setColour(juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
      b->setColour(juce::TextButton::textColourOffId, kDim);
      b->setWantsKeyboardFocus(false);
      addAndMakeVisible(*b);
    }
    winMinBtn.setTooltip("Minimise the window.");
    winCloseBtn.setTooltip("Close Recursive.");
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
  sampleButton.onClick = [this] { select(kSamplerPage); };
  sampleButton.setClickingTogglesState(false);
  if (!edition::kCore) {  // Recursive Core: live input only, no sampler
    addAndMakeVisible(sourceBox);
    addAndMakeVisible(sampleButton);
  }
  updateSampleButton();

  sideOpen = p.modPanelOpen();
  if (sideOpen) {
    modPanel = std::make_unique<ModPanel>(p);
    addAndMakeVisible(*modPanel);
  }
  modBtn.setToggleState(sideOpen, juce::dontSendNotification);
  setSize(viewWidth(), kHeight);
  select(selected);
  startTimerHz(30);
}

void GrimoireView::setModPanelOpen(bool open) {
  if (open == sideOpen) return;
  sideOpen = open;
  proc.setModPanelOpen(open);
  modBtn.setToggleState(open, juce::dontSendNotification);
  if (open) {
    modPanel = std::make_unique<ModPanel>(proc);
    addAndMakeVisible(*modPanel);
  } else {
    modPanel.reset();
  }
  setSize(viewWidth(), kHeight);
  if (onWidthChange) onWidthChange();
  repaint();
}

void GrimoireView::showModSlot(int s) {
  if (modPanel) modPanel->selectSlot(s);
}

void GrimoireView::showSettingsMenu() {
  juce::PopupMenu m, size;
  size.addItem("Auto (fits the screen)", true, chosenSize <= 0, [this] { if (onSizeChoice) onSizeChoice(0); });
  for (int pct : { 75, 100, 125, 150, 175, 200 })
    size.addItem(juce::String(pct) + "%", true, chosenSize == pct, [this, pct] { if (onSizeChoice) onSizeChoice(pct); });
  m.addSectionHeader("Window size (now " + juce::String(actualSize) + "%)");
  m.addSubMenu("Window size", size);
  m.addSeparator();
  m.addItem("My commands...  (key commands)", [this] { openKeyCommands(); });
#if JucePlugin_Build_Standalone
  if (standalone) {
    m.addSeparator();
    m.addItem("Load last state on start", true, GrimoireProcessor::loadLastStateOnStart(),
              [] { GrimoireProcessor::setLoadLastStateOnStart(!GrimoireProcessor::loadLastStateOnStart()); });
    m.addSeparator();
    if (auto* holder = juce::StandalonePluginHolder::getInstance()) {
      m.addItem("Audio / MIDI settings...", [holder] { holder->showAudioSettingsDialog(); });
      m.addItem("Save current state...", [holder] { holder->askUserToSaveState(); });
      m.addItem("Load a saved state...", [holder] { holder->askUserToLoadState(); });
    }
    m.addItem("Reset to default state", [this] {
      juce::Component::SafePointer<juce::DocumentWindow> w(findParentComponentOfClass<juce::DocumentWindow>());
      juce::MessageManager::callAsync([w] {
        if (auto* sw = dynamic_cast<juce::StandaloneFilterWindow*>(w.getComponent())) sw->resetToDefaultState();
      });
    });
  }
#endif
  m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&settingsBtn));
}

// Modulation rings: knobs whose parameter is a matrix target show where the
// modulators push them right now.
void GrimoireView::updateModRings() {
  std::map<juce::String, std::pair<float, juce::uint32>> live;
  const auto& dests = params::modDestinations();
  for (int r = 0; r < GrimoireProcessor::kRows; ++r) {
    const float v = proc.rowShown[size_t(r)].load(std::memory_order_relaxed);
    if (v < 0.0f) continue;
    const int d = juce::roundToInt(proc.apvts.getRawParameterValue(params::rowId(r, "dst"))->load()) - 1;
    const int s = juce::roundToInt(proc.apvts.getRawParameterValue(params::rowId(r, "src"))->load()) - 1;
    if (d < 0 || d >= int(dests.size()) || s < 0) continue;
    live[dests[size_t(d)]] = { v, ModPanel::slotColour(s).getARGB() };
  }
  std::function<void(juce::Component*)> walk = [&](juce::Component* c) {
    if (c == nullptr) return;
    if (auto* sl = dynamic_cast<juce::Slider*>(c); sl != nullptr && sl->getComponentID().isNotEmpty()) {
      auto& props = sl->getProperties();
      auto it = live.find(sl->getComponentID());
      if (it != live.end()) {
        const float old = props["modPos"].isVoid() ? -2.0f : float(double(props["modPos"]));
        if (std::abs(old - it->second.first) > 0.002f) {
          props.set("modPos", it->second.first);
          props.set("modCol", int(it->second.second));
          sl->repaint();
        }
      } else if (props.contains("modPos")) {
        props.remove("modPos");
        sl->repaint();
      }
      return;
    }
    for (auto* ch : c->getChildren()) walk(ch);
  };
  walk(page.get());
  walk(modPanel.get());
  walk(&inGain);
  walk(&outGain);
}

// ---- Several sources on one knob: a small amount knob for each (Vital style) --------------------
class ModAmountStrip : public juce::Component {
 public:
  explicit ModAmountStrip(GrimoireProcessor& p) : proc(p) { setInterceptsMouseClicks(true, true); }
  // Rebuilds for the rows (matrix rows) that target the knob.
  void setRows(const std::vector<int>& r, const juce::String& targetName) {
    if (r == rows && name == targetName) return;
    rows = r; name = targetName;
    knobs.clear(); atts.clear();
    for (int row : rows) {
      const int src = juce::roundToInt(proc.apvts.getRawParameterValue(params::rowId(row, "src"))->load()) - 1;
      auto k = std::make_unique<juce::Slider>(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox);
      k->setColour(juce::Slider::rotarySliderFillColourId, ModPanel::slotColour(juce::jlimit(0, GrimoireProcessor::kMods - 1, src)));
      k->setTooltip("Mod " + juce::String(src + 1) + " > " + name + ": how much (double-click = 50%). Right-click the big knob to remove or bypass it.");
      k->setDoubleClickReturnValue(true, 0.5);
      atts.push_back(std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, params::rowId(row, "amt"), *k));
      addAndMakeVisible(*k);
      knobs.push_back(std::move(k));
    }
    setSize(kCell * int(rows.size()) + 8, kCell + 8);
    resized();
  }
  int count() const { return int(rows.size()); }
  void paint(juce::Graphics& g) override {
    auto r = getLocalBounds().toFloat().reduced(1.0f);
    g.setColour(theme::screen.withAlpha(0.96f));
    g.fillRoundedRectangle(r, 5.0f);
    g.setColour(theme::brass.withAlpha(0.6f));
    g.drawRoundedRectangle(r, 5.0f, 1.0f);
    for (size_t i = 0; i < rows.size(); ++i) {
      const bool byp = proc.apvts.getRawParameterValue(params::rowId(rows[i], "byp"))->load() > 0.5f;
      if (!byp) continue;
      g.setColour(theme::bg.withAlpha(0.55f));  // a bypassed source is dimmed
      g.fillRect(knobs[i]->getBounds());
    }
  }
  void resized() override {
    for (size_t i = 0; i < knobs.size(); ++i) knobs[i]->setBounds(4 + int(i) * kCell, 4, kCell, kCell);
  }
  static constexpr int kCell = 28;

 private:
  GrimoireProcessor& proc;
  std::vector<int> rows;
  juce::String name;
  std::vector<std::unique_ptr<juce::Slider>> knobs;
  std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> atts;
};

int GrimoireView::amountStripShowing() const { return amountStrip && amountStrip->isVisible() ? amountStrip->count() : 0; }

void GrimoireView::updateAmountStrip() {
  if (!amountStrip) {
    amountStrip = std::make_unique<ModAmountStrip>(proc);
    addChildComponent(*amountStrip);
  }
  auto* under = forcedKnob != nullptr ? forcedKnob : juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse();
  ModSlider* knob = nullptr;
  bool onStrip = false;
  for (auto* c = under; c != nullptr; c = c->getParentComponent()) {
    if (c == amountStrip.get()) { onStrip = true; break; }
    if (auto* ms = dynamic_cast<ModSlider*>(c)) { knob = ms; break; }
  }
  if (onStrip) return;  // keep it while the pointer is on it
  if (knob != nullptr && knob->isVisible() && knob->getComponentID().isNotEmpty()) {
    const auto& dests = params::modDestinations();
    int dest = -1;
    for (size_t i = 0; i < dests.size(); ++i) if (dests[i] == knob->getComponentID()) { dest = int(i); break; }
    std::vector<int> rows;
    if (dest >= 0)
      for (int r = 0; r < GrimoireProcessor::kRows; ++r)
        if (juce::roundToInt(proc.apvts.getRawParameterValue(params::rowId(r, "dst"))->load()) == dest + 1 &&
            juce::roundToInt(proc.apvts.getRawParameterValue(params::rowId(r, "src"))->load()) > 0)
          rows.push_back(r);
    if (rows.size() >= 2) {
      amountStrip->setRows(rows, proc.apvts.getParameter(knob->getComponentID())->getName(64));
      auto kb = getLocalArea(knob->getParentComponent(), knob->getBounds());
      int x = kb.getCentreX() - amountStrip->getWidth() / 2;
      int y = kb.getBottom() + 14;  // below the value read-out
      x = juce::jlimit(0, std::max(0, getWidth() - amountStrip->getWidth()), x);
      if (y + amountStrip->getHeight() > getHeight()) y = kb.getY() - amountStrip->getHeight() + 4;
      amountStrip->setTopLeftPosition(x, y);
      amountStrip->toFront(false);
      amountStrip->setVisible(true);
      amountStrip->repaint();
      return;
    }
  }
  if (amountStrip->isVisible()) amountStrip->setVisible(false);
}

GrimoireView::~GrimoireView() {
  amountStrip.reset();
  keyWindow.reset();
  setLookAndFeel(nullptr);
}

void GrimoireView::afterUndo() {
  layoutCards();
  if (page) page->repaint();
  updateUndoButtons();
}

void GrimoireView::updateUndoButtons() {
  auto& um = proc.undoManager;
  undoBtn.setEnabled(um.canUndo());
  redoBtn.setEnabled(um.canRedo());
  auto keys = [](const char* id) {
    const auto k = keycmd::prettyKeys(keycmd::userMap().keysFor(id));
    return k.isEmpty() ? juce::String() : "   (" + k + ")";
  };
  undoBtn.setTooltip(um.canUndo() ? "Undo: " + um.getUndoDescription() + keys("edit.undo") : "Nothing to undo");
  redoBtn.setTooltip(um.canRedo() ? "Redo: " + um.getRedoDescription() + keys("edit.redo") : "Nothing to redo");
}

void GrimoireView::setupStandaloneWindow() {
  if (!standalone || windowDone) return;
  auto* w = findParentComponentOfClass<juce::DocumentWindow>();
  if (w == nullptr) return;
  windowDone = true;
  w->setTitleBarHeight(0);  // our own header replaces it
  // The window's 1-pixel frame is painted in its background colour: make it ours
  // (it showed as thin light lines on the left / right edges).
  w->setBackgroundColour(theme::bg);
  // Windows draws its own 1-pixel frame on the left / right edges of a window with a
  // system drop shadow (JUCE extends that frame into the window). Those were the
  // thin light lines: no system shadow, no lines. (This re-creates the native window,
  // so make sure it still paints with the software renderer.)
  w->setDropShadowEnabled(false);
  if (auto* ed = findParentComponentOfClass<GrimoireEditor>()) ed->useSoftwareRenderer();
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
  // Every key goes through the user's key commands (Settings > My commands).
  const auto id = keycmd::userMap().commandFor(k, [this](const keycmd::Command& c) { return keycmd::availableHere(c, standalone); });
  return id.isNotEmpty() && runCommand(id);
}

KeyCommandsWindow* GrimoireView::keyCommandsWindow() { return dynamic_cast<KeyCommandsWindow*>(keyWindow.get()); }

void GrimoireView::openKeyCommands() {
  if (keyWindow) { keyWindow->toFront(true); return; }
  juce::Component::SafePointer<GrimoireView> safe(this);
  keyWindow = std::make_unique<KeyCommandsWindow>(standalone, [safe] { if (safe != nullptr) safe->keyWindow.reset(); });
}

bool GrimoireView::runCommand(const juce::String& id) {
  const auto* cmd = keycmd::find(id);
  if (cmd == nullptr || !keycmd::availableHere(*cmd, standalone)) return false;

  // Module on / off: one undo step, like a click on the card's switch.
  auto togglePower = [this](int m) {
    if (auto* prm = proc.apvts.getParameter(juce::String(params::slotPrefix(m)) + "_on")) {
      prm->beginChangeGesture();
      prm->setValueNotifyingHost(prm->getValue() > 0.5f ? 0.0f : 1.0f);
      prm->endChangeGesture();
      return true;
    }
    return false;
  };
  static const char* modules[] = { "erosion", "magma", "morphic", "plangent", "sediment" };
  // v1.1: the first slot (in chain order) holding that module, else its own slot.
  auto slotOf = [this](int type) {
    for (int s : proc.getOrder()) if (proc.slotType(s) == type) return s;
    return type;
  };
  for (int m = 0; m < 5; ++m) {
    if (id == juce::String("view.") + modules[m]) { select(slotOf(m)); return true; }
    if (id == juce::String("module.") + modules[m] + ".power") return togglePower(slotOf(m));
  }

  if (id == "edit.undo") { proc.undo(); afterUndo(); return true; }
  if (id == "edit.redo") { proc.redo(); afterUndo(); return true; }
  if (id == "view.modulation") { setModPanelOpen(!sideOpen); return true; }
  if (id == "view.settings") { showSettingsMenu(); return true; }
  if (id == "view.myCommands") { openKeyCommands(); return true; }
  if (id == "view.sampler") { select(kSamplerPage); return true; }
  if (id == "module.defaultOrder") { resetOrder.onClick(); return true; }

  // Transport: the sampler's own clock (the DAW keeps the keys while it runs the sampler).
  if (id == "transport.play" || id == "transport.stop") {
    if (proc.samplerSynced.load()) return false;
    proc.setFreePlaying(id == "transport.play" ? !proc.isFreePlaying() : false);
    return true;
  }
  if (id == "transport.record") { proc.toggleSamplerRecord(); return true; }

#if JucePlugin_Build_Standalone
  if (id.startsWith("app.")) {
    auto* holder = juce::StandalonePluginHolder::getInstance();
    if (holder == nullptr) return false;
    if (id == "app.audioSettings") holder->showAudioSettingsDialog();
    else if (id == "app.saveState") holder->askUserToSaveState();
    else if (id == "app.loadState") holder->askUserToLoadState();
    else if (id == "app.resetState") {
      juce::Component::SafePointer<juce::DocumentWindow> w(findParentComponentOfClass<juce::DocumentWindow>());
      juce::MessageManager::callAsync([w] {
        if (auto* sw = dynamic_cast<juce::StandaloneFilterWindow*>(w.getComponent())) sw->resetToDefaultState();
      });
    }
    return true;
  }
#endif

  // The rest belongs to the sampler page: show it, then run the tool there.
  if (id.startsWith("sampler.") || id.startsWith("transport.")) {
    if (selected != kSamplerPage) select(kSamplerPage);
    if (auto* sp = dynamic_cast<SamplerPage*>(page.get())) return sp->runCommand(id);
  }
  return false;
}

void GrimoireView::paint(juce::Graphics& g) {
  if (backdrop.getWidth() != getWidth() || backdrop.getHeight() != getHeight())
    backdrop = theme::backdrop(getWidth(), getHeight());
  g.drawImageAt(backdrop, 0, 0);

  // Faint brass geometry behind the header.
  {
    juce::Path geo;
    const juce::Point<float> c(float(kWidth) * 0.5f, -40.0f);
    for (int i = 1; i <= 4; ++i) geo.addEllipse(c.x - 90.0f * i, c.y - 90.0f * i, 180.0f * i, 180.0f * i);
    g.setColour(theme::brass.withAlpha(0.035f));
    g.strokePath(geo, juce::PathStrokeType(1.0f));
  }

  // Title: logo mark + letter-spaced name, up in the top-left corner.
  theme::logoMark(g, { 35.0f, 33.0f }, 50.0f, theme::phosphor, 1.6f);
  g.setColour(kText);
  g.setFont(juce::FontOptions(26.0f, juce::Font::plain).withKerningFactor(0.32f));
  g.drawText("RECURSIVE", 60, 15, 320, 30, juce::Justification::left);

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
  g.drawHorizontalLine(getHeight() - 56, 24.0f, float(kWidth - 24));

  // The sidebar's edge.
  if (sideOpen) {
    g.setColour(theme::brassDark.withAlpha(0.5f));
    g.drawVerticalLine(kWidth, 24.0f, float(getHeight() - 24));
  }

  if (dropHover) {
    g.setColour(theme::phosphor.withAlpha(0.8f));
    g.drawRect(getLocalBounds().reduced(3), 2);
  }
}

void GrimoireView::showHint(const juce::String& text) {
  tipText = text;
  hintUntil = juce::Time::getMillisecondCounter() + 2500;
  repaint(hintArea);
}

void GrimoireView::updateTip() {
  if (juce::Time::getMillisecondCounter() < hintUntil) return;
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
  if (edition::kCore) return false;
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
  auto r = getLocalBounds().withWidth(kWidth);
  if (modPanel) modPanel->setBounds(kWidth, 0, kSide, getHeight());
  // Top strip (standalone): minimise, close (top-right corner of the whole window).
  if (standalone) {
    winCloseBtn.setBounds(getWidth() - 12 - 30, 2, 30, 22);
    winMinBtn.setBounds(winCloseBtn.getX() - 32, 2, 30, 22);
  }
  // Header: logo (corner) | SAMPLER card (centred) | Undo Redo Modulation.
  const int hy = kTop;
  modBtn.setBounds(kWidth - 24 - 112, hy + 14, 112, 26);
  redoBtn.setBounds(modBtn.getX() - 12 - 54, hy + 14, 54, 26);
  undoBtn.setBounds(redoBtn.getX() - 4 - 54, hy + 14, 54, 26);
  r.removeFromTop(52 + kTop);
  stripArea = r.removeFromTop(118).reduced(48, 4);
  {
    // Centred in the main area, clear of the RECURSIVE title on the left and Undo on the right.
    const juce::Font titleFont(juce::FontOptions(26.0f, juce::Font::plain).withKerningFactor(0.32f));
    const int titleRight = 60 + juce::roundToInt(juce::GlyphArrangement::getStringWidth(titleFont, "RECURSIVE"));
    const int margin = juce::jmax(titleRight + 24, kWidth - undoBtn.getX() + 24);
    sampleButton.setBounds(margin, hy + 6, kWidth - 2 * margin, 42);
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
  if (!edition::kCore) {
    sourceBox.setBounds(row(160).withSizeKeepingCentre(160, 26));
    footer.removeFromLeft(18);
  }
  settingsBtn.setBounds(footer.removeFromRight(84).withSizeKeepingCentre(84, 26));
  footer.removeFromRight(6);
  resetOrder.setBounds(footer.removeFromRight(96).withSizeKeepingCentre(96, 22));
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

// A slot changed its module type (menu, undo, a loaded project): cards and the open page follow.
void GrimoireView::typesChanged() {
  shownTypesVersion = proc.typesVersion.load();
  for (auto& c : cards) c->refreshType();
  if (selected != kSamplerPage) { page.reset(); select(selected); }
}

void GrimoireView::select(int moduleId) {
  if (edition::kCore && moduleId == kSamplerPage) moduleId = 4;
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
  chosenSize = chosenPercent;
  actualSize = actualPercent;
}

void GrimoireView::timerCallback() {
  for (auto& card : cards) {
    float pk = proc.getChain().tapOut[card->moduleId].takePeak();
    float lv = juce::jlimit(0.0f, 1.0f, std::sqrt(pk));  // rough perceptual scale
    card->level = lv > card->level ? lv : card->level * 0.85f;
    card->repaint();
  }
  if (proc.getOrder() != shownOrder) layoutCards();  // e.g. state restored by the host, or undo
  if (proc.typesVersion.load() != shownTypesVersion) typesChanged();
  info.refresh();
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
  updateModRings();
  updateAmountStrip();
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
  view.onWidthChange = [this] { viewWidthChanged(); };

  // Size: the project's choice, else the last one picked in Settings, else Auto.
  // Pick it BEFORE setting limits: setResizeLimits() immediately clamps the
  // current (still empty) window, which used to shrink it to the minimum.
  int chosen = int(p.apvts.state.getProperty("uiScale", 0));
  if (chosen <= 0) chosen = GrimoireProcessor::appSettings().getIntValue("uiScale", 0);
  const int pct = juce::jlimit(kMinPct, kMaxPct, chosen > 0 ? chosen : autoPercent());
  const int vw = view.viewWidth();
  setSize(vw * pct / 100, GrimoireView::kHeight * pct / 100);
  setResizable(true, true);
  setLimits();
  setSize(vw * pct / 100, GrimoireView::kHeight * pct / 100);
  ready = true;
  view.showSize(chosen > 0 ? currentPercent() : 0, currentPercent());
}

void GrimoireEditor::setLimits() {
  const int vw = view.viewWidth();
  setResizeLimits(vw * kMinPct / 100, GrimoireView::kHeight * kMinPct / 100,
                  vw * kMaxPct / 100, GrimoireView::kHeight * kMaxPct / 100);
  if (auto* c = getConstrainer()) c->setFixedAspectRatio(double(vw) / double(GrimoireView::kHeight));
}

int GrimoireEditor::currentPercent() const {
  return juce::roundToInt(100.0 * getHeight() / GrimoireView::kHeight);
}

void GrimoireEditor::viewWidthChanged() {
  const double s = double(getHeight()) / GrimoireView::kHeight;
  choosing = true;
  setLimits();
  setSize(juce::roundToInt(view.viewWidth() * s), getHeight());
  choosing = false;
}

void GrimoireEditor::applySizeChoice(int pct) {
  const bool isAuto = pct <= 0;
  if (isAuto) pct = autoPercent();
  pct = juce::jlimit(kMinPct, kMaxPct, pct);
  choosing = true;
  setSize(view.viewWidth() * pct / 100, GrimoireView::kHeight * pct / 100);
  choosing = false;
  if (isAuto) proc.apvts.state.removeProperty("uiScale", nullptr);
  else proc.apvts.state.setProperty("uiScale", currentPercent(), nullptr);
  // Also the default for new instances / the next start-up.
  GrimoireProcessor::appSettings().setValue("uiScale", isAuto ? 0 : currentPercent());
  GrimoireProcessor::appSettings().saveIfNeeded();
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
  // Scale by height (the width changes when the sidebar opens). Any rounding sliver
  // at the edges is filled by GrimoireEditor::paint (it used to show the host's white).
  const float s = float(getHeight()) / float(GrimoireView::kHeight);
  view.setTransform(juce::AffineTransform::scale(s));
  // Remember sizes the user drags to (not the ones we set while opening).
  if (ready && !choosing && getWidth() > 0) {
    proc.apvts.state.setProperty("uiScale", currentPercent(), nullptr);
    view.showSize(currentPercent(), currentPercent());
  }
}

// ---- v1.3: footer tempo ----
TempoBox::TempoBox(GrimoireProcessor& p) : proc(p) {
  setJustificationType(juce::Justification::centred);
  setFont(juce::FontOptions(15.0f, juce::Font::bold));
  setEditable(false, true, false);
  setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
  onTextChange = [this] {
    const double v = getText().retainCharacters("0123456789.,").replaceCharacter(',', '.').getDoubleValue();
    if (v >= 20.0 && editable()) { begin(); setTempo(v); end(); }
    refresh();
  };
  refresh();
}

bool TempoBox::editable() const {
  if (edition::kCore) return !proc.hostHasTempo.load();
  return !proc.samplerSynced.load();
}

double TempoBox::current() const {
  auto raw = [this](const char* id) { return double(proc.apvts.getRawParameterValue(id)->load()); };
  if (edition::kCore) return proc.hostHasTempo.load() ? double(proc.hostBpm.load()) : raw("sed_bpm");
  if (proc.samplerSynced.load()) return double(proc.hostBpm.load());
  if (juce::roundToInt(raw("smp_sync")) == 1) return raw("smp_bpm");
  const double own = proc.ownTempo();  // Own (or DAW without a DAW): the sample's own tempo
  return own > 0.0 ? own : 120.0;
}

void TempoBox::refresh() {
  if (isBeingEdited()) return;
  const bool ed = editable();
  setColour(juce::Label::textColourId, ed ? theme::brass : kDim);
  setText(juce::String(current(), 1) + " BPM", juce::dontSendNotification);
  setTooltip(ed ? juce::String("Tempo. Double-click to type it, scroll (Shift = fine) or drag up / down to change it.")
                    + (edition::kCore ? "" : " Changing it sets the sampler's Sync to Free.")
                : juce::String("Tempo, following your DAW."));
}

void TempoBox::begin() {
  if (inGesture) return;
  inGesture = true;
  const char* id = edition::kCore ? "sed_bpm" : "smp_bpm";
  if (!edition::kCore) {
    auto* sync = proc.apvts.getParameter("smp_sync");
    if (juce::roundToInt(sync->convertFrom0to1(sync->getValue())) != 1) {
      // Keep the tempo it plays at now, then switch to Free so the box can change it.
      auto* bpm = proc.apvts.getParameter("smp_bpm");
      const double now = current();
      bpm->beginChangeGesture(); bpm->setValueNotifyingHost(bpm->convertTo0to1(float(now))); bpm->endChangeGesture();
      sync->beginChangeGesture(); sync->setValueNotifyingHost(sync->convertTo0to1(1.0f)); sync->endChangeGesture();
    }
  }
  proc.apvts.getParameter(id)->beginChangeGesture();
}

void TempoBox::end() {
  if (!inGesture) return;
  inGesture = false;
  proc.apvts.getParameter(edition::kCore ? "sed_bpm" : "smp_bpm")->endChangeGesture();
}

void TempoBox::setTempo(double bpm) {
  auto* q = proc.apvts.getParameter(edition::kCore ? "sed_bpm" : "smp_bpm");
  q->setValueNotifyingHost(q->convertTo0to1(float(bpm)));
  refresh();
}

void TempoBox::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
  if (!editable() || isBeingEdited()) return;
  const float d = std::abs(w.deltaY) > std::abs(w.deltaX) ? w.deltaY : -w.deltaX;
  if (d == 0.0f) return;
  const double stepSize = e.mods.isShiftDown() ? 0.1 : 1.0;
  begin();
  const bool up = (d > 0) != w.isReversed;
  const double now = current();
  // Whole BPM per notch (Shift = 0.1); from an in-between tempo it goes to the next whole value.
  const double next = up ? std::floor(now / stepSize + 1e-6) * stepSize + stepSize
                         : std::ceil(now / stepSize - 1e-6) * stepSize - stepSize;
  setTempo(std::round(next / stepSize) * stepSize);
  startTimer(600);  // one undo step per burst of scrolling
}

void TempoBox::timerCallback() { stopTimer(); end(); }

void TempoBox::mouseDown(const juce::MouseEvent& e) {
  juce::Label::mouseDown(e);
  dragStart = current();
}

void TempoBox::mouseDrag(const juce::MouseEvent& e) {
  if (!editable() || isBeingEdited() || std::abs(e.getDistanceFromDragStartY()) < 3) return;
  begin();
  const bool fine = e.mods.isShiftDown();  // whole BPM steps; Shift = 0.1 steps
  const double per = fine ? 0.02 : 0.25;  // BPM per pixel
  const double q = fine ? 10.0 : 1.0;
  setTempo(std::round((dragStart - e.getDistanceFromDragStartY() * per) * q) / q);
}

void TempoBox::mouseUp(const juce::MouseEvent& e) {
  const bool dragged = inGesture;
  end();
  if (!dragged) juce::Label::mouseUp(e);
}
