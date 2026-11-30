# Grimoire: notes for Claude Code (read at the start of every session)

## About the owner
- Music producer and sound designer with **no programming background**. Uses Windows, GitHub Desktop and a DAW.
- Wants Claude to make all technical decisions and just get on with the work.
- Explain in plain language with no jargon. When the owner has to do something, give numbered, click-by-click steps.
- Build and test before saying something works. Say honestly what you couldn't test (Claude can't hear audio).

## What this is
**Grimoire** (formerly "Strata FX"): a multi-module effects plugin (VST3 + Standalone, later AU and Linux) by
"Sourcery Audio". It will later become the FX section of **Sourcerer**, the owner's 64×64 grid sample sequencer
(a separate project). Version 0.5.

Five modules in a reorderable chain (drag the cards or use `<` `>`), each with on/off and dry/wet:
| UI name | Type | Code |
|---|---|---|
| Magma | Drive: Tube, Tape, Hard Clip, Wavefold (4x oversampled), Bitcrush, Decimate | `core/modules/drive.*` |
| Erosion | Filter: MS-20, Polivoks, Ladder, Diode, Comb × LP/BP/HP/Notch, envelope follower (amount, threshold, release) | `core/modules/filter.*` |
| Metamorph | Cross-modulation (Mutable Instruments Warps DSP, MIT), internal osc or sidechain carrier. Mode: Cross-mod / Synth (our own osc whose volume follows the input) / both | `core/modules/warps_module.cpp` |
| Crystal | Resonator (Mutable Instruments Rings DSP, MIT), played by MIDI, audio hits, or both | `core/modules/rings_module.cpp` |

Hybrid FX/synth: `core/common/trigger.h` has `OnsetTrigger` (hit detector: 5 ms power vs 60 ms average, tuned with
`mmfx_render diag`) and `ScaleWalker` (Fixed / Scale Up / Scale Random notes). Planned: an instrument version.
| Sediment | Tempo-synced glitch slicer: Stutter / Warp / Pusher styles | `core/modules/glitch.*` |

Default order: Magma → Erosion → Metamorph → Crystal → Sediment.

Input source (`in_src`, footer): Live Input / Sample / Live + Sample / Sample as Sidechain. The sample player lives in
`PluginProcessor` (load on the message thread, atomic pointer swap, old buffer kept alive; loops, follows DAW
play/stop, free-running in standalone). Only the file path is saved in the project (`samplePath`), not the audio.

## Rules that must not be broken
- **Never show Mutable Instruments product names** (Warps, Rings, Beads…) in the UI or parameter names. Keep the
  MIT copyright notice in `third_party/mi/MI_LICENSE.txt` and the README credits.
- **Never copy code from Livecut / LiveCut** (it's GPL). Sediment is our own implementation inspired by it.
- **No memory allocation, locks or file access on the audio thread.** Anti-click fades on every switch.
- The `core/` library stays **JUCE-free** (portable C++), so it can be reused in Sourcerer and on hardware.
- Parameter IDs (`drv_*`, `flt_*`, `wrp_*`, `rng_*`, `sed_*`) must not be renamed, or saved DAW sessions break.
  Add new parameters freely.
- Latency must stay constant whatever the order or bypass state (the chain reports it to the DAW).

## Project layout
- `core/`: DSP. `chain.*` (order, bypass, mix, latency alignment, per-slot tempo-position shift), `modules/`,
  and `common/` (resampler/RateAdapter for the Mutable engines, oversampler, ScopeTap for visuals).
- `third_party/mi/`: the Warps/Rings/stmlib sources (compiled with `TEST` defined).
- `plugin/`: JUCE plugin. `Params.h` (parameter list + page layouts), `PluginProcessor.*`, `PluginEditor.*`
  (the view is laid out at 1000×830 and scaled by a transform; window resizable 60–300%), and `Visualizers.*`
  (scope, spectrum, transfer curve, history, Sediment cut view).
- `tools/render.cpp`: **offline audio test**. Renders WAVs through every module and reports peak / RMS / NaN /
  CPU / latency. Run it after any DSP change.
- `tools/plugin_test/`: a headless app that processes audio and MIDI, checks state save/restore, and saves PNG
  screenshots of every page (enable with `-DMMFX_BUILD_PLUGIN_TEST=ON`). Use it to look at UI changes.
- `.github/workflows/build.yml`: GitHub Actions build. **Windows only for now.** Mac/Linux entries are commented out.

## Building on this PC (Windows)
- Needs Visual Studio with *Desktop development with C++* and *C++ Clang tools for Windows*, plus CMake and Git.
- Configure: `cmake -B build -A x64 -T ClangCL` (ClangCL is **required**, because the Mutable code uses
  variable-length arrays). **Never pin a Visual Studio version** (no `-G "Visual Studio 17 2022"`).
- Build: `cmake --build build --config Release --target Grimoire_VST3 Grimoire_Standalone mmfx_render`
- Results land in `build/plugin/Grimoire_artefacts/Release/`. To test in the DAW, copy `Grimoire.vst3` to
  `C:\Program Files\Common Files\VST3` (ask the owner to approve the admin prompt), then rescan.

## Open items / next steps
1. **Window size: fixed, awaiting owner confirmation in standalone + DAW.** Cause was `setResizeLimits()` clamping
   the empty editor to the 60% minimum, and `resized()` saving that as `uiWidth`, which was then read back. Now the
   size is chosen before the limits are set, stored as `uiScale` (percent; old `uiWidth` ignored), defaults to
   "Auto" (~78% of usable screen height), and a "Size" menu sits in the header. Sediment also got a `sed_sync`
   (Tempo: DAW / Free) parameter with a live tempo readout.
2. The owner is testing v0.5 and will send feedback. Pay special attention to: filter resonance feel
   (Diode/Ladder), level balance between modules, clicks when reordering or toggling, and Sediment staying on the
   beat in their DAW.
3. Re-enable the Mac (VST3 + AU, universal) and Linux builds in CI once Windows is stable.
4. Later: integrate Grimoire into Sourcerer (master insert first, then per-row sends). See Sourcerer's PLAN.md.

## Working style
- Small, safe steps. After each working step, tell the owner what to commit in GitHub Desktop (summary text)
  so they can always roll back.
- Before big changes in sound or behaviour, explain the plan in 2–3 plain sentences, then do it.
