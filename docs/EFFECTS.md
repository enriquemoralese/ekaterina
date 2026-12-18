# Lo-fi and amp effects: research and design (17/12/2026)

Enrique: "if we include something its best quality or nothing, we need to have a gold standard." He is interested in the two effects 40 names: the Pro Tools Lo-Fi plug-in and the SansAmp.

We design our own effects from what these units do. We copy no code, and we use none of their names in the plugin: "SansAmp" belongs to Tech 21, and "Lo-Fi" and "D-Fi" are Avid product names.

## 1. What the originals do (from their manuals)

### Avid Lo-Fi (D-Fi suite), Digidesign Plug-Ins Guide, chapter 4
- Sample Rate: 700 Hz to 33 kHz at 44.1 kHz sessions (731 Hz to 36 kHz at 48 kHz), "calculated by integer ratios of the session sample rate". Off is bypass.
- Anti-Alias Filter: 0 to 100 %, default 100 %, "automatically removing all aliasing artifacts as the sample rate is lowered"; lower values let "precisely the amount of aliasing you want back into the mix".
- Sample Size: 24 to 2 bits. Quantization is linear ("abruptly cuts off sample data bits", "raunchy", gates at very low bits) or adaptive ("tracking and shifting the amplitude range", "higher apparent bit resolution").
- Noise: pseudo-white noise "shaped by the envelope of the input signal"; 100 % means noise equal to the signal.
- Distortion: gain into clipping "in a smooth, rounded manner".
- Saturation: "simulates the effect of tube saturation with a roll-off of high frequencies".

40's settings (Sound on Sound, 2012): "Sample Rate and Distortion being the buttons that I reach for"; a bass at 4400 Hz. So the core of his use is band-limited downsampling (the default anti-alias at 100 % removes the content above the new Nyquist) plus soft clipping.

### Tech 21 SansAmp PSA (PSA-1.1 owner's manual; Avid's SansAmp PSA-1 plug-in chapter)
- Principle: "a tube amp circuit is recreated using solid state devices, but retaining the same circuit topography, including the push-pull output stage" (Sound on Sound review, 1995). Two stages, "a pre-amp stage and an output stage", with "low-order harmonics".
- Pre-Amp: input sensitivity and first-stage overdrive, "similar to putting a clean booster pedal ahead of a tube amp". Hardware only: an "After Burner" zone with low cut and high boost.
- Buzz, Punch and Crunch: pre-drive tone controls that set "the gain structure within specific frequency bands": Buzz the low-end break-up, Punch the midrange break-up (softer "Fender-style" when cut, harder when boosted), Crunch the upper harmonics and attack.
- Drive: "power amp distortion", like a non-master-volume amp.
- Low and High: post-drive tone, ±12 dB.
- Speaker simulator: "the smooth, even response of a multiple-miked speaker cabinet, free of the harsh peaks, valleys and notches".
- Level: makeup gain back to unity.

40 runs keyboards through it (Sound on Sound, 2012) for warmth and a slight edge.

## 2. Our design

Two effects in the engine's effects chain, before the reverb (so the room stays clean and hi-fi while the instrument is degraded, the way a sampled keyboard sounds in a real space). Both off by default. Off means bit-identical output.

### Degrade (working name in code: `degrade`)
- **Rate**: target sample rate in Hz, continuous (not only integer ratios); 0 or anything from 0.98 of the host rate up means off.
- **Smooth**: 0 to 1. At 1 the content above the new Nyquist is removed before resampling (clean, dark, "underwater"); lower values blend in the aliased, stepped version for grit.
- **Bits**: 24 to 4, with an adaptive mode that follows the signal level.
- **Drive**: soft clipping gain.
- **Noise**: noise following the input's envelope, never heard in silence.

Implementation:
- Downsampling by a fractional ratio with a windowed-sinc low-pass at 0.45 of the target rate (the "Smooth" path), then a hold at the target rate, then reconstruction back to the host rate with a second low-pass. The gritty path skips the first filter and keeps some imaging; "Smooth" crossfades.
- Quantization with TPDF dither, so low bits sound like noise and not like gated distortion, unless a preset turns dither off for the raunchy version. Dither stops below one quantization step, so silence and the quietest tail stay silent (deliberate: no hiss between notes).
- Soft clipping with first-order antiderivative anti-aliasing (ADAA, Parker, Zavalishin and Le Bivic, DAFx 2016) at 2x oversampling, so the distortion does not alias at the host rate.
- Parameters smoothed per sample; no allocation; idle in silence.

### Amp (working name in code: `amp`)
- **Pre**: input gain into the first stage (asymmetric triode-like curve: even harmonics).
- **Low, Mid, High tone before the drive** (the three "character" bands: where the break-up happens).
- **Drive**: second, symmetric push-pull stage (odd harmonics), with a slow sag for softer transients.
- **Cabinet**: a fixed smooth speaker curve (high-pass around 70 Hz, gentle peak 1.5 to 3 kHz, steep roll-off above about 5.5 kHz), not an impulse response of a single mic.
- **Low and High after the drive**, ±12 dB.
- Automatic makeup gain so engaging it does not get louder; **Level** stays on top of it. No dry/wet mix: the oversampling and cabinet filters shift phase, so a mix would comb.
- Both stages with ADAA at 2x oversampling. Bias and sag measured in tests.

## 3. Gold standard: what each effect must pass before it ships

- Off: bit-identical to the engine without the effect.
- Aliasing: a 1 kHz to 18 kHz sine sweep through Amp at full drive and Degrade at Smooth 1 must keep every non-harmonic component below -80 dB relative to the fundamental at 48 kHz (same bar as the instruments).
- Degrade at Smooth 1: content above the target Nyquist at least 80 dB down.
- No zipper noise: sweeping any control on a sine adds nothing above -90 dB outside the expected harmonics.
- Harmonics: Amp's first stage gives a falling series with even harmonics present; the drive stage adds odd harmonics; no harmonic above the 9th louder than -60 dB at moderate drive.
- Loudness: switching Amp on at its default changes integrated loudness by less than 1 LU.
- CPU: each effect at most 1 % on the 8-note chord test at 48 kHz, 256 samples.
- Silence: the noise generator follows the input envelope, so output is zero when the input is.
- Ears: Enrique approves each one blind, against the dry sound and against a gentle low-pass, in the listening kit.

## Sources
- Digidesign Plug-Ins Guide (Pro Tools 7/8 era), chapter 4 "D-Fi": https://www.barryrudolph.com/recall/pdfs/digi/digipluginguide.pdf
- Avid Audio Plug-Ins Guide, chapter 50 "SansAmp PSA-1": https://www.barryrudolph.com/recall/manuals/avid_plug-in_guide.pdf
- Tech 21 SansAmp PSA-1.1 owner's manual: https://www.tech21nyc.com/t21manuals/PSA1.1-OM.pdf
- Sound on Sound, Tech 21 SansAmp PSA1 review (1995): https://www.soundonsound.com/reviews/tech-21-sansamp-psa1
- Sound on Sound, Noah "40" Shebib, recording Drake's "Headlines" (2012): https://www.soundonsound.com/techniques/noah-40-shebib-recording-drakes-headlines
- Parker, Zavalishin, Le Bivic, "Reducing the aliasing of nonlinear waveshaping using continuous-time convolution", DAFx 2016.
