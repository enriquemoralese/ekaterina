# Progress

## Where we are
Phase 2 on branch `fase-2`, at STOP: Enrique listens to `listening/round-03/index.html` (trap bell A dark against B glass; pad A warm against B glassy). Flute and voice are planned only (`docs/PLAN.md`, section 6): do not build them before Enrique answers.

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

## Known issues
- CPU of the soft piano: 4.4 to 6.0% on 8-note chords. Within the 8% target.
- Single-channel tuning readings reach 4.7 cents on some piano notes; the mid stays within 3 cents.
- Bell A drifts in pitch on purpose (up to 5 cents, plus detuned pairs): its raw tuning reading reaches 13 cents; with drift and detuning off it is within 1 cent.
- The velocity step reading in `tools/gates.py` is not meaningful for pads: it measures the first 0.3 s, before a slow attack has opened.
- The commit gate's review diff covers Python only; C++ needs its own clean-context review.

## Waiting on Enrique
- Listening round 03 and scores: bells not approved (B 7, A 3, "plucks, not bells"); pads A 9 and B 8, both liked.
- VocalSet into `samples/inbox/` (Enrique is downloading it).
- A decision on the flute source and the ney plan.
