// The Modulation sidebar: 4 modulator slots (LFO, envelope follower, random, AD,
// drawn shape, step sequencer, macro) and the mod matrix under them.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "ModSlider.h"

class ModPanel;

// A small knob with its name and value written under it.
struct ModKnob {
  ModSlider slider;
  juce::Label label;
  juce::String name;
  std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
};

// A menu with its caption above it.
struct ModChoice {
  juce::ComboBox box;
  juce::Label label;
  std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> att;
};

// The modulator's output over time. Click it to change how much time it shows
// (shared by every modulator display).
class ModScope : public juce::Component, public juce::SettableTooltipClient {
 public:
  ModScope(GrimoireProcessor& p, int slot) : proc(p), slot(slot) {}
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  static double windowSeconds(GrimoireProcessor& p);
  GrimoireProcessor& proc;
  int slot;
};

// Shape: drawn curve with nodes (double-click adds / deletes, drag moves, drag a
// segment bends it, Ctrl-click a segment makes it straight again).
class ShapeEditor : public juce::Component, public juce::SettableTooltipClient {
 public:
  ShapeEditor(GrimoireProcessor& p, int slot);
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void mouseDoubleClick(const juce::MouseEvent&) override;
 private:
  juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced(6.0f, 6.0f); }
  juce::Point<float> toScreen(float x, float y) const;
  juce::Point<float> toModel(juce::Point<float> p) const;
  int nodeAt(juce::Point<float> p) const;
  int segmentAt(juce::Point<float> p) const;
  int gridLines() const;
  bool snapOn() const;
  GrimoireProcessor& proc;
  int slot;
  int dragNode = -1, dragSeg = -1;
  juce::Point<float> grab;
  mmfx::ModData before, start;
  bool changed = false;
};

// Step Mod: up to 32 steps. Click / drag sets levels; Ctrl-click = 0; Shift+Ctrl-click
// resets all; Shift-drag moves all; Alt-drag draws a ramp; Shift+Alt-drag draws
// mirrored ramps at both ends.
class StepEditor : public juce::Component, public juce::SettableTooltipClient {
 public:
  StepEditor(GrimoireProcessor& p, int slot);
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
 private:
  juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced(4.0f, 4.0f); }
  int steps() const;
  int stepAt(float x) const;
  float levelAt(float y) const;
  void apply(const juce::MouseEvent& e);
  GrimoireProcessor& proc;
  int slot;
  mmfx::ModData before, start;
  int mode = 0;  // 0 paint, 1 offset all, 2 ramp, 3 mirrored ramps
  juce::Point<float> from;
  int lastStep = -1;
  bool changed = false;
};

// One slot's editor: type, sync, display / graphic editor, its knobs.
class ModSlotEditor : public juce::Component, private juce::Timer {
 public:
  ModSlotEditor(GrimoireProcessor& p, int slot);
  void resized() override;
  void paint(juce::Graphics&) override;
 private:
  void timerCallback() override;
  void layoutForType();
  ModKnob* knob(const char* what, const char* name, bool bipolar = false);
  ModChoice* choice(const char* what, const char* name);
  GrimoireProcessor& proc;
  int slot;
  int shownType = -1, shownSync = -1;
  std::vector<std::unique_ptr<ModKnob>> knobs;
  std::vector<std::unique_ptr<ModChoice>> choices;
  std::map<juce::String, juce::Component*> byWhat;  // "rate" -> its slider etc.
  ModScope scope;
  ShapeEditor shape;
  StepEditor step;
  juce::ToggleButton rndph { "Random phase" }, snap { "Snap" };
  juce::ToggleButton retrig { "Note retrig" };  // v1.5: mod<i>_retrig
  juce::TextButton polBtn;  // Unipolar / Bipolar (mod<i>_bip)
  std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> aPol;
  std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> aRnd, aSnap, aRetrig;
  juce::TextButton presetBtn { "Curves..." }, revBtn { "Reverse" }, leftBtn { "< Shift" }, rightBtn { "Shift >" };
  // v1.3: Step Mod randomizer (Free / Walk / Gates / Melodic).
  juce::TextButton rndBtn { "Random" };
  juce::ComboBox rndAlgo;
  std::vector<juce::Component*> visibleNow;
};

// The whole sidebar.
class ModPanel : public juce::Component, private juce::Timer {
 public:
  explicit ModPanel(GrimoireProcessor& p);
  void paint(juce::Graphics&) override;
  void resized() override;
  void mouseDown(const juce::MouseEvent&) override;
  void selectSlot(int s);
  static juce::Colour slotColour(int s);
 private:
  void timerCallback() override;
  juce::Rectangle<int> tabArea(int s) const;
  // The target menus list the modules in the chain now (v1.1: any slot can be any module),
  // by position: rebuilt when a slot changes type or the order changes.
  void buildTargetMenu(juce::ComboBox& box, int row, int selectedId = -1);
  int menuTypesVersion = -1;
  std::array<int, 5> menuOrder {};
  GrimoireProcessor& proc;
  int current = 0;
  std::unique_ptr<ModSlotEditor> editor;
  juce::Rectangle<int> tabsArea, matrixArea;
  // The matrix: 32 numbered rows in a scrolling list.
  struct MatrixList : juce::Component {
    void paint(juce::Graphics&) override;
    int rowH = 24, gap = 4, numW = 22;
  };
  MatrixList matrixList;
  juce::Viewport matrixView;
  struct Row {
    juce::ComboBox src, dst;
    juce::Slider amt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> aSrc;
    // The target menu links by item id (= target number + 1), not by position: the effect edition
    // leaves the sampler targets out of the menu, which would shift every later position.
    std::unique_ptr<juce::ParameterAttachment> aDst;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> aAmt;
  };
  std::array<std::unique_ptr<Row>, GrimoireProcessor::kRows> rows;
  std::array<float, GrimoireProcessor::kMods> meter {};
};
