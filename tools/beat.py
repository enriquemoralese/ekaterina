"""Our own 808 trap beat, synthesized from scratch, to hear the piano in context. No samples from anyone else."""

import numpy as np

from tuning_curve import frequency_hz


def _envelope(n: int, sr: int, decay_s: float) -> np.ndarray:
    return np.exp(-np.arange(n) / (decay_s * sr))


def bass_808(note: int, seconds: float, sr: int, velocity: float = 1.0) -> np.ndarray:
    n = int(seconds * sr)
    t = np.arange(n) / sr
    f = frequency_hz(note)
    glide = f * (1 + 1.6 * np.exp(-t / 0.03))
    phase = 2 * np.pi * np.cumsum(glide) / sr
    body = np.sin(phase) * _envelope(n, sr, 0.9)
    fade = np.minimum(1.0, (n - np.arange(n)) / (0.01 * sr))
    return velocity * np.tanh(1.8 * body) / np.tanh(1.8) * fade


def clap(sr: int, rng: np.random.Generator) -> np.ndarray:
    n = int(0.35 * sr)
    noise = rng.standard_normal(n)
    env = np.zeros(n)
    for offset in (0.0, 0.011, 0.022):
        start = int(offset * sr)
        env[start:] += _envelope(n - start, sr, 0.008 if offset < 0.02 else 0.12)
    spectrum = np.fft.rfft(noise * env)
    f = np.fft.rfftfreq(n, 1 / sr)
    spectrum *= np.exp(-0.5 * (np.log(np.maximum(f, 1) / 1400) / 0.6) ** 2)
    out = np.fft.irfft(spectrum, n)
    return out / (np.max(np.abs(out)) + 1e-12)


def hat(sr: int, rng: np.random.Generator, decay_s: float = 0.03) -> np.ndarray:
    n = int(0.2 * sr)
    noise = rng.standard_normal(n)
    spectrum = np.fft.rfft(noise)
    f = np.fft.rfftfreq(n, 1 / sr)
    spectrum *= 1 / (1 + (7000 / np.maximum(f, 1)) ** 4)
    out = np.fft.irfft(spectrum, n) * _envelope(n, sr, decay_s)
    return out / (np.max(np.abs(out)) + 1e-12)


def trap_beat(bars: int, bpm: float, roots: list[int], sr: int, seed: int = 7) -> np.ndarray:
    """Half-time trap pattern: 808 on the chord root, clap on beat 3, eighth-note hats with rolls."""
    rng = np.random.default_rng(seed)
    sixteenth = 60.0 / bpm / 4
    total = int((bars * 16 * sixteenth + 2.0) * sr)
    out = np.zeros(total)

    def place(sound: np.ndarray, step: float, gain: float) -> None:
        start = int(step * sixteenth * sr)
        end = min(total, start + len(sound))
        out[start:end] += gain * sound[: end - start]

    bass_steps = [0, 6, 10]
    clap_sound = clap(sr, rng)
    for bar in range(bars):
        root = roots[bar % len(roots)]
        for i, step in enumerate(bass_steps):
            following = bass_steps[i + 1] if i + 1 < len(bass_steps) else 16
            length = (following - step) * sixteenth
            place(bass_808(root, length, sr), bar * 16 + step, 0.9)
        place(clap_sound, bar * 16 + 8, 0.45)
        for step in range(0, 16, 2):
            place(hat(sr, rng), bar * 16 + step, 0.16 if step % 4 == 0 else 0.11)
        if bar % 2 == 1:
            for k in range(6):
                place(hat(sr, rng, 0.015), bar * 16 + 12 + k * 2 / 3, 0.08 + 0.01 * k)
    return np.stack([out, out], axis=1)
