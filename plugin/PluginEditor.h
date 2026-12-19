#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "Visualizers.h"
#include "ModSlider.h"
#include "Theme.h"
#include "common/trigger.h"

class GrimoireView;

// Dark theme with a per-module accent colour.
class GrimoireLook : public juce::LookAndFeel_V4 {
 public:
  GrimoireLook();
  void drawRotarySlider(juce::Graphics&, int x, int y, int w, int h, float pos,
                        float start, float end, juce::Slider&) override;
  void drawToggleButton(juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
  void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool hi, bool down) override;
  juce::Font getTextButtonFont(juce::TextButton&, int buttonHeight) override;
  void drawComboBox(juce::Graphics&, int w, int h, bool down, int, int, int, int, juce::ComboBox&) override;
  juce::Font getComboBoxFont(juce::ComboBox&) override;
  juce::Font getPopupMenuFont() override;
  void drawLinearSlider(juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                        juce::Slider::SliderStyle, juce::Slider&) override;
};

// One slot in the chain strip: drag to reorder, click to edit, click the name to change its module type.
class SlotCard : public juce::Component, public juce::DragAndDropTarget, public juce::SettableTooltipClient {
 public:
  SlotCard(GrimoireView& editor, GrimoireProcessor& proc, int slot);
  void refreshType();  // colours follow the module type the slot holds
  void paint(juce::Graphics&) override;
  void resized() override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  bool isInterestedInDragSource(const SourceDetails&) override { return true; }
  void itemDragEnter(const SourceDetails&) override { hover = true; repaint(); }
  void itemDragExit(const SourceDetails&) override { hover = false; repaint(); }
  void itemDropped(const SourceDetails&) override;

  int moduleId;  // the slot (0..4); its module type is proc.slotType(moduleId)
  int position = 0;
  bool selected = false;
  float level = 0.0f;  // output meter, 0..1

 private:
  GrimoireView& editor;
  GrimoireProcessor& proc;
  int type() const;
  juce::Rectangle<int> nameArea() const { return { 6, 26, getWidth() - 12, 26 }; }
  void showTypeMenu();
  juce::ToggleButton power;
  ModSlider mix;
  juce::TextButton left { "<" }, right { ">" };
  std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> aPower;
  std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> aMix;
  bool hover = false;
};

// The SAMPLER button in the header: drawn like a module card (accent light, sigil,
// name, loaded sample and its playback position), only wider and thinner.
class SamplerCard : public juce::Button {
 public:
  SamplerCard() : juce::Button("Sampler") {}
  void paintButton(juce::Graphics&, bool over, bool down) override;
  juce::String sampleName;
  bool error = false, dropHover = false;
  float playPos = -1.0f;  // 0..1, < 0 = no sample
};

// v1.6: Sediment's Pitch and Pan Spread have two ends. One round dial shows the range as two arcs from the
// top centre (Min to the left, Max to the right); dragging it moves both ends together. Hovering it shows two
// small knobs, one for each end (both can be modulated like any knob: right-click).
class RangeCell : public juce::Component, public juce::SettableTooltipClient, private juce::Timer {
 public:
  RangeCell(GrimoireProcessor& p, const juce::String& minId, const juce::String& maxId, float minRange, float maxRange,
            bool semitones, juce::Colour col);
  void paint(juce::Graphics&) override;
  void resized() override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void mouseDoubleClick(const juce::MouseEvent&) override;
  void setTips(const juce::String& big, const juce::String& mn, const juce::String& mx);
  void forceHover(bool on) { forced = on; }  // for the test screenshots

 private:
  void timerCallback() override;
  float frac(const juce::String& id, float range) const;  // 0..1 of the end's reach (min side counts its size)
  void setBoth(float v);
  juce::Rectangle<int> dialArea() const;
  GrimoireProcessor& proc;
  juce::String minId, maxId;
  float minRange, maxRange;
  bool semis;
  juce::Colour col;
  ModSlider mn { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox },
            mx { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
  std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> aMn, aMx;
  bool hover = false, dragging = false, forced = false;
  float dragStart = 0.0f;
  int dragY = 0;
};

// The controls of the selected module, built from params::pageItems().
class ModulePage : public juce::Component, private juce::Timer {
 public:
  ModulePage(GrimoireProcessor& proc, int slot);  // shows the module type the slot holds now
  void forceRangeHover(bool on) { for (auto& c : rangeCells) c->forceHover(on); }  // test screenshots
  void paint(juce::Graphics&) override;
  void resized() override;

 private:
  void timerCallback() override;  // relabels filter modes, dims unused knobs
  std::vector<std::pair<juce::Rectangle<int>, juce::String>> groupBoxes;  // knob group headings (Magma)
  struct Control {
    params::Ctl kind;
    juce::String id;  // the plain id ("wrp_algo"); the parameter itself is P(id)
    std::unique_ptr<juce::Label> label;
    std::unique_ptr<juce::Slider> slider;
    std::unique_ptr<juce::ComboBox> combo;
    std::unique_ptr<juce::ToggleButton> toggle;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> aS;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> aC;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> aB;
    std::unique_ptr<juce::ParameterAttachment> aP;  // a menu linked by item id (Morphic's wave list)
  };
  GrimoireProcessor& proc;
  int slot;      // which of the 5 chain slots
  int moduleId;  // the module type it holds (v1.1: any type in any slot)
  // The parameter id of a knob of this page: "wrp_algo", or "s1_wrp_algo" for a copy in another slot.
  juce::String P(const juce::String& base) const { return params::slotParamId(slot, moduleId, base); }
  juce::String onId() const { return juce::String(params::slotPrefix(slot)) + "_on"; }
  std::vector<std::unique_ptr<Control>> controls;
  std::vector<std::unique_ptr<vis::Visual>> visuals;
  std::vector<float> visualWeights;  // relative widths
  int shownModel = -1, shownStyle = -1;
  juce::String blurb;
  juce::Label tempoInfo;  // Sediment: which tempo is in use
  // Audio-trigger light (Crystal, Metamorph).
  mmfx::OnsetTrigger* detector = nullptr;
  int lastHits = 0;
  float hitGlow = 0.0f;
  bool hitActive = false;
  juce::Rectangle<int> hitLightArea() const { return { getWidth() - 160, 14, 140, 20 }; }
  // Morphic: wavetable loading (shown when the wave is Wavetable).
  juce::TextButton wtLoad { "Load wavetable..." }, wtFromSample { "From sample" }, wtPrev { "<" }, wtNext { ">" };
  juce::Label wtName;
  std::unique_ptr<juce::FileChooser> chooser;
  int shownCarrier = -1;
  juce::String lastWtName;
  // v1.2: "Notes" button next to the Scale menu when User 1 / User 2 is picked.
  juce::TextButton scaleNotes { "Notes" };
  juce::ComboBox* scaleCombo = nullptr;
  juce::Rectangle<int> scaleCell;
  int shownScale = -1;
  // v1.6: Sediment Pitch / Pan Spread (the plain knobs of those two items stay hidden).
  std::vector<std::unique_ptr<RangeCell>> rangeCells;
  std::vector<juce::String> rangeOwner;  // the item id each one stands in for
};

// v1.3: the footer's tempo read-out. Double-click to type a tempo, scroll (Shift = fine) or drag up/down to change it.
// Instrument: the sampler's tempo (editing switches Sync to Free); read-only while it follows the DAW.
// Recursive FX: the Free BPM used without a DAW; read-only when the DAW gives a tempo.
class TempoBox : public juce::Label, private juce::Timer {
 public:
  explicit TempoBox(GrimoireProcessor& p);
  void refresh();  // called by the view's timer
  void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;

 private:
  void timerCallback() override;  // ends a scroll gesture (one undo step per scroll)
  bool editable() const;
  double current() const;
  void setTempo(double bpm);
  void begin();
  void end();
  GrimoireProcessor& proc;
  bool inGesture = false;
  double dragStart = 0.0;
};

// The whole interface, laid out at a fixed design size (kWidth x kHeight).
class ModPanel;
class KeyCommandsWindow;
class ModAmountStrip;

class GrimoireView : public juce::Component,
                   public juce::DragAndDropContainer,
                   public juce::FileDragAndDropTarget,
                   public juce::TextDragAndDropTarget,
                   private juce::Timer {
 public:
  static constexpr int kWidth = 1000, kHeight = 908;
  static constexpr int kSide = 410;  // the Modulation sidebar, added on the right when open
  static constexpr int kTop = 28;  // breathing room above the header (standalone: window buttons live there)
  explicit GrimoireView(GrimoireProcessor&);
  ~GrimoireView() override;
  void paint(juce::Graphics&) override;
  void resized() override;
  int viewWidth() const { return kWidth + (sideOpen ? kSide : 0); }
  void setModPanelOpen(bool open);
  bool isModPanelOpen() const { return sideOpen; }
  void showModSlot(int s);  // (test app) pick a modulator tab

  void select(int moduleId);
  void typesChanged();  // a slot changed its module type
  void moveModule(int moduleId, int newPosition);
  // Window size (Settings menu): called with a percentage (0 = Auto).
  std::function<void(int)> onSizeChoice;
  std::function<void()> onWidthChange;  // the sidebar opened or closed
  void showSize(int chosenPercent, int actualPercent);  // chosen 0 = Auto

  // Drop an audio file anywhere on the window to load it as the sample.
  bool isInterestedInFileDrag(const juce::StringArray& files) override;
  void filesDropped(const juce::StringArray& files, int, int) override;
  void fileDragEnter(const juce::StringArray&, int, int) override { dropHover = true; repaint(); }
  void fileDragExit(const juce::StringArray&) override { dropHover = false; repaint(); }
  // Some hosts drag clips as text (a path or file:// link) instead of files.
  bool isInterestedInTextDrag(const juce::String& text) override { return !edition::kCore && audioFileFromText(text).existsAsFile(); }
  void textDropped(const juce::String& text, int, int) override;
  void textDragEnter(const juce::String&, int, int) override { dropHover = true; repaint(); }
  void textDragExit(const juce::String&) override { dropHover = false; repaint(); }
  static juce::File audioFileFromText(const juce::String& text);
  void loadSampleFile(const juce::File& f);  // also used by the test app
  // Keys go through the user's key commands (KeyCommands.h, Settings > My commands).
  bool keyPressed(const juce::KeyPress&) override;
  // Run a key command by id; false = it does nothing here (then the key goes on to the DAW).
  bool runCommand(const juce::String& id);
  void openKeyCommands();
  KeyCommandsWindow* keyCommandsWindow();  // (test app) the open window, or nullptr
  juce::Component* getPage() { return page.get(); }
  int selectedPage() const { return selected; }
  GrimoireProcessor& processor() { return proc; }
  // A message in the footer (instead of the hovered control's tip) for a moment.
  void showHint(const juce::String& text);
  void forceAmountStripFor(juce::Component* knob) { forcedKnob = knob; updateAmountStrip(); }  // (tests)
  int amountStripShowing() const;
  // Standalone: no system title bar; drag the window by the empty header.
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;

 private:
  void setupStandaloneWindow();
  void showSettingsMenu();
  void updateModRings();
  void updateAmountStrip();  // v1.7: one small amount knob per source when a knob has 2+ sources
  std::unique_ptr<ModAmountStrip> amountStrip;
  juce::Component* forcedKnob = nullptr;
  bool standalone = false, windowDone = false;
  juce::TextButton settingsBtn { "Settings" }, winMinBtn { "-" }, winCloseBtn { juce::CharPointer_UTF8("\xc3\x97") };
  juce::TextButton modBtn { "Modulation" };
  std::unique_ptr<ModPanel> modPanel;
  std::unique_ptr<juce::DocumentWindow> keyWindow;  // Settings > My commands
  bool sideOpen = false;
  int chosenSize = 0, actualSize = 100;  // for the Settings menu ticks
  juce::ComponentDragger windowDragger;
  bool draggingWindow = false;
  void timerCallback() override;
  void layoutCards();
  void updateSampleButton();
  void afterUndo();
  void updateUndoButtons();

  GrimoireProcessor& proc;
  GrimoireLook look;
  std::vector<std::unique_ptr<SlotCard>> cards;  // indexed by module id
  std::unique_ptr<juce::Component> page;  // a ModulePage or the SamplerPage
  int selected = 4;
  ModSlider inGain, outGain;
  juce::Label inLabel, outLabel;
  TempoBox info;  // v1.3: the tempo (was the latency)
  juce::TextButton resetOrder { "Default order" };
  juce::ComboBox sourceBox;
  SamplerCard sampleButton;
  juce::TextButton undoBtn { "Undo" }, redoBtn { "Redo" };
  juce::String tipText;  // the last hovered control's tip, shown in the footer
  juce::uint32 hintUntil = 0;  // showHint: keep it until then
  void updateTip();
  juce::Image backdrop;
  std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> aSource;
  juce::String shownSample;
  float shownSamplePos = -1.0f;
  bool dropHover = false;
  std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> aIn, aOut;
  std::array<int, mmfx::Chain::kSlots> shownOrder {};
  int shownTypesVersion = -1;
  juce::Rectangle<int> stripArea, pageArea, hintArea;  // hintArea = where tooltips appear (no pop-ups)

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GrimoireView)
};

// The plugin window: scales the view to any size (fixed aspect ratio) and
// remembers the size with the DAW project.
class GrimoireEditor : public juce::AudioProcessorEditor {
 public:
  explicit GrimoireEditor(GrimoireProcessor&);
  void resized() override;
  void paint(juce::Graphics& g) override { g.fillAll(theme::bg); }
  GrimoireView& getView() { return view; }
  void applySizeChoice(int percent);  // 0 = Auto (fit the screen)
  void viewWidthChanged();            // the sidebar opened / closed: same scale, new width
  int currentPercent() const;
  static int autoPercent();
  void parentHierarchyChanged() override { useSoftwareRenderer(); }
  void visibilityChanged() override { useSoftwareRenderer(); }
  void useSoftwareRenderer();
 private:
  void setLimits();
  GrimoireProcessor& proc;
  GrimoireView view;
  bool ready = false, choosing = false;
  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GrimoireEditor)
};
