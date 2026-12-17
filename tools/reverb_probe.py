"""Measures a reverb impulse response: metallic ringing, echo density, decay per band and stereo width of the tail."""

import argparse
import json
import subprocess
from math import erfc, sqrt
from pathlib import Path

import numpy as np
import soundfile as sf
from scipy.ndimage import median_filter
from scipy.signal import butter, sosfilt

BANDS_HZ = (250, 1000, 4000)


def ringing_db(ir: np.ndarray, sr: int, start_s: float = 0.25, frame: int = 4096, low_hz: float = 150.0, high_hz: float = 8000.0) -> float:
    """Largest narrow peak of the time-averaged tail spectrum above its own 1/3-octave smoothing.

    Every frame is normalised before averaging, so the measure ignores the decay and keeps only modes that ring on.
    """
    mono = ir.mean(axis=1) if ir.ndim == 2 else ir
    tail = mono[int(start_s * sr) :]
    envelope = np.array([np.mean(tail[i : i + frame] ** 2) for i in range(0, len(tail) - frame, frame // 2)])
    if len(envelope) == 0 or envelope.max() <= 0:
        return float("nan")
    usable = np.nonzero(envelope > envelope.max() * 1e-5)[0]
    taper = np.hanning(frame)
    average = np.zeros(frame // 2 + 1)
    for k in usable:
        start = k * (frame // 2)
        spectrum = np.abs(np.fft.rfft(tail[start : start + frame] * taper)) ** 2
        average += spectrum / (spectrum.sum() + 1e-30)
    freqs = np.fft.rfftfreq(frame, 1 / sr)
    level = 10 * np.log10(average + 1e-30)
    log_grid = np.geomspace(low_hz, high_hz, 600)
    on_grid = np.interp(log_grid, freqs, level)
    smooth = median_filter(on_grid, size=int(600 / np.log2(high_hz / low_hz) / 3) | 1, mode="nearest")
    return float(np.max(on_grid - smooth))


def echo_density_time(ir: np.ndarray, sr: int, window_s: float = 0.02, target: float = 0.9) -> float:
    """Seconds until the normalised echo density (Abel and Huang) first reaches the target."""
    mono = ir.mean(axis=1) if ir.ndim == 2 else ir
    half = int(window_s * sr / 2)
    norm = erfc(1 / sqrt(2))
    for centre in range(half, len(mono) - half, half // 2):
        w = mono[centre - half : centre + half]
        sigma = np.sqrt(np.mean(w**2))
        if sigma > 0 and np.mean(np.abs(w) > sigma) / norm >= target:
            return centre / sr
    return float("nan")


def t60_s(ir: np.ndarray, sr: int, centre_hz: float) -> float:
    mono = ir.mean(axis=1) if ir.ndim == 2 else ir
    sos = butter(4, [centre_hz / np.sqrt(2), min(centre_hz * np.sqrt(2), 0.45 * sr)], "bandpass", fs=sr, output="sos")
    energy = np.cumsum((sosfilt(sos, mono) ** 2)[::-1])[::-1]
    curve = 10 * np.log10(energy / energy[0] + 1e-30)
    i5, i35 = np.argmax(curve < -5), np.argmax(curve < -35)
    if i35 <= i5:
        return float("nan")
    return float(60 * (i35 - i5) / sr / 30)


def tail_correlation(ir: np.ndarray, sr: int, start_s: float = 0.2) -> float:
    tail = ir[int(start_s * sr) :]
    return float(np.corrcoef(tail[:, 0], tail[:, 1])[0, 1])


def probe(ir: np.ndarray, sr: int) -> dict:
    return {
        "ringing_db": round(ringing_db(ir, sr), 2),
        "echo_density_s": round(echo_density_time(ir, sr), 3),
        "t60_s": {str(b): round(t60_s(ir, sr, b), 2) for b in BANDS_HZ},
        "tail_lr_correlation": round(tail_correlation(ir, sr), 3),
    }


def main() -> None:
    p = argparse.ArgumentParser()
    p.add_argument("--render", type=Path, required=True)
    p.add_argument("--preset", type=Path, required=True)
    p.add_argument("--samples", type=Path, required=True)
    p.add_argument("--out", type=Path, required=True)
    a = p.parse_args()
    command = [str(a.render), "--preset", str(a.preset), "--impulse-response", "--out", str(a.out), "--samples", str(a.samples)]
    info = json.loads(subprocess.run(command, capture_output=True, text=True, check=True).stdout.strip().splitlines()[-1])
    ir, sr = sf.read(a.out, always_2d=True)
    print(json.dumps({**probe(ir, sr), "cpu_reverb_percent": round(100 * info["cpu_one_core"], 3)}))


if __name__ == "__main__":
    main()
