// The effects chain: five slots in a user-defined order, each with an
// on/off switch and a dry/wet mix. Since v1.1 every slot can run any module
// type (5 Morphics, 2 Magmas + 3 Erosions, ...): slot k starts as type k (so
// old sessions are unchanged) and every slot owns one engine of each type.
// Total latency is constant whatever the order, bypass state or slot types:
// every slot is padded to the slowest module type, so the host can compensate it.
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

  // order[i] = slot in position i. Invalid orders are ignored.
  void setOrder(const std::array<int, kSlots>& order);
  const std::array<int, kSlots>& order() const { return order_; }
  static std::array<int, kSlots> defaultOrder() {
    // Erosion, Magma, Morphic, Plangent, Sediment (owner tried Morphic first in v1.0.8 and preferred this one).
    return { MODULE_DRIVE, MODULE_FILTER, MODULE_WARPS, MODULE_RINGS, MODULE_GLITCH };
  }
  static const char* moduleName(int id);

  // Module type of each slot (a ModuleId). Changing it fades the slot to dry,
  // swaps engines at silence (the new one starts from a reset) and fades back in.
  void setType(int slotIndex, int type);
  int type(int slotIndex) const { return type_[size_t(slotIndex)]; }  // the type playing now
  static std::array<int, kSlots> defaultTypes() { return { 0, 1, 2, 3, 4 }; }

  SlotSettings slot[kSlots];  // indexed by slot
  float inputGainDb = 0.0f, outputGainDb = 0.0f;

  // One engine of each type per slot. driveAt[k] etc. belong to slot k.
  DriveModule driveAt[kSlots];
  FilterModule filterAt[kSlots];
  WarpsModule warpsAt[kSlots];
  RingsModule ringsAt[kSlots];
  GlitchModule glitchAt[kSlots];   // "Sediment"
  // Each type's "home" slot (where it lives by default; same as before v1.1).
  DriveModule& drive = driveAt[MODULE_DRIVE];
  FilterModule& filter = filterAt[MODULE_FILTER];
  WarpsModule& warps = warpsAt[MODULE_WARPS];
  RingsModule& rings = ringsAt[MODULE_RINGS];
  GlitchModule& glitch = glitchAt[MODULE_GLITCH];
  Module* module(int slotIndex, int type);

  void process(float* l, float* r, int n, const ProcessContext& ctx);

  // Visual feedback: what goes into and comes out of each slot.
  ScopeTap tapIn[kSlots], tapOut[kSlots];

 private:
  struct SlotState {
    StereoDelay dry;     // dry copy, delayed by the slot's (padded) latency
    StereoDelay pad;     // pads the wet signal up to the slot latency
    float fade = 1.0f;   // 0 = bypassed, 1 = active
    float mixS = 1.0f;
    float typeFade = 1.0f;  // 0 while swapping engines
  };
  int slotLatency_ = 0;   // every slot's latency (the slowest type's)
  std::array<int, kSlots> type_ { 0, 1, 2, 3, 4 }, pendingType_ { 0, 1, 2, 3, 4 };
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
