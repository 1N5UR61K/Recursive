// Visual feedback components: oscilloscope, spectrum, transfer curve and
// waveform history. They read the chain's ScopeTaps from the UI thread.
#pragma once
#include <functional>
#include <vector>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_dsp/juce_dsp.h>
#include "common/scope_tap.h"
#include "modules/glitch.h"
#include "common/osc_shapes.h"

namespace vis {

// Base: dark panel, 30 fps refresh.
class Visual : public juce::Component, private juce::Timer {
 public:
  explicit Visual(juce::Colour c) : colour(c) { startTimerHz(30); }
  ~Visual() override { stopTimer(); }
  void paint(juce::Graphics& g) override;
 protected:
  virtual void update() {}
  virtual void draw(juce::Graphics& g, juce::Rectangle<float> area) = 0;
  void drawCaption(juce::Graphics& g, juce::Rectangle<float> area, const juce::String& text);
  juce::Colour colour;
 private:
  void timerCallback() override { update(); repaint(); }
};

// Oscilloscope: output (bright) over input (dim), triggered on rising edges.
class ScopeView : public Visual {
 public:
  ScopeView(const mmfx::ScopeTap& in, const mmfx::ScopeTap& out, juce::Colour c, juce::String caption = "scope");
 protected:
  void draw(juce::Graphics&, juce::Rectangle<float>) override;
 private:
  void trace(juce::Graphics&, juce::Rectangle<float>, const mmfx::ScopeTap&, juce::Colour, float width);
  const mmfx::ScopeTap& in;
  const mmfx::ScopeTap& out;
  juce::String caption;
  std::vector<float> tmp;
};

// Spectrum analyser with an optional overlay curve (dB as a function of Hz).
class SpectrumView : public Visual {
 public:
  SpectrumView(const mmfx::ScopeTap& tap, std::function<double()> sampleRate, juce::Colour c,
               juce::String caption = "spectrum");
  std::function<float(float hz)> overlay;      // e.g. a filter response, in dB
  std::function<float()> marker;               // e.g. cutoff frequency, Hz (<=0: none)
 protected:
  void update() override;
  void draw(juce::Graphics&, juce::Rectangle<float>) override;
 private:
  static constexpr int kOrder = 12, kN = 1 << kOrder;
  const mmfx::ScopeTap& tap;
  std::function<double()> sampleRate;
  juce::String caption;
  juce::dsp::FFT fft { kOrder };
  juce::dsp::WindowingFunction<float> window { size_t(kN), juce::dsp::WindowingFunction<float>::hann };
  std::vector<float> data, smooth;
};

// Distortion transfer curve with a dot riding on it at the current input level.
class TransferView : public Visual {
 public:
  TransferView(const mmfx::ScopeTap& in, juce::Colour c, std::function<float(float)> curve);
 protected:
  void update() override;
  void draw(juce::Graphics&, juce::Rectangle<float>) override;
 private:
  const mmfx::ScopeTap& in;
  std::function<float(float)> curve;
  float level = 0.0f;
  std::vector<float> tmp;
};

// Scrolling waveform of the last few seconds (good for granular textures).
class HistoryView : public Visual {
 public:
  HistoryView(const mmfx::ScopeTap& tap, std::function<double()> sampleRate, juce::Colour c,
              std::function<bool()> frozen);
 protected:
  void update() override;
  void draw(juce::Graphics&, juce::Rectangle<float>) override;
 private:
  static constexpr int kColumns = 360;
  static constexpr double kSeconds = 6.0;
  const mmfx::ScopeTap& tap;
  std::function<double()> sampleRate;
  std::function<bool()> frozen;
  std::vector<float> lo, hi;
  int head = 0, lastWrite = -1, accCount = 0;
  float accLo = 0, accHi = 0;
};

// Sediment: phrase progress (units) and the cuts of the current block.
class CutView : public Visual {
 public:
  CutView(const mmfx::GlitchModule::Display& d, juce::Colour c) : Visual(c), disp(d) {}
 protected:
  void draw(juce::Graphics&, juce::Rectangle<float>) override;
 private:
  const mmfx::GlitchModule::Display& disp;
};

// Morphic's oscillator: one cycle of the current wave, or for Wavetable the whole table
// stacked in depth with the playing position lit up (live, after modulation). Click to
// switch to the output spectrum (always the spectrum for the Sidechain carrier).
class OscView : public SpectrumView, public juce::SettableTooltipClient {
 public:
  OscView(const mmfx::ScopeTap& tap, std::function<double()> sampleRate, juce::Colour c);
  std::function<int()> carrier;
  std::function<int()> fmLaw;  // v1.3: FM type in Synth mode
  std::function<float()> alt;  // v1.4: the Algorithm knob's job on other waves (< 0 = unused)
  std::function<float()> pw, wtPos, shape;
  std::function<const mmfx::Wavetable*()> table;
  std::function<juce::String()> tableName;
  void mouseDown(const juce::MouseEvent&) override { spectrum = !spectrum; repaint(); }
 protected:
  void draw(juce::Graphics&, juce::Rectangle<float>) override;
 private:
  bool spectrum = false;
  std::vector<float> buf;
};
// Plangent: the spectrum, plus the Modal Bank's modes as lines (height = level) when it plays.
class ModesView : public SpectrumView {
 public:
  ModesView(const mmfx::ScopeTap& tap, std::function<double()> sampleRate, juce::Colour c, juce::String caption)
      : SpectrumView(tap, std::move(sampleRate), c, std::move(caption)) {}
  std::function<bool()> active;
  std::function<int(float* hz, float* gain, int max)> modes;  // returns how many
  std::function<juce::String()> label;
 protected:
  void draw(juce::Graphics&, juce::Rectangle<float>) override;
};
}  // namespace vis
