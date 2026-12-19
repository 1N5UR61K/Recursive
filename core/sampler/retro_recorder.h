// Rolling ("retrospective") recorder: while armed it always holds the last N
// seconds of audio, so you can grab something that already happened.
//
// Threads: allocate() / stop() / copyOut() on the message thread, write() on the
// audio thread. write() never allocates or locks. The message thread only touches
// the buffers after stop() has made sure the audio thread is out of write().
// A coarse peak history (kBins values, one per capacity/kBins frames) is kept in
// atomics for a live overview display.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <thread>
#include <vector>

namespace mmfx {

class RetroRecorder {
 public:
  static constexpr int kBins = 600;

  // Message thread, recorder stopped. frames = capacity (0 frees the memory).
  void allocate(int frames) {
    std::vector<float>(size_t(std::max(0, frames)), 0.0f).swap(l_);
    std::vector<float>(size_t(std::max(0, frames)), 0.0f).swap(r_);
    cap_ = std::max(0, frames);
    write_ = 0;
    filled_.store(0);
    binFrames_ = std::max(1, cap_ / kBins);
    binAcc_ = 0.0f;
    binCount_ = 0;
    for (auto& p : peaks_) p.store(0.0f);
    binsDone_.store(0);
  }

  // Any thread: the audio thread forgets everything it holds at its next write (keeps recording).
  void requestClear() { clearReq_.store(true); }

  void start() { if (cap_ > 0) { paused_.store(false); armed_.store(true); } }
  // Pause keeps the buffer and stops adding to it (the audio thread just skips).
  void setPaused(bool p) { paused_.store(p); }
  bool isPaused() const { return paused_.load(); }

  // Stops recording and waits until the audio thread has left write().
  void stop() {
    armed_.store(false);
    for (int i = 0; i < 2000 && busy_.load(); ++i) std::this_thread::yield();
  }

  // Audio thread (between writes): stop recording right here.
  void disarm() { armed_.store(false); }

  bool isArmed() const { return armed_.load(); }
  int capacity() const { return cap_; }
  int recorded() const { return std::min(filled_.load(), cap_); }

  // Audio thread.
  void write(const float* L, const float* R, int n) {
    busy_.store(true);
    if (clearReq_.exchange(false)) {
      write_ = 0; filled_.store(0); binAcc_ = 0.0f; binCount_ = 0; binsDone_.store(0);
      for (auto& p : peaks_) p.store(0.0f);
    }
    if (armed_.load() && !paused_.load() && cap_ > 0) {
      for (int i = 0; i < n; ++i) {
        const float a = L[i], b = R ? R[i] : L[i];
        l_[size_t(write_)] = a;
        r_[size_t(write_)] = b;
        if (++write_ >= cap_) write_ = 0;
        binAcc_ = std::max(binAcc_, std::max(std::abs(a), std::abs(b)));
        if (++binCount_ >= binFrames_) {
          const int done = binsDone_.load();
          peaks_[size_t(done % kBins)].store(binAcc_);
          binsDone_.store(done + 1);
          binAcc_ = 0.0f;
          binCount_ = 0;
        }
      }
      const int f = filled_.load();
      if (f < cap_) filled_.store(std::min(cap_, f + n));
    }
    busy_.store(false);
  }

  // Message thread, after stop(): the recorded audio, oldest first.
  void copyOut(float* L, float* R) const {
    const int n = recorded();
    int pos = (write_ - n + cap_) % std::max(1, cap_);
    for (int i = 0; i < n; ++i) {
      L[i] = l_[size_t(pos)];
      R[i] = r_[size_t(pos)];
      if (++pos >= cap_) pos = 0;
    }
  }

  // Peak overview, oldest first: out[0..kBins-1]; bins not yet recorded are 0.
  // Returns how many bins hold audio.
  int peaks(float* out) const {
    const int done = binsDone_.load();
    const int valid = std::min(done, kBins);
    for (int i = 0; i < kBins; ++i) {
      const int age = kBins - 1 - i;  // 0 = newest
      out[i] = age < valid ? peaks_[size_t((done - 1 - age) % kBins)].load() : 0.0f;
    }
    return valid;
  }

 private:
  std::vector<float> l_, r_;
  int cap_ = 0, write_ = 0, binFrames_ = 1, binCount_ = 0;
  float binAcc_ = 0.0f;
  std::atomic<int> filled_ { 0 }, binsDone_ { 0 };
  std::atomic<bool> clearReq_ { false }, armed_ { false }, busy_ { false }, paused_ { false };
  std::atomic<float> peaks_[kBins] {};
};

}  // namespace mmfx
