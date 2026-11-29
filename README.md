# Strata FX

A multi-module effects plugin (VST3 / AU / Standalone) with five modules you can put in any order:

| Module | Type | What it does |
|---|---|---|
| **Magma** | Drive | Tube, Tape, Hard Clip, Wavefold, Bitcrush and Decimate, with Character, Tone and Output controls. |
| **Erosion** | Filter | MS-20 style (LP / HP, screams when driven) or Polivoks style (LP / BP, gritty clipping), plus an envelope follower. |
| **Metamorph** | Cross-modulation | Modulates your sound with an internal oscillator (playable via MIDI) or a sidechain: ring mod, fold, XOR, vocoder… |
| **Crystal** | Resonator | Turns your sound into strings, bells and plates. Can also be played as a MIDI synth voice (Exciter = Internal). |
| **Sediment** | Granular | Granular texture processor with reverb. |

Each module page has live visuals: a transfer curve and scope (Magma), a spectrum with the filter curve (Erosion),
a scope and spectrum (Metamorph, Crystal), and a 6-second waveform history (Sediment). Each card also shows an output meter.

## Using it
- **Reorder:** drag a module card onto another, or use the `<` `>` buttons. **Default order** resets the chain.
- **LED** on each card switches the module on/off. The bar under it is that module's **dry/wet mix**.
- Click a card to see its controls. Double-click a knob to reset it.
- **MIDI** (optional): route a MIDI track to the plugin. Metamorph and Crystal follow the notes (toggle **MIDI Pitch**). Sediment can use notes as seed gates (**MIDI = Seed**).
- **Sidechain** (optional): set Metamorph's Carrier to *Sidechain* and route another track into the plugin's sidechain input.
- The plugin reports its latency (about 9 ms) to your DAW, which compensates for it automatically.

## Building (no programming needed)
See **GITHUB_DESKTOP_GUIDE.md** for step-by-step instructions with GitHub Desktop. In short:
1. Publish this folder to GitHub.
2. Open the **Actions** tab. The *Build* workflow runs by itself. Wait for the green tick (about 15–25 minutes).
3. Open the finished run and download **StrataFX-Windows**, **StrataFX-macOS** or **StrataFX-Linux** at the bottom of the page.
4. Copy `Strata FX.vst3` to your plugin folder:
   - Windows: `C:\Program Files\Common Files\VST3`
   - macOS: `~/Library/Audio/Plug-Ins/VST3` (and `Strata FX.component` to `~/Library/Audio/Plug-Ins/Components`)
   - Linux: `~/.vst3`
5. On macOS the plugin isn't signed. If your DAW blocks it, run this once in Terminal:
   `xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/Strata\ FX.vst3`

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
  - `modules/`: Magma (drive.*), Erosion (filter.*), and Metamorph / Crystal / Sediment (mi_modules.h, *_module.cpp)
  - `chain.*`: ordering, on/off, dry/wet and latency alignment
- `plugin/`: the JUCE plugin (parameters + UI)
- `plugin/Visualizers.*`: the scopes, spectrum, curve and history displays
- `tools/render.cpp`: offline test that renders WAV files through every module
- `third_party/mi/`: Mutable Instruments source code (MIT licence, © Emilie Gillet)

## Credits & licences
Metamorph, Crystal and Sediment are built on open-source DSP code by Emilie Gillet (MIT licence, see
`third_party/mi/MI_LICENSE.txt`). That licence requires keeping the copyright notice, which is why it's credited here.
The plugin itself and its interface don't use the original product names, and the plugin isn't affiliated with the original manufacturer.
