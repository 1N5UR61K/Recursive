// Which product this build is (set by CMake):
// (Product names since v1.0.5: the instrument is "Recursive", the effect is "Recursive FX"; no subtitle in the UI.
//  In the code the effect is still called "Core".)
//   Recursive         = the instrument: sampler + the five modules + modulation.
//   Recursive FX      = the effect: the five modules + modulation on the live input (no sampler).
#pragma once

#ifndef RECURSIVE_CORE
#define RECURSIVE_CORE 0
#endif

namespace edition {
constexpr bool kCore = RECURSIVE_CORE != 0;
inline const char* productName() { return kCore ? "Recursive FX" : "Recursive"; }
}  // namespace edition
