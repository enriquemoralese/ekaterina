# Direction (source of truth, 2026-12-17)

Verbatim copy of Enrique's message approving Phase 1. It overrides anything in docs/BRIEF.md, CLAUDE.md or docs/PLAN.md that contradicts it.

PHASE 1 APPROVED. Ekaterina opens, plays and restores correctly in FL Studio. Tag it and merge to main.

This message is the current source of truth. It overrides anything in the brief, CLAUDE.md, PLAN.md or my earlier messages that contradicts it. Update those files first, then work.

## 1. PRODUCT
Ekaterina is a professional, lightweight VST3/AU instrument for melodic trap, dark trap and ambient. 40 excellent presets, mostly pianos. Name and bundle IDs are frozen.

Sound goal: intimate, felt, glassy, dreamy. No mechanical noise, no bright classical piano, no cheap synth sound, no EDM harshness.

Priority order: 1) sound quality, 2) lightweight.

## 2. ENGLISH EVERYWHERE
- Plugin: all labels, values, menus, tooltips, messages, presets and tags. Use standard synth terms: Volume, Tone, Attack, Release, Dynamics.
- Project: code, comments, tests, commits, docs and listening kits. Translate existing Spanish.
- Your reports to me.
- If any parameter ID is in Spanish, rename it now, once, then freeze all IDs forever.
- Search for leftover Spanish before the STOP.

## 3. ENGINE: HYBRID
- Synthesized live: pads, bells, keys, textures, halos, glass and air layers (wavetable, additive, FM, modal, granular on our own sound).
- Recordings allowed: soft piano, flute, solo female voice. Anywhere else only if you prove it sounds clearly better.
- One small shared library for all presets, lossless FLAC, no duplicates, shared in memory between instances.
- Every recording gets shaped until it sounds like Ekaterina, not like a stock sample.
- Tuning: exact equal temperament up to C5 (MIDI 72), gentle stretch above, +8 cents maximum. All layers in a preset follow the same curve.
- Log every source and license in SOURCES.md.

## 4. LIMITS
- Full install: target 150 MB, maximum 250 MB
- RAM: target 150 MB or less per preset. The current 475 MB no longer passes.
- CPU: target 8% of one core, maximum 12% (8-note chords, long tails, 48 kHz, 256 samples)
- Silence: almost 0%. Window closed: no graphics work.
- Preset load: under 0.5 s
- Universal binary, vector interface, no WebView, no background processes, no telemetry.
- If a limit hurts the sound, don't hide it. Tell me what doing it right costs, and I decide.

## 5. FIX BEFORE PHASE 2
1. Make the voice-stealing declick test fail when the declick is removed.
2. Label the on-screen keyboard like FL Studio: MIDI note 60 is C5.
3. Tell me what format the samples use in RAM, then bring it down: normalized samples at a lower bit depth, mono body, only the soft layers, trimmed tails, or disk streaming. If a change might be audible, give me a blind A/B.

## 6. PHASE 2, PART 1: SOFT PIANO ONLY
1. You may download the Noct soundbank. Compare it with Pleyel Felt (samples/inbox/) and the soft Salamander layers. If Pleyel Felt isn't there yet, remind me and continue with the others. Pick the best source and explain why in plain language.
2. Fix the phase problem. Never sum L+R to make mono. Compare the best channel per note with our own stereo width, against phase-aligned channels with mono lows. No note may lose more than 3 dB in mono.
3. Give me a blind A/B/C at matched volume:
   A. synthesized only
   B. recording only
   C. recording for the body, synthesis for the halo, glass and air
4. Render each one as: soft, medium and hard single notes; slow minor chords; an original dark trap melody at 140 BPM, alone and over an 808 beat; and a dry version with no effects.
5. Put it in one simple local page: play buttons, instant switching, 1 to 10 scores, notes, and a button that copies my feedback as text.
6. Reveal which is which, plus MB, RAM and CPU, only after I vote. If I hear no difference, the lightest one wins.

STOP there. After I approve the piano, the order is: ambient piano, trap bell, pad, flute, female voice.

## 7. SAVE FOR PHASE 4, DO NOT WORK ON IT NOW
The current interface is temporary and not approved.
- Reference: the mood of Kontakt pianos like Noire and Una Corda. Dark, atmospheric, premium, few controls, one strong central visual. Do not copy their layout, art or names.
- Combine it with the clarity of Serum: a simple, immersive Play page and a precise Edit page.
- The central visual is live vector art that reacts to the notes and changes mood by category.
- No photorealistic pianos, wood or heavy images.
- Bend Range goes in settings, not as a main knob.

## 8. HOW WE WORK
- You cannot hear. Never tell me something sounds good. Tell me what you measured, what changed and what to listen for.
- If my feedback is vague, offer 2 or 3 fixes as A/B/C.
- If a sound fails three rounds, rebuild it another way.
- Write everything I like or reject in TASTE.md and read it before designing any sound.
- Report failures honestly, including weak tests.
- At every STOP, include a table of install size, RAM, CPU playing, CPU in silence and load time, compared with the last phase.

Start now: update the docs, do section 5, then section 6, and STOP with the piano listening kit.
