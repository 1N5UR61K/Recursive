// Runs a fixed-rate, fixed-block DSP engine inside a host stream of any
// sample rate / block size. Host -> resample -> engine blocks -> resample ->
// FIFO. The FIFO is primed so the output never under-runs, which gives a
// constant latency that is measured (not guessed) at prepare time.
#pragma once
#include <vector>
#include <algorithm>
#include <cmath>
#include "resampler.h"

namespace mmfx {

class BlockEngine {
 public:
  virtual ~BlockEngine() = default;
  // In-place processing of exactly `n` frames at the engine's own rate.
  virtual void processBlock(float* l, float* r, int n) = 0;
};

class RateAdapter {
 public:
  void prepare(double hostRate, double engineRate, int engineBlock, int maxHostBlock) {
    hostRate_ = hostRate;
    engineRate_ = engineRate;
    block_ = engineBlock;
    up_.init(hostRate, engineRate);
    down_.init(engineRate, hostRate);
    const double r = engineRate / hostRate;
    int maxEng = int(std::ceil(maxHostBlock * r)) + engineBlock * 2 + 64;
    tmpL_.assign(maxEng, 0.0f); tmpR_.assign(maxEng, 0.0f);
    inL_.assign(maxEng + engineBlock, 0.0f); inR_.assign(maxEng + engineBlock, 0.0f);
    int maxOut = int(std::ceil(maxEng / r)) + 64;
    dnL_.assign(maxOut, 0.0f); dnR_.assign(maxOut, 0.0f);
    // Prime: one engine block worth of host samples + both kernels + margin.
    prime_ = int(std::ceil(engineBlock / r)) + 48 + int(std::ceil(40.0 / std::min(r, 1.0)));
    fifoCap_ = prime_ + maxOut + maxHostBlock + 64;
    fifoL_.assign(fifoCap_, 0.0f); fifoR_.assign(fifoCap_, 0.0f);
    reset();
  }

  void reset() {
    up_.reset(); down_.reset();
    inCount_ = 0;
    std::fill(fifoL_.begin(), fifoL_.end(), 0.0f);
    std::fill(fifoR_.begin(), fifoR_.end(), 0.0f);
    fifoRead_ = 0; fifoCount_ = prime_;
  }

  // Processes n host frames in place.
  void process(BlockEngine& engine, float* l, float* r, int n) {
    int m = up_.process(l, r, n, tmpL_.data(), tmpR_.data());
    for (int i = 0; i < m; ++i) {
      inL_[inCount_] = tmpL_[i]; inR_[inCount_] = tmpR_[i]; ++inCount_;
      if (inCount_ == block_) {
        engine.processBlock(inL_.data(), inR_.data(), block_);
        int k = down_.process(inL_.data(), inR_.data(), block_, dnL_.data(), dnR_.data());
        for (int j = 0; j < k; ++j) push(dnL_[j], dnR_[j]);
        inCount_ = 0;
      }
    }
    for (int i = 0; i < n; ++i) {
      if (fifoCount_ > 0) {
        l[i] = fifoL_[fifoRead_]; r[i] = fifoR_[fifoRead_];
        fifoRead_ = (fifoRead_ + 1) % fifoCap_; --fifoCount_;
      } else {
        l[i] = r[i] = 0.0f;  // should never happen
      }
    }
  }

 private:
  void push(float a, float b) {
    if (fifoCount_ >= fifoCap_) return;
    int w = (fifoRead_ + fifoCount_) % fifoCap_;
    fifoL_[w] = a; fifoR_[w] = b; ++fifoCount_;
  }

  double hostRate_ = 48000, engineRate_ = 48000;
  int block_ = 16, inCount_ = 0, prime_ = 0;
  StereoResampler up_, down_;
  std::vector<float> tmpL_, tmpR_, inL_, inR_, dnL_, dnR_;
  std::vector<float> fifoL_, fifoR_;
  int fifoCap_ = 0, fifoRead_ = 0, fifoCount_ = 0;
};

// Measures the latency of an adapter configuration with an identity engine.
inline int measureAdapterLatency(double hostRate, double engineRate, int engineBlock) {
  struct Identity : BlockEngine { void processBlock(float*, float*, int) override {} } id;
  RateAdapter a;
  const int hb = 64;
  a.prepare(hostRate, engineRate, engineBlock, hb);
  std::vector<float> l(hb), r(hb);
  int best = 0; float bestV = 0.0f;
  for (int b = 0; b < 200; ++b) {
    std::fill(l.begin(), l.end(), 0.0f); std::fill(r.begin(), r.end(), 0.0f);
    if (b == 0) { l[0] = r[0] = 1.0f; }
    a.process(id, l.data(), r.data(), hb);
    for (int i = 0; i < hb; ++i)
      if (std::fabs(l[i]) > bestV) { bestV = std::fabs(l[i]); best = b * hb + i; }
  }
  return best;
}

// Simple stereo delay line used to keep dry paths aligned with wet paths.
class StereoDelay {
 public:
  void prepare(int maxDelay) {
    size_ = 1; while (size_ < maxDelay + 2) size_ <<= 1;
    l_.assign(size_, 0.0f); r_.assign(size_, 0.0f); w_ = 0;
  }
  void setDelay(int d) { d_ = std::max(0, std::min(d, size_ - 1)); }
  void reset() { std::fill(l_.begin(), l_.end(), 0.0f); std::fill(r_.begin(), r_.end(), 0.0f); }
  inline void process(float& a, float& b) {
    l_[w_] = a; r_[w_] = b;
    int rd = (w_ - d_) & (size_ - 1);
    a = l_[rd]; b = r_[rd];
    w_ = (w_ + 1) & (size_ - 1);
  }
 private:
  std::vector<float> l_, r_;
  int size_ = 1, w_ = 0, d_ = 0;
};

}  // namespace mmfx
