// Filter: two vintage-style models in one slot.
//  - MS-20 style: Korg-35 Sallen-Key topology with a saturating feedback
//    path (screams when driven, self-oscillates at full resonance). LP / HP.
//  - Polivoks style: 12 dB state-variable filter whose integrators clip,
//    like the Soviet op-amps in the original (gritty, unstable). LP / BP.
// Both run 2x oversampled.
#pragma once
#include "module.h"
#include <atomic>
#include "../common/oversampler.h"

namespace mmfx {

class FilterModule : public Module {
 public:
  enum Model { MS20 = 0, POLIVOKS };
  enum Mode { LOWPASS = 0, HIGH_OR_BAND };  // MS-20: HP, Polivoks: BP

  struct Params {
    int model = MS20;
    int mode = LOWPASS;
    float cutoffHz = 2000.0f;  // 20 .. 20000
    float resonance = 0.3f;    // 0 .. 1 (1 = self-oscillation)
    float drive = 0.3f;        // 0 .. 1
    float envAmount = 0.0f;    // -1 .. 1 (envelope follower -> cutoff, +-5 oct)
  } params;

  void prepare(double sr, int maxBlock) override;
  void reset() override;
  int latency() const override { return Oversampler2x::latency(); }
  void process(float* l, float* r, int n, const ProcessContext&) override;

  // Cutoff after envelope modulation, for the UI's response curve.
  std::atomic<float> displayCutoff { 2000.0f };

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
    float process(float x, float sat, bool highpass);
  };
  struct ClipSvf {
    float ic1 = 0, ic2 = 0, a1 = 0, a2 = 0, a3 = 0, k = 2;
    void reset() { ic1 = ic2 = 0; }
    void set(float g, float kk) { k = kk; a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2; }
    float process(float x, bool band);
  };
  struct Channel {
    Oversampler2x os;
    Korg35 ms;
    ClipSvf pv;
  };

  double sr_ = 48000;
  Channel ch_[2];
  Smoother cutoff_, res_, drive_, env_;
  float envState_ = 0.0f;
  int lastModel_ = -1, lastMode_ = -1;
  float switchFade_ = 1.0f;
};

}  // namespace mmfx
