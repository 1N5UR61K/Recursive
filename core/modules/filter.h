// Erosion: multi-model filter, 2x oversampled.
//  MS-20     Korg-35 Sallen-Key style, saturating feedback, screams when driven
//  Polivoks  12 dB state-variable filter whose integrators clip (gritty, unstable)
//  Ladder    24 dB transistor ladder (Moog style), creamy, self-oscillates
//  Diode     diode ladder (303 style): rubbery resonance with bass loss
//  Comb      tuned delay-line resonator (cutoff = comb pitch)
// Every model has four modes: low-pass, band-pass, high-pass, notch
// (for Comb: comb +, comb -, flange +, flange -).
#pragma once
#include <atomic>
#include <vector>
#include "module.h"
#include "../common/oversampler.h"
#include "../common/trigger.h"

namespace mmfx {

class FilterModule : public Module {
 public:
  enum Model { MS20 = 0, POLIVOKS, LADDER, DIODE, COMB, MODEL_COUNT };
  enum Mode { LOWPASS = 0, BANDPASS, HIGHPASS, NOTCH, MODE_COUNT };

  struct Params {
    int model = MS20;
    int mode = LOWPASS;
    float cutoffHz = 2000.0f;    // 20 .. 20000
    float resonance = 0.3f;      // 0 .. 1 (1 = self-oscillation)
    float drive = 0.3f;          // 0 .. 1
    float envAmount = 0.0f;      // -1 .. 1 (envelope follower -> cutoff, +-5 octaves)
    float envThresholdDb = -40.0f;  // the follower starts opening above this level
    float envReleaseMs = 120.0f;    // how fast it falls back
    // v1.5: classic ADSR on the cutoff, played by MIDI notes (or by audio hits when no MIDI has come in).
    float adsrAttackMs = 3.0f, adsrDecayMs = 250.0f, adsrSustain = 0.0f, adsrReleaseMs = 150.0f;
    float adsrAmount = 0.0f;        // -1 .. 1 (+-5 octaves)
  } params;

  // Resonance knob (0..1) -> the model's internal resonance (0..1, the old scale). The whole knob is
  // usable: every model self-oscillates only in the last half percent (the knob shows 100%).
  static float resonanceCurve(int model, float knob);

  void prepare(double sr, int maxBlock) override;
  void reset() override;
  int latency() const override { return Oversampler2x::latency(); }
  void process(float* l, float* r, int n, const ProcessContext&) override;

  // For the UI.
  std::atomic<float> displayCutoff { 2000.0f };
  std::atomic<float> displayEnv { 0.0f };
  std::atomic<float> displayAdsr { 0.0f };
  static const char* modeName(int model, int mode);
  // Approximate magnitude response (dB) for drawing.
  static float responseDb(int model, int mode, float cutoffHz, float resonance, float hz);

 private:
  struct OnePole {  // TPT one-pole
    float z = 0, G = 0, beta = 0;
    inline float lp(float x) { float v = (x - z) * G; float y = v + z; z = y + v; return y; }
    inline float hp(float x) { float v = (x - z) * G; float y = v + z; z = y + v; return x - y; }
    inline float fb() const { return beta * z; }
  };
  struct Korg35 {
    OnePole a, b, c;
    float alpha = 1, K = 0.01f;
    void reset() { a.z = b.z = c.z = 0; }
    void set(float g, float k, bool highpass);
    float process(float x, bool highpass);
  };
  struct ClipSvf {
    float ic1 = 0, ic2 = 0, a1 = 0, a2 = 0, a3 = 0, k = 2;
    void reset() { ic1 = ic2 = 0; }
    void set(float g, float kk) { k = kk; a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2; }
    float process(float x, int mode);
  };
  struct Ladder {
    float z[4] = {}, G[4] = {}, k = 0, fbLp = 0, fbCoef = 0;
    bool diode = false;
    void reset() { for (auto& v : z) v = 0; fbLp = 0; }
    void set(float g, float res, bool isDiode, float osRate);
    float process(float x, int mode);
  };
  struct Comb {
    std::vector<float> buf;
    int pos = 0;
    float delay = 100, fb = 0, damp = 0, lp = 0;
    void reset() { std::fill(buf.begin(), buf.end(), 0.0f); lp = 0; }
    float process(float x, int mode, float drive);
  };
  struct Channel {
    Oversampler2x os;
    Korg35 ms, ms2;   // MS-20 uses two for band-pass / notch
    ClipSvf pv;
    Ladder ld;
    Comb cb;
  };

  double sr_ = 48000;
  Channel ch_[2];
  Smoother cutoff_, res_, drive_, env_;
  float envLevel_ = 0.0f;
  // ADSR
  enum Stage { IDLE, ATTACK, DECAY, RELEASE };
  int stage_ = IDLE;
  float adsr_ = 0.0f;
  bool gate_ = false;
  OnsetTrigger hits_;
  float hitLevel_ = 0.0f, fastLevel_ = 0.0f;
  int sinceHit_ = 0;
  Smoother adsrAmt_;
  int lastModel_ = -1, lastMode_ = -1;
  float switchFade_ = 1.0f;
};

}  // namespace mmfx
