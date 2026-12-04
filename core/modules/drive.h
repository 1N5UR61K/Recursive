// Drive: tube, tape and digital distortion flavours.
#pragma once
#include <atomic>
#include "module.h"
#include "../common/oversampler.h"
#include "../common/rate_adapter.h"

namespace mmfx {

class DriveModule : public Module {
 public:
  enum Algo { TUBE = 0, TAPE, HARD_CLIP, FOLD, BITCRUSH, DECIMATE, ALGO_COUNT };

  struct Params {
    int algo = TUBE;
    float driveDb = 12.0f;   // 0 .. 36
    float character = 0.3f;  // algorithm-specific, 0 .. 1
    float tone = 1.0f;       // 0 = dark, 1 = open
    float outputDb = 0.0f;   // -24 .. +12
    // Envelope follower (like Magma's): the input level pushes the drive up (or down).
    float envAmount = 0.0f;         // -1 .. 1 = -36 .. +36 dB of drive at full level
    float envThresholdDb = -40.0f;  // level where it starts (full effect 24 dB above)
    float envReleaseMs = 120.0f;
  } params;
  std::atomic<float> displayEnv { 0.0f };  // 0..1, for the UI

  // Static input -> output curve of an algorithm, for drawing (no state).
  static float transfer(int algo, float x, float character);

  void prepare(double sr, int maxBlock) override;
  void reset() override;
  int latency() const override { return Oversampler4x::latency(); }
  void process(float* l, float* r, int n, const ProcessContext&) override;

 private:
  struct Channel {
    Oversampler4x os;
    float tapeLp = 0, tapeHyst = 0, preEmphZ = 0, deEmphZ = 0;
    float dcX = 0, dcY = 0;
    float toneZ = 0;
    float holdSample = 0, holdPhase = 0;
    float crushDelay[64] = {}; int crushPos = 0;  // aligns crushers with OS latency
  };
  static float shape(Channel& c, float x, int algo, float character);
  double sr_ = 48000;
  Channel ch_[2];
  Smoother drive_, character_, tone_, out_, env_;
  float envLevel_ = 0.0f;
  int lastAlgo_ = -1;
  float algoFade_ = 1.0f;
};

}  // namespace mmfx
