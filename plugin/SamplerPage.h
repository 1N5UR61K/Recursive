// The sample player / slicer page: slice view (select, drag to swap, drag out of
// the window to export a slice) and the Playback / Slice / Edit / Generate tools.
#pragma once
#include <set>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"

class SamplerPage;

class SliceView : public juce::Component, public juce::SettableTooltipClient, private juce::Timer {
 public:
  explicit SliceView(SamplerPage& page);
  void paint(juce::Graphics&) override;
  void resized() override { peaksDirty = true; }
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void mouseMove(const juce::MouseEvent&) override;
  void mouseExit(const juce::MouseEvent&) override { hoverSlot = -1; repaint(); }
  int slotAt(float x) const;
  juce::Rectangle<float> slotBounds(int k) const;

 private:
  void timerCallback() override;
  void buildPeaks();
  SamplerPage& page;
  std::vector<float> peakLo, peakHi;  // whole sample, one pair per column
  const void* peaksFor = nullptr;
  bool peaksDirty = true;
  int dragFrom = -1, dropTarget = -1, hoverSlot = -1;
  bool dragging = false, exported = false;
  int playing = -1;
  float phase = 0.0f;
  double gridSig = -1.0;  // loop length x grid, to repaint when either changes
};

// Shown next to the file browser: plays the highlighted file so you can hear it
// before loading it.
class AuditionPreview : public juce::FilePreviewComponent, private juce::Timer {
 public:
  explicit AuditionPreview(GrimoireProcessor& p);
  ~AuditionPreview() override;
  void selectedFileChanged(const juce::File& f) override;
  void paint(juce::Graphics&) override;
  void resized() override;

 private:
  void timerCallback() override { repaint(); }
  GrimoireProcessor& proc;
  juce::File file;
  juce::ToggleButton autoPlay { "Auto-play" };
  juce::TextButton playBtn { "Play" }, stopBtn { "Stop" };
};

// The rolling resampler: Record button, length/source menus, a small live
// overview of the buffer and, once stopped, the captured audio with a highlight
// that can be dragged out of the window, dropped on the slice view, saved, or
// loaded into the sampler.
class ResampleStrip : public juce::Component, public juce::SettableTooltipClient, private juce::Timer {
 public:
  explicit ResampleStrip(SamplerPage& page);
  ~ResampleStrip() override;
  void toggleRecord();  // Resample on / "Stop + keep"
  void paint(juce::Graphics&) override;
  void resized() override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void mouseDoubleClick(const juce::MouseEvent&) override;
  void mouseMove(const juce::MouseEvent&) override;

 private:
  void timerCallback() override;
  void loadIntoSampler();
  void saveAs();
  void buildCapturePeaks();
  int frameAt(float x) const;
  float xOf(int frame) const;
  bool overHighlight(float x) const;
  SamplerPage& page;
  juce::TextButton recBtn { "Resample" }, saveBtn { "Save..." }, loadBtn { "To sampler" };
  juce::ComboBox lenBox, srcBox;
  std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> aLen, aSrc;
  std::unique_ptr<juce::FileChooser> chooser;
  juce::Rectangle<int> wave;
  std::vector<float> livePeaks, capPeaks;
  int liveValid = 0;
  const void* capFor = nullptr;
  int capLen = -1;
  int selA = 0, selB = 0;      // highlighted frames
  int dragMode = 0;            // 0 none, 1 selecting, 2 moving the highlight out
  int anchor = 0;
  bool exported = false;
  juce::String status;
};

class SamplerPage : public juce::Component, private juce::Timer {
 public:
  explicit SamplerPage(GrimoireProcessor& p);
  void paint(juce::Graphics&) override;
  void resized() override;

  GrimoireProcessor& proc;
  std::set<int> selection;  // selected positions (slots)
  void selectionChanged();
  void loadFile(const juce::File& f);
  // Positions the tools act on: the selection, or every slot when nothing is selected.
  std::vector<int> targets() const;
  SliceView& sliceView() { return view; }

 private:
  void timerCallback() override;
  void openChooser();
  void shuffle();
  void refreshEditKnobs();
  void layoutColumn(juce::Rectangle<int> r, const juce::String& caption, std::vector<juce::Component*> rows);

  struct Labeled {
    juce::Label label;
    std::unique_ptr<juce::ComboBox> combo;
    std::unique_ptr<juce::Slider> knob;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> aC;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> aS;
  };
  Labeled* combo(const char* id, const char* label);
  Labeled* knob(const char* id, const char* label);
  std::vector<std::unique_ptr<Labeled>> ctrls;
  std::map<juce::String, Labeled*> byId;

  SliceView view;
  ResampleStrip resampler { *this };
  juce::TextButton loadBtn { "Load sample..." }, removeBtn { "Remove" };
  // Slice: hitpoints / quantize / shuffle mini modules.
  juce::TextButton sliceHitsBtn { "Slice" }, sliceQuantBtn { "Slice" }, silenceBtn { "Remove silences" };
  juce::ToggleButton normBtn { "Normalize" };
  std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> aNorm;
  juce::TextButton shuffleBtn { "Shuffle" }, resetOrderBtn { "Reset order" };
  juce::TextButton allBtn { "All" }, noneBtn { "None" };
  // Rearrange.
  juce::TextButton reverseBtn { "Reverse" }, retrigBtn { "Retrigger" }, clearBtn { "Clear edits" };
  // Playback & grid.
  juce::TextButton playBtn { "Play" }, stopBtn { "Stop" };
  juce::TextButton rsPauseBtn { "Pause" }, rsStopBtn { "Stop" };
  juce::Label rsLabel, lenLabel;
  juce::Slider lenSlider;
  std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> aLen;
  // Generate pitch.
  juce::TextButton randomBtn { "Randomize pitch" };
  juce::ToggleButton evolveBtn { "Evolve" };
  std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> aEvolve;
  juce::Slider pitchKnob, stretchKnob;
  juce::Label pitchLabel, stretchLabel, info, selInfo;
  std::unique_ptr<juce::FileChooser> chooser;
  std::unique_ptr<AuditionPreview> preview;
  std::unique_ptr<mmfx::SliceMap> dragBefore;  // map before a knob drag (for one undo step)
  bool knobDragging = false;
  juce::String shownName;
  static constexpr int kCols = 4, kMinis = 3;
  juce::Rectangle<int> colArea[kCols], miniArea[kMinis];
  juce::String colCaption[kCols], miniCaption[kMinis];
};
