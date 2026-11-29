#include "chain.h"

namespace mmfx {

namespace {
inline float safetyClip(float x) {
  // Transparent below -1 dBFS, soft above, never exceeds ~1.0.
  const float t = 0.89f;
  float a = std::fabs(x);
  if (a <= t) return x;
  float over = (a - t) / (1.0f - t);
  float y = t + (1.0f - t) * (over / (1.0f + over));
  return x < 0 ? -y : y;
}
}  // namespace

Chain::Chain() : order_(defaultOrder()), pendingOrder_(defaultOrder()) {}

const char* Chain::moduleName(int id) {
  switch (id) {
    case MODULE_DRIVE: return "Magma";
    case MODULE_FILTER: return "Erosion";
    case MODULE_WARPS: return "Metamorph";
    case MODULE_RINGS: return "Crystal";
    case MODULE_GLITCH: return "Sediment";
    default: return "?";
  }
}

Module* Chain::module(int id) {
  switch (id) {
    case MODULE_DRIVE: return &drive;
    case MODULE_FILTER: return &filter;
    case MODULE_WARPS: return &warps;
    case MODULE_RINGS: return &rings;
    case MODULE_GLITCH: return &glitch;
    default: return nullptr;
  }
}

void Chain::prepare(double sr, int maxBlock) {
  sr_ = sr;
  dl_.assign(maxBlock, 0.0f);
  dr_.assign(maxBlock, 0.0f);
  latency_ = 0;
  for (int id = 0; id < kSlots; ++id) {
    Module* m = module(id);
    m->prepare(sr, maxBlock);
    state_[id].dry.prepare(m->latency() + 8);
    state_[id].dry.setDelay(m->latency());
    state_[id].fade = slot[id].enabled ? 1.0f : 0.0f;
    state_[id].mixS = slot[id].mix;
    latency_ += m->latency();
  }
  inS_ = dbToGain(inputGainDb);
  outS_ = dbToGain(outputGainDb);
}

void Chain::reset() {
  for (int id = 0; id < kSlots; ++id) { module(id)->reset(); state_[id].dry.reset(); }
}

void Chain::setOrder(const std::array<int, kSlots>& order) {
  bool seen[kSlots] = {};
  for (int v : order) {
    if (v < 0 || v >= kSlots || seen[v]) return;  // must be a permutation
    seen[v] = true;
  }
  if (order == order_ && !orderPending_) return;
  pendingOrder_ = order;
  orderPending_ = order != order_;
}

void Chain::process(float* l, float* r, int n, const ProcessContext& ctx) {
  const float step = float(1.0 / (0.010 * sr_));   // 10 ms fades
  const float gs = float(1.0 - std::exp(-1.0 / (0.02 * sr_)));
  const float inT = dbToGain(inputGainDb), outT = dbToGain(outputGainDb);
  const float orderStep = float(1.0 / (0.005 * sr_));

  for (int i = 0; i < n; ++i) { inS_ += gs * (inT - inS_); l[i] *= inS_; r[i] *= inS_; }

  int upstream = 0;  // latency (samples) of the slots before this one
  for (int pos = 0; pos < kSlots; ++pos) {
    const int id = order_[pos];
    SlotState& S = state_[id];
    const bool on = slot[id].enabled;
    const bool needWet = on || S.fade > 0.0f;

    tapIn[id].push(l, r, n);
    // Keep a latency-aligned copy of the dry signal.
    for (int i = 0; i < n; ++i) { dl_[i] = l[i]; dr_[i] = r[i]; S.dry.process(dl_[i], dr_[i]); }

    if (needWet) {
      // Audio reaching this slot is late by the latency of the slots before
      // it, so shift the musical position to match (keeps slicing on the beat).
      ProcessContext slotCtx = ctx;
      slotCtx.ppq = ctx.ppq - double(upstream) / sr_ * ctx.bpm / 60.0;
      module(id)->process(l, r, n, slotCtx);
      for (int i = 0; i < n; ++i) {
        S.fade = on ? std::min(1.0f, S.fade + step) : std::max(0.0f, S.fade - step);
        S.mixS += gs * (slot[id].mix - S.mixS);
        float w = S.mixS * S.fade;
        l[i] = dl_[i] + w * (l[i] - dl_[i]);
        r[i] = dr_[i] + w * (r[i] - dr_[i]);
      }
    } else {
      for (int i = 0; i < n; ++i) { l[i] = dl_[i]; r[i] = dr_[i]; }
    }
    tapOut[id].push(l, r, n);
    upstream += module(id)->latency();
  }

  for (int i = 0; i < n; ++i) {
    // Re-ordering: dip the output for 5 ms, swap the order at silence.
    if (orderPending_) {
      orderFade_ -= orderStep;
      if (orderFade_ <= 0.0f) { orderFade_ = 0.0f; order_ = pendingOrder_; orderPending_ = false; }
    } else if (orderFade_ < 1.0f) {
      orderFade_ = std::min(1.0f, orderFade_ + orderStep);
    }
    outS_ += gs * (outT - outS_);
    float g = outS_ * orderFade_;
    l[i] = safetyClip(l[i] * g);
    r[i] = safetyClip(r[i] * g);
  }
}

}  // namespace mmfx
