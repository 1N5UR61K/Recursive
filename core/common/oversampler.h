// Linear-phase FIR 2x oversampling (half-band). Cascade two for 4x.
// Latency is an exact integer number of base-rate samples (see latency()).
#pragma once
#include <cmath>
#include <array>

namespace mmfx {

class HalfBand2x {
 public:
  static constexpr int kTaps = 49;          // (kTaps-1)/2 = 24 -> even
  static constexpr int kHalf = (kTaps - 1) / 2;

  HalfBand2x() {
    double sum = 0;
    for (int i = 0; i < kTaps; ++i) {
      double n = i - kHalf;
      double x = n * 0.5;  // cutoff = quarter of oversampled rate
      double s = (n == 0) ? 1.0 : std::sin(M_PI * x) / (M_PI * x);
      double w = 0.42 - 0.5 * std::cos(2 * M_PI * i / (kTaps - 1)) + 0.08 * std::cos(4 * M_PI * i / (kTaps - 1));
      h_[i] = s * w; sum += h_[i];
    }
    for (auto& v : h_) v /= sum;
    reset();
  }
  void reset() { upHist_.fill(0); dnHist_.fill(0); upPos_ = dnPos_ = 0; }

  // One base sample in -> two oversampled samples out.
  inline void up(float x, float& y0, float& y1) {
    y0 = pushUp(x * 2.0f);
    y1 = pushUp(0.0f);
  }
  // Two oversampled samples in -> one base sample out.
  inline float down(float x0, float x1) {
    pushDn(x0);
    return pushDn(x1, true);
  }
  // Base-rate latency of up() followed by down().
  static constexpr int latency() { return kHalf; }  // 12 + 12 base samples

 private:
  inline float pushUp(float x) {
    upHist_[upPos_] = x;
    double acc = 0;
    int p = upPos_;
    for (int i = 0; i < kTaps; ++i) { acc += h_[i] * upHist_[p]; p = (p == 0) ? kTaps - 1 : p - 1; }
    upPos_ = (upPos_ + 1) % kTaps;
    return float(acc);
  }
  inline float pushDn(float x, bool compute = false) {
    dnHist_[dnPos_] = x;
    double acc = 0;
    if (compute) {
      int p = dnPos_;
      for (int i = 0; i < kTaps; ++i) { acc += h_[i] * dnHist_[p]; p = (p == 0) ? kTaps - 1 : p - 1; }
    }
    dnPos_ = (dnPos_ + 1) % kTaps;
    return float(acc);
  }
  std::array<double, kTaps> h_{};
  std::array<float, kTaps> upHist_{}, dnHist_{};
  int upPos_ = 0, dnPos_ = 0;
};

// Mono 4x oversampler built from two cascaded half-band stages.
class Oversampler4x {
 public:
  void reset() { a_.reset(); b0_.reset(); }
  template <typename F>
  inline float process(float x, F&& nonlinear) {
    float u0, u1; a_.up(x, u0, u1);
    float v[4];
    b0_.up(u0, v[0], v[1]);
    b0_.up(u1, v[2], v[3]);
    for (auto& s : v) s = nonlinear(s);
    float d0 = b0_.down(v[0], v[1]);
    float d1 = b0_.down(v[2], v[3]);
    return a_.down(d0, d1);
  }
  static constexpr int latency() { return HalfBand2x::kHalf + HalfBand2x::kHalf / 2; }
 private:
  HalfBand2x a_, b0_;
};

// Mono 2x oversampler.
class Oversampler2x {
 public:
  void reset() { a_.reset(); }
  template <typename F>
  inline float process(float x, F&& nonlinear) {
    float u0, u1; a_.up(x, u0, u1);
    u0 = nonlinear(u0); u1 = nonlinear(u1);
    return a_.down(u0, u1);
  }
  static constexpr int latency() { return HalfBand2x::kHalf; }
 private:
  HalfBand2x a_;
};

}  // namespace mmfx
