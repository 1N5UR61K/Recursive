// A wavetable: up to 256 single-cycle frames of 2048 samples, each stored at
// several band-limited levels (fewer harmonics for higher notes, so nothing aliases).
// Built on the message thread (allocates); read-only on the audio thread.
#pragma once
#include <algorithm>
#include <cmath>
#include <complex>
#include <memory>
#include <vector>

namespace mmfx {

class Wavetable {
 public:
  static constexpr int kSize = 2048;   // samples per frame
  static constexpr int kLevels = 9;    // level L keeps harmonics up to 1024 >> L
  static constexpr int kMaxFrames = 256;

  int frames() const { return frames_; }
  const float* table(int frame, int level) const {
    return data_.data() + (size_t(frame) * kLevels + size_t(level)) * kSize;
  }

  // phase 0..1, pos 0..1 (which frame, blended), inc = cycles per sample (picks the level).
  float sample(double phase, float pos, double inc) const {
    if (frames_ <= 0) return 0.0f;
    const float fp = std::max(0.0f, std::min(1.0f, pos)) * float(frames_ - 1);
    const int f0 = int(fp), f1 = std::min(frames_ - 1, f0 + 1);
    const float ft = fp - float(f0);
    const double harm = 0.45 / std::max(1e-7, inc);
    int level = int(std::ceil(std::log2(std::max(1.0, 1024.0 / std::max(1.0, harm)))));
    level = std::max(0, std::min(kLevels - 1, level));
    const double x = (phase - std::floor(phase)) * kSize;
    const int i0 = int(x) & (kSize - 1), i1 = (i0 + 1) & (kSize - 1);
    const float t = float(x - std::floor(x));
    const float* a = table(f0, level);
    const float* b = table(f1, level);
    const float va = a[i0] + t * (a[i1] - a[i0]);
    const float vb = b[i0] + t * (b[i1] - b[i0]);
    return va + ft * (vb - va);
  }

  // A wavetable file: consecutive single cycles (2048 samples each in most wavetable
  // WAVs; 1024 or 256 also work). Anything else is treated as a sound (fromSound).
  static std::unique_ptr<Wavetable> fromFile(const float* x, int len) {
    for (int fs : { 2048, 1024, 512, 256 })
      if (len >= fs && len % fs == 0 && len / fs <= kMaxFrames) return fromFrames(x, len, fs);
    if (len < kSize) return fromFrames(x, len, len);  // one short cycle
    return fromSound(x, len, 64);
  }

  static std::unique_ptr<Wavetable> fromFrames(const float* x, int len, int frameSize) {
    auto w = std::unique_ptr<Wavetable>(new Wavetable());
    const int n = std::max(1, std::min(kMaxFrames, len / std::max(1, frameSize)));
    std::vector<float> cycle(kSize);
    w->alloc(n);
    for (int f = 0; f < n; ++f) {
      const float* src = x + size_t(f) * size_t(frameSize);
      for (int i = 0; i < kSize; ++i) {  // resample the cycle to 2048 points
        const double p = double(i) * frameSize / kSize;
        const int a = int(p), b = (a + 1) % frameSize;
        const float t = float(p - a);
        cycle[size_t(i)] = src[a] + t * (src[b] - src[a]);
      }
      w->setFrame(f, cycle.data(), false);
    }
    return w;
  }

  // Cuts a longer sound into `count` cycles spread across it (each one made seamless).
  static std::unique_ptr<Wavetable> fromSound(const float* x, int len, int count) {
    auto w = std::unique_ptr<Wavetable>(new Wavetable());
    count = std::max(1, std::min(kMaxFrames, count));
    w->alloc(count);
    std::vector<float> cycle(kSize);
    for (int f = 0; f < count; ++f) {
      const int start = int((double(len) - 2.0 * kSize) * (f + 0.5) / count);
      for (int i = 0; i < kSize; ++i) {
        // Crossfade the window with the one after it: the end flows back into the start.
        auto at = [&](long long k) { k %= len; if (k < 0) k += len; return x[size_t(k)]; };
        const float t = float(i) / kSize;
        cycle[size_t(i)] = at(start + i) * t + at(start + i + kSize) * (1.0f - t);
      }
      w->setFrame(f, cycle.data(), true);
    }
    return w;
  }

 private:
  Wavetable() = default;
  void alloc(int n) { frames_ = n; data_.assign(size_t(n) * kLevels * kSize, 0.0f); }

  void setFrame(int f, const float* cyc, bool normalizeEach) {
    std::vector<std::complex<float>> spec(kSize), tmp(kSize);
    float mean = 0.0f;
    for (int i = 0; i < kSize; ++i) mean += cyc[i];
    mean /= kSize;
    for (int i = 0; i < kSize; ++i) spec[size_t(i)] = { cyc[i] - mean, 0.0f };
    fft(spec, false);
    spec[0] = 0.0f;
    float peak0 = 0.0f;
    for (int lv = 0; lv < kLevels; ++lv) {
      const int maxH = (kSize / 2) >> lv;
      for (int k = 0; k < kSize; ++k) {
        const int h = k <= kSize / 2 ? k : kSize - k;
        tmp[size_t(k)] = h <= maxH && h < kSize / 2 ? spec[size_t(k)] : std::complex<float>(0.0f, 0.0f);
      }
      fft(tmp, true);
      float* out = data_.data() + (size_t(f) * kLevels + size_t(lv)) * kSize;
      for (int i = 0; i < kSize; ++i) out[i] = tmp[size_t(i)].real();
      if (lv == 0) for (int i = 0; i < kSize; ++i) peak0 = std::max(peak0, std::fabs(out[i]));
    }
    // Level: every frame peaks at 1 (made from a sound), or keep the file's levels.
    float g = 1.0f;
    if (normalizeEach) g = peak0 > 1e-4f ? std::min(30.0f, 1.0f / peak0) : 0.0f;
    else if (peak0 > 1.0f) g = 1.0f / peak0;
    if (g != 1.0f)
      for (int lv = 0; lv < kLevels; ++lv) {
        float* out = data_.data() + (size_t(f) * kLevels + size_t(lv)) * kSize;
        for (int i = 0; i < kSize; ++i) out[i] *= g;
      }
  }

  static void fft(std::vector<std::complex<float>>& a, bool inverse) {
    const int n = int(a.size());
    for (int i = 1, j = 0; i < n; ++i) {
      int bit = n >> 1;
      for (; j & bit; bit >>= 1) j ^= bit;
      j ^= bit;
      if (i < j) std::swap(a[size_t(i)], a[size_t(j)]);
    }
    for (int len = 2; len <= n; len <<= 1) {
      const double ang = 2.0 * 3.14159265358979323846 / len * (inverse ? 1.0 : -1.0);
      const std::complex<float> wl(float(std::cos(ang)), float(std::sin(ang)));
      for (int i = 0; i < n; i += len) {
        std::complex<float> w(1.0f, 0.0f);
        for (int j = 0; j < len / 2; ++j) {
          const auto u = a[size_t(i + j)], v = a[size_t(i + j + len / 2)] * w;
          a[size_t(i + j)] = u + v;
          a[size_t(i + j + len / 2)] = u - v;
          w *= wl;
        }
      }
    }
    if (inverse) for (auto& v : a) v /= float(n);
  }

  int frames_ = 0;
  std::vector<float> data_;
};

}  // namespace mmfx
