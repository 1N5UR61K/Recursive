// Lock-free "tap" the audio thread writes into and the UI reads from, for
// oscilloscopes, spectra and meters. A torn read only causes a tiny visual
// glitch, never an audio problem, so no locking is needed.
#pragma once
#include <atomic>
#include <cmath>

namespace mmfx {

class ScopeTap {
 public:
  static constexpr int kSize = 8192;  // power of two
  static constexpr int kMask = kSize - 1;

  void push(const float* l, const float* r, int n) {
    int w = write_.load(std::memory_order_relaxed);
    float pk = 0.0f;
    for (int i = 0; i < n; ++i) {
      float m = 0.5f * (l[i] + r[i]);
      buf_[w] = m;
      w = (w + 1) & kMask;
      float a = std::fabs(m);
      if (a > pk) pk = a;
    }
    write_.store(w, std::memory_order_release);
    float old = peak_.load(std::memory_order_relaxed);
    if (pk > old) peak_.store(pk, std::memory_order_relaxed);
  }

  // Copies the most recent n samples (oldest first) into dst. n <= kSize.
  void read(float* dst, int n) const {
    int w = write_.load(std::memory_order_acquire);
    int start = (w - n) & kMask;
    for (int i = 0; i < n; ++i) dst[i] = buf_[(start + i) & kMask];
  }

  // Total number of samples written so far (wraps), lets the UI pull only
  // what is new since its last look.
  int writePosition() const { return write_.load(std::memory_order_acquire); }
  float sampleAt(int index) const { return buf_[index & kMask]; }

  // Peak since the last call (UI meter).
  float takePeak() { return peak_.exchange(0.0f, std::memory_order_relaxed); }

 private:
  float buf_[kSize] = {};
  std::atomic<int> write_ { 0 };
  std::atomic<float> peak_ { 0.0f };
};

}  // namespace mmfx
