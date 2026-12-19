# Recursive

A multi-module effects plugin (VST3 / AU / Standalone) with five modules you can put in any order:

| Module | Type | What it does |
|---|---|---|
| **Erosion** | Drive | Tube, Tape, Hard Clip, Wavefold, Bitcrush and Decimate, with Character, Tone and Output controls. |
| **Magma** | Filter | 5 models (MS-20, Polivoks, Ladder, Diode, Comb) × 4 modes (low-pass, band-pass, high-pass, notch), plus an envelope follower with threshold and release. |
| **Morphic** | Cross-modulation | Modulates your sound with an internal oscillator (playable via MIDI) or a sidechain: ring mod, fold, XOR, vocoder… |
| **Plangent** | Resonator | Turns your sound into strings, bells and plates. Can also be played as a MIDI synth voice (Exciter = Internal). |
| **Sediment** | Glitch slicer | Tempo-synced beat slicer: Stutter, Warp (rolls) and Pusher (fills) styles, with per-cut volume/pan/pitch, crush and comb. |
| **Sampler** | Sample player / slicer | Load a loop (or drop it on the window): it is sliced at its hits or on a grid and plays in sync with your DAW. Rearrange (drag or Shuffle), reverse, repitch (manual or generative, in a scale), time-stretch (Tape / Granular / Elastic), beat-repeat and thin out (Density) the slices, and drag any slice out into your DAW. Use it as the input, mixed with the input, or as the sidechain.

Each module page has live visuals: a transfer curve and scope (Erosion), a spectrum with the filter curve (Magma),
a scope and spectrum (Morphic, Plangent), and for Sediment the phrase/cut display plus a 6-second waveform history. Each card also shows an output meter.

## Using it
- **Reorder:** drag a module card onto another, or use the `<` `>` buttons. **Default order** resets the chain.
- **Swap a module:** click the module's name on its card and pick another type. Any slot can hold any module, so you can run 5 Morphics, or 2 Magmas and 3 Erosions. Each copy has its own knobs. Undo works.
- **User scales:** pick User 1 or User 2 in Morphic or Plangent's Scale menu, then click **Notes** next to it and click keys to choose the notes (C = the Root note). Both user scales are shared by every module and the sampler, and saved with your project.
- **Tempo (bottom bar):** shows the tempo. Double-click to type a new one, or scroll / drag up and down (hold Shift for fine steps). Changing it sets the sampler to Free. Synced modulators follow this tempo in the standalone, even with live input.
- **Morphic FM waves:** FM, FM Stack, FM Bell and FM Duo. In Synth mode the Algorithm knob picks the FM type: left = exponential, middle = linear, right = through-zero.
- **Morphic Algorithm knob in Synth mode:** besides the FM types it does a job on other waves too: Sub (Square), Mix (Supersaw), Symmetry (Fold), Width (Formant), Odd / Even (Harmonics), Voicing (Chord) and PD Saw / Pulse / Reso (Phase Dist). The knob's label shows what it does.
- **Step Mod Random:** the Random button next to Slope amt fills the steps (Free, Walk, Gates or Melodic).
- **Magma Envelope (ADSR):** Attack, Decay, Sustain, Release and Env Amount move the cutoff on every MIDI note (with no MIDI, on every audio hit). Quick acid: low cutoff, high resonance, Sustain 0, short Decay, Env Amount up. The envelope follower's three knobs sit under their own heading.
- **Magma Resonance:** the filters only whistle on their own (self-oscillate) at 100%; everything below rings but stays silent with no input.
- **Wave editor:** drag on the waveform = move the playhead, double-click = jump there, Ctrl + drag = select. The loop bar snaps to the Grid; right-click it for Snap on/off and **Crop to loop** (keeps only the loop part).
- **Resampler:** the second button is now **Clear** (empties it while it keeps recording). Press and drag on the captured audio to listen (only while held), Ctrl + drag to highlight, Ctrl + scroll to zoom, Shift + scroll to move. It can record the output, the sampler alone, or only what the modules add (wet).
- **Modulation:** right-click a knob to bypass a modulation. A knob with two or more sources shows one small amount knob per source (in each Mod's colour) when you hover it.
- **Sediment Pitch and Pan Spread have a Min and a Max:** each cut lands anywhere between the two. Pitch: Min goes down from the centre (0 to -24 st), Max up (0 to +24 st). Pan Spread: Min = how far left, Max = how far right. The round knob shows the range as two arcs from the top centre (Min to the left, Max to the right), and dragging it moves both ends together. Hover it to get two small knobs, one for each end; right-click either to modulate it.
- **Note retrig (modulators):** off (the default) = MIDI notes leave the LFO / AD / Shape / Step running, free or in tempo. On = every note restarts the cycle (in tempo when synced). A one-shot Shape is always played by notes.
- **LED** on each card switches the module on/off. The bar under it is that module's **dry/wet mix**.
- Click a card to see its controls. Double-click a knob to reset it.
- **MIDI** (optional): route a MIDI track to the plugin. Morphic and Plangent follow the notes (toggle **MIDI Pitch**). Sediment follows your DAW's tempo and bar position (in standalone it uses its Free BPM knob) (**MIDI = Seed**).
- **Sidechain** (optional): set Morphic's Carrier to *Sidechain* and route another track into the plugin's sidechain input.
- The plugin reports its latency (about 6 ms) to your DAW, which compensates for it automatically.
- **Key commands:** *Settings > My commands...* lists every command with its keys. Search by name, category or key;
  click a command, then **Assign** and press the keys you want (if they're taken you can swap or cancel). Your keys are
  saved for you in every project. **Export...** writes them to an `.xml` file (keep it for a new computer), **Import...**
  reads it back (the same file format as Sourceweaver). Defaults: Space play/stop, Ctrl+Z / Ctrl+Y undo/redo,
  1-5 show a module, Shift+1-5 switch it on/off, S sampler, M modulation, H / G slice, = - 0 zoom, T tap tempo, Ctrl+K My commands.

## Building (no programming needed)
See **GITHUB_DESKTOP_GUIDE.md** for step-by-step instructions with GitHub Desktop. In short:
1. Publish this folder to GitHub.
2. Open the **Actions** tab. The *Build* workflow runs by itself. Wait for the green tick (about 15–25 minutes).
3. Open the finished run and download **Recursive-Windows**, **Recursive-macOS** or **Recursive-Linux** at the bottom of the page.
4. Copy `Recursive.vst3` to your plugin folder:
   - Windows: `C:\Program Files\Common Files\VST3`
   - macOS: `~/Library/Audio/Plug-Ins/VST3` (and `Recursive.component` to `~/Library/Audio/Plug-Ins/Components`)
   - Linux: `~/.vst3`
5. On macOS the plugin isn't signed. If your DAW blocks it, run this once in Terminal:
   `xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/Recursive.vst3`

### Manual build (Linux)
```
sudo apt install cmake g++ libasound2-dev libfreetype6-dev libfontconfig1-dev libx11-dev \
  libxcomposite-dev libxcursor-dev libxext-dev libxinerama-dev libxrandr-dev libxrender-dev
cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j4
```
Windows must be built with ClangCL (`-T ClangCL`), because the Mutable Instruments code needs it.

## Project layout
- `core/`: all the DSP in plain C++, with no plugin framework. It can be reused in the bigger plugin or on hardware.
  - `common/`: resampling (each Mutable engine runs at its original sample rate), oversampling and delay helpers
  - `modules/`: Erosion (drive.*), Magma (filter.*), and Morphic / Plangent / Sediment (mi_modules.h, *_module.cpp)
  - `chain.*`: ordering, on/off, dry/wet and latency alignment
- `plugin/`: the JUCE plugin (parameters + UI)
- `plugin/Visualizers.*`: the scopes, spectrum, curve and history displays
- `tools/render.cpp`: offline test that renders WAV files through every module
- `third_party/mi/`: Mutable Instruments source code (MIT licence, © Emilie Gillet)

## Credits & licences
Morphic and Plangent are built on open-source DSP code by Emilie Gillet (MIT licence, see
`third_party/mi/MI_LICENSE.txt`). That licence requires keeping the copyright notice, which is why it's credited here.
Sediment is an original implementation inspired by Livecut (Remy Muller) and Nick Collins' BBCut cutting
algorithms. It contains no code from those projects.
The plugin and its interface don't use the original product names, and the plugin isn't affiliated with the original makers.
