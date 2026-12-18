# Bells: diagnosis and how other instruments make them (18/12/2026)

Round 03 and round 04: every bell from the modal bell layer scored 3 except round 03 glass (7, then 3 as an anchor in round 04). Enrique: "ni una suena a una bell ... siguen sonando como pluck o como un simple piano". He asked whether wavetables can make bells at all and how Xpand!, Serum and Omnisphere do it.

## 1. Diagnosis (measured)

Inharmonic share of a held note (MIDI 73, dry): energy away from multiples of half the fundamental, relative to all energy above 100 Hz.

| Bell | at 0 s | 0.3 s | 1 s | 3 s |
|---|---|---|---|---|
| A dark (r03) | -17.2 dB | -20.6 | -34.1 | -32.3 |
| B glass (r03) | -27.5 | -28.8 | -30.9 | -32.8 |
| C sustained (r04) | -23.4 | -24.6 | -31.0 | -30.0 |
| D breathy (r04) | -24.0 | -17.9 | -29.2 | -30.1 |

So 97 to 99.9 % of the energy sits on a harmonic series, like a piano or a pluck. The causes, from the code:
- The glass mode table is nearly harmonic (ratios 0.5, 1, 2, 3, 4, 6, 8); its inharmonic modes (2.76, 5.4) are at 0.05 to 0.07 of the fundamental.
- The dark table is led by the hum (0.5) and the prime (1.0) at full level; the inharmonic church-bell modes are at 0.03 to 0.22.
- Upper modes decay 5 to 14 times faster than the fundamental, and a 1/(1 + (f/5 kHz)^2) term shortens them further. After the hit only a near-sine fundamental is left.
- The sustaining layers added in round 04 (glass wavetable pad, halo, shimmer) are harmonic too: they made the note longer, not more bell-like.

Wavetables are not the problem in themselves: a wavetable plays a harmonic series, so a bell needs something that adds inharmonic partials that last (FM, ring modulation, inharmonic additive partials or a recording of metal).

## 2. How others do it

- **FM (Chowning 1973; Yamaha DX7; Serum's "FM from B").** A sine carrier modulated by a sine at a non-integer ratio puts sidebands at c ± n·m, all inharmonic. Common ratios: about 1.4, 2.7, 3.5 (tutorials); an envelope on the modulation index makes the attack bright and metallic and lets it mellow while the note rings. Serum bells are built this way: oscillator A in "FM from B", B muted, ratio tuned in small steps, an envelope on FM amount, then delay and plate reverb. (Splice and Monosounds tutorials, Chowning's paper, Dodge and Jerse via course notes; exact values vary by source.)
- **Omnisphere.** Combines sampled sound sources with synthesis, modulation and effects (Wikipedia and reviews). Trap producers use it heavily for bell melodies (Zaytoven, per a directory page citing Sound on Sound; not checked against the original). How each bell patch is built is not public.
- **Xpand!2.** A sample-based instrument (ROMpler): its bells are recordings.
- **Wheezy, Southside.** No source found that names their bell plugins.

## 3. Plan to rebuild (rule 5: after failing rounds, rebuild another way)

1. **FM bell layer**: 2 to 4 sine operators per voice, non-integer ratios, an index envelope (bright attack, slow mellowing, never fully harmonic), slow drift and detuned pairs for width, followed by the existing air, shimmer and reverb. Anti-aliasing: sidebands limited below Nyquist by capping the index per note.
2. **Recorded metal**: real struck metal as the attack and body, with clear terms: University of Iowa Bells (orchestral bells with plastic and brass mallets, three dynamics, "without restriction"), crotales and vibraphone; VSCO 2 CE / VCSL glockenspiel and chimes (CC0). Synthesized air and shimmer on top, the way Omnisphere mixes samples and synthesis.
3. A blind round with both, plus a hybrid (recorded strike + FM sustain), against references Enrique names.

Sources:
- https://splice.com/blog/how-to-make-bell-sound-serum-fm-synthesis/
- https://monosounds.studio/serum-2-fm-synthesis/
- https://web.eecs.umich.edu/%7Efessler/course/100/misc/chowning-73-tso.pdf
- https://courses.cs.washington.edu/courses/cse466/10wi/pdfs/FMSynthesisExamples.pdf
- https://en.wikipedia.org/wiki/Omnisphere
- https://wavs.com/vst-plugin-directory/omnisphere
- https://theremin.music.uiowa.edu/MISbells.html
- https://theremin.music.uiowa.edu/MIScrotales.html
- https://versilian-studios.com/vsco-community/
- https://github.com/sgossner/VCSL

## 4. On hold (18/12/2026)

Enrique: bells later. Loom 2 (AIR Music Technology, an additive synth) is on his Mac and has the kind of bells he wants (folder `10 Bells`, plus Sky Bells and Night Time Bells in `08 Polys`). Its `.tfx` presets are a private binary format that does not match the plugin's saved state, so they cannot be loaded by a host tool without reverse engineering. The way forward: Enrique exports 3 to 6 of his favourites from FL into `references/bells/`, we measure partial ratios, inharmonic decay and brightness over time, and design our own. Nothing is copied.
