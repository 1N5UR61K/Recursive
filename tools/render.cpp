// Offline test: renders a test signal through the chain in several setups,
// writes WAV files and checks for silence / NaNs / clipping / CPU cost.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <random>
#include <string>
#include <vector>
#include "chain.h"
#include "sampler/sample_player.h"
#include "sampler/tempo.h"
#include "common/wavetable.h"
#include "mod/modulators.h"
#include <memory>
#if defined(__SSE__) || defined(_M_X64)
#include <xmmintrin.h>
#include <pmmintrin.h>
#endif

using namespace mmfx;

static void writeWav(const std::string& path, const std::vector<float>& l, const std::vector<float>& r, int sr) {
  FILE* f = fopen(path.c_str(), "wb");
  if (!f) return;
  int n = int(l.size());
  int data = n * 4;
  auto w32 = [&](int v) { fwrite(&v, 4, 1, f); };
  auto w16 = [&](short v) { fwrite(&v, 2, 1, f); };
  fwrite("RIFF", 1, 4, f); w32(36 + data); fwrite("WAVEfmt ", 1, 8, f);
  w32(16); w16(1); w16(2); w32(sr); w32(sr * 4); w16(4); w16(16);
  fwrite("data", 1, 4, f); w32(data);
  for (int i = 0; i < n; ++i) {
    w16(short(std::max(-1.0f, std::min(1.0f, l[i])) * 32767));
    w16(short(std::max(-1.0f, std::min(1.0f, r[i])) * 32767));
  }
  fclose(f);
}

// Drum-ish hits + a saw chord pad: something every module can chew on.
static void makeInput(std::vector<float>& l, std::vector<float>& r, int sr, double seconds) {
  int n = int(sr * seconds);
  l.assign(n, 0); r.assign(n, 0);
  std::mt19937 rng(1);
  std::uniform_real_distribution<float> u(-1, 1);
  double ph[3] = {0, 0, 0};
  const double fr[3] = {130.81, 155.56, 196.0};
  for (int i = 0; i < n; ++i) {
    double t = double(i) / sr;
    double beat = std::fmod(t, 0.5);
    float kick = float(std::sin(2 * M_PI * (50 + 120 * std::exp(-beat * 30)) * beat) * std::exp(-beat * 8));
    double off = std::fmod(t + 0.25, 0.5);
    float hat = u(rng) * float(std::exp(-off * 60)) * 0.3f;
    float pad = 0;
    for (int k = 0; k < 3; ++k) { ph[k] += fr[k] / sr; ph[k] -= std::floor(ph[k]); pad += float(ph[k] * 2 - 1); }
    pad *= 0.12f;
    l[i] = 0.5f * kick + hat + pad;
    r[i] = 0.5f * kick + hat * 0.7f + pad;
  }
}

struct Result { float peak, rms; bool nan; double cpu; };

static Result run(const char* name, int sr, int block, std::function<void(Chain&)> setup,
                  std::function<void(ProcessContext&, double)> midi = nullptr, double seconds = 8.0,
                  std::function<void(Chain&)> report = nullptr) {
  std::vector<float> l, r;
  makeInput(l, r, sr, seconds);
  Chain* chain = new Chain();
  for (auto& s : chain->slot) s.enabled = false;
  setup(*chain);
  chain->prepare(sr, block);
  ProcessContext ctx;
  auto t0 = std::chrono::steady_clock::now();
  int n = int(l.size());
  for (int o = 0; o < n; o += block) {
    int b = std::min(block, n - o);
    ProcessContext c = ctx;
    c.bpm = 120.0; c.playing = true; c.ppq = double(o) / sr * 2.0;  // host transport at 120 BPM
    if (midi) midi(c, double(o) / sr);
    chain->process(&l[o], &r[o], b, c);
    ctx.midiActive = c.midiActive; ctx.note = c.note;
  }
  double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  Result res{0, 0, false, 100.0 * el / seconds};
  double acc = 0;
  for (int i = 0; i < n; ++i) {
    if (!std::isfinite(l[i]) || !std::isfinite(r[i])) res.nan = true;
    res.peak = std::max(res.peak, std::max(std::fabs(l[i]), std::fabs(r[i])));
    acc += l[i] * l[i] + r[i] * r[i];
  }
  res.rms = float(20 * std::log10(std::sqrt(acc / (2.0 * n)) + 1e-9));
  writeWav(std::string("out_") + name + ".wav", l, r, sr);
  printf("%-28s latency %4d  peak %.3f  rms %6.1f dB  %s  cpu %.1f%%\n", name, chain->latency(),
         res.peak, res.rms, res.nan ? "NaN!" : "ok", res.cpu);
  if (report) report(*chain);
  delete chain;
  return res;
}

// Diagnostic: largest "jump" the hit detector sees (in dB) near kicks, hats and
// in between, with maximum sensitivity and no hold.
static void diagTrigger(int sr) {
  std::vector<float> l, r; makeInput(l, r, sr, 4.0);
  OnsetTrigger t;
  const double cfg[][3] = { {3, 20, 0}, {5, 60, 5}, {5, 100, 5}, {8, 100, 8}, {10, 150, 10}, {4, 150, 6} };
  for (auto& c : cfg) {
  t.prepare(sr, c[0], c[1], c[2]);
  printf("short %.0f ms, look-back %.0f ms, skip %.0f ms\n", c[0], c[1], c[2]);
  // Find the smallest rise (dB) that still fires, per region, by sweeping.
  for (float rise : { 3.0f, 4.0f, 5.0f, 6.0f, 8.0f, 10.0f, 12.0f }) {
    t.reset();
    int kicks = 0, hats = 0, other = 0;
    const float sens = (12.0f - rise) / 9.0f;
    for (int o = 0; o < int(l.size()); o += 32) {
      float v;
      int h = t.process(&l[o], &r[o], std::min(32, int(l.size()) - o), -60.0f, sens, 40.0f, v);
      if (h < 0) continue;
      double ph = std::fmod(double(o + h) / sr, 0.5);
      if (ph < 0.03) ++kicks; else if (ph > 0.25 && ph < 0.28) ++hats; else ++other;
    }
    printf("  rise %4.1f dB: kicks %2d/8  hats %2d/8  false %d\n", rise, kicks, hats, other);
  }
  }
}

// Sample player / slicer: a 2 s, 4-beat loop at 120 BPM played in sync at other tempos.
static void testSampler(int sr) {
  std::vector<float> l, r; makeInput(l, r, sr, 2.0);
  const int len = int(l.size());
  printf("\n-- Sample player --\n");
  printf("auto length: %.0f beats (expect 4)\n", SamplePlayer::autoBeats(len, sr));
  auto map = std::make_unique<SliceMap>();
  SamplePlayer::sliceHitpoints(l.data(), r.data(), len, sr, 0.5f, *map);
  map->sampleId = l.data();
  printf("hitpoint slices: %d (expect 8: 4 kicks + 4 hats)  starts:", map->count);
  for (int i = 0; i < map->count; ++i) printf(" %.3f", map->start[i] / double(sr));
  printf("\n");
  {
    auto m2 = std::make_unique<SliceMap>();
    SamplePlayer::sliceHitpoints(l.data(), r.data(), len, sr, 0.95f, *m2);
    printf("hitpoint slices at 95%% sensitivity: %d\n", m2->count);
  }
  {  // v1.7: hits are found by level. 4 loud clicks (0 dB) and 4 quiet ones (-26 dB), then the same on a loud bed.
    const int n = sr * 4;
    std::vector<float> a(size_t(n), 0.0f), bed(size_t(n), 0.0f);
    for (int k = 0; k < 8; ++k) {
      const int pos = int((0.25 + 0.5 * k) * sr);
      const float amp = (k % 2 == 0) ? 1.0f : 0.05f;
      for (int i = 0; i < 2000; ++i) a[size_t(pos + i)] += amp * std::exp(-i / 300.0f) * ((i & 1) ? 0.7f : -0.7f);
    }
    for (int i = 0; i < n; ++i) bed[size_t(i)] = a[size_t(i)] + 0.02f * std::sin(2.0f * float(M_PI) * 110.0f * float(i) / float(sr));
    auto count = [&](const std::vector<float>& x, float sens) { return int(SamplePlayer::hitCuts(x.data(), x.data(), n, sr, sens).size()) - 1; };
    const int low = count(a, 0.1f), mid = count(a, 0.3f), high = count(a, 0.7f), again = count(a, 0.1f);
    printf("hit detection by level: sens 10%% -> %d (expect 4 loud), 30%% -> %d (expect 4: quiet ones are 26 dB down), 70%% -> %d (expect 8), repeat %d  %s\n",
           low, mid, high, again, (low == 4 && mid == 4 && high == 8 && again == low) ? "ok" : "FAILED");
    int prevCount = 0; bool mono = true;
    for (float sv = 0.0f; sv <= 1.0f; sv += 0.1f) { const int c = count(bed, sv); mono = mono && c >= prevCount; prevCount = c; }
    printf("hit detection with a steady tone under it: more sensitivity never gives fewer cuts (ends at %d)  %s\n", prevCount, mono && prevCount >= 4 ? "ok" : "FAILED");
  }
  auto grid = std::make_unique<SliceMap>();
  SamplePlayer::sliceGrid(len, 4.0, Quantize::beats(11), *grid);
  printf("grid 1/16 slices: %d (expect 16)   1/8T = %.4f beats, 1/4D = %.3f, 1/128 = %.5f\n", grid->count,
         Quantize::beats(9), Quantize::beats(4), Quantize::beats(19));

  auto box = std::make_unique<SliceMapBox>();
  {  // v1.7: seeking the free-running playhead (and keeping it inside the loop)
    box->publish(*map);
    auto p = std::make_unique<SamplePlayer>();
    p->prepare(sr);
    p->setSample(l.data(), r.data(), len, sr, l.data());
    std::vector<float> ol(256), orr(256);
    SamplePlayer::Transport t; t.synced = false; t.playing = true; t.bpm = 120.0;
    for (int i = 0; i < 10; ++i) p->process(ol.data(), orr.data(), 256, t, *box);
    p->requestSeek(0.5f);
    p->process(ol.data(), orr.data(), 256, t, *box);
    const float a = p->loopPhase.load();
    p->params.loopStart = 0.25f; p->params.loopEnd = 0.75f;
    p->requestSeek(0.1f);
    p->process(ol.data(), orr.data(), 256, t, *box);
    const float b = p->loopPhase.load();
    p->params.loopStart = 0.0f; p->params.loopEnd = 1.0f;
    printf("seek the playhead: 0.5 -> %.3f, 0.1 inside loop 0.25..0.75 -> %.3f  %s\n", a, b,
           (a > 0.49f && a < 0.56f && b > 0.24f && b < 0.31f) ? "ok" : "FAILED");
  }
  auto play = [&](const char* name, int algo, double bpm, double seconds, bool compare,
                  std::function<void(SliceMap&)> edit, float density = 1.0f) {
    SliceMap m = *map;
    if (edit) edit(m);
    box->publish(m);
    auto p = std::make_unique<SamplePlayer>();
    p->prepare(sr);
    p->params.algo = algo;
    p->params.density = density;
    p->setSample(l.data(), r.data(), len, sr, l.data());
    const int n = int(seconds * sr), block = 256;
    std::vector<float> ol(n), orr(n);
    SamplePlayer::Transport t; t.synced = true; t.playing = true; t.bpm = bpm;
    auto t0 = std::chrono::steady_clock::now();
    for (int o = 0; o < n; o += block) {
      const int b = std::min(block, n - o);
      t.ppq = double(o) / sr * bpm / 60.0;
      p->process(&ol[o], &orr[o], b, t, *box);
    }
    const double cpu = 100.0 * std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / seconds;
    float peak = 0, step = 0; bool nan = false; double err = 0, ref = 0;
    for (int i = 0; i < n; ++i) {
      if (!std::isfinite(ol[i])) nan = true;
      peak = std::max(peak, std::fabs(ol[i]));
      if (i > 0) step = std::max(step, std::fabs(ol[i] - ol[i - 1]));
      if (compare) { const float x = l[i % len]; err += (ol[i] - x) * (ol[i] - x); ref += x * x; }
    }
    writeWav(std::string("out_smp_") + name + ".wav", ol, orr, sr);
    printf("%-26s peak %.3f  max step %.3f  %s  cpu %.2f%%", name, peak, step, nan ? "NaN!" : "ok", cpu);
    if (compare) {
      printf("  diff vs original %.1f dB", 10.0 * std::log10(err / std::max(ref, 1e-9) + 1e-12));
      {  // best lag in 0.55..0.60 s
        int bestD = 0; double bestE = 1e30;
        for (int d = -4000; d <= 4000; ++d) {
          double e = 0;
          for (int i = 26400; i < 28800; i += 4) { double x = ol[i] - l[(i - d + len) % len]; e += x * x; }
          if (e < bestE) { bestE = e; bestD = d; }
        }
        printf("  [lag %d, err %.4f]", bestD, bestE);
      }
      int shown = 0;
      for (int i = 0; i < n && shown < 3; ++i)
        if (std::fabs(ol[i] - l[i % len]) > 0.02f) { printf("\n    first diffs at %d (%.4fs): out %.3f in %.3f", i, double(i) / sr, ol[i], l[i % len]); ++shown; i += sr / 20; }
    }
    printf("\n");
  };
  float inStep = 0;
  for (int i = 1; i < len; ++i) inStep = std::max(inStep, std::fabs(l[i] - l[i - 1]));
  printf("(input max step %.3f)\n", inStep);
  play("off_120_identity", SamplePlayer::ALGO_OFF, 120.0, 4.0, true, nullptr);
  play("off_120_oneslice", SamplePlayer::ALGO_OFF, 120.0, 4.0, true, [&](SliceMap& m) { m.count = 1; m.start[1] = len; });
  play("elastic_120_identity", SamplePlayer::ALGO_ELASTIC, 120.0, 4.0, true, nullptr);
  for (int a = 0; a < 4; ++a) {
    const char* names[] = { "off", "tape", "granular", "elastic" };
    play((std::string(names[a]) + "_140").c_str(), a, 140.0, 6.0, false, nullptr);
    play((std::string(names[a]) + "_95").c_str(), a, 95.0, 6.0, false, nullptr);
  }
  auto edits = [](SliceMap& m) {
    m.moveSlot(1, 5);
    m.reverse[2] = true;
    m.pitch[3] = 7.0f;
    m.pitch[4] = -12.0f;
    m.retrig[0] = float(Quantize::beats(11));
    m.retrig[6] = float(Quantize::beats(15));
    m.stretch[7] = 2.0f;
  };
  for (int a = 0; a < 4; ++a) {
    const char* names[] = { "off", "tape", "granular", "elastic" };
    play((std::string(names[a]) + "_edited_130").c_str(), a, 130.0, 6.0, false, edits);
  }
  play("elastic_density50", SamplePlayer::ALGO_ELASTIC, 120.0, 6.0, false, nullptr, 0.5f);

  // Retrigger: 4 one-beat slices, slice 0 repeats every 1/16 (= 1/4 beat): beat 0 must hold
  // 4 copies of the slice's first 1/16, in every stretch mode, synced and free.
  for (int a = 0; a < 4; ++a)
    for (int synced = 0; synced < 2; ++synced) {
      SliceMap m;
      SamplePlayer::sliceGrid(len, 4.0, 1.0, m);
      m.sampleId = l.data();
      m.retrig[0] = float(Quantize::beats(11));
      box->publish(m);
      auto p = std::make_unique<SamplePlayer>();
      p->prepare(sr);
      p->params.algo = a;
      p->setSample(l.data(), r.data(), len, sr, l.data());
      const int n = len, block = 256;
      std::vector<float> ol(n), orr(n);
      SamplePlayer::Transport t; t.synced = synced != 0; t.playing = true; t.bpm = 120.0;
      for (int o = 0; o < n; o += block) {
        t.ppq = double(o) / sr * 2.0;
        p->process(&ol[o], &orr[o], std::min(block, n - o), t, *box);
      }
      const int q = len / 16;  // 1/16 of a 4-beat loop
      double worst = -200.0;
      for (int rep = 0; rep < 4; ++rep) {
        double e = 0, ref = 0;
        for (int i = int(0.006 * sr); i < q - int(0.004 * sr); ++i) {  // skip the anti-click fades
          const double x = l[size_t(i)], y = ol[size_t(rep * q + i)];
          e += (y - x) * (y - x); ref += x * x;
        }
        worst = std::max(worst, 10.0 * std::log10(e / std::max(ref, 1e-9) + 1e-12));
      }
      printf("retrigger 1/16 x4 %-9s %-6s worst repeat diff %.1f dB  %s\n", a == 0 ? "off" : a == 1 ? "tape" : a == 2 ? "granular" : "elastic",
             synced ? "synced" : "free", worst, worst < -20.0 ? "ok" : "FAILED");
    }

  // ---- v0.8: slots play their own audio (moves keep their size), loop region, density per pass.
  {
    auto renderMap = [&](const SliceMap& m, double ls, double le, float density, int n) {
      auto bx = std::make_unique<SliceMapBox>();
      bx->publish(m);
      auto p = std::make_unique<SamplePlayer>();
      p->prepare(sr);
      p->params.algo = SamplePlayer::ALGO_OFF;
      p->params.loopStart = ls; p->params.loopEnd = le; p->params.density = density;
      p->setSample(l.data(), r.data(), len, sr, l.data());
      std::vector<float> ol(static_cast<size_t>(n), 0.0f), orr(static_cast<size_t>(n), 0.0f);
      SamplePlayer::Transport t; t.synced = true; t.playing = true; t.bpm = 120.0;
      for (int o = 0; o < n; o += 256) { t.ppq = double(o) / sr * 2.0; p->process(&ol[size_t(o)], &orr[size_t(o)], std::min(256, n - o), t, *bx); }
      return ol;
    };
    // Compares out[i] with in[src(i)] away from the edges (anti-click fades).
    auto diffDb = [&](const std::vector<float>& out, std::function<int(int)> srcOf, const std::vector<int>& edges) {
      double e = 0, ref = 0;
      const int guard = int(0.006 * sr);
      for (int i = 0; i < int(out.size()); ++i) {
        bool nearEdge = false;
        for (int ed : edges) nearEdge = nearEdge || std::abs((i % len) - ed) < guard || std::abs((i % len) - ed - len) < guard;
        if (nearEdge) continue;
        const double x = l[size_t(srcOf(i))], y = out[size_t(i)];
        e += (y - x) * (y - x); ref += x * x;
      }
      return 10.0 * std::log10(e / std::max(ref, 1e-9) + 1e-12);
    };
    const int q = len / 4;
    SliceMap base;
    base.sampleId = l.data();
    SamplePlayer::setCuts(base, len, { 0, q, 2 * q });  // slots: 1/4, 1/4, 1/2
    {  // short slot 0 moved onto slot 2: [0,q) <-> [2q,3q), the rest untouched
      SliceMap m = base;
      const bool ok = m.moveSlot(0, 2);
      auto out = renderMap(m, 0.0, 1.0, 1.0f, len);
      const double d = diffDb(out, [&](int i) { return i < q ? i + 2 * q : (i >= 2 * q && i < 3 * q) ? i - 2 * q : i; },
                              { 0, q, 2 * q, 3 * q });
      printf("move short slice onto long one (keeps its size): %s, %d slots, diff %.1f dB  %s\n", ok ? "moved" : "FAILED",
             m.count, d, ok && d < -40.0 ? "ok" : "FAILED");
    }
    {  // long slot 2 moved onto slot 0: halves swap
      SliceMap m = base;
      const bool ok = m.moveSlot(2, 0);
      auto out = renderMap(m, 0.0, 1.0, 1.0f, len);
      const double d = diffDb(out, [&](int i) { return (i + 2 * q) % len; }, { 0, q, 2 * q, 3 * q });
      printf("move long slice onto short one (keeps its size): %s, diff %.1f dB  %s\n", ok ? "moved" : "FAILED", d,
             ok && d < -40.0 ? "ok" : "FAILED");
    }
    {  // overlapping move to the left: slot 1 to slot 0 = rotate
      SliceMap m;
      m.sampleId = l.data();
      SamplePlayer::setCuts(m, len, { 0, q, 3 * q });  // 1/4, 1/2, 1/4
      const bool ok = m.moveSlot(1, 0);               // the 1/2 slot first, then the old first quarter
      auto out = renderMap(m, 0.0, 1.0, 1.0f, len);
      const double d = diffDb(out, [&](int i) { return i < 2 * q ? i + q : i < 3 * q ? i - 2 * q : i; }, { 0, q, 2 * q, 3 * q });
      printf("move with overlap (rotate): %s, diff %.1f dB  %s\n", ok ? "moved" : "FAILED", d, ok && d < -40.0 ? "ok" : "FAILED");
    }
    {  // loop region 1/4..1/2 of the loop: one beat repeats
      SliceMap m;
      m.initWhole(len);
      m.sampleId = l.data();
      auto out = renderMap(m, 0.25, 0.5, 1.0f, len);
      const double d = diffDb(out, [&](int i) { return q + i % q; }, { 0, q, 2 * q, 3 * q });
      printf("loop region 1/4..1/2 repeats that beat: diff %.1f dB  %s\n", d, d < -40.0 ? "ok" : "FAILED");
      auto grain = renderMap(m, 0.5, 0.51, 1.0f, len);
      float pk = 0; bool bad = false;
      for (float v : grain) { pk = std::max(pk, std::fabs(v)); bad = bad || !std::isfinite(v); }
      printf("tiny loop region (grain): peak %.3f  %s\n", pk, bad ? "NaN!" : "ok");
    }
    {  // density: a pass's draws decide; more density never removes a slot
      SliceMap m;
      SamplePlayer::sliceGrid(len, 4.0, 0.25, m);
      m.sampleId = l.data();
      auto bx = std::make_unique<SliceMapBox>();
      bx->publish(m);
      auto p = std::make_unique<SamplePlayer>();
      p->prepare(sr);
      p->setSample(l.data(), r.data(), len, sr, l.data());
      std::vector<float> ol(512), orr(512);
      SamplePlayer::Transport t; t.synced = true; t.playing = true; t.bpm = 120.0;
      p->process(ol.data(), orr.data(), 512, t, *bx);
      int at25 = 0, at75 = 0; bool mono = true;
      for (int s = 0; s < m.count; ++s) {
        const float dr = p->densityDraw[s].load();
        at25 += dr < 0.25f; at75 += dr < 0.75f;
        mono = mono && (dr >= 0.25f || dr < 0.75f);
      }
      printf("density draws (16 slots): %d play at 25%%, %d at 75%%  %s\n", at25, at75, mono && at75 >= at25 ? "ok" : "FAILED");
    }
    {  // edge removal + cut keep the audio where it was
      SliceMap m = base;
      m.cutAt(q / 2);
      m.removeEdge(1);
      bool same = m.count == base.count;
      for (int k = 0; k < m.count && same; ++k) same = m.start[k] == base.start[k] && m.src[k] == base.src[k];
      printf("cut + remove edge round trip: %s\n", same ? "ok" : "FAILED");
    }
  }

  printf("\n-- Note modes (root C3 = 48, Hungarian Minor, 2 octaves): first 16 notes --\n");
  for (int mode = 0; mode < ScaleWalker::MODE_COUNT; ++mode) {
    ScaleWalker w; w.reset();
    printf("%-20s", ScaleWalker::modeName(mode));
    bool ok = true;
    for (int i = 0; i < 16; ++i) {
      const float n = w.next(mode, 17, 48.0f, 2, 0.5f);
      ok = ok && n >= 48.0f && n < 48.0f + 24.0f;
      printf(" %2.0f", n);
    }
    printf("  %s\n", ok ? "ok" : "OUT OF RANGE");
  }
  printf("scales: %d, e.g. %s / %s / %s\n", Scales::count(), Scales::name(17), Scales::name(19), Scales::name(26));
}

// ---- Tempo detection: synthetic drum loops (kick / snare / hats) at known tempos ----
static std::vector<float> drumLoop(int sr, double bpm, double seconds, const char* kick, const char* snare,
                                   const char* hats, double offsetBeats = 0.0, unsigned seed = 1) {
  const int n = int(seconds * sr);
  std::vector<float> out(size_t(n), 0.0f);
  std::mt19937 rng(seed);
  std::uniform_real_distribution<float> uni(-1.0f, 1.0f);
  const double stepSec = 60.0 / bpm / 4.0;  // 16ths
  const int steps = int(seconds / stepSec) + 2;
  for (int s = -1; s < steps; ++s) {
    const int st = ((s % 16) + 16) % 16;
    const int at = int((s * stepSec + offsetBeats * 60.0 / bpm) * sr);
    auto add = [&](int len, auto fn) {
      for (int i = 0; i < len; ++i) { const int p = at + i; if (p >= 0 && p < n) out[size_t(p)] += fn(i); }
    };
    if (kick[st] == 'x')
      add(int(0.25 * sr), [&](int i) { const double t = double(i) / sr; return float(0.9 * std::sin(2 * 3.14159 * (50 * t + 70 * 0.04 * (1 - std::exp(-t / 0.04)))) * std::exp(-t / 0.09)); });
    if (snare[st] == 'x')
      add(int(0.15 * sr), [&](int i) { const double t = double(i) / sr; return float((0.5 * uni(rng) + 0.3 * std::sin(2 * 3.14159 * 190 * t)) * std::exp(-t / 0.05)); });
    if (hats[st] == 'x') {
      float last = 0.0f;
      add(int(0.04 * sr), [&](int i) { const float v = uni(rng); const float h = v - last; last = v; return float(0.18 * h * std::exp(-double(i) / sr / 0.012)); });
    }
  }
  return out;
}

static void testTempo(int sr) {
  printf("-- Tempo from file names --\n");
  struct N { const char* name; double expect; };
  for (auto t : { N{ "Break 172 bpm.wav", 172 }, N{ "dnb_174_Am.wav", 174 }, N{ "120BPM house loop.wav", 120 },
                  N{ "kick 909.wav", 0 }, N{ "Recording 2026-12-09 14-03-22.wav", 0 }, N{ "Loop01 92.5.wav", 92.5 },
                  N{ "bpm140_garage.wav", 140 }, N{ "pad C3 4bars.wav", 0 } }) {
    bool sure = false;
    const double v = tempoFromName(t.name, &sure);
    printf("  %-36s -> %6.1f %s  %s\n", t.name, v, sure ? "(sure)" : "(maybe)", std::abs(v - t.expect) < 0.01 ? "ok" : "WRONG");
  }
  printf("-- Tempo heard in the audio (synthetic drum loops) --\n");
  struct L { const char* what; double bpm; double secs; const char* k; const char* s; const char* h; double off; };
  const L loops[] = {
    { "four to the floor 128", 128, 15.0, "x...x...x...x...", "....x.......x...", "..x...x...x...x.", 0.0 },
    { "dnb 172 (8th hats)", 172, 11.16, "x.........x.....", "....x.......x...", "x.x.x.x.x.x.x.x.", 0.0 },
    { "dnb 174 (16th hats)", 174, 11.03, "x.........x.....", "....x.......x...", "xxxxxxxxxxxxxxxx", 0.0 },
    { "hip hop 90 (8th hats)", 90, 10.67, "x......x..x.....", "....x.......x...", "x.x.x.x.x.x.x.x.", 0.0 },
    { "dubstep 140 half-time", 140, 13.71, "x.........x.....", "........x.......", "x.x.x.x.x.x.x.x.", 0.0 },
    { "house 124, odd length, off-beat start", 124, 13.37, "x...x...x...x...", "....x.......x...", "..x...x...x...x.", 0.37 },
    { "techno 135", 135, 14.22, "x...x...x...x...", "................", "..x...x...x...x.", 0.0 },
    { "breakbeat 100", 100, 9.6, "x.....x...x.....", "....x.......x..x", "x.x.x.x.x.x.x.x.", 0.0 },
  };
  int ok = 0, total = 0;
  for (const auto& lp : loops) {
    auto a = drumLoop(sr, lp.bpm, lp.secs, lp.k, lp.s, lp.h, lp.off);
    double conf = 0.0;
    const auto t0 = std::chrono::steady_clock::now();
    const double v = detectTempo(a.data(), a.data(), int(a.size()), sr, &conf);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    const bool good = std::abs(v - lp.bpm) < 0.6;
    ok += good; ++total;
    printf("  %-40s expect %5.1f  heard %6.2f  confidence %4.2f  (%.0f ms)  %s\n", lp.what, lp.bpm, v, conf, ms,
           good ? "ok" : (std::abs(v * 2 - lp.bpm) < 1 || std::abs(v / 2 - lp.bpm) < 1) ? "OCTAVE" : "WRONG");
  }
  printf("  %d of %d right\n", ok, total);
  // The whole guess: an 8-bar 172 loop, named and unnamed; a noise one-shot.
  auto dnb = drumLoop(sr, 172, 8 * 4 * 60.0 / 172, "x.........x.....", "....x.......x...", "x.x.x.x.x.x.x.x.");
  for (const char* nm : { "Amen 172bpm.wav", "loop.wav", "dnb 172.wav" }) {
    auto g = guessTempo(nm, dnb.data(), dnb.data(), int(dnb.size()), sr);
    printf("  guess %-18s -> %6.2f BPM, %5.2f beats (%s)\n", nm, g.bpm, g.beats, tempoSourceName(g.source));
  }
  std::vector<float> noise(size_t(sr) * 3);
  std::mt19937 rng(3);
  std::uniform_real_distribution<float> uni(-0.3f, 0.3f);
  for (auto& v : noise) v = uni(rng);
  auto gn = guessTempo("texture.wav", noise.data(), noise.data(), int(noise.size()), sr);
  double nc = 0.0;
  detectTempo(noise.data(), noise.data(), int(noise.size()), sr, &nc);
  printf("  guess noise 3 s          -> %6.2f BPM, %5.2f beats (%s, confidence %.2f)\n", gn.bpm, gn.beats,
         tempoSourceName(gn.source), nc);
  // A pad (no drums): slow chord swells.
  std::vector<float> pad(size_t(sr) * 6);
  for (size_t i = 0; i < pad.size(); ++i) {
    const double t = double(i) / sr;
    pad[i] = float(0.2 * (std::sin(2 * 3.14159 * 220 * t) + std::sin(2 * 3.14159 * 277 * t)) * (0.6 + 0.4 * std::sin(t * 0.9)));
  }
  double pc = 0.0;
  const double pv = detectTempo(pad.data(), pad.data(), int(pad.size()), sr, &pc);
  auto gp = guessTempo("pad.wav", pad.data(), pad.data(), int(pad.size()), sr);
  printf("  pad 6 s: heard %.2f (confidence %.2f) -> %6.2f BPM (%s)\n", pv, pc, gp.bpm, tempoSourceName(gp.source));
  // A long "live recording": 40 s of 128 BPM starting anywhere.
  auto rec = drumLoop(sr, 128, 40.3, "x...x...x...x...", "....x.......x...", "..x...x...x...x.", 1.37, 7);
  auto gr = guessTempo("Recording.wav", rec.data(), rec.data(), int(rec.size()), sr);
  printf("  40 s recording at 128    -> %6.2f BPM, %5.2f beats (%s)\n", gr.bpm, gr.beats, tempoSourceName(gr.source));
}

// Minimal WAV reader (16 / 24 / 32-bit PCM, 32-bit float) for "mmfx_render tempo <files>".
static bool readWav(const std::string& path, std::vector<float>& l, std::vector<float>& r, int& sr) {
  FILE* f = fopen(path.c_str(), "rb");
  if (!f) return false;
  std::vector<unsigned char> d;
  unsigned char buf[65536];
  size_t got;
  while ((got = fread(buf, 1, sizeof buf, f)) > 0) d.insert(d.end(), buf, buf + got);
  fclose(f);
  if (d.size() < 44 || memcmp(d.data(), "RIFF", 4) != 0) return false;
  auto u16 = [&](size_t p) { return unsigned(d[p] | (d[p + 1] << 8)); };
  auto u32 = [&](size_t p) { return unsigned(d[p] | (d[p + 1] << 8) | (d[p + 2] << 16) | (unsigned(d[p + 3]) << 24)); };
  int fmt = 1, ch = 2, bits = 16;
  for (size_t p = 12; p + 8 <= d.size();) {
    const unsigned sz = u32(p + 4);
    if (memcmp(&d[p], "fmt ", 4) == 0) { fmt = int(u16(p + 8)); ch = int(u16(p + 10)); sr = int(u32(p + 12)); bits = int(u16(p + 22)); if (fmt == 0xFFFE) fmt = int(u16(p + 32)); }
    if (memcmp(&d[p], "data", 4) == 0) {
      const int bps = bits / 8, frames = int(std::min<size_t>(sz, d.size() - p - 8) / size_t(bps * ch));
      l.resize(size_t(frames)); r.resize(size_t(frames));
      for (int i = 0; i < frames; ++i)
        for (int c = 0; c < std::min(ch, 2); ++c) {
          const size_t q = p + 8 + size_t(i * ch + c) * size_t(bps);
          float v = 0.0f;
          if (fmt == 3 && bits == 32) memcpy(&v, &d[q], 4);
          else if (bits == 16) v = float(short(u16(q))) / 32768.0f;
          else if (bits == 24) v = float(int((d[q] << 8) | (d[q + 1] << 16) | (unsigned(d[q + 2]) << 24)) >> 8) / 8388608.0f;
          else if (bits == 32) v = float(int(u32(q))) / 2147483648.0f;
          (c == 0 ? l : r)[size_t(i)] = v;
        }
      if (ch == 1) r = l;
      return frames > 0;
    }
    p += 8 + sz + (sz & 1);
  }
  return false;
}

int main(int argc, char** argv) {
  if (argc > 1 && std::string(argv[1]) == "diag") { diagTrigger(48000); return 0; }
  if (argc > 2 && std::string(argv[1]) == "tempo") {
    for (int i = 2; i < argc; ++i) {
      std::vector<float> l, r;
      int sr = 44100;
      if (!readWav(argv[i], l, r, sr)) { printf("%s: can't read\n", argv[i]); continue; }
      double conf = 0.0;
      const double heard = detectTempo(l.data(), r.data(), int(l.size()), sr, &conf);
      std::string name = argv[i];
      name = name.substr(name.find_last_of("/\\") + 1);
      auto g = guessTempo(name, l.data(), r.data(), int(l.size()), sr);
      printf("%-50s %6.2f s  heard %6.2f (conf %5.2f)  ->  %6.2f BPM, %6.2f beats (%s)\n", name.c_str(),
             double(l.size()) / sr, heard, conf, g.bpm, g.beats, tempoSourceName(g.source));
    }
    return 0;
  }
  if (argc > 1 && std::string(argv[1]) == "tempo") { testTempo(44100); return 0; }
  if (argc > 1 && std::string(argv[1]) == "sampler") { testSampler(48000); return 0; }
  int sr = argc > 1 ? atoi(argv[1]) : 48000;
  int block = argc > 2 ? atoi(argv[2]) : 256;
  printf("Sample rate %d, block %d\n", sr, block);
#if defined(__SSE__) || defined(_M_X64)
  // Hosts flush denormals; do the same here or CPU numbers are meaningless.
  _MM_SET_FLUSH_ZERO_MODE(_MM_FLUSH_ZERO_ON);
  _MM_SET_DENORMALS_ZERO_MODE(_MM_DENORMALS_ZERO_ON);
#endif
  {
    std::vector<float> l, r; makeInput(l, r, sr, 8.0);
    writeWav("out_00_input.wav", l, r, sr);
  }
  auto midiSeq = [](ProcessContext& c, double t) {
    const float notes[4] = {48, 51, 55, 58};
    int step = int(t / 0.5);
    double ph = std::fmod(t, 0.5);
    c.midiActive = true;
    c.note = notes[step % 4];
    c.gate = ph < 0.25;
    c.noteOn = ph < 0.006;  // first block of each step
  };

  run("01_drive_tube", sr, block, [](Chain& c) { c.slot[MODULE_DRIVE].enabled = true; c.drive.params.algo = 0; c.drive.params.driveDb = 18; });
  run("02_drive_tape", sr, block, [](Chain& c) { c.slot[MODULE_DRIVE].enabled = true; c.drive.params.algo = 1; c.drive.params.driveDb = 18; });
  run("03_drive_hardclip", sr, block, [](Chain& c) { c.slot[MODULE_DRIVE].enabled = true; c.drive.params.algo = 2; c.drive.params.driveDb = 18; });
  run("04_drive_fold", sr, block, [](Chain& c) { c.slot[MODULE_DRIVE].enabled = true; c.drive.params.algo = 3; c.drive.params.driveDb = 12; c.drive.params.character = 0.4f; });
  run("05_drive_bitcrush", sr, block, [](Chain& c) { c.slot[MODULE_DRIVE].enabled = true; c.drive.params.algo = 4; c.drive.params.driveDb = 6; c.drive.params.character = 0.7f; });
  run("06_drive_decimate", sr, block, [](Chain& c) { c.slot[MODULE_DRIVE].enabled = true; c.drive.params.algo = 5; c.drive.params.driveDb = 6; c.drive.params.character = 0.6f; });
  run("07_filter_ms20_lp", sr, block, [](Chain& c) { c.slot[MODULE_FILTER].enabled = true; c.filter.params.cutoffHz = 800; c.filter.params.resonance = 0.85f; c.filter.params.drive = 0.5f; c.filter.params.envAmount = 0.6f; });
  run("08_filter_ms20_hp", sr, block, [](Chain& c) { c.slot[MODULE_FILTER].enabled = true; c.filter.params.mode = 1; c.filter.params.cutoffHz = 600; c.filter.params.resonance = 0.8f; });
  run("09_filter_polivoks_lp", sr, block, [](Chain& c) { c.slot[MODULE_FILTER].enabled = true; c.filter.params.model = 1; c.filter.params.cutoffHz = 700; c.filter.params.resonance = 0.9f; c.filter.params.drive = 0.6f; c.filter.params.envAmount = 0.5f; });
  run("10_filter_polivoks_bp", sr, block, [](Chain& c) { c.slot[MODULE_FILTER].enabled = true; c.filter.params.model = 1; c.filter.params.mode = 1; c.filter.params.cutoffHz = 1200; c.filter.params.resonance = 0.8f; });
  run("11_warps_ringmod", sr, block, [](Chain& c) { c.slot[MODULE_WARPS].enabled = true; c.warps.params.algorithm = 0.35f; c.warps.params.followMidi = false; c.warps.params.pitch = 60; });
  run("12_warps_fold", sr, block, [](Chain& c) { c.slot[MODULE_WARPS].enabled = true; c.warps.params.algorithm = 0.15f; c.warps.params.timbre = 0.7f; });
  run("13_warps_vocoder_midi", sr, block, [](Chain& c) { c.slot[MODULE_WARPS].enabled = true; c.warps.params.algorithm = 1.0f; c.warps.params.carrier = 2; }, midiSeq);
  run("14_rings_modal", sr, block, [](Chain& c) { c.slot[MODULE_RINGS].enabled = true; });
  run("15_rings_sympathetic", sr, block, [](Chain& c) { c.slot[MODULE_RINGS].enabled = true; c.rings.params.model = 1; c.rings.params.polyphony = 2; });
  run("16_rings_string_midi", sr, block, [](Chain& c) { c.slot[MODULE_RINGS].enabled = true; c.rings.params.model = 2; c.rings.params.polyphony = 4; }, midiSeq);
  run("17_rings_internal_midi", sr, block, [](Chain& c) { c.slot[MODULE_RINGS].enabled = true; c.rings.params.model = 0; c.rings.params.exciter = 1; c.rings.params.polyphony = 4; }, midiSeq);
  run("18_sediment_stutter", sr, block, [](Chain& c) { c.slot[MODULE_GLITCH].enabled = true; });
  run("19_sediment_warp", sr, block, [](Chain& c) { c.slot[MODULE_GLITCH].enabled = true; c.glitch.params.style = 1; c.glitch.params.pitchMin = -7; c.glitch.params.panLeft = c.glitch.params.panRight = 0.6f; });
  run("20_sediment_pusher", sr, block, [](Chain& c) { c.slot[MODULE_GLITCH].enabled = true; c.glitch.params.style = 2; c.glitch.params.activity = 0.9f; c.glitch.params.pitchMax = 5; });
  run("21_sediment_crush_comb", sr, block, [](Chain& c) { c.slot[MODULE_GLITCH].enabled = true; c.glitch.params.style = 1; c.glitch.params.crush = 0.7f; c.glitch.params.comb = 0.6f; c.glitch.params.gate = 0.6f; });
  run("21b_filter_ladder_lp", sr, block, [](Chain& c) { c.slot[MODULE_FILTER].enabled = true; c.filter.params.model = 2; c.filter.params.cutoffHz = 600; c.filter.params.resonance = 0.8f; c.filter.params.envAmount = 0.7f; });
  run("21c_filter_diode_lp", sr, block, [](Chain& c) { c.slot[MODULE_FILTER].enabled = true; c.filter.params.model = 3; c.filter.params.cutoffHz = 500; c.filter.params.resonance = 0.85f; c.filter.params.drive = 0.5f; c.filter.params.envAmount = 0.8f; });
  run("21d_filter_comb", sr, block, [](Chain& c) { c.slot[MODULE_FILTER].enabled = true; c.filter.params.model = 4; c.filter.params.cutoffHz = 220; c.filter.params.resonance = 0.9f; });
  run("21e_filter_ms20_bp", sr, block, [](Chain& c) { c.slot[MODULE_FILTER].enabled = true; c.filter.params.mode = 1; c.filter.params.cutoffHz = 1000; c.filter.params.resonance = 0.7f; });
  run("22_full_chain", sr, block, [](Chain& c) {
    for (auto& s : c.slot) s.enabled = true;
    c.slot[MODULE_WARPS].mix = 0.5f; c.slot[MODULE_RINGS].mix = 0.5f;
    c.drive.params.driveDb = 9; c.filter.params.cutoffHz = 3000; c.filter.params.resonance = 0.5f;
  }, midiSeq);
  run("23_full_chain_reordered", sr, block, [](Chain& c) {
    for (auto& s : c.slot) s.enabled = true;
    c.setOrder({MODULE_GLITCH, MODULE_RINGS, MODULE_FILTER, MODULE_WARPS, MODULE_DRIVE});
    c.slot[MODULE_WARPS].mix = 0.3f; c.slot[MODULE_RINGS].mix = 0.6f;
  });

  // Hybrid FX/synth: audio hits play Plangent. The input has 16 kicks + 16 hats in 8 s.
  auto crystalHits = [](Chain& c) {
    printf("    -> %d audio hits detected (input has 16 kicks + 16 hats)\n", c.rings.detector.hits.load());
  };
  run("24_crystal_audio_fixed", sr, block, [](Chain& c) {
    c.slot[MODULE_RINGS].enabled = true; auto& p = c.rings.params;
    p.exciter = 1; p.trigger = 1; p.model = 2; p.followMidi = false; p.pitch = 45;
  }, nullptr, 8.0, crystalHits);
  run("25_crystal_audio_scale_rnd", sr, block, [](Chain& c) {
    c.slot[MODULE_RINGS].enabled = true; auto& p = c.rings.params;
    p.exciter = 1; p.trigger = 1; p.model = 0; p.polyphony = 4; p.noteMode = 2; p.scale = 3; p.octaves = 2;
    p.followMidi = false; p.pitch = 57;
  }, nullptr, 8.0, crystalHits);
  run("26_crystal_input_scale_up", sr, block, [](Chain& c) {
    c.slot[MODULE_RINGS].enabled = true; auto& p = c.rings.params;
    p.exciter = 0; p.trigger = 1; p.model = 1; p.noteMode = 1; p.scale = 1; p.followMidi = false;
    p.trigThresholdDb = -20.0f; p.trigSensitivity = 0.3f;  // only the kicks
  }, nullptr, 8.0, crystalHits);
  run("27_crystal_midi_plus_audio", sr, block, [](Chain& c) {
    c.slot[MODULE_RINGS].enabled = true; auto& p = c.rings.params;
    p.exciter = 1; p.trigger = 2; p.noteMode = 1; p.polyphony = 2;
  }, midiSeq, 8.0, crystalHits);

  run("28_crystal_audio_sensitive", sr, block, [](Chain& c) {
    c.slot[MODULE_RINGS].enabled = true; auto& p = c.rings.params;
    p.exciter = 1; p.trigger = 1; p.noteMode = 1; p.trigSensitivity = 0.95f; p.trigThresholdDb = -40.0f;
  }, nullptr, 8.0, crystalHits);

  auto morphHits = [](Chain& c) {
    printf("    -> %d audio hits detected\n", c.warps.detector.hits.load());
  };
  run("29_metamorph_synth_sub", sr, block, [](Chain& c) {
    c.slot[MODULE_WARPS].enabled = true; auto& p = c.warps.params;
    p.mode = WarpsModule::MODE_SYNTH; p.carrier = 0; p.followMidi = false; p.pitch = 33; p.timbre = 0.0f;
    p.attackMs = 2.0f; p.releaseMs = 250.0f;
  }, nullptr, 8.0, morphHits);
  run("30_metamorph_synth_scale", sr, block, [](Chain& c) {
    c.slot[MODULE_WARPS].enabled = true; auto& p = c.warps.params;
    p.mode = WarpsModule::MODE_SYNTH; p.carrier = 2; p.followMidi = false; p.pitch = 45; p.timbre = 0.4f;
    p.noteMode = 2; p.scale = 3; p.octaves = 2;
  }, nullptr, 8.0, morphHits);
  run("31_metamorph_both_midi", sr, block, [](Chain& c) {
    c.slot[MODULE_WARPS].enabled = true; auto& p = c.warps.params;
    p.mode = WarpsModule::MODE_BOTH; p.carrier = 1; p.algorithm = 0.35f; p.noteMode = 1;
  }, midiSeq, 8.0, morphHits);
  // v0.9: Square (pulse width) and Wavetable waves, as synth and as cross-mod carrier.
  static std::unique_ptr<Wavetable> testTable;
  {
    std::vector<float> snd(48000 * 2);
    for (size_t i = 0; i < snd.size(); ++i) {  // a sweep that gets brighter: 64 different waves
      const float t = float(i) / 48000.0f, ph = 6.2831853f * 110.0f * t;
      snd[i] = std::sin(ph) + (t / 2.0f) * 0.6f * std::sin(3.0f * ph) + (t / 2.0f) * 0.4f * std::sin(7.0f * ph);
    }
    testTable = Wavetable::fromSound(snd.data(), int(snd.size()), 64);
  }
  run("31b_morphic_square_synth", sr, block, [](Chain& c) {
    c.slot[MODULE_WARPS].enabled = true; auto& p = c.warps.params;
    p.mode = WarpsModule::MODE_SYNTH; p.carrier = WarpsModule::CARRIER_SQUARE; p.pulseWidth = 0.2f;
    p.followMidi = false; p.pitch = 45; p.timbre = 0.2f;
  }, nullptr, 8.0, morphHits);
  run("31c_morphic_square_xmod", sr, block, [](Chain& c) {
    c.slot[MODULE_WARPS].enabled = true; auto& p = c.warps.params;
    p.mode = WarpsModule::MODE_CROSSMOD; p.carrier = WarpsModule::CARRIER_SQUARE; p.pulseWidth = 0.5f; p.algorithm = 0.3f;
  }, nullptr, 8.0, nullptr);
  run("31d_morphic_wavetable_synth", sr, block, [](Chain& c) {
    c.slot[MODULE_WARPS].enabled = true; auto& p = c.warps.params;
    c.warps.wavetable.store(testTable.get());
    p.mode = WarpsModule::MODE_SYNTH; p.carrier = WarpsModule::CARRIER_WAVETABLE; p.wtPos = 0.7f;
    p.followMidi = false; p.pitch = 45; p.timbre = 0.0f;
  }, nullptr, 8.0, morphHits);
  run("31e_morphic_wavetable_xmod", sr, block, [](Chain& c) {
    c.slot[MODULE_WARPS].enabled = true; auto& p = c.warps.params;
    c.warps.wavetable.store(testTable.get());
    p.mode = WarpsModule::MODE_CROSSMOD; p.carrier = WarpsModule::CARRIER_WAVETABLE; p.wtPos = 0.3f; p.algorithm = 0.5f;
  }, nullptr, 8.0, nullptr);
  run("31f_morphic_wavetable_empty", sr, block, [](Chain& c) {  // no table loaded yet: must still play (a saw)
    c.slot[MODULE_WARPS].enabled = true; auto& p = c.warps.params;
    c.warps.wavetable.store(nullptr);
    p.mode = WarpsModule::MODE_SYNTH; p.carrier = WarpsModule::CARRIER_WAVETABLE; p.followMidi = false; p.pitch = 45;
  }, nullptr, 8.0, nullptr);
  // Modulators: every type / wave / model stays in range with no NaN; Free and Sync run at the right speed.
  {
    auto mod = std::make_unique<Modulator>();
    mod->prepare(48000.0);
    ModClock clock { 0.0, 120.0, true };
    int bad = 0, tested = 0;
    auto runFor = [&](double secs, std::function<void(float)> each) {
      const int n = 64;
      for (int i = 0; i < int(secs * 48000.0 / n); ++i) {
        mod->tick(n, clock, false);
        clock.ppq += n / 48000.0 * clock.bpm / 60.0;
        each(mod->value());
      }
    };
    for (int type = 1; type < Modulator::TYPE_COUNT; ++type)
      for (int v = 0; v < 8; ++v)
        for (float shape : { 0.0f, 0.5f, 1.0f }) {
          mod->params = {};
          mod->params.type = type; mod->params.wave = v; mod->params.model = v % 5; mod->params.shape = shape;
          mod->params.curve = shape * 2.0f - 1.0f; mod->params.skew = 1.0f - shape * 2.0f; mod->params.sync = (v & 1) != 0;
          mod->params.rateHz = 7.0f; mod->params.speed = shape; mod->params.slope = v % 4;
          ModData d; d.setPreset(v % ModData::kPresets);
          for (int s = 0; s < ModData::kMaxSteps; ++s) d.steps[s] = float((s * 7) % 11) / 10.0f;
          mod->setData(d);
          const float lo = Modulator::bipolar(type) ? -1.0001f : -0.0001f;
          runFor(3.0, [&](float y) { if (!std::isfinite(y) || y < lo || y > 1.0001f) ++bad; });
          ++tested;
        }
    // Speed: count rising zero crossings of a sine LFO.
    auto crossings = [&](bool sync, float hz, int note) {
      mod->params = {};
      mod->params.type = Modulator::LFO; mod->params.sync = sync; mod->params.rateHz = hz; mod->params.note = note;
      mod->reset();
      int c = 0; float prev = 0.0f;
      runFor(10.0, [&](float y) { if (prev < 0.0f && y >= 0.0f) ++c; prev = y; });
      return c;
    };
    const int free2 = crossings(false, 2.0f, 6), sync14 = crossings(true, 1.0f, 6);
    const double beats14 = Modulator::noteBeats(6);
    printf("modulators: %d settings, %d out-of-range values  %s\n", tested, bad, bad == 0 ? "ok" : "FAILED");
    printf("LFO free 2 Hz: %d cycles in 10 s (expect 20), sync %s at 120 BPM: %d (expect %.0f)  %s\n", free2,
           Modulator::noteName(6), sync14, 20.0 / beats14,
           (std::abs(free2 - 20) <= 1 && std::abs(sync14 - 20.0 / beats14) <= 1) ? "ok" : "FAILED");
  }
  // v1.5 Magma: self-oscillation only at the very top of the Resonance knob, and the ADSR.
  {
    auto tailDb = [&](int model, int mode, float fc, float res) {
      FilterModule f; f.params.model = model; f.params.mode = mode; f.params.cutoffHz = fc; f.params.resonance = res;
      f.params.drive = 0.0f; f.prepare(sr, block);
      std::mt19937 rng(1); std::uniform_real_distribution<float> u(-1.0f, 1.0f);
      std::vector<float> L(static_cast<size_t>(block)), R(static_cast<size_t>(block)); ProcessContext ctx;
      const int N = int(sr * 2.0); double acc = 0; int cnt = 0;
      for (int o = 0; o < N; o += block) {
        for (int i = 0; i < block; ++i) { float x = (o + i < 240) ? 0.01f * u(rng) : 0.0f; L[size_t(i)] = R[size_t(i)] = x; }
        f.process(L.data(), R.data(), block, ctx);
        if (o > N - int(sr * 0.3)) for (int i = 0; i < block; ++i) { acc += double(L[size_t(i)]) * L[size_t(i)]; ++cnt; }
      }
      return 10.0 * std::log10(acc / std::max(1, cnt) + 1e-30);
    };
    const char* names[] = { "MS-20", "Polivoks", "Ladder", "Diode" };
    for (int model = 0; model < 4; ++model)
      for (float fc : { 1500.0f, 6000.0f }) {
        const double at99 = tailDb(model, 0, fc, 0.99f), at100 = tailDb(model, 0, fc, 1.0f);
        printf("magma %s LP %.0f Hz: no input, 99%% res %.0f dB, 100%% res %.0f dB  %s\n", names[model], fc, at99, at100,
               at99 < -80.0 && at100 > -40.0 ? "ok" : "FAILED");
      }
    // ADSR: a note opens the cutoff (200 Hz + 5 octaves), Sustain 0 brings it back down, then a note-off.
    FilterModule f; f.params.cutoffHz = 200.0f; f.params.adsrAmount = 1.0f; f.params.adsrAttackMs = 2.0f;
    f.params.adsrDecayMs = 100.0f; f.params.adsrSustain = 0.0f; f.prepare(sr, 16);
    std::vector<float> L(16, 0.0f), R(16, 0.0f);
    float peak = 0.0f, after = 0.0f;
    for (int b = 0; b * 16 < sr; ++b) {  // small blocks: the display value is read once per block
      ProcessContext ctx; ctx.midiActive = true; ctx.gate = b * 16 < sr / 2; ctx.noteOn = b == 0;
      f.process(L.data(), R.data(), 16, ctx);
      peak = std::max(peak, f.displayCutoff.load());
      if ((b + 1) * 16 >= sr / 2 && after == 0.0f) after = f.displayCutoff.load();
    }
    printf("magma ADSR: peak cutoff %.0f Hz (expect ~6400), after decay %.0f Hz, at rest %.0f Hz  %s\n", peak, after,
           f.displayCutoff.load(), peak > 5000.0f && after < 300.0f && f.displayCutoff.load() < 210.0f ? "ok" : "FAILED");
    // With no MIDI, audio hits play it.
    FilterModule h; h.params.cutoffHz = 200.0f; h.params.adsrAmount = 1.0f; h.params.adsrDecayMs = 80.0f; h.prepare(sr, block);
    std::vector<float> il, ir; makeInput(il, ir, sr, 2.0);
    float hpeak = 0.0f; ProcessContext none;
    for (int o = 0; o + block <= int(il.size()); o += block) { h.process(&il[size_t(o)], &ir[size_t(o)], block, none); hpeak = std::max(hpeak, h.displayCutoff.load()); }
    printf("magma ADSR from audio hits: peak cutoff %.0f Hz  %s\n", hpeak, hpeak > 2000.0f ? "ok" : "FAILED");
  }
  // v1.6 Sediment: Pan left / right reach and Pitch min / max. A one-sided pan range must never land on the other side.
  {
    auto sideEnergy = [&](float panL, float panR, double& eL, double& eR) {
      GlitchModule g; g.params.style = 0; g.params.panLeft = panL; g.params.panRight = panR; g.params.crush = 0.0f; g.params.comb = 0.0f;
      g.prepare(sr, block);
      std::vector<float> il, ir; makeInput(il, ir, sr, 8.0);
      ProcessContext ctx; ctx.playing = true; ctx.bpm = 120.0;
      eL = eR = 0.0;
      for (int o = 0; o + block <= int(il.size()); o += block) {
        ctx.ppq = double(o) / sr * 2.0;
        g.process(&il[size_t(o)], &ir[size_t(o)], block, ctx);
        for (int i = 0; i < block; ++i) { eL += double(il[size_t(o + i)]) * il[size_t(o + i)]; eR += double(ir[size_t(o + i)]) * ir[size_t(o + i)]; }
      }
    };
    double l1, r1, l2, r2, l3, r3;
    sideEnergy(0.0f, 0.9f, l1, r1);   // only right of the centre
    sideEnergy(0.9f, 0.0f, l2, r2);   // only left
    sideEnergy(0.0f, 0.0f, l3, r3);   // centred
    printf("sediment pan: right only L/R %.2f, left only L/R %.2f, centred L/R %.2f  %s\n", l1 / std::max(r1, 1e-9), l2 / std::max(r2, 1e-9),
           l3 / std::max(r3, 1e-9), (l1 / r1 < 0.9 * l3 / r3 && l2 / r2 > 1.05 * l3 / r3) ? "ok" : "FAILED");  // dry parts pass untouched, so compare with centred
  }
  // Switching mode while playing must not click: the largest jump between
  // neighbouring samples should stay in the same range as without switching.
  {
    // Smooth input (a soft sine) so any click would stand out.
    std::vector<float> l(sr * 4), r;
    for (size_t i = 0; i < l.size(); ++i) l[i] = 0.3f * float(std::sin(2 * M_PI * 110.0 * double(i) / sr));
    r = l;
    auto maxStep = [&](int fixedMode) {  // fixedMode < 0 = keep switching
      std::vector<float> L = l, R = r;
      Chain* c = new Chain(); for (auto& s : c->slot) s.enabled = false;
      c->slot[MODULE_WARPS].enabled = true; auto& p = c->warps.params;
      p.followMidi = false; p.pitch = 45; p.algorithm = 0.0f; p.timbre = 0.0f;  // crossfade: smooth
      p.mode = fixedMode < 0 ? 0 : fixedMode;
      c->prepare(sr, block);
      ProcessContext ctx; float worst = 0, prev = 0;
      for (int o = 0; o + block <= int(L.size()); o += block) {
        if (fixedMode < 0) p.mode = (o / block / 20) % 3;  // change mode every 20 blocks
        c->process(&L[o], &R[o], block, ctx);
        for (int i = o; i < o + block; ++i) { worst = std::max(worst, std::fabs(L[i] - prev)); prev = L[i]; }
      }
      delete c; return worst;
    };
    const float steady = std::max(maxStep(0), std::max(maxStep(1), maxStep(2)));
    const float sw = maxStep(-1);
    printf("Morphic mode-switch click check: max step %.4f steady, %.4f while switching  %s\n",
           steady, sw, sw < steady * 1.5f + 0.005f ? "ok" : "CLICK!");
  }

  // Latency alignment check: with mix = 0.5 on a linear setting, the dry and
  // wet paths must line up (no comb filtering) -> impulse stays one spike.
  {
    Chain c; for (auto& s : c.slot) s.enabled = false;
    c.slot[MODULE_FILTER].enabled = true; c.slot[MODULE_FILTER].mix = 0.5f;
    c.filter.params.cutoffHz = 20000; c.filter.params.resonance = 0; c.filter.params.drive = 0;
    c.prepare(sr, block);
    std::vector<float> l(block * 20, 0), r(block * 20, 0); l[100] = r[100] = 0.5f;
    ProcessContext ctx;
    for (int o = 0; o < int(l.size()); o += block) c.process(&l[o], &r[o], block, ctx);
    int pk = 0; for (int i = 0; i < int(l.size()); ++i) if (std::fabs(l[i]) > std::fabs(l[pk])) pk = i;
    printf("Filter latency check: reported %d, measured %d\n", c.latency(), pk - 100);
  }
  return 0;
}
