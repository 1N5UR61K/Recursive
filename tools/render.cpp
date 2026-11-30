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

int main(int argc, char** argv) {
  if (argc > 1 && std::string(argv[1]) == "diag") { diagTrigger(48000); return 0; }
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
  run("19_sediment_warp", sr, block, [](Chain& c) { c.slot[MODULE_GLITCH].enabled = true; c.glitch.params.style = 1; c.glitch.params.pitch = -7; c.glitch.params.panSpread = 0.6f; });
  run("20_sediment_pusher", sr, block, [](Chain& c) { c.slot[MODULE_GLITCH].enabled = true; c.glitch.params.style = 2; c.glitch.params.activity = 0.9f; c.glitch.params.pitch = 5; });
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

  // Hybrid FX/synth: audio hits play Crystal. The input has 16 kicks + 16 hats in 8 s.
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
    printf("Metamorph mode-switch click check: max step %.4f steady, %.4f while switching  %s\n",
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
