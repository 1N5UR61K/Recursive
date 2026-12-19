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
  void resized() override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void mouseDoubleClick(const juce::MouseEvent&) override;
  void mouseMove(const juce::MouseEvent&) override;
  void mouseExit(const juce::MouseEvent&) override { hoverSlot = -1; laneHover = -1; repaint(); }
  void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
  int slotAt(float x) const;
  juce::Rectangle<float> slotBounds(int k) const;
  // What clicks select: the slices, or (before anything is sliced) the grid cells.
  int itemCount() const;
  int itemAt(float x) const;
  juce::Rectangle<float> itemBounds(int i) const;
  // Zoom: 1 = the whole loop; the view shows [viewStart, viewStart + 1/zoom) of it.
  void setZoom(double z, double anchorFrac);
  void zoomBy(double factor) { setZoom(zoom * factor, viewStart + 0.5 / zoom); }  // around the middle of the view
  double getZoom() const { return zoom; }

  // Retrigger lanes: one bar under each slice, drawn like velocity in a piano roll.
  static constexpr int kLaneSteps = 6;           // off, then 1/2 .. 1/64
  static float laneBeats(int level);             // 0 = off
  static float laneLevel(float beats);           // continuous, 0..kLaneSteps

 private:
  void timerCallback() override;
  void buildPeaks();
  juce::Rectangle<float> waveArea() const;       // where slices are drawn (full width of the loop at zoom 1)
  juce::Rectangle<float> laneArea() const;
  juce::Rectangle<float> loopBarArea() const;    // the loop bar above the waveform
  int loopHandleAt(juce::Point<float> p) const;  // 1 = start edge, 2 = end edge, 3 = the bar (move), 0 = none
  void setLoop(double s, double e);
  bool loopSnapOn() const;
  double snapFrac(double f, bool down = false) const;  // to the Grid quantize (when Snap is on)
  std::set<int>& sel();
  float xOfFrac(double f) const;
  double fracAtX(float x) const;
  void peakRange(int a, int b, float& lo, float& hi) const;
  void laneSet(float x0, float x1, float y);
  SamplerPage& page;
  juce::Slider zoomSlider;
  double zoom = 1.0, viewStart = 0.0;
  std::vector<float> peakLo, peakHi;  // whole sample, one pair per column
  const void* peaksFor = nullptr;
  const float* audL = nullptr;
  const float* audR = nullptr;
  int audLen = 0;
  bool peaksDirty = true;
  int dragFrom = -1, dropTarget = -1, hoverSlot = -1, laneHover = -1;
  bool dragging = false, exported = false;
  bool laneDrawing = false;
  float laneLastX = 0.0f;
  std::unique_ptr<mmfx::SliceMap> laneBefore;
  int playing = -1;
  float phase = 0.0f;
  double gridSig = -1.0;  // loop length x grid, to repaint when either changes
  // Loop bar dragging.
  int loopDrag = 0;
  double loopGrab = 0.0, loopS0 = 0.0, loopE0 = 1.0;
  // Box selection (Ctrl + drag, or a drag before anything is sliced).
  bool boxing = false, ctrlDown = false, scrubbing = false;
  float boxX0 = 0.0f, boxX1 = 0.0f;
  std::set<int> boxBase;
  int anchorItem = -1;
  // Density display (repaint when the draws or the knob change).
  float densSig = -1.0f;
  // REC: the take drawn live while it records.
  bool recordingShown() const;
  void paintRecording(juce::Graphics&);
  std::vector<float> recLo, recHi;
  const float* recFor = nullptr;
  int recUpTo = 0;
  bool wasRecording = false;
};

// The big Play button of the sampler: a triangle and a glow, so it is easy to find.
class PlayButton : public juce::Button {
 public:
  PlayButton() : juce::Button("Play") {}
  void paintButton(juce::Graphics&, bool over, bool down) override;
};

// Record (the live input into the sampler): a classic red circle. state: 0 idle,
// 1 armed (blinks: waiting for play or the next grid line), 2 recording, 3 stopping.
class RecButton : public juce::Button {
 public:
  RecButton() : juce::Button("Rec") {}
  void paintButton(juce::Graphics&, bool over, bool down) override;
  int state = 0;
  bool blink = false;
  double seconds = 0.0;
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
  void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
  void syncSourceBox();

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
 public:
  static constexpr int kTransportW = 112;  // the Pause / Stop buttons sit under Resample (owned by the page)
 private:
  std::vector<float> livePeaks, capPeaks;
  int liveValid = 0;
  const void* capFor = nullptr;
  int capLen = -1;
  double viewA = 0.0, viewB = 1.0;  // the part of the capture shown (fractions; zoom with Ctrl + scroll)
  int lastScrubX = -100;
  int selA = 0, selB = 0;      // highlighted frames
  int dragMode = 0;            // 0 none, 1 highlighting (Ctrl), 2 pre-listen from the highlight (can be dragged out), 3 pre-listen
  int anchor = 0;
  bool exported = false;
  juce::String status;
};

class SamplerPage : public juce::Component, private juce::Timer {
 public:
  explicit SamplerPage(GrimoireProcessor& p);
  ~SamplerPage() override;
  void paint(juce::Graphics&) override;
  void resized() override;

  GrimoireProcessor& proc;
  std::set<int> selection;  // selected positions (slots)
  std::set<int> gridSel;    // selected grid cells (only before anything is sliced)
  void selectionChanged();
  void loadFile(const juce::File& f);
  // Positions the tools act on: the selection, or every slot when nothing is selected.
  // Grid cells picked before slicing are cut into slots first (materializeGrid).
  std::vector<int> targets();
  bool sliced() const { return proc.getSliceMap().count > 1; }
  int gridCells() const;
  std::pair<int, int> cellRange(int i) const;  // frames
  std::vector<std::pair<int, int>> gridRanges() const;
  void materializeGrid();
  SliceView& sliceView() { return view; }
  bool retrigLanes() const { return retrigBtn.getToggleState(); }
  void showRetrigLanes(bool on) { retrigBtn.setToggleState(on, juce::dontSendNotification); view.repaint(); }
  void applyRetrigToSelection();
  juce::Rectangle<int> resamplerTransportArea() const;  // under the Resample button
  void togglePlay();  // space bar
  bool runCommand(const juce::String& id);  // a key command ("sampler.*", "transport.*"); false = not here

 private:
  void timerCallback() override;
  void openChooser();
  void shuffle();
  void refreshEditKnobs();
  void updateEditLabels();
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
  RecButton recBtn;
  juce::TextButton clearSlicesBtn { "Clear" };
  juce::Label tempoBig;  // the tempo, big, in the page header
  int blinkCount = 0;
  // Slice: hitpoints / quantize / shuffle mini modules.
  juce::TextButton sliceHitsBtn { "Slice" }, sliceQuantBtn { "Slice" }, silenceBtn { "Remove silences" };
  juce::ToggleButton normBtn { "Normalize" };
  std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> aNorm;
  juce::TextButton shuffleBtn { "Shuffle" }, resetOrderBtn { "Reset order" };
  juce::TextButton allBtn { "All" }, noneBtn { "None" };
  // Rearrange.
  juce::TextButton reverseBtn { "Reverse" }, retrigBtn { "Retrigger" }, clearBtn { "Clear edits" };
  // Playback & grid.
  PlayButton playBtn;
  juce::TextButton stopBtn { "Stop" };
  juce::TextButton rsPauseBtn { "Pause" }, rsStopBtn { "Clear" };
  juce::Label lenLabel, loopLenLabel, bpmLabel;
  juce::Label tempoBox;  // the sample's own tempo (DAW / Own sync): double-click to type it
  // Tap tempo (v1.0.3, replaced x2 / /2): tap 4+ times with the loop; applied (one undo step)
  // when the tapping stops, snapped to a whole number of beats when it is close.
  juce::TextButton tapBtn { "TAP" };
  std::vector<double> taps;  // ms
  double tapBpm = 0.0;
  void tapped();
  void finishTap();
 public:
  // Test app: n taps, interval apart (ms), then the tapping stops.
  void testTap(int n, double intervalMs) {
    taps.clear();
    const double t0 = juce::Time::getMillisecondCounterHiRes() - n * intervalMs - 2000.0;
    for (int i = 0; i < n; ++i) taps.push_back(t0 + i * intervalMs);
    tapBpm = 60000.0 / intervalMs;
    finishTap();
  }
 private:
  juce::Slider lenSlider;      // loop speed (smp_speed)
  juce::Slider loopLenSlider;  // loop length = loop end - loop start
  juce::Slider bpmSlider;      // Free BPM (smp_bpm)
  std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> aLen, aBpm;
  bool loopLenDragging = false;
  // Generate pitch.
  juce::TextButton randomBtn { "Randomize pitch" };
  juce::ToggleButton evolveBtn { "Evolve" };
  std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> aEvolve;
  juce::Slider pitchKnob, stretchKnob;
  juce::Label pitchLabel, stretchLabel, info, selInfo;
  std::unique_ptr<juce::FileChooser> chooser;
  std::unique_ptr<AuditionPreview> preview;
  std::unique_ptr<juce::WildcardFileFilter> browseFilter;
  std::unique_ptr<juce::FileBrowserComponent> browser;
  std::unique_ptr<juce::FileChooserDialogBox> browseBox;  // the sample browser (with recent folders)
  std::unique_ptr<mmfx::SliceMap> dragBefore;  // map before a knob drag (for one undo step)
  bool knobDragging = false;
  juce::String shownName;
  static constexpr int kCols = 4, kMinis = 4;  // HITPOINTS, QUANTIZE, PITCH & STRETCH (Slice), SHUFFLE (Rearrange)
  juce::Rectangle<int> colArea[kCols], miniArea[kMinis];
  juce::String colCaption[kCols], miniCaption[kMinis];
};
