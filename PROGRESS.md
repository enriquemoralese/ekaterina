# Progress

## Moves (31/12/2026, on `main`)
- Underwater and Full Reverb along the bars of the song, in their own tab. Enrique approved the sketch and the finished page on 31/12/2026.
- Cost, 8 notes at 96 kHz, synthesized layers: 3.75 to 3.85 % of a core with both moving.
- Not checked: how it sounds, and inside FL Studio that a section plays once in SONG mode. Tested only with a simulated song.

## Phrases, spaces, synths, duets (branch `phrases-spaces-synths-duets`, on `main` since 28/12/2026)
Enrique is away and asked for the four parts in a row, without stops. He reviews at the end; nothing goes to `main` before that.
- [x] 1. Spoken bank: 150 whole phrases (conversations, interviews, radio, old films) for deep house, in the Samples page. The 14 voices of today stay. Only public domain or free licences, each phrase with its source.
- [x] 2. About 25 author reverbs, besides the five of today.
- [x] 3. 20 sounds: 10 plucks and 10 synths that do not feel like a piano. Faded Summer rebuilt, because it sounds like one.
- [x] 4. Duets: 60 sounds in their own category, two existing sounds each (`docs/SOUNDMAP.md`, third round). The existing ones are not touched. 65 built by eleven agents, five dropped by the judges.
  - Every one is at least 4.0 from any other sound, its parents included. The closest pairs, up to 4.5: Night Train and Night Pulse, Cold Light and Slow Snow, Frozen Keys and Penthouse, Night Highway and Midnight Echo, Stone Garden and Stone Floor, Blue Room and Paper Moon, Deep Field and Future Bell, Rose Garden and Rose Static, Slow Sunrise and Soft Piano.
  - Known and kept: Shoreline touches the limiter by 0.01 dB in a chord of eight hard notes; Dim Lights has a step of 3.3 dB between two neighbour notes; Rose Garden and Distant Shore are bright in long high chords; Frozen Keys and Last Train lean about 12 dB at MIDI 74 and 75, as their piano does.
- [x] Installed on the Mac on 28/12/2026 from the branch: auval and pluginval 10 pass in AU and VST3, 251 MB.
- [x] Enrique approved the merge to `main` on 28/12/2026. No new sound, phrase or reverb is locked yet.
- Authorised by him on 25/12/2026: up to 10 GB of public archive audio, deleted at the end; a local transcription program inside the project; the Duets tab and a phrases section in Samples, in the design of today.

## 101 sounds (24/12/2026, on `main` since 25/12/2026)
Goal: 27 Keys, 30 Pads, 29 Bells, 10 Synths, 5 Bass. Enrique approved the merge on 25/12/2026 after playing some of them.
- [x] Phase 1, engine and measuring. Synth layer (`engine/Synth.h`): three band-limited oscillators, up to 5 unison voices each, drift, 24 dB ladder, filter envelope, sub, vowels, legato glide. New last parameter `layerSynth`. Nine new recorded sets. `blend` and `spaceType` play in the renderer. Browser with seven tabs in two rows. Four sounds hidden (`"hidden": true`); old songs that use them still open. All sounds at -30 LUFS except the hidden ones. The 30 old sounds rendered bit-identical before the drive and gain changes (60 renders).
- [x] Phase 2, sound map: `docs/SOUNDMAP.md`, 76 cards.
- [x] Phase 3, swarm: 76 agents, one per card, two finalists each (152 presets, all measured).
- [x] Phase 4, judges: three per family with clean context and hidden authorship (defects, redundancy, card and taste). One winner per card; where two judges agreed, that one shipped, with these exceptions: Obsidian B and Red Eye A for a clear note and a body that lives after the strike, Golden Hour B with half its sub-octave, Round Sub B because its card asks to be heard on small speakers, Honey Poly B and Silk Lead A for steadier and less flute-like tone.
  - Proven problems fixed before shipping: random oscillator phases that changed the level of a repeated note by up to 10 dB (Raindrop Pluck, Black Comet, Mercury Lead, Phantom Voice), two octave layers that cancelled (Warm Current), recordings that leaned up to 13 dB to one side, ticks in the bowed glasses, strikes up to 9 dB over their neighbours, a vibraphone note led by a partial, Dusk Harmonium 3.8 from Candle Organ (now it plays the reed set).
  - Every winner was played on every semitone of its register: the largest step against its neighbours is 5.1 dB (Soft Piano has 6.1).
  - Pairs between 4.0 and 5.0, each with its own use: Attic Upright and Cold Hands 4.6, Soft Piano and Two Rooms 4.8, Attic Upright and Old Photographs 4.9, Amber Brass and Tape Garden 4.9, Paper Moon and Two Rooms 4.9.
- [x] Phase 5, tests, install and docs. Installed on the Mac on 25/12/2026 from the branch: auval and pluginval 10 pass in AU and VST3, 257 Python tests, engine and plugin suites, references unchanged.
- [ ] Enrique plays the rest of the 76 sounds at his own pace. None of them is locked yet.
- Cost, 8 notes, HQ off, M3 Pro: no sound over 7.3 % of a core (the guide was 15 %); HQ doubles it. Installed: 222 MB (99 before). RAM of the samples: 142 MB with the Accurate piano, 56 MB in Titan, none in Round Sub. Load at most 0.2 s in the five measured.
- Not checked: how anything sounds, and anything inside FL Studio.
- Kept as they are: the notes 74 to 77 of the Accurate piano lean up to 13 dB to one side in the new sounds, as the recording of the approved Soft Piano does; Far Horns leans 9 dB at MIDI 72.
- Open for Enrique: `sample.aligned` 1 would also even the touch of Soft Piano, Ambient Piano, Midnight Echo and Toronto Nights, but it changes approved sounds. The release `samples-1` on GitHub lacks the sets added on 24/12/2026.

Songs saved before 23/12/2026 (no recipe) may change in volume: about -4 dB for most sounds, Ambient Piano -3.9, Soft Piano -2.4, Glass Pad +2.7; Warm Pad and the four hidden ones stay. Velvet Rhodes, Vesper Organ, Dark Toll and Violet Analog also have less drive. Studio instruments follow the tuning curve above C5 now (up to 8 cents higher); no shipped sound used them, an old song that raised Studio may notice.

## Where we were (23/12/2026)
30 presets, six pages, on `main`. Public repo: https://github.com/enriquemoralese/ekaterina; the prepared samples are in its release `samples-1`. Bells wait until Enrique asks (`docs/BELLS.md`); flutes are on hold.

## EQ (23/12/2026)
- Its own tab, chosen by Enrique among three placements. Eight bands dragged over the live spectrum, seven ready curves (Low Cut, High Cut, Room for the 808, Room for Vocals, Less Mud, Air, Old Radio) and Flat.
- Spectrum and heatmap always together, without a selector.
- A point at the bottom is muted: its frequency falls 137 dB or more, and at the narrowest width a note one semitone away loses 0.7 dB. Gain up to +30 dB, width up to Q 40.
- Measured: within 0.6 dB of the analog curves up to 20 kHz in HQ with cuts down to -24 dB and boosts up to 12, no clicks, no allocations, no delay. All 14 filters at once cost 0.56 % of a core at 96 kHz (M3 Pro); off, it only reads its knobs and the 30 presets stay the same.
- The ready curves come from common practice, not from listening: nobody has judged them yet. Not tried inside FL Studio.

## Half-Time and a simpler window (23/12/2026)
- Half-Time in Effects: one click, 1 beat to 2 bars, a mix. Measured: an octave down within 1 cent, no clicks, no allocations.
- Gone: the strip of 14 modulation buttons, the macro knobs, unused layers and empty connections. HQ, A/B and MPE moved to Settings.
- HQ is on in new instances; saved songs keep their own choice. It costs twice the CPU: 3.0 to 6.5 % of a core for Warm Pad and 4.5 to 9.6 % for Soft Piano, 8 notes, M3 Pro.
- Window open and silent on the Mac's own Retina screen: 570 to 40 mW in Default, 800 to 430 mW in Neon. The earlier figures below missed this: they do not show what macOS spent enlarging the eclipse.
- Enrique approved it on 23/12/2026 once Half-Time had the same button as the other effects. Nobody has judged how Half-Time sounds.

## Lighter window, songs that keep their sound, safe exports (23/12/2026)
- Window open and silent, old against new, alternated on the same Mac (M3 Pro): 966 to 264 million instructions a second and about 70 % less energy in Default; 1330 to 470 and about 70 % less in Neon. Frames taken at the same instant differ by at most 4 levels of 255, the grain.
- About 20 MB less memory per instance without a space.
- A project carries the text of its preset and of the blended one.
- Exports: starting right after opening a song lost its first second (reproduced with a test, 0.0000 peak); now it waits for the sound.
- All 30 presets render as before (`tools/references.py`, engine tests).
- Not checked inside FL Studio: that it reports an export as offline, which is what turns the wait on.

## LFO 1 opens at 1 Hz (23/12/2026)
- It opened at 5 Hz because the mod wheel's vibrato used it. The vibrato now has its own 5 Hz sine and sounds the same; saved songs keep what they had.

## Themes, drawn LFO and knob steps (23/12/2026), look approved by Enrique
- New Settings button next to the name: Default, Rainbow, Neon, Psychedelic, Holo, with Brightness and Speed. Default is the original window.
- Measured with the standalone window open and silent: 24 % of one core in Default, 27 % in Neon. Not measured inside FL Studio.
- Env 1 and Env 2 reach a true 0 ms attack, drawn as a vertical line.
- LFO 1 and LFO 2 share one large graph: points to drag, bends, a dot that follows the engine's own phase. What is drawn is what plays, and it is kept in projects, saved sounds, undo and A / B.
- Every knob stops at useful values and shows them as ticks; Shift moves freely. Nothing changes until a knob is turned: the 30 presets render bit-identical.
- Not tried inside FL Studio yet, and nobody has judged how a drawn LFO sounds.

## Knobs say what moves them (22/12/2026)
- Source named above the knob's label, a message on drop, and one source can be removed from the right-click menu. Approved by Enrique. The blend test measured the slow choir too early and failed now and then, also before this change; it now listens for longer.

## Samples page (22/12/2026)
- New fifth page: 14 voices (175 cuts) from VocalSet, three ways to play (Keys, Slices, Chop), formant, tune, speed, double, tape pitch, your own acapella cut and tuned by itself, and a chop you can drag to the song as a two-bar WAV.
- Measured: held notes 0.3 to 3 cents from the key (median per kit), 456 notes checked for the right octave, one voice about 0.2 % CPU, 14 MB on disk, a kit loads in 0.1 to 0.5 s and only when the page or Samples is used.
- Enrique approved the interface on 22/12/2026. Nobody has judged the sound yet. Not tested inside FL Studio: the drag to the playlist and the chop following the song.
- Dropped recordings are read in mono and up to 5 minutes, with at most 256 cuts.

## Second one-shot (21/12/2026), interface approved by Enrique, tag `one-shot-2`
- No sounds added. All 30 presets render bit-identical to `one-shot-1`.
- New: modulation by dragging, layers, filter, five modelled studio instruments, blend of two sounds, glide, mono, MPE, Human, six spaces plus dropped ones, undo, A/B, save, favourites, search, studio quality.
- The modelled instruments and spaces have only been measured: nobody has listened to them yet.
- Missing: several takes for the user's own recordings.
- Not tested inside FL Studio: studio quality on export and MPE.
- Dropped for now (Enrique): a rendered piano in a hall instead of the eclipse; the focus is elsewhere.

## One-shot build (21/12/2026), branch `one-shot`, UI approved by Enrique
- 30 presets: 10 keys, 10 pads, 10 bells. The 4 approved ones are unchanged; he likes the keys and pads as a whole; bells have hits and misses, not listed yet.
- New UI: animated eclipse that reacts to notes, preset browser, effects page, drop a sound to play it.
- `tools/references.py` tolerance went from 2^-21 to 2^-19: Glass Pad differs from its reference by 1.2e-6 (about -118 dB) after the rebuild. No reference was rewritten.
- Known: the approved pads sit 4 to 7 dB below the rest (locked), the installer still signs ad hoc, and drums are out of scope.

## Phase 0 (done, 16/12/2026)
- Tools, sources and licences reviewed; plan in `docs/PLAN.md`.

## Phase 1 (approved and tagged `fase-1`, 17/12/2026)
- Sampler engine, loader, universal signed VST3/AU/Standalone plugin, render CLI, screenshot tool.
- Piano: Accurate-Salamander, 5 layers, 150 zones, 475 MB RAM (32-bit float stereo).

## Phase 2, part 1 (in progress)
- New direction saved in `docs/DIRECTION.md`. Everything renamed to English; parameter IDs frozen.
- Section 5 fixes: declick test now fails when the declick is removed (0.0597 vs 0.0012 with it); keyboard labels MIDI 60 = C5; samples now int16 mono, 4 soft layers: 95 MB instead of 475 MB.
- Hybrid engine: synthesized body, halo, glass, air, EQ and FDN reverb, all allocation-free.
- Sources measured: Accurate, Noct (downloaded 17/12/2026) and Pleyel Felt. Shipped default (`Soft Piano`): Noct mono body plus synthesized halo, glass and air, until the listening test decides.
- Listening kit round 01: (1) synth vs recording vs hybrid, (2) Accurate vs Noct vs Pleyel, (3) stereo A vs B, (4) 16-bit vs 32-bit float in RAM.

## Round 01 result (17/12/2026)
- C hybrid won (9); Accurate body won (9); phase-aligned stereo won (8); 16-bit, no difference heard. Pleyel Felt removed.

## Round 02 work (17/12/2026)
- New soft piano (`presets/lab/soft_piano_v2.json`): Accurate body, aligned stereo stored as mid plus 24 kHz side (142 MB RAM instead of 190), halo, glass and air lowered 2.5 dB to keep the round 01 balance against the quieter Accurate body.
- Aliasing gate rebuilt: the old test subtracted two sample rates and counted filter-shape differences and a one-sample phase offset as aliasing. Real aliasing: -80 dB.
- Tuning: halo and glass now use each sample's measured inharmonicity; detuned pairs beat at most 0.8 Hz; the gate measures the mid with pairs centred.
- Reverb: 16 lines, 6 input diffusers, 2 ms modulation; ringing 3.4 to 4.3 dB (was 4.6 to 6.7), density at 115 to 140 ms (was 150 to 175). Probe: `tools/reverb_probe.py`.
- Ambient piano A (long halo) and B (frozen): `presets/lab/ambient_a_long_halo.json`, `presets/lab/ambient_b_frozen.json`.
- The round 01 winner is rendered with the round 01 engine (`build/round01/ekaterina_render`, built from commit a2541a3) so the comparison is exact.

## Round 02 result (17/12/2026)
- New soft piano 9 against 7; ambient piano A 10 against B 5. Both approved, tagged (`sound-soft-piano-1`, `sound-ambient-piano-1`), installed and locked by `tests/test_references.py`. B dropped in its current form.

## Round 03 work (17/12/2026)
- New engine layers, all synthesized and off by default: bell (two sets of modes, detuned pairs, slow pitch drift, tail that rings after release), pad (six wavetable oscillators with independent drift, moving filter), shimmer (twelve partials that swell at unrelated speeds). Also a presence cut (2 to 6 kHz) and mono lows.
- Candidates: `presets/lab/bell_a_dark.json`, `bell_b_glass.json`, `pad_a_warm.json`, `pad_b_glassy.json`. B of each aims directly at "dreamy, floaty".
- `tools/space_probe.py` measures band balance, width, mono lows and repeating movement.

## Round 03 result (17/12/2026)
- Bells not approved: B glass 7, A dark 3, "plucks, not bells". Pads: A warm 9, B glassy 8, both installed as `Warm Pad` and `Glass Pad`, tagged and locked.
- OVO40 named as the reference (`docs/OVO40.md`).

## Round 04 work (17/12/2026)
- Effects in the engine: Degrade (lowered sample rate, bits, noise, drive) and Amp (two-stage tube-style drive with cabinet), both off by default, measured by `tools/color_probe.py` against `docs/EFFECTS.md`.
- Bells that hold their tone: dry level 4 to 6 s after the hit is -8 (C) and -11 dB (D) from the attack, against -35 dB for round 03 bell B.
- Pad C (Warm Pad muffled, Under and Amp), pad D (Soft Piano with Warm Pad), keys A and B (Soft Piano through Under). The planned pad from the stretched Ambient Piano body was replaced by the piano pad: it sat too close to the rejected frozen piano.
- New MIDI part: close four-note chords under the melody.
- Denormals flush to zero inside `Engine::process` and the renderer, not only in the plugin: the effects' filters slowed the renderer down in silence.
- Keys run at 11 kHz: at 5.5 kHz notes above MIDI 100 lost their fundamental (measured -71 cents at MIDI 101).

## Known issues
- `closing 300 ms into a long recording` (plugin tests, `samples` part) fails now and then because closing takes about 2 s against its 1.5 s limit; the version before 23/12/2026 does it too. Never run two copies of that part at once, `all` included: they share a temporary file and the Trash.
- Amp at full drive aliases above 2 kHz (worst -42 dB at 18 kHz); at moderate drive it stays below -80 dB. Clean full drive needs about 16x oversampling, roughly 3 times the CPU.
- Amp costs 3.0 % of one core and Degrade with drive 1.7 %, above the 1 % per effect set in `docs/EFFECTS.md`. With them, pad C reaches 8.7 % and keys B 9.6 % on 8-note chords (target 8 %, maximum 12 %).
- Keys B's sample-and-hold grit puts aliased partials near high notes on purpose (tuning reading -17 cents at MIDI 106, aliasing gate -61 dB).
- CPU readings are noisy when other processes run: take the best of five, one render at a time. The round 04 kit's reveal shows single noisy readings (80 to 127 % on three versions); the real values are in the round 04 STOP table.
- CPU of the soft piano: 4.4 to 6.0% on 8-note chords. Within the 8% target.
- Single-channel tuning readings reach 4.7 cents on some piano notes; the mid stays within 3 cents.
- Bell A drifts in pitch on purpose (up to 5 cents, plus detuned pairs): its raw tuning reading reaches 13 cents; with drift and detuning off it is within 1 cent.
- The velocity step reading in `tools/gates.py` is not meaningful for pads: it measures the first 0.3 s, before a slow attack has opened.
- The commit gate's review diff covers Python only; C++ needs its own clean-context review.

## Waiting on Enrique
- Try in FL Studio: export with HQ, MPE, dragging a chop to the playlist, and the chop following the song.
- Listen to the studio instruments, the spaces, the voices and the drawn LFOs.
- Later: the bell rebuild. Loom 2 (AIR, additive) is installed on his Mac with about 40 bell presets he likes as references; the reference audio has to be exported from FL. Dark Toll measures almost no energy on the harmonics of C6, a first lead.
- What to do with Under and Amp: inaudible on the soft piano at the round 04 settings. Their CPU and full-drive aliasing cost is still his call.
- Decided on 23/12/2026: levels between presets and between octaves stay as they are.
