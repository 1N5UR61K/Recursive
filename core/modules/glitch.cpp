#include "glitch.h"

namespace mmfx {

namespace {
// Pusher fill rhythms (durations in beats), our own set.
// Each fill is a list of groups and each group becomes one block of cuts.
struct Fill { int groups; int count[5]; float dur[5][8]; };
const Fill kFills[] = {
  { 2, {4, 1}, {{0.5f, 0.5f, 0.5f, 0.5f}, {2.0f}} },
  { 3, {2, 4, 2}, {{0.75f, 0.75f}, {0.25f, 0.25f, 0.25f, 0.25f}, {1.0f, 0.5f}} },
  { 2, {3, 6}, {{0.6667f, 0.6667f, 0.6666f}, {0.3333f, 0.3333f, 0.3334f, 0.3333f, 0.3333f, 0.3334f}} },
  { 4, {1, 2, 4, 8}, {{1.0f}, {0.5f, 0.5f}, {0.25f, 0.25f, 0.25f, 0.25f},
                      {0.125f, 0.125f, 0.125f, 0.125f, 0.125f, 0.125f, 0.125f, 0.125f}} },
  { 3, {3, 2, 3}, {{0.5f, 0.25f, 0.25f}, {1.0f, 0.5f}, {0.6667f, 0.6667f, 0.6666f}} },
  { 2, {2, 8}, {{1.5f, 0.5f}, {0.25f, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f}} },
  { 4, {2, 3, 2, 1}, {{0.75f, 0.25f}, {0.3333f, 0.3333f, 0.3334f}, {0.5f, 0.5f}, {1.0f}} },
  { 3, {4, 4, 1}, {{0.375f, 0.375f, 0.125f, 0.125f}, {0.25f, 0.25f, 0.25f, 0.25f}, {2.0f}} },
};
constexpr int kNumFills = int(sizeof(kFills) / sizeof(kFills[0]));

inline float expEnv(float i, float fade, float size) {
  if (fade < 1.0f) return 1.0f;
  return (1.0f - std::exp(-5.0f * i / fade)) * (1.0f - std::exp(5.0f * (i - size) / fade));
}
}  // namespace

GlitchModule::GlitchModule() {}

void GlitchModule::prepare(double sr, int) {
  sr_ = sr;
  recMax_ = int(sr * 12.0);          // longest cut we can ever replay
  recL_.assign(size_t(recMax_) + 4, 0.0f);
  recR_.assign(size_t(recMax_) + 4, 0.0f);
  combMax_ = int(sr * 0.03) + 4;
  combL_.assign(size_t(combMax_), 0.0f);
  combR_.assign(size_t(combMax_), 0.0f);
  reset();
}

void GlitchModule::reset() {
  lastUnit_ = -1;
  phraseActive_ = false;
  totalUnits_ = unitsDone_ = unitsInBlock_ = unitsInsideBlock_ = 0;
  numCuts_ = curCut_ = 0;
  recLen_ = readIdx_ = 0;
  freePpq_ = 0.0;
  wetFade_ = 0.0f;
  std::fill(combL_.begin(), combL_.end(), 0.0f);
  std::fill(combR_.begin(), combR_.end(), 0.0f);
  display.active = false;
}

// ---- Cut choosing -----------------------------------------------------------

void GlitchModule::addCut(double sizeSamples, float gate, float amp, float pan, float cents) {
  if (numCuts_ >= kMaxCuts) return;
  Cut& c = cuts_[numCuts_++];
  c.size = std::max(16, int(sizeSamples + 0.5));
  c.length = std::max(8, int(float(c.size) * gate));
  c.amp = amp; c.pan = pan; c.cents = cents;
}

void GlitchModule::chooseStutter() {
  const int unitsLeft = totalUnits_ - unitsDone_;
  const float minAmp = 1.0f - params.ampVar;
  if (float(unitsLeft) / float(subdiv_) < params.stutterArea && rnd() < params.stutterChance) {
    // End-of-phrase stutter: the rest of the phrase becomes fast repeats.
    static const int mult[] = { 1, 2, 3, 4, 6, 8 };
    static const float prob[] = { 0.4f, 0.3f, 0.1f, 0.1f, 0.05f, 0.05f };
    float v = rnd(), acc = 0.0f; int m = 1;
    for (int i = 0; i < 6; ++i) { acc += prob[i]; if (v <= acc) { m = mult[i]; break; } }
    const int repeats = std::min(kMaxCuts, unitsLeft * m);
    unitsInBlock_ = unitsLeft;
    const float p0 = rnd(-params.panLeft, params.panRight), p1 = rnd(-params.panLeft, params.panRight);
    const float a0 = rnd(minAmp, 1.0f), a1 = rnd(minAmp, 1.0f);
    const float c1 = rnd(params.pitchMin * 100.0f, params.pitchMax * 100.0f);
    for (int i = 0; i < repeats; ++i) {
      float ph = float(i) / float(repeats);
      addCut(spu_ / m, params.gate, a0 + (a1 - a0) * ph, p0 + (p1 - p0) * ph, c1 * ph);
    }
  } else {
    // Odd-length cuts (1, 3, 5... units) played 1..maxRepeats times.
    int units = 2 * int(rnd(0.0f, float(subdiv_) / 4.0f) + 0.5f) + 1;
    int repeats = rndInt(1, std::max(1, params.maxRepeats));
    while (units > unitsLeft) units -= 2;
    if (units < 1) units = 1;
    while (repeats * units > unitsLeft) {
      if (repeats > 1) --repeats;
      else { units = unitsLeft; repeats = 1; }
    }
    unitsInBlock_ = repeats * units;
    for (int i = 0; i < repeats; ++i)
      addCut(units * spu_, params.gate, rnd(minAmp, 1.0f), 0.0f, 0.0f);
  }
}

void GlitchModule::chooseWarp() {
  const int unitsLeft = totalUnits_ - unitsDone_;
  const float minAmp = 1.0f - params.ampVar;
  // Block of 1, 2 or 4 units.
  float v = rnd();
  int block = v < 0.5f ? 1 : (v < 0.9f ? 2 : 4);
  block = std::max(1, std::min(block, unitsLeft));
  unitsInBlock_ = block;
  if (rnd() < params.straight) {
    addCut(block * spu_, params.gate, rnd(minAmp, 1.0f), 0.0f, 0.0f);
    return;
  }
  static const int rep[] = { 4, 8, 16, 32 };
  const int repeats = (float(block) / float(subdiv_) < 0.25f) ? rep[rndInt(0, 2)] : rep[rndInt(1, 3)];
  const float p0 = rnd(-params.panLeft, params.panRight), p1 = rnd(-params.panLeft, params.panRight);
  const float a0 = rnd(minAmp, 1.0f), a1 = rnd(minAmp, 1.0f);
  const float c1 = rnd(params.pitchMin * 100.0f, params.pitchMax * 100.0f);
  const double total = block * spu_;
  if (rnd() < 0.5f) {  // regular roll
    for (int i = 0; i < repeats; ++i) {
      float ph = float(i) / float(repeats);
      addCut(total / repeats, params.gate, a0 + (a1 - a0) * ph, p0 + (p1 - p0) * ph, c1 * ph);
    }
  } else {             // accelerating roll (optionally reversed = slowing down)
    const double k = std::max(0.5, std::min(0.99, double(params.rollSpeed)));
    const double first = total * (1.0 - k) / (1.0 - std::pow(k, repeats));
    const bool ritard = rnd() < 0.5f;
    for (int i = 0; i < repeats; ++i) {
      int j = ritard ? repeats - 1 - i : i;
      float ph = float(i) / float(repeats);
      addCut(first * std::pow(k, j), params.gate, a0 + (a1 - a0) * ph, p0 + (p1 - p0) * ph, c1 * ph);
    }
  }
}

void GlitchModule::choosePusher() {
  const float minAmp = 1.0f - params.ampVar;
  const double unitsPerBeat = double(subdiv_) / barQ_;
  const double spb = spu_ * unitsPerBeat;  // samples per beat
  const int unitsLeftInBar = subdiv_ - (unitsDone_ % subdiv_);
  auto rndPitch = [&] { return (params.pitchMin == 0.0f && params.pitchMax == 0.0f) ? 0.0f : rnd(params.pitchMin, params.pitchMax) * 100.0f; };

  // The last bar of a phrase is a fill.
  if (totalUnits_ - unitsDone_ == subdiv_ && !fill_) {
    fill_ = true; fillNumber_ = rndInt(0, kNumFills - 1); fillPos_ = 0;
  }
  if (fill_) {
    const Fill& f = kFills[fillNumber_];
    if (fillPos_ < f.groups) {
      double beats = 0.0;
      for (int i = 0; i < f.count[fillPos_]; ++i) {
        beats += f.dur[fillPos_][i];
        addCut(spb * f.dur[fillPos_][i], params.gate, rnd(minAmp, 1.0f),
               rnd(-params.panLeft, params.panRight), rndPitch());
      }
      unitsInBlock_ = std::max(1, std::min(unitsLeftInBar, int(beats * unitsPerBeat + 0.5)));
      ++fillPos_;
      return;
    }
    fill_ = false;
  }

  // Groups of 1 or 3 eighth notes, sometimes split into sixteenths.
  const double done = double(unitsDone_) / double(subdiv_);
  const int eighth = int(done * 8.0) % 8;
  static const float weights[] = { 0.0f, 0.3f, 0.0f, 0.5f, 0.7f, 0.8f, 0.9f, 0.6f };
  int groups = (rnd() < 0.5f) ? 1 : 3;
  if ((int(done * 16.0) % 4) == 2) groups = 1;
  unitsInBlock_ = std::max(1, std::min(unitsLeftInBar, int(groups * unitsPerBeat * 0.5 + 0.5)));
  if (rnd() < weights[eighth] * params.activity) {
    for (int i = 0; i < groups * 2; ++i)
      addCut(0.25 * spb, params.gate, rnd(minAmp, 1.0f), rnd(-params.panLeft, params.panRight), rndPitch());
  } else {
    for (int i = 0; i < groups; ++i)
      addCut(0.5 * spb, params.gate, rnd(minAmp, 1.0f), 0.0f, rndPitch());
  }
}

// Optional per-cut colour: bit crushing and comb resonance.
void GlitchModule::colourCuts() {
  for (int i = 0; i < numCuts_; ++i) {
    Cut& c = cuts_[i];
    c.bits = 0.0f; c.hold = 1; c.combMs = 0.0f; c.combFb = 0.0f;
    if (params.crush > 0.0f && rnd() < params.crush) {
      c.bits = rnd(16.0f - 13.0f * params.crush, 16.0f);
      c.hold = 1 + int(rnd() * params.crush * 12.0f);
    }
    if (params.comb > 0.0f && rnd() < params.comb) {
      c.combMs = rnd(1.0f, 20.0f);
      c.combFb = rnd(0.3f, 0.9f) * params.comb;
    }
  }
}

void GlitchModule::newPhrase() {
  const int bars = rndInt(1, std::max(1, std::min(8, params.maxPhraseBars)));
  totalUnits_ = bars * subdiv_;
  unitsDone_ = 0;
  unitsInBlock_ = unitsInsideBlock_ = 0;
  phraseActive_ = true;
  fill_ = false;
}

void GlitchModule::newBlock() {
  numCuts_ = 0;
  unitsInsideBlock_ = 0;
  switch (params.style) {
    case WARP: chooseWarp(); break;
    case PUSHER: choosePusher(); break;
    default: chooseStutter(); break;
  }
  if (numCuts_ == 0) addCut(spu_, 1.0f, 1.0f, 0.0f, 0.0f);
  if (unitsInBlock_ < 1) unitsInBlock_ = 1;
  colourCuts();
  startBlock();

  // Publish for the UI.
  double total = 0.0;
  const int shown = std::min(numCuts_, int(kMaxShownCuts));
  for (int i = 0; i < shown; ++i) total += cuts_[i].size;
  for (int i = 0; i < shown; ++i) {
    display.cutSize[i] = float(cuts_[i].size / std::max(1.0, total));
    display.cutAmp[i] = cuts_[i].amp;
  }
  display.numCuts = shown;
}

void GlitchModule::startBlock() {
  recLen_ = 0;
  readIdx_ = 0;
  beginCut(0);
}

void GlitchModule::beginCut(int index) {
  curCut_ = index;
  display.currentCut = std::min(index, int(kMaxShownCuts) - 1);
  if (index >= numCuts_) return;
  const Cut& c = cuts_[index];
  const float a = c.amp, p = c.pan;
  const float q = 0.78539816f;  // pi/4
  gLL_ = a * (p < 0 ? 1.0f : std::cos(p * 2 * q));
  gLR_ = a * (p < 0 ? 0.0f : std::sin(p * 2 * q));
  gRL_ = a * (p > 0 ? 0.0f : -std::sin(p * 2 * q));
  gRR_ = a * (p > 0 ? 1.0f : std::cos(p * 2 * q));
  // The first cut plays the live input, so it can't be pitched.
  ratio_ = (index > 0 && std::fabs(c.cents) > 0.5f) ? std::pow(2.0, c.cents / 1200.0) : 1.0;
  combDelay_ = c.combMs > 0.0f ? std::min(combMax_ - 2, std::max(1, int(c.combMs * 0.001 * sr_))) : 0;
  combFb_ = c.combFb;
  holdCount_ = 0;
}

void GlitchModule::onUnit(long bar, int sd) {
  (void)bar;
  if (!phraseActive_ || unitsDone_ >= totalUnits_) {
    if (sd == 0) newPhrase();
    else { phraseActive_ = false; return; }  // wait for the next bar line
  }
  if (unitsInsideBlock_ >= unitsInBlock_) newBlock();
  ++unitsInsideBlock_;
  ++unitsDone_;
  display.unitsDone = unitsDone_;
  display.totalUnits = totalUnits_;
}

// ---- Audio ------------------------------------------------------------------

void GlitchModule::process(float* l, float* r, int n, const ProcessContext& ctx) {
  static const int kSubdivs[] = { 6, 8, 12, 16, 24, 32 };
  int sd = params.subdivision;
  bool ok = false;
  for (int v : kSubdivs) if (v == sd) ok = true;
  if (!ok) sd = 16;
  if (sd != subdiv_) { subdiv_ = sd; phraseActive_ = false; lastUnit_ = -1; }
  display.subdivision = subdiv_;

  const double bpm = std::max(20.0, std::min(400.0, ctx.bpm));
  barQ_ = std::max(1.0, ctx.barQuarters);
  spu_ = sr_ * 60.0 / bpm * barQ_ / double(subdiv_);
  fadeSamples_ = std::max(1.0f, params.fadeMs * 0.001f * float(sr_));

  // Follow the host when it plays, otherwise run our own clock.
  double ppq;
  if (ctx.playing) { ppq = ctx.ppq; freePpq_ = ppq; }
  else ppq = freePpq_;
  if (ctx.playing != wasPlaying_) { phraseActive_ = false; lastUnit_ = -1; wasPlaying_ = ctx.playing; }
  const double ppqPerSample = bpm / 60.0 / sr_;
  const double unitsPerQuarter = double(subdiv_) / barQ_;
  const float fadeStep = 1.0f / float(0.005 * sr_);

  for (int i = 0; i < n; ++i) {
    const double pos = (ppq + i * ppqPerSample) * unitsPerQuarter;
    const long unit = long(std::floor(pos + 1e-9));
    if (unit != lastUnit_) {
      if (lastUnit_ >= 0 && unit != lastUnit_ + 1) phraseActive_ = false;  // jump / loop
      lastUnit_ = unit;
      long bar = unit >= 0 ? unit / subdiv_ : (unit - subdiv_ + 1) / subdiv_;
      int sdIdx = int(unit - bar * subdiv_);
      onUnit(bar, sdIdx);
    }

    const float inL = l[i], inR = r[i];
    float outL = inL, outR = inR;
    const bool slicing = phraseActive_ && curCut_ < numCuts_;
    wetFade_ = slicing ? std::min(1.0f, wetFade_ + fadeStep) : std::max(0.0f, wetFade_ - fadeStep);

    if (curCut_ < numCuts_) {
      if (recLen_ < recMax_) { recL_[size_t(recLen_)] = inL; recR_[size_t(recLen_)] = inR; ++recLen_; }
      const Cut& c = cuts_[curCut_];
      float sl = 0.0f, sr = 0.0f;
      if (readIdx_ < c.length) {
        double rp = readIdx_ * ratio_;
        int ip = int(rp);
        float fr = float(rp - ip);
        if (ip + 1 < recLen_) {
          sl = recL_[size_t(ip)] + fr * (recL_[size_t(ip + 1)] - recL_[size_t(ip)]);
          sr = recR_[size_t(ip)] + fr * (recR_[size_t(ip + 1)] - recR_[size_t(ip)]);
        } else if (ip < recLen_) {
          sl = recL_[size_t(ip)]; sr = recR_[size_t(ip)];
        }
        const float env = expEnv(float(readIdx_), fadeSamples_, float(c.length));
        float a = env * (gLL_ * sl + gRL_ * sr);
        float b = env * (gLR_ * sl + gRR_ * sr);
        // Bit crush / sample hold.
        if (c.bits > 0.0f) {
          if (holdCount_++ % c.hold == 0) { holdL_ = a; holdR_ = b; }
          float qn = std::pow(2.0f, c.bits - 1.0f);
          a = std::round(holdL_ * qn) / qn; b = std::round(holdR_ * qn) / qn;
        }
        sl = a; sr = b;
      }
      // Comb colour (keeps ringing across the gate).
      if (combDelay_ > 0) {
        int rd = combPos_ - combDelay_; if (rd < 0) rd += combMax_;
        float yl = sl + combFb_ * combL_[size_t(rd)];
        float yr = sr + combFb_ * combR_[size_t(rd)];
        combL_[size_t(combPos_)] = yl; combR_[size_t(combPos_)] = yr;
        sl = yl * (1.0f - 0.5f * combFb_); sr = yr * (1.0f - 0.5f * combFb_);
      } else {
        combL_[size_t(combPos_)] = 0.0f; combR_[size_t(combPos_)] = 0.0f;
      }
      combPos_ = (combPos_ + 1) % combMax_;

      if (++readIdx_ >= c.size) { readIdx_ = 0; beginCut(curCut_ + 1); }
      outL = inL + wetFade_ * (sl - inL);
      outR = inR + wetFade_ * (sr - inR);
    } else {
      outL = inL; outR = inR;
    }
    l[i] = outL; r[i] = outR;
  }
  if (!ctx.playing) freePpq_ = ppq + n * ppqPerSample;
  display.active = phraseActive_;
}

}  // namespace mmfx
