#include "tempo.h"
#include "sample_player.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <vector>

namespace mmfx {

namespace {
constexpr double kPi = 3.14159265358979323846;
bool isSep(char c) { return c == ' ' || c == '_' || c == '-' || c == '.' || c == '(' || c == ')' || c == '[' || c == ']'; }
}  // namespace

const char* tempoSourceName(int source) {
  switch (source) {
    case TempoGuess::NAME: return "from the file name";
    case TempoGuess::AUDIO: return "detected";
    case TempoGuess::RECORDED: return "recorded";
    case TempoGuess::EDITED: return "set by hand";
    default: return "guessed from the length";
  }
}

double tempoFromName(const std::string& nameIn, bool* sure) {
  if (sure) *sure = false;
  std::string s;
  for (char c : nameIn) s += char(std::tolower(static_cast<unsigned char>(c)));
  if (auto dot = s.find_last_of('.'); dot != std::string::npos && s.size() - dot <= 6) s.resize(dot);  // extension
  const size_t n = s.size();
  double weak = 0.0;
  int weakCount = 0;
  for (size_t i = 0; i < n;) {
    if (!std::isdigit(static_cast<unsigned char>(s[i]))) { ++i; continue; }
    size_t k = i;
    while (k < n && std::isdigit(static_cast<unsigned char>(s[k]))) ++k;
    if (k + 1 < n && (s[k] == '.' || s[k] == ',') && std::isdigit(static_cast<unsigned char>(s[k + 1]))) {
      ++k;
      while (k < n && std::isdigit(static_cast<unsigned char>(s[k]))) ++k;
    }
    std::string num = s.substr(i, k - i);
    std::replace(num.begin(), num.end(), ',', '.');
    const double v = std::atof(num.c_str());
    size_t a = k;
    while (a < n && isSep(s[a])) ++a;
    const bool bpmAfter = s.compare(a, 3, "bpm") == 0;
    size_t b = i;
    while (b > 0 && isSep(s[b - 1])) --b;
    const bool bpmBefore = b >= 3 && s.compare(b - 3, 3, "bpm") == 0;
    if ((bpmAfter || bpmBefore) && v >= 40.0 && v <= 300.0) {
      if (sure) *sure = true;
      return v;
    }
    const bool glued = (i > 0 && std::isalnum(static_cast<unsigned char>(s[i - 1]))) ||
                       (k < n && std::isalpha(static_cast<unsigned char>(s[k])));
    if (!glued && v >= 60.0 && v <= 200.0) { weak = v; ++weakCount; }
    i = k;
  }
  return weakCount == 1 ? weak : 0.0;
}

double detectTempo(const float* l, const float* r, int length, double rate, double* confidence) {
  if (confidence) *confidence = 0.0;
  if (l == nullptr || rate <= 0.0 || length < int(rate * 1.5)) return 0.0;
  const int len = std::min(length, int(rate * 60.0));  // a minute is plenty (~0.2 s of work)
  const int hop = std::max(1, int(std::lround(rate / 172.0)));  // ~5.8 ms frames
  const double fr = rate / hop;
  const int frames = len / hop;
  if (frames < 64) return 0.0;

  // 1. Onset strength: spectral flux (how much the log spectrum rises, frame to frame)
  // in 24 bands. Kicks and snares mark the beat; the top bands (hats, dense 8ths / 16ths)
  // only blur it, so they count less.
  std::vector<float> nov(size_t(frames), 0.0f);
  {
    constexpr int N = 1024, kBands = 24;
    const int fftN = rate > 60000.0 ? 2 * N : N;  // ~ 23 ms windows
    const size_t fsz = static_cast<size_t>(fftN);
    std::vector<float> re(fsz, 0.0f), im(fsz, 0.0f), win(fsz, 0.0f);
    for (int i = 0; i < fftN; ++i) win[size_t(i)] = float(0.5 - 0.5 * std::cos(2.0 * kPi * i / fftN));
    // Band edges: log-spaced 40 Hz .. 16 kHz.
    int edge[kBands + 1];
    float bandW[kBands];
    for (int b = 0; b <= kBands; ++b) {
      const double hz = 40.0 * std::pow(16000.0 / 40.0, double(b) / kBands);
      edge[b] = std::clamp(int(hz * fftN / rate), 1, fftN / 2);
    }
    for (int b = 0; b < kBands; ++b) {
      edge[b + 1] = std::max(edge[b + 1], edge[b] + 1);
      const double hz = 40.0 * std::pow(16000.0 / 40.0, (b + 0.5) / kBands);
      bandW[b] = hz < 4000.0 ? 1.0f : 0.35f;
    }
    std::vector<float> prevB(kBands, 0.0f), curB(kBands, 0.0f);
    // In-place radix-2 FFT.
    auto fft = [&]() {
      const int n = fftN;
      for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { std::swap(re[size_t(i)], re[size_t(j)]); std::swap(im[size_t(i)], im[size_t(j)]); }
      }
      for (int len = 2; len <= n; len <<= 1) {
        const double ang = -2.0 * kPi / len;
        const float wr = float(std::cos(ang)), wi = float(std::sin(ang));
        for (int i = 0; i < n; i += len) {
          float cr = 1.0f, ci = 0.0f;
          for (int k = 0; k < len / 2; ++k) {
            const size_t a = size_t(i + k), b = size_t(i + k + len / 2);
            const float tr = re[b] * cr - im[b] * ci, ti = re[b] * ci + im[b] * cr;
            re[b] = re[a] - tr; im[b] = im[a] - ti;
            re[a] += tr; im[a] += ti;
            const float nr = cr * wr - ci * wi;
            ci = cr * wi + ci * wr;
            cr = nr;
          }
        }
      }
    };
    for (int f = 0; f < frames; ++f) {
      const int c = f * hop + hop / 2 - fftN / 2;  // window centred on the frame
      for (int i = 0; i < fftN; ++i) {
        const int p = c + i;
        const float x = (p >= 0 && p < len) ? (r ? 0.5f * (l[p] + r[p]) : l[p]) : 0.0f;
        re[size_t(i)] = x * win[size_t(i)];
        im[size_t(i)] = 0.0f;
      }
      fft();
      float o = 0.0f;
      for (int b = 0; b < kBands; ++b) {
        double e = 0.0;
        for (int k = edge[b]; k < edge[b + 1]; ++k) e += double(re[size_t(k)]) * re[size_t(k)] + double(im[size_t(k)]) * im[size_t(k)];
        curB[size_t(b)] = float(std::log(1.0 + 1000.0 * e / (edge[b + 1] - edge[b])));
        if (f > 0) o += bandW[b] * std::max(0.0f, curB[size_t(b)] - prevB[size_t(b)]);
      }
      prevB.swap(curB);
      nov[size_t(f)] = o;
    }
  }
  // Remove the local average (a quarter second each way) so only the peaks remain.
  {
    std::vector<double> sum(size_t(frames) + 1, 0.0);
    for (int f = 0; f < frames; ++f) sum[size_t(f) + 1] = sum[size_t(f)] + nov[size_t(f)];
    const int half = std::max(2, int(fr * 0.25));
    std::vector<float> out(static_cast<size_t>(frames), 0.0f);
    for (int f = 0; f < frames; ++f) {
      const int a = std::max(0, f - half), b = std::min(frames, f + half + 1);
      const float avg = float((sum[size_t(b)] - sum[size_t(a)]) / (b - a));
      out[size_t(f)] = std::max(0.0f, nov[size_t(f)] - avg);
    }
    nov.swap(out);
  }

  // 2. Autocorrelation of the onset strength.
  const double minBpm = 60.0, maxBpm = 200.0;
  const int maxLag = std::min(frames - 2, int(16.0 * 60.0 * fr / 110.0) + 4);  // up to 16 beats (fine tuning)
  if (maxLag < int(60.0 * fr / maxBpm) * 2) return 0.0;
  std::vector<double> ac(size_t(maxLag) + 2, 0.0);
  for (int lag = 1; lag <= maxLag + 1 && lag < frames; ++lag) {
    double s = 0.0;
    const float* a = nov.data();
    const float* b = nov.data() + lag;
    const int cnt = frames - lag;
    for (int t = 0; t < cnt; ++t) s += double(a[t]) * b[t];
    ac[size_t(lag)] = s / cnt;
  }
  auto acAt = [&](double lag) {
    if (lag < 1.0 || lag >= double(maxLag)) return 0.0;
    const int i = int(lag);
    const double f = lag - i;
    return ac[size_t(i)] * (1.0 - f) + ac[size_t(i) + 1] * f;
  };
  // 3. Comb: a tempo scores the correlation at 1, 2, 3 and 4 beats, the bar (4 beats)
  // counting most: music in 4 repeats by the bar, which tells 174 from 116 (2/3 of it).
  auto score = [&](double bpm) {
    const double L = 60.0 * fr / bpm;
    return acAt(L) + acAt(2.0 * L) + 0.5 * acAt(3.0 * L) + 1.5 * acAt(4.0 * L);
  };
  // Fine tuning: many beats far apart pin the tempo down to a hundredth.
  auto fine = [&](double bpm) {
    const double L = 60.0 * fr / bpm;
    double s = 0.0;
    for (int k = 1; k <= 16 && k * L < maxLag; ++k) s += acAt(k * L);
    return s;
  };
  // Prefer the usual "DJ" range (78..182 BPM); outside it a tempo has to be much stronger.
  auto prior = [](double bpm) {
    double d = 0.0;
    if (bpm < 78.0) d = std::log2(78.0 / bpm);
    else if (bpm > 182.0) d = std::log2(bpm / 182.0);
    return std::exp(-0.5 * (d / 0.2) * (d / 0.2));
  };
  double best = 0.0, bestS = -1.0, total = 0.0;
  int count = 0;
  const double step = 0.05;
  for (double t = minBpm; t <= maxBpm + 1e-9; t += step) {
    const double s = score(t);
    total += s;
    ++count;
    const double sp = s * prior(t);
    if (sp > bestS) { bestS = sp; best = t; }
  }
  if (best <= 0.0 || total <= 0.0) return 0.0;
  const double mean = total / count;
  if (confidence) *confidence = mean > 0.0 ? score(best) / mean : 0.0;
  // 80-95 or 160-190? (half-time hip hop or drum'n'bass.) Both fit; the fast one wins
  // unless the slow one is clearly stronger (the usual complaint: DnB read as 87).
  if (best >= 80.0 && best < 95.0 && score(best * 2.0) >= 0.78 * score(best)) best *= 2.0;
  // A cut loop holds a whole number of beats, usually 4, 8, 16 or 32. Breakbeats can fool
  // the comb into a related tempo (2/3 or 3/2 of the real one: a 160 break heard as 106.6,
  // i.e. 5.32 beats in a 2-bar loop). If the heard tempo does not fit the length but a
  // related one fits it exactly, and the audio backs it too, the loop is right.
  {
    const double dur = double(length) / rate;
    const auto fit = [dur](double bpm) { const double b = dur * bpm / 60.0; return std::abs(b - std::round(b)); };
    if (dur >= 1.5 && dur <= 24.0 && fit(best) > 0.08) {
      const double s0 = score(best);
      double pick = 0.0, pickS = -1.0;
      for (double f : { 1.5, 2.0 / 3.0, 2.0, 0.5, 4.0 / 3.0, 0.75 }) {
        const double c = best * f;
        if (c < minBpm || c > maxBpm) continue;
        const double beats = std::round(dur * c / 60.0);
        const int nb = int(beats);
        if (nb < 2 || fit(c) > 0.04) continue;
        const bool bars = nb % 4 == 0 || nb == 2;   // whole bars (or half a bar)
        const bool pow2 = (nb & (nb - 1)) == 0;      // 2, 4, 8, 16, 32 ...
        if (!bars) continue;
        const double sc = score(c);
        if (sc < 0.4 * s0) continue;                 // the audio has to agree too
        const double rank = sc * prior(c) * (pow2 ? 1.5 : 1.0);
        if (rank > pickS) { pickS = rank; pick = beats * 60.0 / dur; }
      }
      if (pick > 0.0) {
        if (confidence) *confidence = mean > 0.0 ? std::max(*confidence, score(pick) / mean) : 0.0;
        return pick;  // exact: the loop's own length says it
      }
    }
  }
  // Refine within half a percent.
  {
    double fb = best, fs = -1.0;
    for (double t = best * 0.995; t <= best * 1.005; t += 0.005) {
      const double s = fine(t);
      if (s > fs) { fs = s; fb = t; }
    }
    best = fb;
  }
  // Most music is at a whole tempo.
  if (std::abs(best - std::round(best)) < 0.25) best = std::round(best);
  return best;
}

double beatsAtTempo(int length, double rate, double bpm, double snap) {
  if (length <= 0 || rate <= 0.0 || bpm <= 0.0) return 4.0;
  const double b = double(length) / rate * bpm / 60.0;
  const double nb = std::round(b);
  if (nb >= 1.0 && std::abs(b - nb) < snap) return nb;
  return std::max(0.25, b);
}

TempoGuess guessTempo(const std::string& fileName, const float* l, const float* r, int length, double rate) {
  TempoGuess g;
  if (length <= 0 || rate <= 0.0) return g;
  const double dur = double(length) / rate;
  g.beats = SamplePlayer::autoBeats(length, rate);
  g.bpm = g.beats * 60.0 / dur;
  g.source = TempoGuess::LENGTH;
  auto use = [&](double bpm, int source) {
    // A heard tempo is already exact: only a nearly whole length counts as a cut loop.
    g.beats = beatsAtTempo(length, rate, bpm, source == TempoGuess::AUDIO ? 0.03 : 0.08);
    g.bpm = g.beats * 60.0 / dur;
    g.source = source;
    return g;
  };
  bool sure = false;
  const double named = tempoFromName(fileName, &sure);
  if (named > 0.0 && sure) return use(named, TempoGuess::NAME);
  double conf = 0.0;
  const double heard = detectTempo(l, r, length, rate, &conf);
  if (named > 0.0) {  // a lone number: believe it if the audio or the length agrees
    bool agrees = false;
    if (heard > 0.0)
      for (double f : { 0.5, 1.0, 2.0 }) agrees = agrees || std::abs(heard / (named * f) - 1.0) < 0.04;
    const double b = dur * named / 60.0;
    agrees = agrees || (b >= 2.0 && std::abs(b - std::round(b)) < 0.05);
    if (agrees) return use(named, TempoGuess::NAME);
  }
  if (heard > 0.0 && conf >= 4.0) return use(heard, TempoGuess::AUDIO);  // drums score 10+, noise / pads under 4
  return g;
}

}  // namespace mmfx
