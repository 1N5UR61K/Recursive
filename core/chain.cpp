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
    case MODULE_DRIVE: return "Erosion";
    case MODULE_FILTER: return "Magma";
    case MODULE_WARPS: return "Morphic";
    case MODULE_RINGS: return "Plangent";
    case MODULE_GLITCH: return "Sediment";
    default: return "?";
  }
}

Module* Chain::module(int s, int t) {
  if (s < 0 || s >= kSlots) return nullptr;
  switch (t) {
    case MODULE_DRIVE: return &driveAt[s];
    case MODULE_FILTER: return &filterAt[s];
    case MODULE_WARPS: return &warpsAt[s];
    case MODULE_RINGS: return &ringsAt[s];
    case MODULE_GLITCH: return &glitchAt[s];
    default: return nullptr;
  }
}

void Chain::setType(int s, int t) {
  if (s < 0 || s >= kSlots || t < 0 || t >= MODULE_COUNT) return;
  pendingType_[size_t(s)] = t;
}

void Chain::prepare(double sr, int maxBlock) {
  sr_ = sr;
  dl_.assign(maxBlock, 0.0f);
  dr_.assign(maxBlock, 0.0f);
  slotLatency_ = 0;
  for (int s = 0; s < kSlots; ++s)
    for (int t = 0; t < MODULE_COUNT; ++t) {
      Module* m = module(s, t);
      m->prepare(sr, maxBlock);
      slotLatency_ = std::max(slotLatency_, m->latency());
    }
  for (int s = 0; s < kSlots; ++s) {
    type_[size_t(s)] = pendingType_[size_t(s)];
    SlotState& S = state_[s];
    S.dry.prepare(slotLatency_ + 8);
    S.dry.setDelay(slotLatency_);
    S.pad.prepare(slotLatency_ + 8);
    S.pad.setDelay(slotLatency_ - module(s, type_[size_t(s)])->latency());
    S.fade = slot[s].enabled ? 1.0f : 0.0f;
    S.mixS = slot[s].mix;
    S.typeFade = 1.0f;
  }
  latency_ = slotLatency_ * kSlots;
  inS_ = dbToGain(inputGainDb);
  outS_ = dbToGain(outputGainDb);
}

void Chain::reset() {
  for (int s = 0; s < kSlots; ++s) {
    for (int t = 0; t < MODULE_COUNT; ++t) module(s, t)->reset();
    state_[s].dry.reset();
    state_[s].pad.reset();
  }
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
    // Type change: while bypassed, swap at once; else fade the wet signal out first.
    const bool swapping = pendingType_[size_t(id)] != type_[size_t(id)];
    if (swapping && (S.fade <= 0.0f || S.typeFade <= 0.0f)) {
      type_[size_t(id)] = pendingType_[size_t(id)];
      Module* nm = module(id, type_[size_t(id)]);
      nm->reset();
      S.pad.reset();
      S.pad.setDelay(slotLatency_ - nm->latency());
    }
    const bool stillSwapping = pendingType_[size_t(id)] != type_[size_t(id)];
    Module* mod = module(id, type_[size_t(id)]);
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
      mod->process(l, r, n, slotCtx);
      for (int i = 0; i < n; ++i) S.pad.process(l[i], r[i]);
      for (int i = 0; i < n; ++i) {
        S.fade = on ? std::min(1.0f, S.fade + step) : std::max(0.0f, S.fade - step);
        S.typeFade = stillSwapping ? std::max(0.0f, S.typeFade - step) : std::min(1.0f, S.typeFade + step);
        S.mixS += gs * (slot[id].mix - S.mixS);
        float w = S.mixS * S.fade * S.typeFade;
        l[i] = dl_[i] + w * (l[i] - dl_[i]);
        r[i] = dr_[i] + w * (r[i] - dr_[i]);
      }
    } else {
      for (int i = 0; i < n; ++i) { l[i] = dl_[i]; r[i] = dr_[i]; }
    }
    tapOut[id].push(l, r, n);
    upstream += slotLatency_;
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
