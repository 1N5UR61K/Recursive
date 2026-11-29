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
| Metamorph | Cross-modulation (Mutable Instruments Warps DSP, MIT), internal osc or sidechain carrier | `core/modules/warps_module.cpp` |
| Crystal | Resonator (Mutable Instruments Rings DSP, MIT), MIDI-playable | `core/modules/rings_module.cpp` |
| Sediment | Tempo-synced glitch slicer: Stutter / Warp / Pusher styles | `core/modules/glitch.*` |

Default order: Magma → Erosion → Metamorph → Crystal → Sediment.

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
1. **TOP PRIORITY: the window opens too small, in BOTH the VST3 and the Standalone** on the owner's Windows PC,
   even after v0.5 changed the default to 1.5× the 1000×830 design (capped at 90% of screen height, in the
   `GrimoireEditor` constructor, `plugin/PluginEditor.cpp`). Things to investigate:
   - Is the 1.5× default actually applied? Log the size the editor ends up with. A saved `uiWidth` property in the
     plugin state (or the standalone's saved settings) may override it, and so may host resizing. The fixed
     aspect-ratio constrainer and the resize limits could also clamp it.
   - Windows display scaling (DPI): check what `Desktop::getDisplays()` reports (userArea, scale) inside a DAW
     vs. standalone, and whether the host applies its own scale factor to VST3s.
   - **Fix:** base the first-open size on the screen (e.g. about 75–80% of the usable screen height, keeping the
     aspect ratio) instead of a fixed multiplier. Also add a **UI size menu** (e.g. 75 / 100 / 125 / 150 / 200 %)
     in the header, remembered with the project, so the owner can always choose. Verify with the headless test
     app's screenshots, then ask the owner to confirm in both the standalone and their DAW.
2. The owner is testing v0.5 and will send feedback. Pay special attention to: filter resonance feel
   (Diode/Ladder), level balance between modules, clicks when reordering or toggling, and Sediment staying on the
   beat in their DAW.
3. Re-enable the Mac (VST3 + AU, universal) and Linux builds in CI once Windows is stable.
4. Later: integrate Grimoire into Sourcerer (master insert first, then per-row sends). See Sourcerer's PLAN.md.

## Working style
- Small, safe steps. After each working step, tell the owner what to commit in GitHub Desktop (summary text)
  so they can always roll back.
- Before big changes in sound or behaviour, explain the plan in 2–3 plain sentences, then do it.
