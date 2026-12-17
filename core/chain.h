// The effects chain: five modules in a user-defined order, each with an
// on/off switch and a dry/wet mix. Total latency is constant whatever the
// order or bypass state, so the host can compensate it.
#pragma once
#include <array>
#include <vector>
#include "modules/module.h"
#include "modules/drive.h"
#include "modules/filter.h"
#include "modules/mi_modules.h"
#include "modules/glitch.h"
#include "common/scope_tap.h"

namespace mmfx {

class Chain {
 public:
  static constexpr int kSlots = MODULE_COUNT;

  struct SlotSettings {
    bool enabled = true;
    float mix = 1.0f;  // 0 = dry, 1 = wet
  };

  Chain();
  void prepare(double sampleRate, int maxBlock);
  void reset();
  int latency() const { return latency_; }

  // order[i] = ModuleId in position i. Invalid orders are ignored.
  void setOrder(const std::array<int, kSlots>& order);
  const std::array<int, kSlots>& order() const { return order_; }
  static std::array<int, kSlots> defaultOrder() {
    // Owner's choice (v1.0.8): Morphic, Plangent, Erosion, Magma, Sediment. Saved sessions keep their own order.
    return { MODULE_WARPS, MODULE_RINGS, MODULE_DRIVE, MODULE_FILTER, MODULE_GLITCH };
  }
  static const char* moduleName(int id);

  SlotSettings slot[kSlots];  // indexed by ModuleId
  float inputGainDb = 0.0f, outputGainDb = 0.0f;

  DriveModule drive;
  FilterModule filter;
  WarpsModule warps;
  RingsModule rings;
  GlitchModule glitch;   // "Sediment"

  void process(float* l, float* r, int n, const ProcessContext& ctx);

  // Visual feedback: what goes into and comes out of each slot (by ModuleId).
  ScopeTap tapIn[kSlots], tapOut[kSlots];

 private:
  Module* module(int id);
  struct SlotState {
    StereoDelay dry;
    float fade = 1.0f;   // 0 = bypassed, 1 = active
    float mixS = 1.0f;
  };
  std::array<int, kSlots> order_, pendingOrder_;
  bool orderPending_ = false;
  float orderFade_ = 1.0f;
  SlotState state_[kSlots];
  std::vector<float> dl_, dr_;
  int latency_ = 0;
  double sr_ = 48000;
  float inS_ = 1.0f, outS_ = 1.0f;
};

}  // namespace mmfx
