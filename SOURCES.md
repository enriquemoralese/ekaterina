# Audio sources and licences

Personal use. Every sample that goes into the instrument is logged here with its origin and licence.
Status: **E** = evaluated (measured), **P** = pending download, **U** = used in the instrument, **L** = listening comparison only.

| Source | Planned use | Licence | Status | Notes |
|---|---|---|---|---|
| Noct-Salamander Grand Piano V6.3 (soundbank #3 of the Accurate-Salamander project), C. Yamauchi and H. Narikawa. https://archive.org/details/httpswww.ir.isas.jaxa.jpcyamauchaccuratesalamander | Soft piano body (round 01 winner, now the reference) | CC BY 3.0, same as the original (README "Licence: CC-by (same licence as the original version)", verified in the downloaded README) | U (installed until round 02 decides) | Downloaded 17/12/2026 (849 MB zip, 48 kHz / 24-bit FLAC), extracted to `samples/raw/noct/`. In use: layers 1, 4, 8 and 12 of 30 roots, one channel per note, int16. Measured against Accurate: same peaks, attack centroid equal at C2 and 12 to 22% lower from C4 to C5 (C4 v8: 648 vs 735 Hz; C5 v8: 832 vs 1060 Hz), sustain up to 19% darker at C6, tails 0 to 10 s longer to -40 dB (most in the bass), noise tail 6 to 8 dB higher (-43 to -72 dB below peak). Tuning not corrected in the WAVs (C2 -8, C4 -4, C6 +7 cents), corrected per zone. Same phase problem as Accurate (C5 loses 8.3 to 9.2 dB in mono). |
| Accurate-Salamander V6.3 (soundbank #0), C. Yamauchi and H. Narikawa. Same URL | Soft piano body (won the body test in round 01) | CC BY 3.0, same as the original; modifications must be stated | E, candidate in round 02 | Downloaded 16/12/2026. Round 02 set `accurate_ms`: layers 1, 4, 8, 12; phase-aligned stereo stored as mid (48 kHz) and side (24 kHz), 16-bit; 142 MB RAM, 34.6 MB FLAC. |
| Pleyel Felt (DecentSampler version), Björn Groos (Pianobook). https://www.pianobook.co.uk/packs/pleyel-felt/ | None | Pianobook EULA (see below) | Removed | Out of the project after round 01 (scored 5/10), 17/12/2026. Extracted copies and built set deleted; the original zip stays in Enrique's Downloads. |
| Salamander Grand Piano V3, Alexander Holm, SFZ mapping by kinwie. https://github.com/sfzinstruments/SalamanderGrandPiano | Original of the above | CC BY 3.0 (LICENSE file in the repo, verified) | E | 48 kHz / 24-bit, 16 layers, minor thirds. |
| VCSL, Versilian Studios. https://github.com/sgossner/VCSL | Alternative pianos, hand chimes, glass, vibraphone | CC0 1.0 (verified in the repo) | E | Selection downloaded 16/12/2026 to `samples/raw/vcsl_sel/`. No useful flutes or voices. |
| VocalSet 1.1. https://zenodo.org/records/1442513 | Voices of the Samples page | CC BY 4.0 (Zenodo API) | U | Downloaded by Enrique in a browser, extracted 22/12/2026 to `samples/raw/vocalset/` (3,613 WAVs, 20 singers, mono 44.1 kHz). `tools/vocals.py` keeps 175 cuts in 14 kits from 9 singers: voice at least 44 to 54 dB above the room, steady pitch, no clipping, no repeats. `f3_caro_straight.wav` is left out: it holds the same take as `f3_dona_straight.wav`, and its melody is Dona nobis pacem. Left out as not useful: vocal fry, lip trills, inhaled, trills, spoken. The songs are public domain (Row Row Row Your Boat, Dona nobis pacem, Caro mio ben). |
| Newari Bansuri, Pianobook. https://www.pianobook.co.uk/packs/newari-bansuri/ | None | No licence of its own on the pack page (checked 17/12/2026), so the Pianobook EULA appears to apply (same restrictions as Pleyel Felt) | Blocked | Not downloaded. Only usable with written permission from its author. |

## Pleyel Felt: measurements (17/12/2026, kept for the record; the source is out of the project)
- 62 WAV files, 44.1 kHz, 24-bit stereo: 48 note samples (12 roots x 2 velocity layers p/f x 2 round robins), 12 release triggers (mechanical, excluded), 2 pedal noises (excluded).
- Roots every 7 semitones: MIDI 24, 31, 38, 45, 52, 59, 66, 73, 80, 87, 94, 101. The .dspreset maps each root up to 6 semitones down; we split at midpoints instead (at most 3.5 semitones of transposition).
- Round robins: the .dspreset uses rr1 everywhere and rr2 only at D#5. File `rr1-f-a#5` plays G#5 (1656.7 Hz), which is why the .dspreset maps it at root 92; we use rr2 for that root. `rr1-p-c0` is mostly noise (peak -46.7 dBFS); rr2 is used.
- Tuning not corrected: about -35 cents at C1, -16 at G1, -9 to -22 at D2, -11 to -15 at A2, +4 to +7 at B3 and F#4. Corrected per zone.
- Noise tail 29 to 49 dB below the peak (absolute -48 to -85 dBFS), noisier than Salamander (-72 to -95 dBFS).
- Phase: up to 9.2 dB lost in mono (G#5), 7.9 dB at B3, 5.6 dB at C#5.
- Length 4.3 to 26 s; release triggers 1.0 to 1.7 s.
- Level between roots is uneven: in a dry render at the same velocity, note 72 is 10 to 15 dB quieter than note 60.

## Pleyel Felt and Newari Bansuri: Pianobook licence
Read on 17/12/2026 from https://www.pianobook.co.uk/terms-conditions/ ("Updated 25th April 2022"):
- Section 5 forbids using the samples "reformatted for use in another sampler" or as "programmes or patches in a sampler, microchip, computer or any sample playback device".
- The only stated exception: "It is also acceptable to use free Pianobook products and samples to create a new Pianobook instrument", with "we kindly ask you to seek the permission of the original owner".
- Section 6: a personal, non-transferable licence "solely for your own personal use"; no sharing or redistribution.
- Commercial music made with the samples is allowed when they are combined with other sounds.
- Conclusion: putting Pleyel Felt inside Ekaterina, even for personal use, is not clearly allowed. Before it goes into the plugin we need written permission from Björn Groos (Pianobook profile `boemmes`, or https://www.pianobook.co.uk/contact/). It was in the round 01 private comparison only, at Enrique's request, and was removed after it. Nothing from it was ever installed. The same licence question applies to Newari Bansuri before it goes into the plugin.

## Required attributions (CC BY)
- Salamander Grand Piano V3 by Alexander Holm, CC BY 3.0, remastered as Accurate-Salamander and Noct-Salamander Grand Piano V6.3 by C. Yamauchi and H. Narikawa, CC BY 3.0. Our modifications: velocity layer selection, one channel per note or phase alignment with mono lows (stored as mid plus a half-rate side), silence and tail trimming, fades, per-note tuning correction to the instrument curve, peak normalization with level restored by gain, 16-bit dither, felt lowpass, EQ and synthesized layers added at playback.
- VocalSet by Julia Wilkins, Prem Seetharaman, Alison Wahl and Bryan Pardo, CC BY 4.0, https://zenodo.org/records/1442513. Our modifications: selection, cutting, rumble filter, up to 14 dB less room noise, fades, level, 16-bit dither.
