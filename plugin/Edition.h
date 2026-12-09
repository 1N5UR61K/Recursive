// Which product this build is (set by CMake):
// (Product names since v1.0: the instrument is "Recursive Sampler", the effect is "Recursive".
//  In the code the effect is still called "Core".)
//   Recursive Sampler = the instrument: sampler + the five modules + modulation.
//   Recursive         = the effect: the five modules + modulation on the live input (no sampler).
#pragma once

#ifndef RECURSIVE_CORE
#define RECURSIVE_CORE 0
#endif

namespace edition {
constexpr bool kCore = RECURSIVE_CORE != 0;
inline const char* productName() { return kCore ? "Recursive" : "Recursive Sampler"; }
}  // namespace edition
