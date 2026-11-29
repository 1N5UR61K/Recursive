// Streaming windowed-sinc sample-rate converter (stereo).
// Push any number of input frames, it emits every output frame it can.
#pragma once
#include <cmath>
#include <vector>
#include <cstddef>

namespace mmfx {

class StereoResampler {
 public:
  // inRate -> outRate. zeroCrossings controls quality (8 = good).
  void init(double inRate, double outRate, int zeroCrossings = 8) {
    ratio_ = outRate / inRate;
    step_ = inRate / outRate;          // input samples per output sample
    passthrough_ = std::fabs(ratio_ - 1.0) < 1e-9;
    double fc = 0.5 * std::fmin(1.0, ratio_) * 0.9;  // cycles per input sample
    halfWidth_ = zeroCrossings / (2.0 * fc);
    gainScale_ = 2.0 * fc;
    const int tableLen = int(std::ceil(halfWidth_ * kPhases)) + 2;
    table_.assign(tableLen, 0.0f);
    for (int i = 0; i < tableLen; ++i) {
      double tau = double(i) / kPhases;
      double x = 2.0 * fc * tau;
      double s = (tau == 0.0) ? 1.0 : std::sin(M_PI * x) / (M_PI * x);
      double u = tau / halfWidth_;
      double w = u >= 1.0 ? 0.0 : 0.42 + 0.5 * std::cos(M_PI * u) + 0.08 * std::cos(2.0 * M_PI * u);
      table_[i] = float(s * w * gainScale_);
    }
    reset();
  }

  void reset() {
    for (int c = 0; c < 2; ++c) for (auto& v : hist_[c]) v = 0.0f;
    written_ = 0;
    // First output is placed so that it has a full kernel of history (zeros).
    tOut_ = 0.0;
  }

  bool passthrough() const { return passthrough_; }

  // Returns number of frames written to outL/outR (must hold enough room:
  // ceil(n * ratio) + 2).
  int process(const float* inL, const float* inR, int n, float* outL, float* outR) {
    if (passthrough_) {
      for (int i = 0; i < n; ++i) { outL[i] = inL[i]; outR[i] = inR[i]; }
      return n;
    }
    int produced = 0;
    for (int i = 0; i < n; ++i) {
      const long long idx = written_++;
      hist_[0][idx & kMask] = inL[i];
      hist_[1][idx & kMask] = inR[i];
      // Emit all outputs whose kernel is fully covered by received input.
      while (tOut_ + halfWidth_ <= double(idx)) {
        render(tOut_, outL[produced], outR[produced]);
        ++produced;
        tOut_ += step_;
      }
    }
    return produced;
  }

 private:
  static constexpr int kPhases = 512;
  static constexpr int kHist = 1024;
  static constexpr int kMask = kHist - 1;

  inline float kernel(double tau) const {
    tau = std::fabs(tau) * kPhases;
    int i = int(tau);
    if (i + 1 >= int(table_.size())) return 0.0f;
    float f = float(tau - i);
    return table_[i] + (table_[i + 1] - table_[i]) * f;
  }

  inline void render(double t, float& l, float& r) const {
    long long k0 = (long long)std::ceil(t - halfWidth_);
    long long k1 = (long long)std::floor(t + halfWidth_);
    float al = 0.0f, ar = 0.0f;
    for (long long k = k0; k <= k1; ++k) {
      if (k < 0) continue;
      float h = kernel(t - double(k));
      al += h * hist_[0][k & kMask];
      ar += h * hist_[1][k & kMask];
    }
    l = al; r = ar;
  }

  double ratio_ = 1.0, step_ = 1.0, halfWidth_ = 1.0, gainScale_ = 1.0, tOut_ = 0.0;
  bool passthrough_ = true;
  long long written_ = 0;
  std::vector<float> table_;
  float hist_[2][kHist] = {};
};

}  // namespace mmfx
