# Ekaterina

VST3 + AU + Standalone instrument for FL Studio on Mac, for melodic trap, dark trap and ambient. Hybrid engine: a few shaped recordings plus synthesized layers. 181 sounds in six families: 27 Keys, 30 Pads, 29 Bells, 30 Synths, 5 Bass and 60 Duets, which play two of the others at once (the map is `docs/SOUNDMAP.md`).
Source of truth: `docs/DIRECTION.md` (17/12/2026), which overrides `docs/BRIEF.md` where they differ. The 40 presets both mention became 30 on 21/12/2026. Architecture: `docs/PLAN.md`. Sound reference: `docs/OVO40.md`. Effects design and their quality bar: `docs/EFFECTS.md`.

## At the start of every session
1. Read `CLAUDE.md`, `PROGRESS.md` and `TASTE.md`.
2. Before designing any sound, read `TASTE.md` again.

## Working rules
0. One-shot mode (Enrique, 21/12/2026): no listening rounds or stops in between; he reviews the finished result. The phase rules below apply again only if he asks for them.
1. Work in phases. At every STOP, wait for an answer. Never start the next phase alone.
2. Claude cannot hear. Never say something sounds good. Report what was measured, what changed and what to listen for.
3. Measurements prove something is broken, never that it is good. Only Enrique's ears approve a sound.
4. Vague feedback ("too synthy", "cheap", "thin"): turn it into 2 or 3 technical causes and render one fix per cause as A/B/C.
5. If a sound fails three rounds, rebuild it another way and say so.
6. Write likes and rejections into `TASTE.md`. That file is private: it stays on Enrique's Mac, out of git, and is never published. Keep `CLAUDE.md`, `PROGRESS.md` and `TASTE.md` current.
7. If a limit hurts the sound, do not hide it: say what doing it right costs and let Enrique decide.
8. At every STOP, include a table of install size, RAM, CPU playing, CPU in silence and load time, compared with the last phase.
9. Everything in English: plugin text, code, tests, commits, docs, kits. Parameter IDs are frozen.
10. git: one commit per working step on the phase branch; tag each approved phase (`fase-N`). Large samples stay out of git (`samples/`).
11. Ask before installing system software, using `sudo` or downloading more than 200 MB. Group the questions.
12. No placeholders, fake controls or "coming soon". Report failures honestly, including weak tests.

## Commands
- Build: `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build`
- Tests: `./build/tests/engine/ekaterina_engine_tests [share/shares]` (`1/5` to `5/5` at the same time are the whole suite in a fifth of the time), `./build/tests/plugin/ekaterina_plugin_tests_artefacts/Release/ekaterina_plugin_tests` (parts `core`, `new`, `studio`, `eq`, `projects`, `samples`, `themes`, `motion`, or everything; it reads the installed presets, or a copy of that folder set through `CFFIXED_USER_HOME`; an open FL Studio with an older build rejects newer presets, so install with it closed) and `.venv/bin/python -m pytest -q tests`
- Approved sounds: `.venv/bin/python -I tools/references.py` fails if a render of an approved sound changes; `--write` only after Enrique approves the change
- Lint: `uvx ruff@0.17.7 check --no-cache --quiet .`
- Prepare the soft piano (Accurate, phase-aligned mid/side): `.venv/bin/python -I tools/prepare_piano.py --origin samples/raw/accurate/48khz24bit --sfz samples/raw/accurate/sfz_minimum/Accurate-SalamanderGrandPiano_flat.Recommended.sfz --layers 1,4,8,12 --stereo aligned --side-decimation 2 --name "Accurate soft, aligned mid/side" --credit "Accurate-Salamander V6.3" --out samples/built/accurate_ms` (`--stereo mono` for one channel per note, `--bits 24` for a reference)
- Build the studio instruments and spaces: `VECLIB_MAXIMUM_THREADS=1 OPENBLAS_NUM_THREADS=1 .venv/bin/python -I tools/studio.py [--only NAME ...]` (writes `samples/built/studio_*` and `samples/built/spaces`)
- Build the women's choirs from VocalSet, and the strings, horns, glasses, metal and upright from VCSL and VSCO 2: `VECLIB_MAXIMUM_THREADS=1 OPENBLAS_NUM_THREADS=1 .venv/bin/python -I tools/choir.py` and the same with `tools/recorded.py [--only NAME ...]`
- Prepare the dark piano: as the soft piano, from `samples/raw/noct` (`Noct-SalamanderGrandPiano_flat.sfz`) to `samples/built/noct_ms`
- Write how much later each velocity layer sounds than the next (`prepare_piano.py` already does it): `.venv/bin/python -I tools/align_layers.py samples/built/accurate_ms ...`
- Build the voices of the Samples page (needs VocalSet in `samples/raw/vocalset`): `.venv/bin/python -I tools/vocals.py [--only NAME ...]` (writes `samples/built/voices`)
- Build the spoken voices: `.venv/bin/python -I tools/phrases.py [--cut samples/raw/speech] [--only NAME ...]` (`tools/phrases.json` lists every phrase with its source and rights; `--cut` needs the recordings downloaded again from those addresses)
- Build the author reverbs: `.venv/bin/python -I tools/spaces.py [--only NAME ...]` (recipes in `tools/spaces.json`), measure them: `tools/space_catalog.py`
- Play or describe a voice: `build/render/ekaterina_vocal_artefacts/Release/ekaterina_vocal <kit folder | audio file> (--describe | --out o.wav --note 60,0,1 --set vocalFormant=5)`
- Render: `build/render/ekaterina_render_artefacts/Release/ekaterina_render --preset <json> --midi <mid> --out <wav> [--samples samples/built] [--rate 48000] [--block 256] [--sample-format int16|float32] [--dry] [--set parameter=value ...] [--space ir.flac] [--presets folder]` (plays the preset's `blend` partner, looked up in that folder, and its `spaceType`)
- Gates: `.venv/bin/python -I tools/gates.py --render <ekaterina_render> --preset "presets/Soft Piano.json" --samples samples/built --out build/gates/soft`
- Reverb probe (ringing, echo density, decay per band): `.venv/bin/python -I tools/reverb_probe.py --render <ekaterina_render> --preset <json> --samples samples/built --out build/ir.wav` (the renderer's `--impulse-response` writes the wet impulse response)
- Space probe (band balance, width, mono lows, repeating movement): `.venv/bin/python -I tools/space_probe.py --render <ekaterina_render> --samples samples/built --preset <json> [--notes 73]`
- Listening kit: `.venv/bin/python -I tools/listening_kit.py --config listening/round-03/kit.json --renderer <ekaterina_render> --samples samples/built --kit listening/round-03` (a candidate may name its own `renderer`, used to replay an earlier round exactly)
- Install and validate: `scripts/install.sh && scripts/validate.sh`
- UI screenshots: `./build/tools/capture/ekaterina_capture_artefacts/Release/ekaterina_capture build/captures [preset ...]` (idle, playing and effects for each preset; every page for the first one)
- Catalogue (loudness, peak, CPU, range, tuning, crest, what drive takes, tail, attack, movement, width, clicks, nearest neighbours, a spectrogram per sound): `.venv/bin/python -I tools/catalog.py [--only NAME ...] [--match] [--folder candidates] [--pictures folder] [--save prints.json] [--against prints.json]`; each family plays its own phrase; `--match` levels every preset that is not locked to -30 LUFS, Bass to -24 dB unweighted because LUFS does not hear a sub

## Layout
- `engine/`: all DSP in C++20, no UI, no JUCE GUI, tested on its own. `loading/` reads presets and sample maps.
- `plugin/`: JUCE wrapper and UI. `Eclipse` is the animated visual (shaded on the CPU at half resolution), `Widgets` the controls, `Pages` the Sound and Motion pages, `LfoEditor` the large LFO graph, `EqPage` the EQ tab, `Steps` the values each knob stops at, `Samples` the Samples page, `Theme` the colours of the window, `Settings` the panel that chooses them, `Editor` the layout (fixed 1180x790 canvas, scaled), `UserSounds` imports dropped audio, spaces and voices.
- `render/`: CLI that renders preset + MIDI to WAV with the same engine and prints CPU, RAM and load time.
- `tools/`: offline Python (analysis, sample preparation, gates, loudness, listening kits). Environment in `.venv` (uv, Python 3.12).
- `approved/`: locked renders of approved sounds and their list (`approved.json`). `references/` is Enrique's own audio for measuring, out of git.
- `presets/`: 181 shipped presets, and four hidden ones (`"hidden": true`: Dust Sampler, Smoked Wurli, Worn Cassette, Lost Signal) that only old songs and blends reach, with `category` and `description`; Soft Piano, Ambient Piano, Warm Pad and Glass Pad are approved and locked; `presets/lab/` holds comparison presets that are not installed.
- `samples/`: `raw/` (one folder per source), `inbox/`, `downloads/`, `built/` (prepared sets). Out of git.
- `listening/round-XX/`: listening kits (WAVs out of git).

## Current technical decisions
- Name **Ekaterina**, frozen. Plugin IDs never change: manufacturer `Ektr`, plugin `Ek01`, bundle `com.ekaterina.instrumento`, AU type `aumu`.
- Parameter IDs (frozen since 17/12/2026): `volume`, `tone`, `attack`, `release`, `dynamics`, `bendRange`. Phase 1 projects lose their knob values (one-time rename).
- Parameters added 21/12/2026, frozen too: `drive`, `driveTone`, `lofi`, `lofiGrit`, `tape`, `tapeAge`, `chorus`, `chorusRate`, `echo`, `echoTime`, `echoRepeats`, `space`, `spaceLength`, `pump`, `pumpRate`, `air`, `width`. At their defaults they do nothing. `space` and `spaceLength` replace the preset's reverb mix and decay; the loader fills them from the patch when the preset does not name them.
- Second one-shot parameters (21/12/2026), frozen too: 78 "extra" ones in `engine/Modulation.h` (`enum class Extra`), 102 in total. **Neutral by default:** every one of them leaves the 30 sounds bit-identical until somebody moves it.
- Modulation (`engine/Modulator.cpp`): 12 routes stored as parameters (source, target, amount), evaluated every 32 samples; the wheel and pressure vibrato has its own 5 Hz sine (`vibratoByWheel`, `vibratoByPressure`), so LFO 1 can open at 1 Hz; songs from before keep `lfo1ByWheel`; per voice for voice targets, newest voice for global knobs. The UI reads live values through `shownOffset` and `shownSource`. A knob names above its label its newest source and how many more (`movedBy`); Air shows Wheel from the start because of the default route. Messages show on every page: in the name plate on Play, in the wave panel on Samples and in the line under the stage on the rest.
- Samples page (22/12/2026, `engine/Vocal.h`): `VocalPlayer` is separate from the engine's voices and joins its effects through `Engine::setInsert`, so the 30 sounds stay bit-identical. Its 17 parameters (`vocalOn` and the other `vocal...`) are frozen and live in `vocalDescriptions`, not in `parameterDescriptions`: presets never touch them. A recording is marked pulse by pulse (YIN, then the best match near each next pulse) and every pulse is played as a grain: spacing gives the note, the grain's own speed gives the formant, the read position gives the time.
- Voices are folders with `voice.flac` and `map.json`; shipped ones in `Samples/voices`, the user's in `User/Voices` (a project stores the name, not the audio). A cut with several notes has C5 as its root, so that key plays it as sung. Scale "As sung" keeps each cut's note.
- Spoken voices (25/12/2026): `"kind": "Spoken"` in `map.json`, 15 voices of 10 whole phrases, one per key from C5. Choosing one turns on Slices and Play whole, and leaving it brings back how the last singer was played (`sungSettings`, saved in the project). `vocalFit` makes a phrase last whole half bars. A phrase is dragged out as a WAV with the effects and its whole tail (`bouncePhrase`). The first word sounds within 45 ms of the key.
- Chops: `makeChop` is a pure function of kit, bank, seed, density, key and scale, shared by the player, the drawing and `bounceChop`, which renders two bars twice offline and keeps the second pass so the WAV loops with its tails. It leaves out Blend and the sound itself: only the voice and the effects. The player walks the pattern by the host's position: it counts steps one by one, so each sounds once even if Swing or the tempo moves, and a jump of more than 0.12 steps (loop, count-in, seek) starts again there.
- Studio layer: five sets computed by `tools/studio.py` (tine, reed, pipe, strings, voices) with two takes per note, loaded only when `studio` is first raised. Spaces: computed impulse responses, or a dropped recording, through a two-stage FFT convolver (256-sample wet delay).
- Author reverbs (25/12/2026, `docs/SPACES.md`): 25 computed places chosen by `spacePlace` (0 none), which wins over `spaceType`; their order is frozen. Choosing one sets its natural length. A place keeps its level at every sample rate; the five recorded types and dropped recordings are 3 dB louder in Studio HQ, as finished songs have them, and end at 6.9 s there (`SpaceKernel::firstLongest`). `spacePlace` 0 leaves everything as before.
- Synth layer (24/12/2026, `engine/Synth.h`): three oscillators from band-limited tables (sine, triangle, saw, pulse as two saws), up to five unison voices each, drift, a 24 dB ladder solved without delay, two contour envelopes, mono sub, vowels, late vibrato. With `legato` and Mono, tied notes slide on the same voice. The tables are built in the engine's constructor, never in the audio thread. Its level is `layerSynth`, the last parameter of the list.
- A held recording (choirs, strings, horns, glasses) opens and closes with `sample.attack` and `sample.release`; at 0 the knobs rule, as before.
- Two oscillators or layers on the same pitch at a similar level cancel differently on every key and every hit: let one lead, or lock them with `synth.freePhase` 0 and `unison` 1. `catalog.py` plays only Cs, so it does not see it: play every semitone and repeat a note (24/12/2026).
- Studio sources, in this frozen order: Tine, Reed, Pipe, Strings, Voices, Choir, Orchestra, Glass.
- Blend (`engine/Blend.h`, shared with the renderer): a second `Engine` plays another preset with its own effects, joined by a final limiter. Studio quality runs the engine at twice the rate with a 127-tap decimator (31 samples of latency), always or only on export. New instances open with it always on (Enrique, 23/12/2026); it doubles the CPU (Soft Piano, 8 notes: 4.5 to 9.6 % of a core). A saved song keeps the choice it was saved with.
- Live effects (`engine/Effects.h`): drive, lo-fi, Tone, air, tape, chorus, echo, reverb, pump, width. Echo and pump follow the host tempo. The lo-fi never retunes a running filter: it crossfades to a fresh one, because moving the elliptic filter's coefficients while it ran blew up to 4e7. A peak limiter holds the output at -1 dBFS; below that it does not touch the signal.
- FM layer (`engine/Fm.h`): three carrier and modulator pairs, each doubled for width, index capped below Nyquist. Bells use non-integer ratios. Choirs are the pad oscillators through three moving formants.
- The Attack and Release knobs scale every synthesized layer relative to the preset's own values; attacks longer than the preset's grow with a gentle curve so pads never vanish. User sounds are not host programs, because hosts fix the program count at start.
- Themes (23/12/2026, `plugin/Theme.h`): Default, Rainbow, Neon, Psychedelic and Holo. A theme is one function of canvas position and time in OKLCH; every accented area is painted through `theme::ink`, `theme::at`, `theme::surface` or `theme::glow`, never with the accent directly, and Default returns the plain accent, so it is the original window. The choice, Brightness (80 % by default) and Speed (18 %) are one per computer, in `settings.json` next to `favorites.txt`, never in the project. Colours repaint the canvas 20 times a second, only while they move.
- `env1Attack` and `env2Attack` at the bottom of their range (1 ms) mean 0 ms: full level from the first sample, shown as "0 ms" and drawn as a vertical line. The range itself is frozen.
- Drawn LFOs (23/12/2026, `engine/DrawnWave.h`): up to 32 points with a bend each, one drawing per LFO, no new parameters. A drawing belongs to the fixed shape it started from and plays only while that shape is chosen; picking a shape clears it. The audio thread reads a 2048-step table averaged over 5 ms, so vertical lines do not click. Saved as `lfo1Wave` and `lfo2Wave` in projects and presets.
- Knob steps (`plugin/Steps.cpp`) act only while a knob is turned by hand; automation, presets and projects keep any value. Shift moves freely.
- Recipes (23/12/2026): a project carries the full text of its preset and of the blended one (`recipe`, `blendRecipe`), so changing or deleting a preset never changes a finished song. Choosing the preset again brings the installed version. Projects from before, or with a recipe that cannot be built, use the installed preset. Recordings are not inside the project: only their path is.
- Exports: when the host renders offline, `processBlock` first waits for the loader (`waitForSound`, 30 s at most). In real time it never waits.
- Drawing costs (23/12/2026): macOS joins every changed area into one rectangle, so two small things moving far apart repaint what is between them. The eclipse is shaded by rows (`shadeRow`, vectorised), only on the Play page, and about 10 times a second in silence. JUCE's separate-areas renderer (`JUCE_COREGRAPHICS_RENDER_WITH_MULTIPLE_PAINT_CALLS`) was tried and cost more: 40 % of a core against 25 %. Compare versions by instructions and energy, never by CPU percentage, which moves with the clock speed.
- The convolver takes its 18 MB when the first space arrives, not before.
- Half-Time (23/12/2026, `engine/HalfTime.h`): the last effect before the limiter. It plays the first half of each window (1 beat to 2 bars) at half speed, an octave down, locked to the host's beat. Two parameters, `halfTime` and `halfTimeLength`, at the end of the host's list. While the engine sleeps, `rest` keeps its place in the song.
- EQ (23/12/2026, `engine/Equalizer.h`, `plugin/EqPage.*`): eight bands (low cut, low shelf, four bells, high shelf, high cut) in its own tab, after every effect and before the volume and the limiter. Parameters `eq`, `eqLevel` and four per band, at the end of the host's list, off by default. Off or flat it returns the sound bit by bit. The filters keep the analog poles and match the analog height at the bottom, at their own frequency and at the top; cuts of a bell and shelves are the exact inverse of the boost, because that way round the match holds. Gain knobs go in decibels from +30 to -24 and then fall to silence at their last step (`eqDecibels`, and `eqKnob` for the way back; Enrique, 24/12/2026: a point at the bottom has to be muted for real); the graph uses the same scale, so its bottom edge is silence. A bell stops widening below -12 dB and a shelf below -24, so a deep cut leaves its neighbours alone. The engine and the drawing read one `EqPlan`. In a blend both engines run it with the same settings, which equals one EQ over the sum. `Scope` feeds the spectrum and writes only while the tab is open. The spectrum is always drawn over a heatmap (Enrique, 24/12/2026, like Parametric EQ 2; no selector, by his choice): the same spectrum seen from above, one glowing line per frequency, against the loudest of the last moments. No added delay.
- The window stays simple (Enrique, 23/12/2026): only LFO 1 and LFO 2 wait to be dragged. Macros are never offered (`isEverydaySource`) and no preset connects them; a song that used one still plays and shows it. Studio HQ, A/B and MPE live in Settings. Layers shows only what the sound uses and Connections only what is connected.
- A new control copies the one that already does that job: every effect is an `EffectModule` with the same button, menu and knobs, drawn and clicked by one path. Adding a second look for the same job is the mistake Enrique has corrected twice.
- The eclipse is enlarged by `Eclipse::enlarge` to the exact pixels of the screen. macOS took some 37 ms per frame to do it on a Retina display: 570 mW with the window open and silent, against 40 mW now.
- Knobs show whole words, never single letters (Enrique, 23/12/2026).
- The window says Reverb (Enrique, 23/12/2026) for what the code, the parameter IDs and the files call `space`.
- User sounds live in `~/Library/Application Support/Ekaterina/User` and the installer never touches them.
- C++20, CMake + Ninja, JUCE **8.0.18-security** pinned by tag in `external/JUCE` (out of git) and checked by CMake. Universal `arm64;x86_64`, ad hoc signing, macOS 11+.
- Tuning: exact equal temperament up to C5 (MIDI 72), linear stretch to +8 cents at MIDI 96, flat above. Every layer follows this curve, synthesized partials included. Gates measure against it.
- Note names: FL Studio convention in the UI (MIDI 60 = C5). In code and docs, MIDI numbers.
- Piano stereo: never sum L+R. Chosen in round 01: channels aligned in phase, lows below 150 Hz in mono, side narrowed until mono loss is at most 3 dB. Stored as mid at full rate plus side at half rate (side above 11 kHz measured at -73 dB median): 142 MB instead of 190, with every note at full length.
- Samples in RAM: int16 normalized per zone with TPDF dither (93 dB SNR measured), mono or stereo, read by a 16-tap sinc interpolator. One process-wide cache shares a sample set between plugin instances. Files are FLAC, checked by size and SHA-256.
- Synthesized layers: modal piano body (`PartialBank<56>`), felt lowpass fitted to the recordings' spectral centroid, halo (`PartialBank<16>`, up to 8 harmonics, width), glass, air (noise into bandpass filters), hammer noise. Halo and glass partials use each zone's measured inharmonicity (map key `inharmonicity`) so they line up with the recording; detuned pairs beat at most 0.8 Hz. Partials start at phase 0 on the note-on sample.
- Bell, pad and shimmer layers: bell modes live in the strike bank (pairs capped by `bell.beatHz`, pitch drift every 256 samples, `tailRings` keeps the tail going after release); pad is six wavetable oscillators (`PadWaves`, band-limited to 16 kHz, built once outside the audio thread) into a moving 24 dB lowpass; shimmer is twelve partials with independent swells. All movement uses `Drift` (smoothed random targets at random intervals), never an LFO.
- `stereo.monoBelowHz` removes side signal below a frequency after the reverb; `eq.presenceDb` controls 2 to 6 kHz.
- Felt filter steps aside when its cutoff would pass 18 kHz or 0.45 of the sample rate, so every sample rate sounds the same.
- Effects: EQ, Tone filter and a 16-line FDN reverb (6 input allpass diffusers per side, modulated taps up to 2 ms). `--dry` / `setEffectsBypassed` skips them for dry renders.
- Velocity: linear in dB, range 60 dB x Dynamics; equal-power crossfade between layers. The takes of a piano enter with different phase, so that crossfade can lose up to 10 dB between two layers; `sample.aligned` 1 delays the earlier take by the map's `louderLagMs` and crossfades linearly. It is 0 by default, so sounds from before 24/12/2026 stay bit-identical.
- Audio thread: no allocation, no locks, no file access. Presets load on a separate thread; the program swaps only after all voices are silent. In silence the engine returns zeros without processing.
- Plugin state: schema version (7, which adds the recipes; 6 added the drawn LFOs; 5 added the voice; 4 added the blend, the dropped space and the quality; missing Samples settings open at their defaults, with Samples off; knobs missing from an older project come from its preset) + parameters + preset name. Restoring a project loads its preset and keeps the project's own knob values; choosing a preset applies the preset's knob values. Installed presets appear to the host as programs. Old programs are freed only after the audio thread has adopted the newest one. The state stores the requested preset, even while it loads; names with a path are ignored. NaN knob values never reach the engine. Pitch bend retunes voices at most every 32 samples.

## Rules and what enforces them
| Rule | Enforced by |
|---|---|
| Approved sounds never change by accident | `tests/test_references.py` |
| The size of every family, even level, distinct, mono safe, drive within 1 dB of crest | `tests/test_catalog.py` |
| Effects bounded while every control moves | `tests/engine/tests.cpp` |
| Preset switching and project restore | `tests/plugin/main.cpp` |
| Routes safe, glide, MPE, Human, convolution exact | `tests/engine/tests.cpp` |
| Undo, A/B, save, blend, spaces, quality, restored projects | `tests/plugin/main.cpp` (`studio` and `projects` parts) |
| Voice pitch, formants, cuts, chops in key, no allocations | `tests/engine/tests.cpp` |
| Voices in projects, undo, own acapella, two-bar bounce | `tests/plugin/main.cpp` (`samples` part) |
| Voice kits even, clean at both ends, credited | `tests/test_vocals.py` |
| Spoken phrases free to use, with their source; the word starts with the key | `tests/test_phrases.py` |
| Author reverbs without ringing, flutter nor mono loss, apart from each other | `tests/test_spaces.py` |
| Studio instruments in tune, seamless, mono safe | `tests/test_studio.py` |
| Recorded sets in tune (low notes included), looped without a seam, mono safe, centred, with even strikes and without bow ticks | `tests/test_recorded.py` |
| Velocity layers of the pianos never cancel in aligned presets | `tests/engine/tests.cpp` (`testAlignedLayersNeverCancel`), `tests/test_align_layers.py` |
| Synth layer in tune, without aliasing, clicks nor allocations; legato, MPE slides | `tests/engine/tests.cpp` (`testSynth...`, `testLegatoGlide`, `testLadderSlope`) |
| Hidden sounds stay out of the lists and still open, blend and save | `tests/plugin/main.cpp` (`testRetiredSoundsStillOpen`) |
| Eight tabs, two rows, whole words | `tests/plugin/main.cpp` (`testBrowserTabs`) |
| Default is the original window, themes kept, clean edge around the eclipse, 0 ms attack drawn vertical | `tests/plugin/main.cpp` (`themes` part) |
| Drawn LFOs edited, undone, saved and restored; every knob reaches its steps and both ends | `tests/plugin/main.cpp` (`motion` part) |
| Text boxes are `TypingField`: nothing keeps the computer keyboard from the host | `tests/plugin/main.cpp` (`testComputerKeyboard`) |
| In the app, and only there, the computer keys follow FL Studio's `Layout Piano.scr` note by note (A, F and K are silent there too). Scales stay in FL Studio (Enrique, 24/12/2026) | `tests/plugin/main.cpp` (`testComputerLayout`) |
| A song keeps its sound when presets change; an export has its first note | `tests/plugin/main.cpp` (`projects` part) |
| Every effect has the same button, menus and knobs; only two sources to drag; Connections shows what is used | `tests/plugin/main.cpp` (`testSimpleWindow`) |
| Half-Time in tune, on the beat, no clicks, no allocations | `tests/engine/tests.cpp` (`testHalfTime`) |
| The EQ follows its analog curves, is drawn as it sounds, never clicks nor allocates, and is not there when off | `tests/engine/tests.cpp` (`testEqCurves`, `testEqualizer`) |
| EQ points, presets, one undo per move, songs and saved sounds | `tests/plugin/main.cpp` (`eq` part) |
| The eclipse is the same picture at every screen scale | `tests/plugin/main.cpp` (`themes` part) |
| The eclipse rests in silence and on other pages | `tests/plugin/main.cpp` (`themes` part) |
| Lint at zero (Python) | `calidad.toml` + commit hook |
| No comments in code (Python; C++ by convention) | commit hook (Python) / review (C++) |
| A test with every code change | commit hook |
| Clean-context review for large changes | commit hook |
| Declick, tuning, zero allocations, idle in silence, int16 SNR | `tests/engine/tests.cpp` |
| Mono loss at most 3 dB per note, tuning on the mid with pairs centred, real aliasing, CPU, RAM, load | `tools/gates.py` |
| No metallic ringing in the reverb | `tools/reverb_probe.py` (measured, not yet a hard gate) |
