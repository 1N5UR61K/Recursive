#include "sample_player.h"
#include <algorithm>
#include <cmath>
#include "../common/trigger.h"

namespace mmfx {

// ---- Quantize ----------------------------------------------------------------

const char* Quantize::name(int i) {
  static const char* n[kCount] = { "1/1", "1/2 dotted", "1/2", "1/2 triplet", "1/4 dotted", "1/4", "1/4 triplet",
                                   "1/8 dotted", "1/8", "1/8 triplet", "1/16 dotted", "1/16", "1/16 triplet",
                                   "1/32 dotted", "1/32", "1/32 triplet", "1/64 dotted", "1/64", "1/64 triplet",
                                   "1/128" };
  return n[std::max(0, std::min(kCount - 1, i))];
}

double Quantize::beats(int i) {
  i = std::max(0, std::min(kCount - 1, i));
  if (i == 0) return 4.0;
  if (i == kCount - 1) return 4.0 / 128.0;
  const int group = (i - 1) / 3;            // 0 = halves, 1 = quarters, ...
  const int kind = (i - 1) % 3;             // 0 dotted, 1 straight, 2 triplet
  const double base = 2.0 / double(1 << group);  // 1/2 = 2 beats
  return kind == 0 ? base * 1.5 : kind == 1 ? base : base * 2.0 / 3.0;
}

// ---- SliceMap editing ---------------------------------------------------------------

void SliceMap::initWhole(int frames) {
  length = std::max(0, frames);
  resetEdits();
  count = length > 0 ? 1 : 0;
  start[0] = 0;
  start[1] = length;
  src[0] = 0;
}

void SliceMap::copySlot(int from, int to, const SliceMap& m) {
  src[to] = m.src[from]; reverse[to] = m.reverse[from]; pitch[to] = m.pitch[from]; stretch[to] = m.stretch[from];
  retrig[to] = m.retrig[from]; mute[to] = m.mute[from]; norm[to] = m.norm[from]; order[to] = to;
}

int SliceMap::cutAt(int f) {
  if (count <= 0 || f < 0 || f > length) return -1;
  if (f == length) return count;
  const int k = slotAtFrame(f);
  if (start[k] == f) return k;
  if (count >= kMax || f - start[k] < 16 || start[k + 1] - f < 16) return -1;  // full, or a sliver
  const int L = start[k + 1] - start[k], d = f - start[k];
  for (int i = count; i > k; --i) start[i + 1] = start[i];
  const SliceMap old = *this;
  for (int i = count - 1; i > k; --i) copySlot(i, i + 1, old);
  copySlot(k, k + 1, old);
  start[k + 1] = f;
  if (reverse[k]) { src[k] = old.src[k] + L - d; src[k + 1] = old.src[k]; }  // backwards: the end comes first
  else src[k + 1] = old.src[k] + d;
  ++count;
  return k + 1;
}

void SliceMap::removeEdge(int k) {
  if (k < 1 || k >= count) return;
  const SliceMap old = *this;
  for (int i = k; i < count; ++i) start[i] = old.start[i + 1];
  for (int i = k; i < count - 1; ++i) copySlot(i + 1, i, old);
  // The slot before keeps playing its own audio, now for longer.
  if (old.reverse[k - 1]) src[k - 1] = std::max(0, old.src[k - 1] - old.len(k));
  --count;
}

bool SliceMap::swapRegions(int x0, int y0, int n) {
  for (int f : { x0, x0 + n, y0, y0 + n })
    if (cutAt(f) < 0) return false;
  // Give both regions the same inner edges, so the pieces pair up exactly.
  std::vector<int> offs;
  for (int k = 0; k < count; ++k) {
    if (start[k] > x0 && start[k] < x0 + n) offs.push_back(start[k] - x0);
    if (start[k] > y0 && start[k] < y0 + n) offs.push_back(start[k] - y0);
  }
  for (int o : offs)
    if (cutAt(x0 + o) < 0 || cutAt(y0 + o) < 0) return false;
  int i = slotAtFrame(x0), j = slotAtFrame(y0);
  const SliceMap old = *this;
  for (; i < count && start[i] < x0 + n; ++i, ++j) {
    if (old.len(i) != old.len(j)) return false;
    copySlot(i, j, old);
    copySlot(j, i, old);
  }
  return true;
}

void SliceMap::rotateIn(int b, int a) {
  // Slot a moves to slot b's place (b < a); the slots b..a-1 shift right behind it.
  const SliceMap old = *this;
  int pos = old.start[b];
  copySlot(a, b, old);
  start[b] = pos;
  pos += old.len(a);
  for (int t = b; t < a; ++t) {
    copySlot(t, t + 1, old);
    start[t + 1] = pos;
    pos += old.len(t);
  }
}

bool SliceMap::moveSlot(int a, int b) {
  if (a == b || a < 0 || b < 0 || a >= count || b >= count) return false;
  SliceMap m = *this;
  int L = m.len(a);
  const int a0 = m.start[a], b0 = m.start[b];
  bool ok;
  if (b > a) {
    const int room = m.length - b0;  // near the end: only the part that fits moves
    if (room < L) { if (m.cutAt(a0 + room) < 0) return false; L = room; }
    ok = m.swapRegions(a0, b0, L);
  } else if (b0 + L <= a0) {
    ok = m.swapRegions(a0, b0, L);
  } else {
    m.rotateIn(b, a);
    ok = true;
  }
  if (ok) *this = m;
  return ok;
}

void SliceMap::permuteRun(int first, const std::vector<int>& perm) {
  const int n = int(perm.size());
  if (first < 0 || first + n > count) return;
  const SliceMap old = *this;
  int pos = old.start[first];
  for (int i = 0; i < n; ++i) {
    const int from = first + perm[size_t(i)];
    copySlot(from, first + i, old);
    start[first + i] = pos;
    pos += old.len(from);
  }
}

// ---- Analysis -------------------------------------------------------------------

double SamplePlayer::autoBeats(int length, double rate) {
  if (length <= 0 || rate <= 0) return 4.0;
  const double dur = double(length) / rate;
  double best = 4.0, bestScore = 1e9;
  for (double b : { 1.0, 2.0, 4.0, 8.0, 16.0, 32.0, 64.0, 128.0 }) {
    const double tempo = b * 60.0 / dur;
    double score = std::fabs(std::log(tempo / 120.0));
    if (tempo < 70.0 || tempo >= 180.0) score += 10.0;
    if (score < bestScore) { bestScore = score; best = b; }
  }
  return best;
}

double SamplePlayer::naturalTempo(int length, double rate) {
  if (length <= 0 || rate <= 0) return 120.0;
  return autoBeats(length, rate) * 60.0 / (double(length) / rate);
}

std::vector<int> SamplePlayer::gridCuts(int from, int to, int length, double beats, double stepBeats, float scatter,
                                        uint32_t seed) {
  std::vector<int> cuts;
  if (to <= from || length <= 0) return cuts;
  uint32_t s = seed ? seed : 0x9e3779b9u;
  auto rnd = [&s] { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return float(s >> 8) / 16777216.0f; };
  const double perBeat = double(length) / std::max(0.01, beats);
  const int octaves = scatter > 0.0f ? std::max(1, int(std::ceil(scatter * 3.0f))) : 0;  // up to x1/8..x8
  double pos = from;
  while (pos < to - 16 && int(cuts.size()) < SliceMap::kMax) {
    cuts.push_back(int(std::llround(pos)));
    int k = 0;
    if (octaves > 0 && rnd() < scatter) k = int(std::floor(rnd() * float(2 * octaves + 1))) - octaves;
    const double stepFrames = std::max(16.0, stepBeats * std::pow(2.0, double(k)) * perBeat);
    pos += stepFrames;
  }
  return cuts;
}

void SamplePlayer::setCuts(SliceMap& m, int length, std::vector<int> cuts) {
  m.length = length;
  m.resetEdits();
  cuts.push_back(0);
  std::sort(cuts.begin(), cuts.end());
  std::vector<int> keep;
  for (int c : cuts) {
    if (c < 0 || c >= length - 16) continue;
    if (!keep.empty() && c - keep.back() < 16) continue;
    keep.push_back(c);
    if (int(keep.size()) >= SliceMap::kMax) break;
  }
  if (keep.empty()) keep.push_back(0);
  m.count = int(keep.size());
  for (int i = 0; i < m.count; ++i) m.start[i] = m.src[i] = keep[size_t(i)];
  m.start[m.count] = length;
}

void SamplePlayer::computeNorm(const float* l, const float* r, SliceMap& m) {
  for (int s = 0; s < m.count; ++s) {
    float peak = 0.0f;
    const int a = std::max(0, m.src[s]), b = std::min(m.length, m.src[s] + m.len(s));
    for (int i = a; i < b; ++i) peak = std::max(peak, std::max(std::fabs(l[i]), std::fabs(r[i])));
    m.norm[s] = peak > 1e-4f ? std::min(16.0f, 0.95f / peak) : 1.0f;  // at most +24 dB
  }
}

void SamplePlayer::findSilent(const float* l, const float* r, const SliceMap& m, float sensitivity, bool* silent) {
  float top = 0.0f;
  for (int i = 0; i < m.length; ++i) top = std::max(top, std::max(std::fabs(l[i]), std::fabs(r[i])));
  // Sensitivity 0 = only near-digital silence (-60 dB), 1 = anything below -12 dB of the loudest hit.
  const float thr = top * std::pow(10.0f, (-60.0f + 48.0f * std::max(0.0f, std::min(1.0f, sensitivity))) / 20.0f);
  for (int s = 0; s < m.count; ++s) {
    float peak = 0.0f;
    const int a = std::max(0, m.src[s]), b = std::min(m.length, m.src[s] + m.len(s));
    for (int i = a; i < b; ++i) peak = std::max(peak, std::max(std::fabs(l[i]), std::fabs(r[i])));
    silent[s] = peak < thr;
  }
}

void SamplePlayer::sliceGrid(int length, double beats, double stepBeats, SliceMap& m) {
  m.length = length;
  m.resetEdits();
  const double step = std::max(16.0, stepBeats / std::max(0.01, beats) * double(length));
  int count = std::max(1, std::min(SliceMap::kMax, int(std::ceil(double(length) / step - 1e-6))));
  for (int i = 0; i < count; ++i) m.start[i] = m.src[i] = int(std::llround(i * step));
  m.count = count;
  m.start[count] = length;
}

void SamplePlayer::sliceHitpoints(const float* l, const float* r, int length, double rate, float sensitivity,
                                  SliceMap& m) {
  setCuts(m, length, hitCuts(l, r, length, rate, sensitivity));
}

// v1.7: Sensitivity is about LEVEL (the owner's request: "how small a hit still makes a cut" must mean volume):
// 0 = only hits within 6 dB of the loudest point, 1 = hits down to -54 dB below it. What counts as a hit is the tuned
// OnsetTrigger (a rise over the last 60 ms, see mmfx_render diag); the setting only eases that rise a little (9 dB down to 3 dB).
// No state is kept between calls, so slicing again after Clear slices gives the same cuts.
std::vector<int> SamplePlayer::hitCuts(const float* l, const float* r, int length, double rate, float sensitivity) {
  std::vector<int> pts;
  pts.push_back(0);
  if (l == nullptr || length < 64) return pts;
  if (r == nullptr) r = l;
  float top = 0.0f;
  for (int i = 0; i < length; ++i) top = std::max(top, std::max(std::fabs(l[i]), std::fabs(r[i])));
  if (top < 1e-4f) return pts;
  const float sens = std::max(0.0f, std::min(1.0f, sensitivity));
  const float thrDb = 20.0f * std::log10(top) - 6.0f - 48.0f * sens;  // hits must reach this level (power dB = 20 log amplitude)
  OnsetTrigger det;
  det.prepare(rate);
  const int minGap = int(0.045 * rate);
  const int back = int(0.004 * rate);
  float vel = 0.0f;
  for (int off = 0; off < length; off += 64) {
    const int n = std::min(64, length - off);
    const int hit = det.process(l + off, r + off, n, thrDb, 0.33f + 0.67f * sens, 50.0f, vel);  // rise 9 dB .. 3 dB: only a small part of the setting
    if (hit < 0) continue;
    int p = std::max(0, off + hit - back);
    // Snap to the quietest sample in the 3 ms before, so the cut lands before the attack.
    int best = p;
    float bestV = 1e9f;
    for (int k = std::max(0, p - int(0.003 * rate)); k <= p; ++k) {
      const float v = std::fabs(l[k]) + std::fabs(r[k]);
      if (v < bestV) { bestV = v; best = k; }
    }
    if (best - pts.back() >= minGap && length - best >= minGap) pts.push_back(best);
    if (int(pts.size()) >= SliceMap::kMax) break;
  }
  return pts;
}

// ---- Playback -------------------------------------------------------------------

void SamplePlayer::prepare(double sampleRate) {
  sr_ = sampleRate > 0 ? sampleRate : 48000.0;
  fadeLen_ = std::max(16, int(0.003 * sr_));
  reset();
}

void SamplePlayer::reset() {
  for (auto& v : voices_) v.on = false;
  lastKey_ = kNoKey;
  lastPass_ = -(1LL << 62);
  freePpq_ = 0.0;
  startPpq_ = 0.0;
  wasPlaying_ = false;
  playingPosition.store(-1);
}

void SamplePlayer::setSample(const float* l, const float* r, int length, double rate, const void* id) {
  if (id != id_) reset();
  L_ = l; R_ = r ? r : l; len_ = l ? length : 0; rate_ = rate > 0 ? rate : 44100.0; id_ = id;
}

inline void SamplePlayer::readAt(double pos, float& l, float& r) const {
  if (pos < 0.0 || pos >= double(len_ - 1)) { l = r = 0.0f; return; }
  const int i = int(pos);
  const float f = float(pos - i);
  l = L_[i] + f * (L_[i + 1] - L_[i]);
  r = R_[i] + f * (R_[i + 1] - R_[i]);
}

void SamplePlayer::releaseAll() {
  for (auto& v : voices_)
    if (v.on && !v.releasing) { v.releasing = true; v.gainStep = std::max(v.gain, 1e-3f) / float(fadeLen_); }
}

void SamplePlayer::trigger(int slice, double rateScale, float pitchSemis, double elapsed) {
  Voice* v = nullptr;
  for (auto& c : voices_) if (!c.on) { v = &c; break; }
  if (!v) {  // steal the quietest
    v = &voices_[0];
    for (auto& c : voices_) if (c.gain < v->gain) v = &c;
  }
  Voice& nv = *v;
  nv = Voice();
  nv.on = true;
  if (mapValid_) {  // slot `slice` plays its own audio (src) for its own length
    nv.sliceStart = std::max(0, std::min(len_ - 1, map_.src[slice]));
    nv.sliceLen = std::max(1, std::min(map_.len(slice), len_ - nv.sliceStart));
    nv.rev = map_.reverse[slice];
    nv.level = params.normalize ? map_.norm[slice] : 1.0f;
  } else {
    nv.sliceStart = 0; nv.sliceLen = len_;
  }
  const float stretch = (mapValid_ && map_.stretch[slice] > 0.01f) ? map_.stretch[slice] : 1.0f;
  const double pitchRatio = std::pow(2.0, double(pitchSemis) / 12.0);
  const double src = rate_ / sr_;
  nv.algo = params.algo;
  switch (params.algo) {
    case ALGO_OFF: nv.timeRate = src * pitchRatio / stretch; break;
    case ALGO_TAPE: nv.timeRate = src * rateScale * pitchRatio / stretch; break;
    default:
      nv.timeRate = src * rateScale / stretch;
      nv.readRate = src * pitchRatio;
      nv.grainLen = std::max(64, int((params.algo == ALGO_GRANULAR ? 0.07 : 0.04) * sr_)) & ~1;
      nv.hop = nv.grainLen / 2;
      nv.g[0].on = true; nv.g[0].first = true; nv.g[0].pos = 0.0; nv.g[0].age = 0;
      break;
  }
  nv.gain = 0.0f;
  nv.gainStep = 1.0f / float(fadeLen_);
  // Already `elapsed` output samples into the event: skip ahead (no fade needed when it's tiny).
  nv.u = elapsed * nv.timeRate;
  for (auto& g : nv.g) if (g.on) g.pos = nv.u;
}

// Elastic (WSOLA): start the next grain where it lines up best with what the
// previous grain is playing now, so the overlap adds up without phasing.
double SamplePlayer::elasticStart(const Voice& v, double candidate, const Voice::Grain& prev) const {
  const int range = int(0.008 * rate_);
  const int len = std::max(8, int(v.hop * v.readRate));
  const int stride = 4;
  auto mono = [&](double u) {
    const double a = v.rev ? double(v.sliceStart + v.sliceLen - 1) - u : double(v.sliceStart) + u;
    const int i = int(a);
    return (i >= 0 && i < len_) ? L_[i] + R_[i] : 0.0f;
  };
  double best = candidate, bestScore = -1e30;
  for (int d = -range; d <= range; d += 3) {
    double s = candidate + d, score = 0.0;
    for (int k = 0; k < len; k += stride) score += double(mono(s + k)) * double(mono(prev.pos + k));
    score -= std::fabs(score) * 0.25 * std::abs(d) / double(range);  // prefer small shifts
    if (score > bestScore) { bestScore = score; best = s; }
  }
  return best;
}

float SamplePlayer::renderVoice(Voice& v, float& outR) {
  outR = 0.0f;
  if (!v.on) return 0.0f;
  if (v.releasing) {
    v.gain -= v.gainStep;
    if (v.gain <= 0.0f) { v.on = false; return 0.0f; }
  } else if (v.gain < 1.0f) {
    v.gain = std::min(1.0f, v.gain + v.gainStep);
  }
  if (!v.releasing && v.u >= double(v.sliceLen)) {  // reached the end of its slice
    v.releasing = true; v.gainStep = std::max(v.gain, 1e-3f) / float(fadeLen_);
  }
  auto absPos = [&](double u) { return v.rev ? double(v.sliceStart + v.sliceLen - 1) - u : double(v.sliceStart) + u; };
  float l = 0.0f, r = 0.0f;
  if (v.algo == ALGO_OFF || v.algo == ALGO_TAPE) {
    readAt(absPos(v.u), l, r);
  } else {
    const float twoPiOverLen = 6.2831853f / float(v.grainLen);
    for (auto& g : v.g) {
      if (!g.on) continue;
      float w = (g.first && g.age < v.hop) ? 1.0f : 0.5f - 0.5f * std::cos(twoPiOverLen * float(g.age));
      float gl, gr;
      readAt(absPos(g.pos), gl, gr);
      l += gl * w; r += gr * w;
      g.pos += v.readRate;
      if (++g.age >= v.grainLen) g.on = false;
    }
    if (++v.sinceGrain >= v.hop) {
      v.sinceGrain = 0;
      Voice::Grain* fresh = !v.g[0].on ? &v.g[0] : (!v.g[1].on ? &v.g[1] : nullptr);
      Voice::Grain* other = fresh == &v.g[0] ? &v.g[1] : &v.g[0];
      if (fresh) {
        double start = v.u + v.timeRate;  // the grain starts on the next output sample
        // (no search needed when nothing is stretched: the grains already line up)
        if (v.algo == ALGO_ELASTIC && other->on && std::fabs(v.timeRate - v.readRate) > 1e-6)
          start = elasticStart(v, start, *other);
        else if (v.algo == ALGO_GRANULAR && std::fabs(v.timeRate - v.readRate) > 1e-6)
          start += (rnd() - 0.5f) * 0.012 * rate_;  // a little grain jitter (only when stretching)
        fresh->on = true; fresh->first = false; fresh->age = 0; fresh->pos = start;
      }
    }
  }
  v.u += v.timeRate;
  outR = r * v.gain * v.level;
  return l * v.gain * v.level;
}

void SamplePlayer::process(float* outL, float* outR, int n, const Transport& t, const SliceMapBox& box) {
  if (box.version() != mapVersion_) { mapVersion_ = box.version(); map_ = box.latest(); }
  if (L_ == nullptr || len_ < 2) {
    std::fill(outL, outL + n, 0.0f); std::fill(outR, outR + n, 0.0f);
    playingPosition.store(-1);
    return;
  }
  mapValid_ = map_.sampleId == id_ && map_.count > 0 && map_.length == len_;
  // The whole sample spans beats_ beats: its own guessed length divided by the speed.
  const double ownBeats = params.sampleBeats > 0.0 ? params.sampleBeats : autoBeats(len_, rate_);
  beats_ = params.beats > 0.0 ? params.beats : ownBeats / std::max(1.0 / 64.0, params.speed);
  tempo_ = beats_ * 60.0 / (double(len_) / rate_);
  // Synced: the DAW tempo. Free: the Free BPM. Own: the sample's own tempo.
  const double natural = ownBeats * 60.0 / (double(len_) / rate_);
  const double bpm = t.synced ? std::max(20.0, t.bpm) : (t.bpm > 0.0 ? std::max(20.0, t.bpm) : natural);
  const double rateScale = bpm / tempo_;
  const bool running = t.playing;
  if (running && !wasPlaying_) {
    lastKey_ = kNoKey;
    if (!t.synced) freePpq_ = startPpq_;  // Play restarts from the top (or the last seek)
  }
  wasPlaying_ = running;
  {
    const float sk = seekReq_.exchange(-1.0f);
    if (sk >= 0.0f && !t.synced) {
      const double lsk = std::max(0.0, std::min(1.0, double(params.loopStart)));
      const double lek = std::max(lsk, std::min(1.0, double(params.loopEnd)));
      const double target = std::max(lsk, std::min(lek, double(sk)));
      startPpq_ = std::max(0.0, (target - lsk) * beats_);
      if (running) { freePpq_ = startPpq_; lastKey_ = kNoKey; }
      loopPhase.store(float(target));
    }
  }
  clockPpq_ = t.synced ? t.ppq : freePpq_;
  clockBpm_ = bpm;
  clockBpmUI.store(float(bpm));
  const double beatPerSample = bpm / 60.0 / sr_;
  const int count = mapValid_ ? map_.count : 1;
  // The looping part of the timeline.
  const double ls = std::max(0.0, std::min(1.0, params.loopStart));
  const double le = std::max(ls, std::min(1.0, params.loopEnd));
  const double regStart = ls * beats_;
  const double regLen = std::max(1.0 / 64.0, (le - ls) * beats_);

  int pos = -1;
  for (int i = 0; i < n; ++i) {
    if (running) {
      double ppq = t.synced ? t.ppq + i * beatPerSample : freePpq_;
      if (!t.synced) freePpq_ += beatPerSample;
      const double loopIdx = std::floor(ppq / regLen);
      const double inLoop = std::min(beats_ - 1e-9, regStart + (ppq - loopIdx * regLen));
      if ((long long)loopIdx != lastPass_) {  // a new pass: draw which slots play this time
        lastPass_ = (long long)loopIdx;
        for (int s = 0; s < count; ++s) { draw_[s] = rnd(); densityDraw[s].store(draw_[s], std::memory_order_relaxed); }
      }
      // Which slot are we in? (slots are sorted)
      int k = 0;
      if (mapValid_) {
        int lo = 0, hi = count - 1;
        while (lo < hi) {
          const int mid = (lo + hi + 1) / 2;
          if (map_.slotBeat(mid, beats_) <= inLoop) lo = mid; else hi = mid - 1;
        }
        k = lo;
      }
      const int slice = k;
      const double q = mapValid_ ? double(map_.retrig[slice]) : 0.0;
      const double slotStart = mapValid_ ? map_.slotBeat(k, beats_) : 0.0;
      const long long sub = q > 1e-6 ? (long long)std::floor((inLoop - slotStart) / q) : 0;
      const long long key = ((long long)loopIdx * 256 + k) * 65536 + sub;
      if (key != lastKey_) {
        const bool newSlot = lastKey_ == kNoKey || (key >> 16) != (lastKey_ >> 16);
        lastKey_ = key;
        if (newSlot) {
          slotMuted_ = (params.density < 0.999f && draw_[k] >= params.density) || (mapValid_ && map_.mute[slice]);
          slotPitch_ = 0.0f;
          if (params.evolve && rnd() < params.evolveChance) {
            const int range = std::max(1, params.evolveRange);
            const int semis = int(std::lround((rnd() * 2.0f - 1.0f) * float(range)));
            slotPitch_ = float(Scales::snap(semis, params.scale));
          }
        }
        releaseAll();
        // Start exactly where the slot (or repeat) began, even mid-way (sub-sample accurate).
        // (A loop that starts inside a slot starts its audio part-way in.)
        const double eventBeat = slotStart + double(sub) * q;
        const double elapsed = std::max(0.0, (inLoop - eventBeat) / beatPerSample);
        if (!slotMuted_) trigger(slice, rateScale, (mapValid_ ? map_.pitch[slice] : 0.0f) + slotPitch_, elapsed);
      }
      pos = k;
      if (i == n - 1) loopPhase.store(float(inLoop / beats_));
    } else if (lastKey_ != kNoKey) {
      releaseAll();
      lastKey_ = kNoKey;
    }
    float l = 0.0f, r = 0.0f;
    for (auto& v : voices_) {
      if (!v.on) continue;
      float vr;
      l += renderVoice(v, vr);
      r += vr;
    }
    outL[i] = l * params.level;
    outR[i] = r * params.level;
  }
  playingPosition.store(running ? pos : -1);
}

}  // namespace mmfx
