// A knob / slider that can be modulated straight from itself: right-click = pick a
// modulator (adds or removes a mod matrix row), right-click + drag = set how much.
// Works for any slider whose componentID is a modulation target (params::modDestinations).
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

class GrimoireProcessor;

class ModSlider : public juce::Slider {
 public:
  using juce::Slider::Slider;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;

 private:
  GrimoireProcessor* processor() const;
  int targetIndex() const;  // in params::modDestinations(), -1 = not a target
  void showMenu(GrimoireProcessor& p, int dest);
  void hint(const juce::String& text);
  void showRange(GrimoireProcessor& p, int row, float amount);
  bool rightDown = false, amountDrag = false;
  int dragRow = -1;
  float dragStart = 0.0f;
};
