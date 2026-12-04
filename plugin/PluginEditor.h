#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "Visualizers.h"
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

// One module in the chain strip: drag to reorder, click to edit.
class SlotCard : public juce::Component, public juce::DragAndDropTarget {
 public:
  SlotCard(GrimoireView& editor, GrimoireProcessor& proc, int moduleId);
  void paint(juce::Graphics&) override;
  void resized() override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  bool isInterestedInDragSource(const SourceDetails&) override { return true; }
  void itemDragEnter(const SourceDetails&) override { hover = true; repaint(); }
  void itemDragExit(const SourceDetails&) override { hover = false; repaint(); }
  void itemDropped(const SourceDetails&) override;

  int moduleId;
  int position = 0;
  bool selected = false;
  float level = 0.0f;  // output meter, 0..1

 private:
  GrimoireView& editor;
  juce::ToggleButton power;
  juce::Slider mix;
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

// The controls of the selected module, built from params::pageItems().
class ModulePage : public juce::Component, private juce::Timer {
 public:
  ModulePage(GrimoireProcessor& proc, int moduleId);
  void paint(juce::Graphics&) override;
  void resized() override;

 private:
  void timerCallback() override;  // relabels filter modes, dims unused knobs
  struct Control {
    params::Ctl kind;
    juce::String id;
    std::unique_ptr<juce::Label> label;
    std::unique_ptr<juce::Slider> slider;
    std::unique_ptr<juce::ComboBox> combo;
    std::unique_ptr<juce::ToggleButton> toggle;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> aS;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> aC;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> aB;
  };
  GrimoireProcessor& proc;
  int moduleId;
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
};

// The whole interface, laid out at a fixed design size (kWidth x kHeight).
class GrimoireView : public juce::Component,
                   public juce::DragAndDropContainer,
                   public juce::FileDragAndDropTarget,
                   public juce::TextDragAndDropTarget,
                   private juce::Timer {
 public:
  static constexpr int kWidth = 1000, kHeight = 908;
  static constexpr int kTop = 28;  // breathing room above the header (standalone: window buttons live there)
  explicit GrimoireView(GrimoireProcessor&);
  ~GrimoireView() override;
  void paint(juce::Graphics&) override;
  void resized() override;

  void select(int moduleId);
  void moveModule(int moduleId, int newPosition);
  // UI size menu: called with a percentage (0 = Auto).
  std::function<void(int)> onSizeChoice;
  void showSize(int chosenPercent, int actualPercent);  // chosen 0 = Auto

  // Drop an audio file anywhere on the window to load it as the sample.
  bool isInterestedInFileDrag(const juce::StringArray& files) override;
  void filesDropped(const juce::StringArray& files, int, int) override;
  void fileDragEnter(const juce::StringArray&, int, int) override { dropHover = true; repaint(); }
  void fileDragExit(const juce::StringArray&) override { dropHover = false; repaint(); }
  // Some hosts drag clips as text (a path or file:// link) instead of files.
  bool isInterestedInTextDrag(const juce::String& text) override { return audioFileFromText(text).existsAsFile(); }
  void textDropped(const juce::String& text, int, int) override;
  void textDragEnter(const juce::String&, int, int) override { dropHover = true; repaint(); }
  void textDragExit(const juce::String&) override { dropHover = false; repaint(); }
  static juce::File audioFileFromText(const juce::String& text);
  void loadSampleFile(const juce::File& f);  // also used by the test app
  bool keyPressed(const juce::KeyPress&) override;  // Ctrl+Z / Ctrl+Y / Ctrl+Shift+Z, space = play / stop
  juce::Component* getPage() { return page.get(); }
  // Standalone: no system title bar; drag the window by the empty header.
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;

 private:
  void setupStandaloneWindow();
  bool standalone = false, windowDone = false;
  juce::TextButton winMenuBtn { "Settings" }, winMinBtn { "-" }, winCloseBtn { juce::CharPointer_UTF8("\xc3\x97") };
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
  juce::Slider inGain, outGain;
  juce::Label inLabel, outLabel, info;
  juce::TextButton resetOrder { "Default order" };
  juce::ComboBox sizeBox;
  juce::ComboBox sourceBox;
  SamplerCard sampleButton;
  juce::TextButton undoBtn { "Undo" }, redoBtn { "Redo" };
  juce::String tipText;  // the last hovered control's tip, shown in the footer
  void updateTip();
  juce::Image backdrop;
  std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> aSource;
  juce::String shownSample;
  float shownSamplePos = -1.0f;
  bool dropHover = false;
  std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> aIn, aOut;
  std::array<int, mmfx::Chain::kSlots> shownOrder {};
  juce::Rectangle<int> stripArea, pageArea, hintArea;  // hintArea = where tooltips appear (no pop-ups)

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GrimoireView)
};

// The plugin window: scales the view to any size (fixed aspect ratio) and
// remembers the size with the DAW project.
class GrimoireEditor : public juce::AudioProcessorEditor {
 public:
  explicit GrimoireEditor(GrimoireProcessor&);
  void resized() override;
  GrimoireView& getView() { return view; }
  void applySizeChoice(int percent);  // 0 = Auto (fit the screen)
  int currentPercent() const;
  static int autoPercent();
  void parentHierarchyChanged() override { useSoftwareRenderer(); }
  void visibilityChanged() override { useSoftwareRenderer(); }
 private:
  void useSoftwareRenderer();
  GrimoireProcessor& proc;
  GrimoireView view;
  bool ready = false, choosing = false;
  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GrimoireEditor)
};
