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
                  std::function<void(ProcessContext&, double)> midi = nullptr, double seconds = 8.0) {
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
  delete chain;
  return res;
}

int main(int argc, char** argv) {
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
  run("18_beads_48k", sr, block, [](Chain& c) { c.slot[MODULE_BEADS].enabled = true; c.slot[MODULE_BEADS].mix = 0.7f; c.beads.params.reverb = 0.3f; });
  run("19_beads_size_small", sr, block, [](Chain& c) { c.slot[MODULE_BEADS].enabled = true; c.beads.params.size = 0.2f; c.beads.params.pitch = 12; });
  run("20_beads_dirty_tape", sr, block, [](Chain& c) { c.slot[MODULE_BEADS].enabled = true; c.beads.params.quality = 3; c.beads.params.feedback = 0.4f; });
  run("21_beads_midi_seed", sr, block, [](Chain& c) { c.slot[MODULE_BEADS].enabled = true; c.beads.params.midiSeed = true; c.beads.params.seedLock = false; c.beads.params.density = 0.5f; }, midiSeq);
  run("21b_beads_midi_clock", sr, block, [](Chain& c) { c.slot[MODULE_BEADS].enabled = true; c.beads.params.midiSeed = true; c.beads.params.density = 0.7f; }, midiSeq);
  run("22_full_chain", sr, block, [](Chain& c) {
    for (auto& s : c.slot) s.enabled = true;
    c.slot[MODULE_WARPS].mix = 0.5f; c.slot[MODULE_RINGS].mix = 0.5f; c.slot[MODULE_BEADS].mix = 0.5f;
    c.drive.params.driveDb = 9; c.filter.params.cutoffHz = 3000; c.filter.params.resonance = 0.5f;
    c.beads.params.reverb = 0.4f;
  }, midiSeq);
  run("23_full_chain_reordered", sr, block, [](Chain& c) {
    for (auto& s : c.slot) s.enabled = true;
    c.setOrder({MODULE_BEADS, MODULE_RINGS, MODULE_FILTER, MODULE_WARPS, MODULE_DRIVE});
    c.slot[MODULE_WARPS].mix = 0.3f; c.slot[MODULE_RINGS].mix = 0.6f;
  });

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
