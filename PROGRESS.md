# Progress

## Where we are
Phase 2, part 1 (soft piano) on branch `fase-2`, at STOP: Enrique listens to `listening/round-01/index.html`.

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

## Known issues
- Pleyel Felt: licence does not clearly allow use inside Ekaterina (see SOURCES.md). Its recordings vary 10 to 15 dB in level between neighbouring roots and are noisier than Salamander.
- The aliasing gate is not meaningful for synthesized layers (random phases differ between renders); it is valid for recordings only.
- Synthesized piano tuning reads up to 2.5 cents off the curve at the top octave because the measurement fits stretched partials; recordings read 0.4 cents.

## Waiting on Enrique
- Listening round 01 and scores.
- VocalSet v1.1 from a browser into `samples/inbox/` (Zenodo blocks automated downloads).
- Newari Bansuri into `samples/inbox/` (for the flute, later).
