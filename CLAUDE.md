# Ekaterina

VST3 + AU + Standalone instrument for FL Studio on Mac, for melodic trap, dark trap and ambient. Hybrid engine: a few shaped recordings plus synthesized layers. 40 excellent presets, mostly pianos.
Source of truth: `docs/DIRECTION.md` (17/12/2026), which overrides `docs/BRIEF.md` where they differ. Architecture: `docs/PLAN.md`.

## At the start of every session
1. Read `CLAUDE.md`, `PROGRESS.md` and `TASTE.md`.
2. Before designing any sound, read `TASTE.md` again.

## Working rules
1. Work in phases. At every STOP, wait for an answer. Never start the next phase alone.
2. Claude cannot hear. Never say something sounds good. Report what was measured, what changed and what to listen for.
3. Measurements prove something is broken, never that it is good. Only Enrique's ears approve a sound.
4. Vague feedback ("too synthy", "cheap", "thin"): turn it into 2 or 3 technical causes and render one fix per cause as A/B/C.
5. If a sound fails three rounds, rebuild it another way and say so.
6. Write likes and rejections into `TASTE.md`. Keep `CLAUDE.md`, `PROGRESS.md` and `TASTE.md` current.
7. If a limit hurts the sound, do not hide it: say what doing it right costs and let Enrique decide.
8. At every STOP, include a table of install size, RAM, CPU playing, CPU in silence and load time, compared with the last phase.
9. Everything in English: plugin text, code, tests, commits, docs, kits. Parameter IDs are frozen.
10. git: one commit per working step on the phase branch; tag each approved phase (`fase-N`). Large samples stay out of git (`samples/`).
11. Ask before installing system software, using `sudo` or downloading more than 200 MB. Group the questions.
12. No placeholders, fake controls or "coming soon". Report failures honestly, including weak tests.

## Commands
- Build: `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build`
- Tests: `./build/tests/engine/ekaterina_engine_tests` and `.venv/bin/python -m pytest -q tests`
- Lint: `uvx ruff@0.17.7 check --no-cache --quiet .`
- Prepare the soft piano (Noct, mono body): `.venv/bin/python -I tools/prepare_piano.py --source salamander --origin samples/raw/noct/48khz24bit --sfz samples/raw/noct/sfz_minimum/Noct-SalamanderGrandPiano_flat.sfz --layers 1,4,8,12 --stereo mono --name "Noct soft, mono" --credit "Noct-Salamander V6.3" --out samples/built/noct_mono` (`--stereo aligned` for option B, `--bits 24` for the reference; `--source pleyel --dspreset <file>` for Pleyel Felt)
- Render: `build/render/ekaterina_render_artefacts/Release/ekaterina_render --preset <json> --midi <mid> --out <wav> [--samples samples/built] [--rate 48000] [--block 256] [--sample-format int16|float32] [--dry]`
- Gates: `.venv/bin/python -I tools/gates.py --render <ekaterina_render> --preset "presets/Soft Piano.json" --samples samples/built --out build/gates/soft`
- Listening kit: `.venv/bin/python -I tools/listening_kit.py --config listening/round-01/kit.json --renderer <ekaterina_render> --samples samples/built --kit listening/round-01`
- Install and validate: `scripts/install.sh && scripts/validate.sh`
- UI screenshots: `./build/tools/capture/ekaterina_capture_artefacts/Release/ekaterina_capture build/captures`

## Layout
- `engine/`: all DSP in C++20, no UI, no JUCE GUI, tested on its own. `loading/` reads presets and sample maps.
- `plugin/`: JUCE wrapper and the temporary UI (the real UI is Phase 4).
- `render/`: CLI that renders preset + MIDI to WAV with the same engine and prints CPU, RAM and load time.
- `tools/`: offline Python (analysis, sample preparation, gates, loudness, listening kits). Environment in `.venv` (uv, Python 3.12).
- `presets/`: shipped presets (`Soft Piano.json`); `presets/lab/` holds comparison presets that are not installed.
- `samples/`: `raw/` (one folder per source), `inbox/`, `downloads/`, `built/` (prepared sets). Out of git.
- `listening/round-XX/`: listening kits (WAVs out of git).

## Current technical decisions
- Name **Ekaterina**, frozen. Plugin IDs never change: manufacturer `Ektr`, plugin `Ek01`, bundle `com.ekaterina.instrumento`, AU type `aumu`.
- Parameter IDs (frozen since 17/12/2026): `volume`, `tone`, `attack`, `release`, `dynamics`, `bendRange`. Phase 1 projects lose their knob values (one-time rename).
- C++20, CMake + Ninja, JUCE **8.0.18-security** pinned by tag in `external/JUCE` (out of git) and checked by CMake. Universal `arm64;x86_64`, ad hoc signing, macOS 11+.
- Tuning: exact equal temperament up to C5 (MIDI 72), linear stretch to +8 cents at MIDI 96, flat above. Every layer follows this curve, synthesized partials included. Gates measure against it.
- Note names: FL Studio convention in the UI (MIDI 60 = C5). In code and docs, MIDI numbers.
- Piano stereo: never sum L+R. Option A: best channel per note (running median over 5 roots) plus our own pan and width. Option B: channels aligned in phase, lows below 150 Hz in mono, side narrowed until mono loss is at most 3 dB.
- Samples in RAM: int16 normalized per zone with TPDF dither (93 dB SNR measured), mono or stereo, read by a 16-tap sinc interpolator. One process-wide cache shares a sample set between plugin instances. Files are FLAC, checked by size and SHA-256.
- Synthesized layers: modal piano body (`PartialBank<56>`) with inharmonicity measured on Noct, felt lowpass fitted to the recordings' spectral centroid, halo (`PartialBank<8>`), glass, air (noise into bandpass filters), hammer noise.
- Effects: EQ, Tone filter and an 8-line FDN reverb. `--dry` / `setEffectsBypassed` skips them for dry renders.
- Velocity: linear in dB, range 60 dB x Dynamics; equal-power crossfade between layers.
- Audio thread: no allocation, no locks, no file access. Presets load on a separate thread; the program swaps only after all voices are silent. In silence the engine returns zeros without processing.
- Plugin state: schema version (2) + parameters + preset name.

## Rules and what enforces them
| Rule | Enforced by |
|---|---|
| Lint at zero (Python) | `calidad.toml` + commit hook |
| No comments in code (Python; C++ by convention) | commit hook (Python) / review (C++) |
| A test with every code change | commit hook |
| Clean-context review for large changes | commit hook |
| Declick, tuning, zero allocations, idle in silence, int16 SNR | `tests/engine/tests.cpp` |
| Mono loss at most 3 dB per note, tuning, CPU, RAM, load | `tools/gates.py` |
