# NEBLINA: build brief

(Copy of the original brief, 16/12/2026. Its scope still holds where `docs/DIRECTION.md` (17/12/2026) does not override it; DIRECTION.md wins on any conflict. The final name is **Ekaterina**; "Neblina" was the working name.)

You are the lead audio DSP engineer, sound designer and UI designer on this project. Build me a software instrument (VST3 + AU) for FL Studio on my Mac. "Neblina" is a working name. Ask me once, in Phase 0, if I want another one, because changing it later breaks saved FL projects.

I make melodic and dark trap. I'm not an audio programmer, so make the technical decisions yourself and explain them in plain language. I judge with my ears. I will wait for quality. Do not rush, and do not try to build everything in one go.

## 1. What I want

A playable instrument with **40 excellent presets**, not 200 average ones. Each should sound like something I would pay for, straight from the preset, with no extra mixing.

**The core sound is the piano.** Felt, intimate, glassy, dreamy, ambient. I already own normal classical pianos, so a plain clean piano is a failure. An obvious synth pretending to be a piano is also a failure. The target is between them: the body of a real piano, with a halo around it that you feel more than you hear.

**Musical references, for mood only:**
- Richie Souf, Metro Boomin, Turbo, and melodies on Gunna, Travis Scott and Future records. Especially "Rent Money" and "Super Trapper" by Future.
- C418: soft, sparse, nostalgic, slightly imperfect.
- Clams Casino: hazy, washed out, emotional, chopped voices.
- Some house music, for warm keys and pads.

**I do not want:**
- EDM, rave or supersaw sounds, or harsh highs
- Kalimba
- Cheap General MIDI sounds
- Cute, happy flutes
- Piano mechanical noise: no hammer, key or pedal clicks

**Originality:** the quality level of Omnisphere, Serum and Vital is the bar, but do not copy their presets, samples, wavetables, code or interface. Make everything ours.

## 2. Rules for working with me

1. **Work in the phases in section 8. Stop at every STOP and wait for my answer.** Never start the next phase on your own.
2. **You cannot hear.** Never tell me something "sounds great". Tell me what you measured, what you changed, and what I should listen for.
3. Measurements can prove a sound is broken. They cannot prove it is good. Only my ears approve a sound.
4. When I give vague feedback ("too synthy", "cheap", "thin"), turn it into 2 or 3 likely technical causes. Render one fix for each as A/B/C, and let me choose.
5. If a sound fails three rounds, stop tweaking it. Rebuild it with a different source or method, and say so.
6. Keep `CLAUDE.md` (rules and architecture), `PROGRESS.md` (where we are and what's next) and `TASTE.md` (everything I liked or rejected, and why) up to date. Read all three at the start of every session, and read `TASTE.md` before designing any sound.
7. Use git. Commit each working step, and tag each approved phase. Keep large samples out of git.
8. Ask before installing system software, using `sudo`, or downloading more than 200 MB. Group these requests so I answer once.
9. No placeholders, fake controls or "coming soon". Every visible control must work.
10. Report failures honestly. If something isn't good enough, say it before I find it.

## 3. Platform

- My machine: MacBook with M3 Pro, 16 GB RAM, FL Studio for Mac.
- C++20, CMake, the current stable JUCE 8 release (pin the version). Formats: VST3, AU and Standalone.
- **Build a universal binary** (`CMAKE_OSX_ARCHITECTURES="arm64;x86_64"`). FL Studio on Mac has been reported to ignore VST3s built for one architecture only. Ad-hoc sign the bundles.
- Personal use only. Still, record the source and license of every sample in `SOURCES.md`.

Structure the code in three parts:
- `engine/`: all the DSP, with no UI code
- `plugin/`: JUCE wrapper and interface
- `render/`: a command-line tool that loads a preset and a MIDI file and writes a WAV using **the same engine code as the plugin**. What I approve in a WAV must be what I get in FL Studio.

## 4. Sound engine

**Three layers per preset, each one optional.** Use one layer when one is enough. Never add a layer just to fill a slot. Each layer can be:
- **Sampler**: multisampled, velocity crossfades, round robin where available, clean loops, high-quality interpolation
- **Wavetable**: band-limited, with unison and drift, and a curated built-in table list. No user import.
- **FM / additive**: for glass, bells and inharmonic partials
- **Granular**: for halos, textures and voices

Each layer has level, pan, width, tuning, filter (low-pass, high-pass, band-pass, with smooth resonance), amp envelope, key range and velocity response.

**Modulation:** 2 envelopes, 2 LFOs, 1 slow random source, velocity, mod wheel, aftertouch and key tracking. Drag and drop onto any knob, with a visible ring showing the range.

**Performance modes:** poly, mono and legato with glide. Configurable pitch bend range.

**Effects, in this order:** EQ, saturation, tape (wow, flutter, gentle high loss), chorus, delay (tempo sync, filtered feedback), reverb (lush and modulated, with optional shimmer), safety limiter. Spend the most effort on the reverb, because half of this sound is the reverb. It must not ring metallically.

**Six big macros, mapped by hand for every preset:**
| Macro | What it does |
|---|---|
| Soft | Darker, rounder, gentler attack |
| Space | Reverb and delay depth, while the note stays clear |
| Age | Tape wobble, saturation, lost highs |
| Width | Stereo size, with safe low end in mono |
| Motion | Slow movement in tone, pitch and halo |
| Texture | Level of the halo, air or grain layer |

Every macro must sound usable from 0 to 100%.

## 5. How to make it not sound synthy

These are starting recipes. Improve them if you know better, and tell me why.

**The main idea: build the synthetic layers out of the real recording.** Take each piano note, remove its attack, then stretch, blur and freeze its spectrum offline to make a halo multisample. The halo then shares the piano's own overtones, so the two fuse into one instrument.

- **Pianos:** start from the softest velocity layers only. Round off the attack, tame 2 to 5 kHz, and keep the low mids warm but not muddy. Velocity should change tone, not just volume. Add a very quiet glass layer (sine or FM partials, slow decay) that you only miss when it's muted. Add tiny per-note differences in tuning, tone and pan so repeated notes never sound identical. Exclude release, pedal and key-noise samples.
- **Pads:** a real variety: warm analog, airy and choir-like, cinematic, slowly evolving, dark drone. They must move over 10 or more seconds without an obvious LFO cycle.
- **Trap bells:** a real variety: dark detuned, clean glass, icy FM, lo-fi tape, deep church-like. Slightly detuned pairs, controlled highs and dark tails that leave room for 808s and hats. No kalimba.
- **Flutes:** powerful, breathy and dramatic, like an Arabic ney. Not cute. Breath noise that follows the note, a small pitch scoop on the attack, vibrato that arrives late, overblown edge on high velocity or mod wheel, and expressive mono legato.
- **Voices:** female, human, wordless. Use real sung long tones, with formants preserved. Do not shift any recording more than about 3 semitones, unless the pitched effect is the point. Blend several singers for choirs. Include one intimate solo voice and one hazy, pitched-down, Clams Casino-type voice.

**Candidate sources (check each license, quality and download yourself):**
| Use | Source |
|---|---|
| Piano | Salamander Grand Piano: Yamaha C5, 16 velocity layers, 48 kHz / 24-bit, CC-BY: https://sfzinstruments.github.io/pianos/salamander |
| Piano, retuned version | Accurate-Salamander: https://www.ir.isas.jaxa.jp/~cyamauch/AccurateSalamander/ |
| Pianos, struck glass and metal, winds | VCSL, CC0: https://github.com/sgossner/VCSL |
| Female voice | VocalSet: 11 female singers, long tones on 5 vowels, about 2.1 GB: https://zenodo.org/records/1442513 |
| Bansuri flute | Newari Bansuri, 3 velocity layers: https://www.pianobook.co.uk/packs/newari-bansuri/ |
| Duduk, as a color | Strezov duduk freebie, includes WAVs: https://bedroomproducersblog.com/2017/12/17/strezov-sampling-duduk-free/ |

I haven't found a free, properly multisampled ney. Look for one. If there isn't one, build it from a real flute source plus modeled breath, scoop and overblow. If that doesn't convince me, tell me what to buy or record. Some downloads need an account or an email. Give me the link and I'll do it, then drop the files in `samples/inbox/`.

If no source is good enough for a top-quality felt piano, say so in Phase 0 and recommend what to record or buy. Do not hide a weak source behind reverb.

## 6. The 40 presets

Give them short, original, evocative names. No artist or song names.

**Soft Pianos (8):** 1. close and felt, almost dry. 2. warm and dark for late-night chords. 3. glassy top, soft body. 4. lo-fi tape, nostalgic. 5. small room, lonely. 6. wide and modern for trap melodies. 7. muted and short for fast patterns. 8. slightly detuned, sad.

**Ambient Pianos (8):** 9. long halo behind every note. 10. shimmer, very high and soft. 11. frozen piano that becomes a pad. 12. underwater and dark. 13. reversed swell into each note. 14. dusty grains around the notes. 15. huge cinematic space. 16. C418-type calm and simplicity.

**Pads (7):** 17. warm analog. 18. airy choir. 19. cinematic and wide. 20. slow evolving. 21. dark drone for dark trap. 22. glass pad. 23. hazy and washed out.

**Trap Bells (6):** 24. dark detuned. 25. clean glass. 26. icy FM. 27. lo-fi tape bell. 28. deep and ominous. 29. bell with a soft pad tail.

**Flutes (4):** 30. powerful solo ney. 31. dark and breathy, low register. 32. flute in a huge space. 33. flute layered with air for trap melodies.

**Voices (3):** 34. intimate solo female. 35. ethereal female choir. 36. pitched-down hazy voice.

**Keys (2):** 37. warm electric piano with depth, also good for house. 38. soft, dreamy digital keys.

**Textures (2):** 39. vinyl, air and tonal dust that follows the key. 40. dark evolving atmosphere.

If two presets end up too similar, replace one. Every preset needs mood tags (dark, sad, dreamy, warm, cold, cinematic, lo-fi, wide, intimate).

## 7. Interface

Dark mode, premium, calm. I like Serum, but it's a bit complicated. This should be clear in 10 seconds.

- **Play page (default):** preset browser, one central live visual that reacts to the sound, the six macros, keyboard.
- **Edit page:** the three layers with waveforms, filters, envelopes, LFOs, modulation and effects. Everything in view, with no hidden menus.
- **Browser:** categories, search, mood tags, favorites, previous and next, save my own preset.
- **Randomize:** musical, not chaotic. Stay inside safe ranges for that category, with a small/medium/wild choice, undo, and locks per section.
- Also: undo/redo, A/B compare, output meter, double-click to reset, Shift for fine control, type in a value, tooltips in plain language, resizable and sharp on Retina.
- Create one distinct visual identity: one accent color family, good typography, subtle depth, smooth 60 fps motion. Avoid default JUCE looks, neon purple gradients, fake wood and fake screws.
- Look at your own screenshots at several sizes and fix spacing, alignment, clipping and contrast before showing me.

## 8. Phases

**Phase 0: Plan and sources.**
Check my tools (Xcode, CMake, disk space). Check every candidate source. Analyze the actual audio: noise, tuning, loop quality, velocity layers. Write the architecture and the plan. Give me one grouped list of installs, downloads and questions.
**STOP.**

**Phase 1: It loads in FL Studio.**
Make a minimal but real plugin: one sampler layer, one piano, a plain interface. Build universal, sign, install, validate with `auval` and `pluginval`. Give me the exact steps to scan it in FL Studio.
**STOP until I confirm it opens and plays in FL Studio.**

**Phase 2: Sound lab.** This is the most important phase.
Build the parts of the engine needed for six hero sounds: soft piano, ambient piano, pad, trap bell, ney, female voice. Give me two clearly different versions of each, in a listening kit (section 9). Keep iterating until I approve all six. They set the quality bar for the other 34. Do not work on the interface in this phase.
**STOP.**

**Phase 3: Full engine.**
Finish all layers, modulation, effects, macros, presets and state saving. Add automated tests.
Re-render the six approved sounds and prove they didn't change.
**STOP.**

**Phase 4: Interface.**
First show me three clearly different visual directions as images of both pages. I choose one. Then build it, and send real screenshots.
**STOP after the mockups, and again after the build.**

**Phase 5: The other presets, in batches.**
About 9 at a time, pianos first. Send a listening kit for each batch. I answer keep, fix or replace. Use `TASTE.md` to make each batch better than the last.
**STOP after every batch.**

**Phase 6: Polish.**
Balance loudness across all 40. Test every macro on every preset. Fix CPU, loading time and rough edges. Write a one-page guide. Do the final install and make a backup of the full project.
**STOP for final approval.**

## 9. Listening kit

For each sound, render with the `render/` tool:
- single notes: low, middle and high, each soft, medium and hard
- a slow minor chord progression
- an original dark trap melody at about 140 BPM
- the same melody over a simple 808 and drum loop you make, to check it sits in a beat
- a short dry version with effects off, so reverb can't hide a weak source

Match loudness between versions so louder doesn't win. Put everything in `listening/round-XX/` with a simple local HTML page: play buttons, instant A/B switching, a 1 to 10 score, a notes box, and a button that copies all my feedback as text to paste back to you.

I may add audio to `references/`. Use it only to measure things like brightness, decay, width and dynamics. Never sample it.

## 10. Quality gates

Check these before every STOP, and show me a short pass/fail table:
- Tuning within 3 cents, unless detuned on purpose
- No clicks at loops, note starts, note ends, voice stealing or preset changes
- No audible aliasing: test with high notes and sweeps
- No clipping, DC offset or runaway feedback. True peak at or below -1 dBTP at normal playing levels.
- Low end holds up in mono
- Smooth change between velocity layers
- No memory allocation, locks or file access on the audio thread
- 8-note chords with long tails stay under about 15% of one performance core at 48 kHz, 256 samples. If a preset needs more, tell me.
- Presets load in under 1 second, and samples use less than about 500 MB of RAM
- Works at 44.1, 48 and 96 kHz
- Saving, closing and reopening an FL project restores the exact sound
- `pluginval` at strictness 10, and `auval`, both pass

## 11. Start now

Read this whole file. Create `CLAUDE.md`, `PROGRESS.md`, `TASTE.md` and `SOURCES.md`. Then do **Phase 0 only**, and stop.
