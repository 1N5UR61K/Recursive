#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "Visualizers.h"

class StrataView;

// Dark theme with a per-module accent colour.
class StrataLook : public juce::LookAndFeel_V4 {
 public:
  StrataLook();
  void drawRotarySlider(juce::Graphics&, int x, int y, int w, int h, float pos,
                        float start, float end, juce::Slider&) override;
  void drawToggleButton(juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
};

// One module in the chain strip: drag to reorder, click to edit.
class SlotCard : public juce::Component, public juce::DragAndDropTarget {
 public:
  SlotCard(StrataView& editor, StrataProcessor& proc, int moduleId);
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
  StrataView& editor;
  juce::ToggleButton power;
  juce::Slider mix;
  juce::TextButton left { "<" }, right { ">" };
  std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> aPower;
  std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> aMix;
  bool hover = false;
};

// The controls of the selected module, built from params::pageItems().
class ModulePage : public juce::Component {
 public:
  ModulePage(StrataProcessor& proc, int moduleId);
  void paint(juce::Graphics&) override;
  void resized() override;

 private:
  struct Control {
    params::Ctl kind;
    std::unique_ptr<juce::Label> label;
    std::unique_ptr<juce::Slider> slider;
    std::unique_ptr<juce::ComboBox> combo;
    std::unique_ptr<juce::ToggleButton> toggle;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> aS;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> aC;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> aB;
  };
  StrataProcessor& proc;
  int moduleId;
  std::vector<std::unique_ptr<Control>> controls;
  std::vector<std::unique_ptr<vis::Visual>> visuals;
  std::vector<float> visualWeights;  // relative widths
  juce::TextButton seed { "SEED (hold)" };
  juce::String blurb;
};

// The whole interface, laid out at a fixed design size (kWidth x kHeight).
class StrataView : public juce::Component,
                   public juce::DragAndDropContainer,
                   private juce::Timer {
 public:
  static constexpr int kWidth = 1000, kHeight = 830;
  explicit StrataView(StrataProcessor&);
  ~StrataView() override;
  void paint(juce::Graphics&) override;
  void resized() override;

  void select(int moduleId);
  void moveModule(int moduleId, int newPosition);

 private:
  void timerCallback() override;
  void layoutCards();

  StrataProcessor& proc;
  StrataLook look;
  std::vector<std::unique_ptr<SlotCard>> cards;  // indexed by module id
  std::unique_ptr<ModulePage> page;
  int selected = 4;
  juce::Slider inGain, outGain;
  juce::Label inLabel, outLabel, info;
  juce::TextButton resetOrder { "Default order" };
  std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> aIn, aOut;
  std::array<int, mmfx::Chain::kSlots> shownOrder {};
  juce::Rectangle<int> stripArea, pageArea;
  juce::TooltipWindow tooltips { this, 600 };

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StrataView)
};

// The plugin window: scales the view to any size (fixed aspect ratio) and
// remembers the size with the DAW project.
class StrataEditor : public juce::AudioProcessorEditor {
 public:
  explicit StrataEditor(StrataProcessor&);
  void resized() override;
  StrataView& getView() { return view; }
 private:
  StrataProcessor& proc;
  StrataView view;
  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StrataEditor)
};
