# Plan and architecture

Written in Phase 0 (16/12/2026), updated for the hybrid direction (17/12/2026, `docs/DIRECTION.md`).

## 1. Tools on the Mac (measured in Phase 0)
| Item | State |
|---|---|
| Chip and RAM | M3 Pro, 18 GB |
| Compiler | Apple clang 17 (Command Line Tools), no full Xcode |
| CMake, Ninja, pluginval | Installed in Phase 0 (pluginval in `tools/bin/`) |
| auval | `/usr/bin/auval` |
| clang-tidy | Not installed; ask if the audio thread needs it |
| Python | `.venv` with Python 3.12, numpy, scipy, soundfile, pytest |
| JUCE | 8.0.18-security, pinned |

## 2. Sources (measured)
Detail and licences in `SOURCES.md`.
- **Salamander family (Yamaha C5 grand, CC BY 3.0).** 48 kHz / 24-bit, 16 layers, a root every minor third. Clean (noise -72 to -95 dBFS). Uncorrected tuning (stretch of a grand). Partial phase inversion between the two mics on several notes (up to 9 dB lost in mono). Accurate is the faithful remaster; Noct is the softest of its four soundbanks.
- **Pleyel Felt (Pianobook).** A real felt upright, 2 layers, a root every 7 semitones, noisier and uneven in level. Licence does not clearly allow use inside a plugin.
- **VCSL (CC0).** Hand chimes, glasses and vibraphone are good raw material for bells and glass; no useful flutes or voices.
- **VocalSet (CC BY 4.0).** The only clean female voice source found. Pending download.
- **Ney / flute.** No free multisampled ney with a clear licence. Plan: bansuri plus modelling; buying only after listening.

## 3. Architecture in plain language
Three programs share one engine:
1. **`engine/` (the sound engine).** Plain C++20. Takes notes, returns audio. Knows nothing about windows.
2. **`plugin/` (what FL Studio opens).** JUCE wraps the engine as VST3, AU and Standalone, saves state and draws the UI.
3. **`render/` (the listening machine).** Preset + MIDI to WAV with the same engine, and it prints CPU, RAM and load time. What is approved in a WAV is what plays in FL.

Plus **`tools/`**, offline Python that measures and prepares recordings before they reach the plugin, runs the gates and builds listening kits.

### Hybrid engine
- **Synthesized layers** for what synthesis does well and cheaply: piano body (modal synthesis with measured inharmonicity and a felt lowpass), halo (slow, detuned harmonics), glass (bright detuned partials), air (filtered noise at the note's harmonics). Pads, bells, keys and textures will be synthesized too.
- **Recordings** only where synthesis falls short: soft piano, flute and solo female voice, or elsewhere only if clearly better. Each one is shaped (felt filter, EQ, layers) until it sounds like Ekaterina.
- **One small shared library** of lossless FLAC with no duplicates. Loaded into RAM as 16-bit, normalized per zone, mono where the stereo was broken, shared between all plugin instances in the same process.
- **Tuning:** one curve for every layer (exact up to C5, at most +8 cents above).
- **Effects:** EQ, a Tone filter and an 8-line FDN reverb with modulated taps and allpass diffusion. Skipped entirely in silence.

### Real-time rules
The audio thread never allocates, never waits on a lock and never reads the disk. Presets load on another thread; the swap happens only once every voice is silent. In silence the engine returns zeros without processing, and with the window closed nothing is drawn.

## 4. Limits (DIRECTION.md)
| Item | Target | Maximum |
|---|---|---|
| Install size | 150 MB | 250 MB |
| RAM per preset | 150 MB or less | |
| CPU, 8-note chords with long tails, 48 kHz, 256 samples | 8% of one core | 12% |
| CPU in silence | almost 0% | |
| Preset load | under 0.5 s | |

## 5. Phases
| Phase | Output |
|---|---|
| 1 (approved) | Minimal real plugin: sampler piano, universal, signed, validated |
| 2 | Sound lab. Part 1: soft piano (A synth / B recording / C hybrid). Then ambient piano, trap bell, pad, flute, female voice, one at a time, each approved by ear |
| 3 | Full engine, macros, presets, state, tests; re-render proving approved sounds did not change |
| 4 | UI: Play and Edit pages, central live vector visual, Bend Range in settings |
| 5 | The 40 presets in batches with listening kits |
| 6 | Level matching, CPU, guide, backup |
