# Recursive: notes for Claude Code (read at the start of every session)

## About the owner
- Music producer and sound designer with **no programming background**. Uses Windows, GitHub Desktop and a DAW.
- Wants Claude to make all technical decisions and just get on with the work.
- Explain in plain language with no jargon. When the owner has to do something, give numbered, click-by-click steps.
- Build and test before saying something works. Say honestly what you couldn't test (Claude can't hear audio).

## What this is
**Recursive** (formerly "Grimoire", before that "Strata FX"; renamed to avoid clashes with other products): a
multi-module effects plugin (VST3 + Standalone, later AU and Linux). **Since v1.0 two products** from one code base:
product **"Recursive"** (CMake target `Recursive`; the full instrument: sampler + 5 modules + modulation; PLUGIN_CODE `Grmr`,
IS_SYNTH, input bus optional; called "Recursive Sampler" up to v1.0.4; **no subtitle** in the UI) and product **"Recursive FX"** (CMake target
`RecursiveCore`, called "Core" in the code; effect: live input, 5 modules + modulation, no sampler; PLUGIN_CODE `Rcor`, built with
`RECURSIVE_CORE=1`, see `plugin/Edition.h` `edition::kCore`). Targets `RecursiveCore_VST3/_Standalone`, test app `RecursiveCoreTest`. **No company/brand name anywhere** for now
("Sourcery Audio" was dropped: clashes with an existing audio brand; vendor shown in DAWs = "Recursive"; the hidden
manufacturer code `Srcy` and bundle id stay so sessions still load). It will later become the FX
section of **Sourcerer** (possible new name: "Sourceweaver"), the owner's 64×64 grid sample sequencer (a separate
project). Version 1.7.0 (`project(MMFX VERSION ...)` in the top CMakeLists; if the exe still shows the old version,
delete `build/plugin/Recursive_artefacts/JuceLibraryCode/Recursive_resources.rc` and rebuild). The plugin code `Grmr` and bundle id were kept, so old DAW sessions still find it.
Internal C++ class names still say `Grimoire*` (not visible to users; fine to leave).

Five modules in a reorderable chain (drag the cards or use `<` `>`), each with on/off and dry/wet:
| UI name | Type | Code |
|---|---|---|
| Erosion | Drive: Tube, Tape, Hard Clip, Wavefold (4x oversampled), Bitcrush, Decimate, envelope follower (`drv_env/thresh/release`, adds up to ±36 dB drive) | `core/modules/drive.*` (`drv_*`) |
| Magma | Filter: MS-20, Polivoks, Ladder, Diode, Comb × LP/BP/HP/Notch, envelope follower | `core/modules/filter.*` (`flt_*`) |
| Morphic | Cross-modulation (Mutable Instruments Warps DSP, MIT) + Synth mode (our osc following the input level) | `core/modules/warps_module.cpp` (`wrp_*`) |
| Plangent | Resonator (Mutable Instruments Rings DSP, MIT), played by MIDI, audio hits, or both | `core/modules/rings_module.cpp` (`rng_*`) |
| Sediment | Tempo-synced glitch slicer: Stutter / Warp / Pusher styles | `core/modules/glitch.*` (`sed_*`) |

(v0.6 renamed: Magma↔Erosion swapped, Metamorph→Morphic, Crystal→Plangent. Parameter IDs unchanged.)
Default order: Erosion → Magma → Morphic → Plangent → Sediment (`Chain::defaultOrder`). The owner tried
Morphic → Plangent first and went back: he prefers this one ("more surprising"; you can reorder anyway).

Hybrid FX/synth: `core/common/trigger.h` has `OnsetTrigger` (hit detector: 5 ms power vs 60 ms average, tuned with
`mmfx_render diag`), `Scales` (38 scales, **append-only** list) and `ScaleWalker` (10 note modes, append-only:
Fixed, Up, Random, Down, Up/Down, Walk, Euclidean, Fibonacci, Cellular Automaton, Game of Life; the "Pattern"
knob `*_nvar` shapes the last five). Planned: an instrument version.

### Sampler (sample player / slicer / mangler)
- Footer: `in_src` = Live Input / Sample / Live + Sample / Sample as Sidechain; the "SAMPLER" button opens its page
  (page id 5 in `GrimoireView::select`). Files can be dropped anywhere on the window.
- Engine: `core/sampler/sample_player.*` (JUCE-free). **v0.8 slice model**: slot k occupies timeline frames
  `start[k]..start[k+1]` and plays audio from `src[k]` for its own length; all edits (reverse/pitch/stretch/
  retrig/mute/norm) are per slot. `order[]` is legacy (identity, only read to migrate old sessions). `count == 1` =
  not sliced (a fresh load is NOT auto-sliced). Moves keep each slice's length (`moveSlot` = region swap, or rotate
  when overlapping; `permuteRun` for Shuffle); `cutAt`, `removeEdge` (right-click delete = merge into the slot before),
  `resetPositions`. `mmfx_render sampler` checks all of these at -120 dB.
  Sync `smp_sync` = DAW / Free (`smp_bpm`) / Own (sample's natural tempo; Transport bpm <= 0 means Own). Loop speed
  `smp_speed` (1/8x..8x; beats = autoBeats / speed). Loop region `smp_lstart`/`smp_lend` (fractions; dragged on the
  loop bar above the waveform, live). `smp_len` is legacy (migrated to the nearest speed). Stretch: Off / Tape /
  Granular / Elastic (WSOLA). Density = per-loop-pass draw per slot (`densityDraw[k]`, shown live in the view);
  Evolve = random scale pitch per play. Quantize list: `Quantize` (1/1..1/128 incl. dotted/triplet).
  Sediment Tempo `sed_sync` = DAW / Free / Own (Own = the sampler's clock: `clockPpq/clockBpm/clockRunning`).
- Slice view (v0.8): unsliced = only dim green grid lines; clicks select grid cells (`gridSel`, size = Grid); the tools
  first cut them into slots (`materializeGrid` → `cutRanges`). Click / Ctrl+click / Shift+click (range) / drag or
  Ctrl+drag = box select; right-click deletes; slice edges are bright ivory (`theme::sliceLine`) with a flag.
- Standalone (v0.8): JUCE's title bar is removed (`setTitleBarHeight(0)`), minimise / close in the top strip (Settings
  moved to the footer in v0.9 and builds its own menu via `StandalonePluginHolder`) (`GrimoireView::kTop` = 28 px), drag the window by the empty
  header. The standalone forgets the previous run's sample (first `setStateInformation` within 5 s of start-up).
  Space = play/stop when the sampler isn't following the DAW. Resampler Stop waits for the next bar line
  (`pollResampleStop`, whole bars only, 12 s timeout).
- **Gotcha:** the Edit tool sometimes leaves a file's modified time unchanged, so MSBuild skips it. If a change
  doesn't show up, touch the file (`(Get-Item f).LastWriteTime = Get-Date`) and rebuild.
- UI edits a master `SliceMap` on the message thread and publishes copies through `SliceMapBox` (lock-free ring);
  the audio thread copies the latest at block start. Every edit goes through `editSlices`/`commitSliceEdit` (undo).
- Slice edits are saved in the project (`SLICES` child of the state). Only the sample *path* is saved, not audio.
- Drag a slice outside the window = `exportSlot()` renders it to a temp WAV and starts an OS file drag.
- v0.7.1: slice view has no text badges; zoom (slider bottom-right, Ctrl+scroll, scroll = pan, position bar) via
  `SliceView::setZoom`; Retrigger is a toggle that shows **retrigger lanes** (drag bars up like velocity: off,
  1/2..1/64 = `SliceView::laneBeats`); picking a Quantize (retrigger) value with slices selected applies it at once.
  Retrigger engine was always right (`mmfx_render sampler` checks 4 exact repeats); Granular jitter only when stretching.
  Page order: header, waveform, the four columns, resampler at the bottom (its Pause/Stop under Resample).
  PLAYBACK & GRID starts with a big `PlayButton`, then Stop, then Sync. Main header (v0.8): logo | `SamplerCard`
  (card-style SAMPLER button with accent light, sigil, sample name, play position; centred) | Undo Redo | Default
  order. Module cards show their sigil top-left (no I, II, III numerals). Footer: IN OUT
  knobs (no text, value pops up) | input menu | tooltip text | latency | Size. There is **no tooltip
  pop-up window**: `GrimoireView::updateTip` shows the last hovered control's tip in the footer (`hintArea`).
  App icon = `plugin/resources/icon*.png` (black logo sigil, ICON_BIG/ICON_SMALL).
- v0.8 page layout: PLAYBACK & GRID (Play/Stop = `setFreePlaying`, greyed when `samplerSynced`; Sync; Loop speed |
  Tempo (editable BPM in Free, read-out in DAW/Own); Loop length slider (= lend - lstart); Grid `smp_gridq`;
  Stretch; Density, Level) | SLICE (mini modules: HITPOINTS = Sensitivity, Normalize `smp_norm`, Remove silences,
  Slice; QUANTIZE = `smp_slq` + Scatter `smp_scatter`, Slice; PITCH & STRETCH) | REARRANGE (Retrigger, Reverse,
  Clear edits, Quantize (retrigger) `smp_quant`, SHUFFLE mini: Variation, Shuffle, Reset order, All, None) |
  GENERATE PITCH. Slicing with slices selected cuts only those
  (`sliceSample(quantized, slots)`). `smp_slmode` is no longer shown (kept for old sessions).
- Sample load / remove are undoable (`SampleAction` holds shared_ptr samples; replaced samples are retired and
  freed a few audio blocks later). Undo history keeps few samples (20000 units each, min 30 transactions).
- Load sample... opens JUCE's own file browser with `AuditionPreview` (click a file = hear it; `auditionFile`
  plays it straight to the output, after the effects).
- Drag audio INTO the window (files, or text paths / file:// links some DAWs send) = load it into the sampler.
- **Rolling resampler** (`core/sampler/retro_recorder.h`, `ResampleStrip` in `SamplerPage.*`): while on, keeps the
  last `rs_len` (11 s..11 min) of the output or input (`rs_src`) in a ring buffer allocated on the message thread
  (up to ~250 MB). Stop = copy to `capture_`, free the ring. The highlight can be dragged out of the window, dropped
  on the slice view (loads it), saved, or sent "To sampler" (written to Documents\Recursive\Resamples first).

### v0.9 additions
- **Modulation** (`core/mod/modulators.*`, JUCE-free; UI `plugin/ModPanel.*`): header button "Modulation" opens a
  sidebar (`GrimoireView::kSide` = 410 px) that widens the window; the editor now scales by **height**
  (`GrimoireEditor::viewWidthChanged`). 8 slots since v1.0.7 (`mod1_..mod8_*`: type Off/LFO/Env Follower/Random/AD/Shape/Step
  Mod/Macro, sync, rate, note, wave, shape, phase, ...) + 8 matrix rows (`mm1_..mm8_src/dst/amt`). Targets =
  `params::modDestinations()` (**append-only**). Modulation runs every 64 samples when any slot is on, writes
  overrides read by `pullParameters` via `modded()`; DAW automation still sees the plain knob. Knobs with a
  `componentID` = param id get a live ring (`modPos` property, `GrimoireView::updateModRings`). Shape nodes and
  steps live in `ModData` (state child `MODDATA`, undoable, published with `LatestBox`). LFO/Shape retrigger on MIDI
  note-on (Free); Sync locks to the sampler/DAW clock. Sine/Triangle/Saw are pure at Shape 50%.
- **Morphic**: carrier Square (`wrp_pw`) and Wavetable (`wrp_wtpos`, same knob place; "Load wavetable..." /
  "From sample" buttons; `core/common/wavetable.h`, 2048-sample frames, band-limited). Path saved as `wavetablePath`.
- **Sampler**: REC button records the live input, starting/stopping on the `smp_gridq` grid (waits for Play when
  stopped); takes go to Documents\Recursive\Recordings and load undoably. Clear slices button; Normalize shows in the
  waveform; Ctrl+drag on the loop bar moves the loop; loop speed is now `smp_spd` (18 values, 1/16x..16x;
  `smp_speed` kept for old sessions and migrated); big tempo read-out in the header; "PRE-LISTEN" in the browser.
- **Layout**: logo top-left corner; header = SAMPLER | Undo Redo Modulation; footer = IN OUT | source | tips |
  latency | Default order | **Settings** (window size, also remembered in `appSettings()` as the default; standalone:
  "Load last state on start" (off = always defaults), audio/MIDI, save/load state, reset). Size box removed.
- Standalone edge lines were Windows' own 1-px frame from JUCE's native drop shadow (DwmExtendFrameIntoClientArea
  {1,1,0,0}): `setDropShadowEnabled(false)` in `setupStandaloneWindow` (re-creates the HWND, so re-apply the
  software renderer). The DAW's light edges were unpainted editor slivers: `GrimoireEditor::paint` fills bg.

### Rendering (important)
The editor forces JUCE's **software renderer** (`GrimoireEditor::useSoftwareRenderer`). JUCE 8's default Direct2D
renderer dropped most text and blackened panels on the owner's PC (with the Bahnschrift font), while the test
screenshots (software) looked fine. Font = JUCE default sans (Verdana on Windows). `RecursiveTest` checks the
real window's renderer ("window renderer: Software Renderer").
**The real cause of the invisible text / black panels (v0.6.1):** file-level `const juce::Colour kText = theme::text;`
copies were made at start-up before the `theme::` colours existed (start-up order across files is not fixed),
so they were empty (transparent). Only the real plugin/standalone showed it; the test app happened to start up in
another order. Rule: copy `theme::` colours only by reference (`const juce::Colour& k = theme::x;`) or inside
functions. To check the real window, launch the standalone and grab only its window (PrintWindow), not the screen.

### Undo / redo
`GrimoireProcessor::undoManager`. Every knob/menu/button **gesture** from the UI becomes one step (parameter
listener `parameterGestureChanged`), plus module re-orders (`changeOrder`) and slice edits. DAW automation is not
recorded. Header buttons + Ctrl+Z / Ctrl+Y / Ctrl+Shift+Z (keys only when the plugin window has focus).

### Look
`plugin/Theme.h`: charcoal/concrete backdrop, aged brass, phosphor green glow. Logo = `theme::logoMark` (v1.0.3: the owner's spray-painted sigil "recursive logo idea.jpeg", cut out to a white alpha mask `plugin/resources/logo_mask.png`, embedded via `juce_add_binary_data(RecursiveAssets)` and drawn tinted; the app icons `icon*.png` are the same shape in black); each module has its own sigil `theme::moduleGlyph` (Erosion earth triangle, Magma fire triangles, Morphic vesica, Plangent rings, Sediment strata diamond, Sampler hexagon+wave). Accents (swapped in v0.8): Erosion red, Magma copper/bronze, Morphic violet, Plangent cyan, Sediment orange, Sampler green. The backdrop (`theme::backdrop`) has concrete pores, ink drips, spray and faint graffiti sigils (an ink layer at 13% opacity); panels are 86% opaque so a trace shows through. Keep it subtle. Font: system default sans (see Rendering).
Plangent: the note pattern (Notes/Scale) steps on every strike, MIDI notes and audio hits, even with Played By = MIDI (like Morphic).
Based on the owner's mood board (dark concrete, brass, phosphor CRT, occult geometry).

### v1.0 additions
- **Tempo** (`core/sampler/tempo.*`, JUCE-free): BPM in the file name ("bpm" next to it = sure; a lone number is
  checked against the audio), else audio detection (spectral-flux onsets + comb autocorrelation, 60..200 BPM,
  80-95 doubled when the double is nearly as strong), else the old length guess. Stored per sample
  (`LoadedSample::beats/tempoSource`, state `sampleBeats`/`sampleTempoSource`), fed to `SamplePlayer::Params::sampleBeats`.
  One "Sample tempo" box on the page (double-click to type, TAP; undoable `TempoAction`). `mmfx_render tempo [files]`.
- **REC**: takes recorded on the DAW clock keep the DAW tempo exactly (`recDaw_`); stopping the transport ends a take;
  live red waveform while recording (`SliceView::paintRecording`).
- Defaults: every module off. Modulation holds still while a transport exists and is stopped (Env follower and Macro
  keep running); no transport at all (live standalone) = runs. It restarts from its Phase on play.
- Morphic: Algorithm knob becomes Pulse Width (Square) / WT Position (Wavetable) in Synth mode (one shared place).
- Right-click any modulatable knob (`ModSlider`, componentID = param id): menu of Mod 1-8 (tick = assigned, shows %),
  right-drag = amount of that row (Shift = fine). `GrimoireProcessor::setModRow/freeModRow`. Matrix = 32 rows
  (`mm1..mm32`), scrollable, numbered. `GrimoireView::showHint` shows a message in the footer.
- Sample browser remembers the last 5 folders (`appSettings` "recentSampleDirs", shown first in the browser).
- v1.0.1: the matrix target menu links by item id (`juce::ParameterAttachment`, id = target + 1), never by position:
  the effect edition leaves the sampler targets out of the menu (a ComboBoxAttachment picked the wrong knob there).
  Right-drag shows the amount's span as a pale band around the knob (slider props `modRange`/`modRangeBi`/`modRangeCol`).
- v1.0.2: per-modulator **Unipolar / Bipolar** switch `mod<i>_bip` (default off = Unipolar; button in the corner of the
  slot's scope). `GrimoireProcessor::polarised()` maps the raw output (LFO/Random are -1..1, the rest 0..1). Sessions
  without `mod1_bip` load LFO/Random slots as Bipolar so they sound the same.
- v1.0.3: tempo detection checks a cut loop's length: if the heard tempo gives a fractional beat count (loops up to
  24 s) and a related tempo (x1.5, x2/3, x2, x0.5, x4/3, x0.75) gives whole bars with audio support (score >= 40%),
  that one wins, exact from the length (owner's "Ten Break 2.wav": 106.6 -> 160.16, 8 beats). The x2 / /2 buttons
  were replaced by **TAP** (`SamplerPage::tapped/finishTap`: 4+ taps, applied 1.5 s after the last tap as one undo
  step, fitted to whole beats when within 3%).
- v1.0.4: **Morphic waves** in `core/common/osc_shapes.h` (`OscVoice`, our own code, modular-inspired): carrier list
  appended Supersaw, FM, Sync, Fold, Formant, Harmonics, Chord, Noise, Phase Dist (ids 6..14 = `OscShape`), all with
  one new knob `wrp_shape` "Wave Shape" (mod target appended at the END of modDestinations). Wave Shape / Pulse Width /
  WT Position share ONE grid place (no longer swapped with Algorithm; Algorithm just dims in Synth). Knob rows: 7 sound
  knobs, then Attack Release Threshold Trig Sens Trig Hold Pattern. `vis::OscView` (Morphic's right display) draws the
  wave's cycle, or the wavetable stacked in depth with the live position (`WarpsModule::live*` atomics; knob values
  when Morphic is off); click = spectrum. Wavetable `<` `>` = `GrimoireProcessor::stepWavetable` (same folder, natural
  sort, wraps). Fixed: Synth-mode Square was nearly silent at Timbre ~50% (the fold nulls a flat wave; Square skips it).
  The mod target menu groups by module in first-seen order (`ModPanel`), so late additions join their module.
- v1.0.5: names: instrument = **"Recursive"**, effect = **"Recursive FX"** (PRODUCT_NAME only; plugin codes and bundle ids
  unchanged), no "SAMPLER" subtitle. **JUCE 8.0.17-security** (same as Sourcerer; ships the ASIO SDK headers) and
  `JUCE_ASIO=1`. Morphic Synth: Timbre is smoothed per sample (`timbre_`; block steps made a fine zipper on low basses).
  **Plangent Modal Bank** (`core/modules/modal_bank.h`, our own, JUCE-free): `rng_model` appended "Modal Bank" (id 6, the
  new default); up to 64 coupled-form resonators per voice (1/2/4 voices round-robin), coefficients every 32 samples,
  29 materials (`ModalBank::Material`, list order = `rng_mata`/`rng_matb` choices, append-only) built in `prepare()`;
  `rng_morph` glides every mode A->B (log ratio, levels, decays), `rng_partials` 1..64 (fractional fade). Structure =
  stretch, Brightness = tilt + mallet, Damping = T60 (20 s .. 60 ms), Position = mode comb. Exciter Input = modal filter
  (input feeds the voices that have been played); Internal = click + noise mallet per strike. Runs at host rate,
  delayed by the original engine's latency (`bankDelay_`), crossfaded with it (`wR_/wB_`), soft-limited. Display:
  `vis::ModesView` draws the modes over the spectrum. `RecursiveTest` checks all materials both ways (`checkModalBank`).
- v1.0.6: **Key commands** (`plugin/KeyCommands.*`, window `plugin/KeyCommandsWindow.*`): one table `keycmd::commands()`
  (stable ids like `transport.play`, **never rename, only append**), `GrimoireView::keyPressed` -> `keycmd::userMap().commandFor`
  -> `GrimoireView::runCommand` (sampler tools via `SamplerPage::runCommand`). Settings > "My commands..." = search,
  Assign / Add key / Remove keys, conflict -> Swap or Cancel, Reset, Export / Import XML. Saved app-wide in `appSettings()`
  "keyCommands". XML shared with Sourceweaver: `<KeyCommands app="Recursive" version="1"><Command id=".." keys="ctrl + Z;F5"/>`
  (keys = `KeyPress::getTextDescription` joined by ';'; import ignores unknown ids, missing ids keep defaults, another
  app's file only if all its ids are ours). The test app calls `keycmd::setPersistence(false)`.
- v1.0.7: **8 modulators** (`GrimoireProcessor::kMods = 8`, like Recursive Mod): `mod5_..mod8_*` added (old sessions load them Off), matrix Source list built from kMods (None, Mod 1..8; append-only), mod5-8 rate/shape/phase/speed/slamt/macro appended at the END of `modDestinations()`. Tabs = two rows of four (name + type on one line), colours = Recursive Mod's 8. `RecursiveTest` keeps its processors on the heap (two on main()'s stack overflowed it). Sourceweaver got the same change (`params::kMods`) plus vox2midi's metronome click. Recursive itself has no metronome.

- v1.0.8: **Synced Rate is a knob** (owner's request): in Sync the Rate knob's place shows a knob on `modN_note` (choice
  param, labelled "Rate", steps through the note values), no Note menu (same as Recursive Mod v0.1.2).
  **MIDI plays Morphic / Plangent with no audio in** (when MIDI Pitch is on): Morphic's synth voice opens fully while a
  note is held (`renderSynth(..., midiGate, midiOn)`; a note-on also steps the note pattern); Cross-mod mode alone still
  needs audio. Plangent with Exciter = Audio Input: a MIDI strike adds a 6 ms noise pluck (`RingsEngine::pluck`) / a
  Modal Bank strike when the input is quiet (`inLevel_`: full below -50 dB, none above -30 dB, so playing audio sounds
  as before).

- v1.1: **Any slot can hold any module type** (e.g. 5 Morphics). Click the name on a card -> menu "Module in this slot"
  (`SlotCard::showTypeMenu`, undoable `GrimoireProcessor::changeType`, state property `types`; missing = 0 1 2 3 4).
  A "slot" is still 0..4 (order, `_on`/`_mix` stay per slot); its type = `slotType(slot)`. Each slot owns one engine of
  every type (`Chain::driveAt/filterAt/warpsAt/ringsAt/glitchAt[slot]`; `drive`/`filter`/... are references to the home
  slot's), `Chain::setType` swaps behind a 10 ms fade. Every slot is padded to the slowest type (`slotLatency_`), so
  latency is constant whatever the types (560 at 48k). **Knob ids**: slot k holding its own type uses the plain id
  (`flt_cutoff`); any other slot/type pair uses a clone `s<k+1>_<id>` (`params::slotParamId`, `baseParamId`,
  `typeOfParam`); `sed_bpm`/`sed_sync` are shared. Clone mod targets are appended at the END of `modDestinations()`;
  the matrix menu (`ModPanel::buildTargetMenu`) groups targets by chain position and the type each slot holds now.
  Wavetables are per slot (`wavetablePath` for slot 3, `wavetablePath_s<N>` otherwise). Key commands view.X /
  module.X.power act on the first slot holding type X. `RecursiveTest`: `checkSlotTypes` + `ui_0_as_morphic.png`.

- v1.2: **User scales** "User 1" / "User 2" appended to the scale list (indices 38/39, `Scales::kUser1/kUser2`). Notes
  live in two global int params `usr1_notes` / `usr2_notes` (0..4095, bit k = k semitones above the root; defaults
  Major 0xAB5 / Minor 0x5AD), shared by every Morphic, Plangent and the sampler. The core stays stateless:
  `GrimoireProcessor::resolveScale(index)` turns 38/39 into `Scales::kUserBase (4096) + mask`, and `Scales::get()`
  (now returns by value) builds the scale from that (empty = root only). UI: a "Notes" button appears beside the
  Scale menu when a user scale is picked and opens `ScaleKeys` (one-octave keyboard in a CallOutBox, "Copy a scale...",
  "Root only"; each click = one undo step). Test: `checkUserScales` + `ui_2_user_scale.png`.

- v1.3: **Synced modulators follow the sampler's tempo without a DAW**: the instrument (not Core) uses the sampler's
  clock whenever the sampler isn't DAW-synced, even with Live input (`idleClockPpq_`, `samplerBpm` in processBlock;
  before, live input fell back to Sediment's Free BPM). `checkModFollowsSamplerTempo` (LFO/AD/Shape/Step, sample + live,
  120 -> 60 BPM). **Footer tempo** `TempoBox` replaces the latency read-out: double-click to type, scroll (Shift fine,
  one undo step per burst) or drag; instrument edits `smp_bpm` and switches `smp_sync` to Free; read-only while the
  sampler follows the DAW; Core edits `sed_bpm` (read-only with a DAW tempo). **Play button** fills bright while playing.
  **Morphic FM**: carrier list appended "FM Stack", "FM Bell", "FM Duo" (ids 15-17, `oscIsFm`); in Synth mode (only) the
  Algorithm knob picks the FM type by thirds (`fmLawFromKnob`: Expo / Linear / Through-zero; label shows it) via
  `OscVoice::fmLaw` + `OscVoice::fm()` (true frequency modulation, own operator phases); Cross-mod and Both keep the
  old phase-modulated FM (`FM_LEGACY`). Wave Shape / Timbre / Algorithm tips depend on mode + wave (`params::morphicTip`).
  **Step Mod Random** button + algorithm menu (Free / Walk / Gates / Melodic) in the 4th knob column, one undo step.

- v1.4: **Morphic Synth is pure at Timbre 0%**: the fold `sin(pi/2*osc*drive)` bent even a sine at drive 1; now the fold
  fades in over Timbre 0..25% (Square still skips it). **Algorithm knob jobs** in Synth mode (`OscVoice::alt`, smoothed
  `alt_`, -1 = unused/old sound in Cross-mod/Both; `oscHasAltKnob`): Square = Sub (square an octave down), Supersaw =
  Mix (detuned saws vs centre), Fold = Symmetry (bias before folding, DC removed), Formant = Width (grain length),
  Harmonics = Odd / Even, Chord = Voicing (close / 1st / 2nd inversion / open), Phase Dist = type by thirds (Saw / Pulse /
  Resonance, `pdTypeFromKnob`). Not on Sine/Triangle/Saw/Wavetable/Sync/Noise (nothing natural). Knob label + tip follow.
  **Wave menu order** `params::carrierMenuOrder()` (FM family under FM), linked by item id via `ParameterAttachment`
  (`Control::aP`); values stay append-only. FM tip shortened. Play button: lit body, triangle/PLAY in near-white green.
  Footer tempo: scroll and drag move in whole BPM (Shift = 0.1); from an in-between tempo a notch lands on the next whole.

- v1.5: **Magma Resonance** knob -> `FilterModule::resonanceCurve(model, knob)`: each model's own onset (measured: MS-20 /
  Polivoks 0.962, Ladder 0.931, Diode ~0.78 at high cutoffs, old scale) is reached only above 99.5% (shows "100%"); below
  that it rings and dies away (`mmfx_render` "magma ... 99% res -300 dB"). Comb unchanged. The response drawing uses it too.
  **Magma ADSR** `flt_eatk/edec/esus/erel/eamt` (+-5 oct; analog-style curves; attack aims at 1.3): MIDI notes (ctx noteOn /
  gate, block accurate) or, while no MIDI has come in (`ctx.midiActive` false), audio hits (`OnsetTrigger`, gate held until
  the level falls 12 dB under the hit). Targets appended at the END of `modDestinations()` with their slot clones after them.
  Page: Magma lays out its knobs in two groups (`ModulePage::groupBoxes`, headings "ENVELOPE FOLLOWER" / "ENVELOPE"); the
  follower knobs are labelled Amount / Threshold / Release (param names "Magma Follower ..."; ids unchanged). Magma accent =
  orange-red 0xffff7326. **Note retrig** per modulator `mod<i>_retrig` (default off, also for old sessions): notes restart
  LFO/AD/Shape/Step only when on (one-shot Shape always). Synced + running + a note: `Modulator::syncAnchor_` = that ppq, so
  the cycle restarts at the note but stays in tempo; transport start clears it (song grid). Mod Type tip shortened.
  Tests: `checkNoteRetrigger` (free/synced x on/off), `mmfx_render` magma lines.

- v1.6: **Sediment Pitch / Pan Spread have Min and Max** (owner's request; Livecut's source was NOT read, it is GPL and its
  repo isn't reachable from the cloud). Behaviour: every cut / roll picks its pitch in [pitchMin, pitchMax] and its pan in
  [-panLeft, +panRight]. New params `sed_pmin` (-24..0), `sed_pmax` (0..24), `sed_panl`, `sed_panr` (0..1, default 0.2 each);
  `GlitchModule::Params` has `pitchMin/pitchMax/panLeft/panRight` (old `panSpread` / `pitch` removed). The old `sed_pitch` /
  `sed_pan` params stay for old sessions and matrix rows as plain offsets (sed_pitch splits into the min / max side,
  `sed_pan - 0.2` is added to both pan reaches), so old sessions sound the same. New ids are appended at the END of
  `modDestinations()` (+ slot clones). UI: `RangeCell` (PluginEditor.*) replaces those two knobs: a round dial with two arcs
  from the top centre (drag = both ends together, double-click = reset) and two small `ModSlider`s (Min / Max, right-click to
  modulate, live rings) shown on hover. The old plain knobs stay hidden but built (layout unchanged). Not done: the Vital-style
  per-source amount knobs under every knob (shown by the owner as a possible general solution; he asked only for these two).
  Tests: `mmfx_render` "sediment pan" (a one-sided pan stays on its side), `ui_4_range(_hover).png`.

- v1.7: **Wave editor**: plain drag before slicing = scrub the playhead (`SamplePlayer::requestSeek`, free clock only; Play starts from the last seek, `startPpq_`),
  Ctrl + drag = selection box, double-click = jump the playhead. Sliced + plain drag still moves a slice. **Loop bar** snaps to the Grid
  quantize (state property `loopSnap`, default on; Alt while dragging = free); right-click the bar: Snap to grid / **Crop to loop**
  (`GrimoireProcessor::cropToLoop`, undoable `SampleAction`, WAV in Documents\Recursive\Crops, keeps its share of the beats). No separate
  sample start/end markers (the loop already trims; asked the owner about phraseFlow-style ones). **Hitpoints**: Sensitivity is now a level
  threshold relative to the loudest point (0 = within 6 dB, 1 = down to -54 dB) plus the tuned onset rise eased a little (`SamplePlayer::hitCuts`).
  **Sediment Pan big dial** moved only Min: the pan Min param is 0..1 (not negative like pitch), fixed in `RangeCell::setBoth`.
  **Resampler**: second button = **Clear** (`RetroRecorder::requestClear`, keeps running); highlight bug fixed (the whole capture was highlighted so a
  plain drag started a drag-out); plain drag = pre-listen only while pressed (`GrimoireProcessor::startScrub/stopScrub`, reads `capture_`), leaving the
  strip with it starts the drag-out; Ctrl + drag highlights; Ctrl + scroll zoom, Shift + scroll scrolls (`viewA/viewB`). `rs_src` = Output / Input(hidden,
  = Output) / **Sampler only** (dry sampler before the mix) / **Wet** (chain output minus the dry input delayed by the chain latency); the menu shows
  item ids 1..3 for values 0, 2, 3. **Modulation bypass**: new param `mm<r>_byp` per matrix row (right-click a knob > Bypass Mod N / all). **Several sources
  on one knob**: hovering it shows `ModAmountStrip` (GrimoireView::updateAmountStrip): one small amount knob per source in the slot colours (bound to `mm<r>_amt`).

## Rules that must not be broken
- **Never show Mutable Instruments product names** (Warps, Rings, Beads…) in the UI or parameter names. Keep the
  MIT copyright notice in `third_party/mi/MI_LICENSE.txt` and the README credits.
- **Never copy code from Livecut / LiveCut** (it's GPL). Sediment is our own implementation inspired by it.
- **No memory allocation, locks or file access on the audio thread.** Anti-click fades on every switch.
- The `core/` library stays **JUCE-free** (portable C++), so it can be reused in Sourcerer and on hardware.
- Parameter IDs (`drv_*`, `flt_*`, `wrp_*`, `rng_*`, `sed_*`, `smp_*`, `in_*`) must not be renamed, or saved DAW
  sessions break. Add new parameters freely. Choice lists (scales, note modes) may only grow at the end.
- Latency must stay constant whatever the order or bypass state (the chain reports it to the DAW).
- **Every standalone has ASIO on Windows. Always, no matter what** (owner's rule for every audio tool we make):
  `JUCE_ASIO=1` with a JUCE that ships the ASIO headers (8.0.17-security or newer).

## Project layout
- `core/`: DSP. `chain.*` (order, bypass, mix, latency alignment, per-slot tempo-position shift), `modules/`,
  `sampler/` (slice player), and `common/` (resampler/RateAdapter, oversampler, ScopeTap, trigger/scales).
- `third_party/mi/`: the Warps/Rings/stmlib sources (compiled with `TEST` defined).
- `plugin/`: JUCE plugin. `Params.h` (parameter pages + tooltips), `PluginProcessor.*` (params, sample loading,
  slices, undo), `PluginEditor.*` (the view is laid out at 1000×880 and scaled; window resizable 60–300%),
  `SamplerPage.*`, `Visualizers.*`, `Theme.h`.
- `tools/render.cpp`: **offline audio test**. Renders WAVs through every module and reports peak / RMS / NaN /
  CPU / latency. Run it after any DSP change. `mmfx_render sampler` tests the slicer (identity at the loop's own
  tempo must be exact: "diff vs original -31 dB" is only the loop wrap), stretch modes and note modes.
- `tools/plugin_test/`: headless app `RecursiveTest`: audio/MIDI, sample player, undo, slice export, state
  save/restore, and PNG screenshots of every page incl. the sampler (`ui_0..5.png`). Enable with
  `-DMMFX_BUILD_PLUGIN_TEST=ON`.
- `.github/workflows/build.yml`: GitHub Actions build for Windows, macOS (universal VST3 + AU + Standalone) and Linux (VST3 + Standalone + offline audio test). Mac/Linux are built only there (can't be tested on this PC).

## Building on this PC (Windows)
- Needs Visual Studio with *Desktop development with C++* and *C++ Clang tools for Windows*, plus CMake and Git.
- Configure: `cmake -B build -A x64 -T ClangCL` (ClangCL is **required**, because the Mutable code uses
  variable-length arrays). **Never pin a Visual Studio version** (no `-G "Visual Studio 17 2022"`).
- Build: `cmake --build build --config Release --target Recursive_VST3 Recursive_Standalone mmfx_render`
- Results land in `build/plugin/Recursive_artefacts/Release/`. To test in the DAW, copy `Recursive.vst3` to
  `C:\Program Files\Common Files\VST3` (ask the owner to approve the admin prompt), then rescan. The old
  `Grimoire.vst3` there can be deleted (same plugin id).

## Open items / next steps
000. v1.0 (9 Dec 2026) awaiting the owner's test: two products ("Recursive Sampler" instrument + "Recursive" effect), tempo detection on real loops,
   REC tempo in the DAW, right-click modulation, mod pause on stop, recent folders. Instrument hosting: check the DAW
   lets the instrument receive audio (input bus) for Live input.
00. v0.9 (8 Dec 2026) awaiting the owner's test: modulation sidebar (all 7 types, matrix, rings), Morphic Square /
   Wavetable, REC into the sampler (synced start/stop), Settings menu (size, load last state), edge lines gone,
   Ctrl+drag loop, Clear slices, normalize view, new loop speeds.
0. v0.8 (Dec 2026) awaiting the owner's test: grid selection before slicing, size-keeping moves, loop bar dragging
   while playing, Own sync, space bar, standalone without title bar (Settings menu, minimise, close, dragging),
   resampler stopping on the bar, Erosion envelope.
1. Owner is testing v0.6 (sampler, undo, new names, new look, scales/note modes) together with Sourcerer.
   Watch for: sampler staying on the beat in their DAW, slice drag-out into their DAW, Elastic/Granular quality,
   clicks at slice edges, undo inside their DAW (some DAWs grab Ctrl+Z: the header buttons always work).
2. Window size fix (v0.5) still awaiting owner confirmation in standalone + DAW.
3. Mac and Linux builds were switched on in CI with v0.7: check they pass on GitHub. Mac plugins are unsigned (Gatekeeper may need right-click > Open, or xattr -cr).
4. Later: integrate Recursive into Sourcerer (master insert first, then per-row sends). See Sourcerer's PLAN.md.
   The sampler engine in `core/sampler` is reusable there.

## Working style
- Small, safe steps. After each working step, tell the owner what to commit in GitHub Desktop (summary text)
  so they can always roll back.
- Before big changes in sound or behaviour, explain the plan in 2–3 plain sentences, then do it.
