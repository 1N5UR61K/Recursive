// Tempo of a sample: read from its file name ("Break 172 bpm", "dnb_174_Am"), or
// heard in the audio (onset envelope + comb filter, like a DJ program), else guessed
// from its length. Portable C++, no JUCE. Message thread only (it allocates).
#pragma once
#include <string>

namespace mmfx {

struct TempoGuess {
  enum Source { LENGTH = 0, NAME, AUDIO, RECORDED, EDITED };
  double bpm = 120.0;   // the sample's own tempo
  double beats = 4.0;   // how many beats the whole sample lasts at that tempo
  int source = LENGTH;
};

// A tempo written in a file name. Numbers next to "bpm" always count; a lone
// number between 60 and 200 only "maybe" (*sure = false). 0 = none.
double tempoFromName(const std::string& name, bool* sure = nullptr);

// The beat of the audio (BPM, 0 = no clear beat). confidence: about 1 = noise, 2+ = clear.
double detectTempo(const float* l, const float* r, int length, double rate, double* confidence = nullptr);

// Name first, then the audio, else the old length guess.
TempoGuess guessTempo(const std::string& fileName, const float* l, const float* r, int length, double rate);

// Beats for a known tempo; snapped to a whole beat when the length is almost exactly one
// (a cut loop), else left as it is (a recording of any length).
double beatsAtTempo(int length, double rate, double bpm, double snap = 0.08);

const char* tempoSourceName(int source);

}  // namespace mmfx
