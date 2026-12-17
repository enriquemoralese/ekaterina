"""Measures how a sound fills its space: band balance, width, mono lows, tail colour and repeating movement."""

import argparse
import json
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
import soundfile as sf
from scipy.signal import butter, sosfiltfilt

sys.path.insert(0, str(Path(__file__).resolve().parent))

from midi_kit import Note, write_midi

BANDS = {"lows_below_150": (20, 150), "low_mids_150_500": (150, 500), "mids_500_2k": (500, 2000), "presence_2k_6k": (2000, 6000), "air_above_6k": (6000, 20000)}


def band_balance(x: np.ndarray, rate: int) -> dict[str, float]:
    """Energy of each band relative to the whole signal, in dB."""
    power = np.sum(np.abs(np.fft.rfft(x, axis=0)) ** 2, axis=1)
    f = np.fft.rfftfreq(len(x), 1 / rate)
    total = power.sum() + 1e-30
    return {name: round(float(10 * np.log10(power[(f >= lo) & (f < hi)].sum() / total + 1e-12)), 1) for name, (lo, hi) in BANDS.items()}


def side_to_mid_db(x: np.ndarray, rate: int, low: float, high: float) -> float:
    """Side energy relative to mid energy inside a band."""
    sos = butter(4, [low, high], "band", fs=rate, output="sos")
    y = sosfiltfilt(sos, x, axis=0)
    mid, side = y.mean(axis=1), (y[:, 0] - y[:, 1]) / 2
    return float(10 * np.log10((np.mean(side**2) + 1e-30) / (np.mean(mid**2) + 1e-30)))


def movement(x: np.ndarray, rate: int, hop_s: float = 0.1) -> np.ndarray:
    """Level of five bands over time in dB, one row per hop, with the slow trend removed."""
    hop = int(hop_s * rate)
    frames = len(x) // hop
    rows = []
    for k in range(frames):
        segment = x[k * hop : (k + 1) * hop].mean(axis=1) * np.hanning(hop)
        power = np.abs(np.fft.rfft(segment)) ** 2
        f = np.fft.rfftfreq(hop, 1 / rate)
        rows.append([10 * np.log10(power[(f >= lo) & (f < hi)].sum() + 1e-12) for lo, hi in ((150, 400), (400, 900), (900, 1800), (1800, 3500), (3500, 8000))])
    levels = np.array(rows)
    t = np.linspace(-1, 1, frames)
    return levels - np.stack([np.polyval(np.polyfit(t, levels[:, b], 1), t) for b in range(levels.shape[1])], axis=1)


def strongest_cycle(levels: np.ndarray, hop_s: float = 0.1, minimum_s: float = 1.0) -> tuple[float, float]:
    """Highest autocorrelation peak of the movement and its period. A perfect repeating LFO reads close to 1."""
    z = levels - levels.mean(axis=0)
    n = len(z)
    energy = float(np.sum(z**2)) + 1e-30
    best, period = 0.0, 0.0
    correlation = np.array([np.sum(z[: n - lag] * z[lag:]) / energy * n / (n - lag) for lag in range(n // 2)])
    below = np.flatnonzero(correlation < 0.2)
    first = max(int(minimum_s / hop_s), int(below[0]) if len(below) else n)
    for lag in range(first, len(correlation) - 1):
        if correlation[lag] > best and correlation[lag] >= correlation[lag - 1] and correlation[lag] >= correlation[lag + 1]:
            best, period = float(correlation[lag]), lag * hop_s
    return round(best, 2), round(period, 1)


def probe(binary: Path, preset: Path, samples: Path, notes: tuple[int, ...] = (57, 60, 64), hold_s: float = 40.0) -> dict:
    """Render a held minor chord and one short chord, and measure both."""
    with tempfile.TemporaryDirectory() as folder:
        def take(name: str, length: float, pitches: tuple[int, ...] = notes) -> tuple[np.ndarray, int]:
            midi, wav = Path(folder) / f"{name}.mid", Path(folder) / f"{name}.wav"
            write_midi(midi, [Note(0.0, length, n, 80) for n in pitches])
            subprocess.run([str(binary), "--preset", str(preset), "--midi", str(midi), "--out", str(wav), "--samples", str(samples)], check=True, capture_output=True)
            return sf.read(wav, always_2d=True)

        held, rate = take("held", hold_s)
        short, _ = take("short", 1.0)
        low, _ = take("low", 8.0, (33,))
    peak = float(np.max(np.abs(held)))
    body = held[int(4 * rate) : int(hold_s * rate)]
    tail = short[int(1.5 * rate) : int(5 * rate)]
    levels = movement(body, rate)
    cycle, period = strongest_cycle(levels)
    return {
        "held_chord_peak_dbfs": round(20 * np.log10(peak + 1e-12), 1),
        "whole_note": band_balance(short[: int(5 * rate)], rate),
        "tail": band_balance(tail, rate),
        "held": band_balance(body, rate),
        "low_note_side_to_mid_below_120_db": round(side_to_mid_db(low, rate, 20, 120), 1),
        "side_to_mid_1k_6k_db": round(side_to_mid_db(tail, rate, 1000, 6000), 1),
        "movement_db": round(float(levels.std()), 2),
        "strongest_cycle": cycle,
        "cycle_seconds": period,
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--render", type=Path, required=True)
    parser.add_argument("--preset", type=Path, nargs="+", required=True)
    parser.add_argument("--samples", type=Path, required=True)
    parser.add_argument("--notes", type=int, nargs="+", default=[57, 60, 64])
    args = parser.parse_args()
    for preset in args.preset:
        print(json.dumps({"preset": preset.stem, **probe(args.render, preset, args.samples, tuple(args.notes))}))


if __name__ == "__main__":
    main()
