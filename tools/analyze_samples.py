"""Measures the technical quality of samples: noise, tuning, brightness, attack, decay and stereo phase."""

import json
import re
import sys
from pathlib import Path

import numpy as np
import soundfile as sf

NOTES = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}
ACCIDENTALS = {"": 0, "#": 1, "b": -1}
EXTENSIONS = {".wav", ".flac", ".aif", ".aiff"}


def note_to_midi(name: str) -> int | None:
    found = re.findall(r"([A-G])([#b]?)(-?\d)", name)
    if not found:
        return None
    letter, accidental, octave = found[-1]
    return 12 * (int(octave) + 1) + NOTES[letter] + ACCIDENTALS[accidental]


def rounded(x: float | None, digits: int) -> float | None:
    if x is None or not np.isfinite(x):
        return None
    return round(float(x), digits)


def db(x: float) -> float:
    return 20 * np.log10(max(x, 1e-12))


def rms(x: np.ndarray) -> float:
    return float(np.sqrt(np.mean(x**2))) if len(x) else 0.0


def parabolic_peak(spectrum: np.ndarray, i: int) -> float:
    if i <= 0 or i >= len(spectrum) - 1:
        return float(i)
    a, b, c = np.log(spectrum[i - 1] + 1e-20), np.log(spectrum[i] + 1e-20), np.log(spectrum[i + 1] + 1e-20)
    den = a - 2 * b + c
    return i + (0.5 * (a - c) / den if den != 0 else 0.0)


def single_partial_tuning(x: np.ndarray, sr: int, midi: int, onset: int) -> tuple[float, float]:
    """Deviation in cents of the fundamental and of the second partial from the nominal note."""
    f0 = 440.0 * 2 ** ((midi - 69) / 12)
    start = onset + int(0.15 * sr)
    length = min(len(x) - start, int(max(1.0, 40 / f0) * sr))
    if length < int(0.1 * sr):
        return float("nan"), float("nan")
    segment = x[start : start + length] * np.hanning(length)
    n = 1 << int(np.ceil(np.log2(length * 8)))
    spectrum = np.abs(np.fft.rfft(segment, n))
    resolution = sr / n
    out = []
    for k in (1, 2):
        lo, hi = int(f0 * k * 2 ** (-0.6 / 12) / resolution), int(f0 * k * 2 ** (0.6 / 12) / resolution)
        if hi >= len(spectrum) or hi <= lo:
            out.append(float("nan"))
            continue
        i = lo + int(np.argmax(spectrum[lo:hi]))
        f = parabolic_peak(spectrum, i) * resolution
        out.append(1200 * np.log2(f / (f0 * k)))
    return out[0], out[1]


def partial_fit_tuning(x: np.ndarray, sr: int, midi: int, onset: int, partials: int = 6) -> tuple[float, float, int]:
    """Fits f_k = k F sqrt(1 + B k^2) to the first partials; returns cents of the fitted first partial, B and how many partials were used."""
    nominal = 440.0 * 2 ** ((midi - 69) / 12)
    start = onset + int(0.15 * sr)
    length = min(len(x) - start, int(max(1.0, 40 / nominal) * sr))
    if length < int(0.1 * sr):
        return float("nan"), float("nan"), 0
    segment = x[start : start + length] * np.hanning(length)
    n = 1 << int(np.ceil(np.log2(length * 8)))
    spectrum = np.abs(np.fft.rfft(segment, n))
    resolution = sr / n
    floor = np.median(spectrum) * 30
    measured: list[tuple[int, float, float]] = []
    for k in range(1, partials + 1):
        estimate = k * nominal * np.sqrt(1 + 4e-4 * k * k) if midi < 60 else k * nominal * np.sqrt(1 + 2e-3 * k * k)
        lo = int(min(k * nominal, estimate) * 2 ** (-0.7 / 12) / resolution)
        hi = int(max(k * nominal, estimate) * 2 ** (0.7 / 12) / resolution)
        if hi >= len(spectrum) - 1 or k * nominal > 0.45 * sr:
            break
        i = lo + int(np.argmax(spectrum[lo:hi]))
        if spectrum[i] < floor:
            continue
        measured.append((k, parabolic_peak(spectrum, i) * resolution, float(spectrum[i])))
    if not measured:
        return float("nan"), float("nan"), 0
    ks = np.array([m[0] for m in measured], dtype=float)
    freqs = np.array([m[1] for m in measured])
    weights = np.array([m[2] for m in measured])
    best = (np.inf, 0.0, 0.0)
    for b in np.concatenate([[0.0], np.geomspace(1e-6, 2e-2, 500)]):
        model = ks * np.sqrt(1 + b * ks * ks)
        f = np.exp(np.sum(weights * np.log(freqs / model)) / np.sum(weights))
        error = np.sum(weights * np.log(freqs / (f * model)) ** 2)
        if error < best[0]:
            best = (error, f, b)
    _, f, b = best
    first_partial = f * np.sqrt(1 + b)
    return float(1200 * np.log2(first_partial / nominal)), float(b), len(measured)


def centroid(x: np.ndarray, sr: int) -> float:
    spectrum = np.abs(np.fft.rfft(x * np.hanning(len(x))))
    f = np.fft.rfftfreq(len(x), 1 / sr)
    return float(np.sum(f * spectrum) / (np.sum(spectrum) + 1e-20))


def band_energy(x: np.ndarray, sr: int, lo: float, hi: float) -> float:
    spectrum = np.abs(np.fft.rfft(x * np.hanning(len(x)))) ** 2
    f = np.fft.rfftfreq(len(x), 1 / sr)
    total = np.sum(spectrum) + 1e-20
    return float(np.sum(spectrum[(f >= lo) & (f < hi)]) / total)


def stereo_phase(data: np.ndarray, sr: int, onset: int) -> dict:
    """Loss when summed to mono, correlation, balance and inter-channel delay over the first second and a half."""
    empty = {"mono_loss_db": None, "lr_correlation": None, "lr_balance_db": None, "lr_delay_samples": None}
    if data.shape[1] != 2:
        return empty
    segment = data[onset + int(0.03 * sr) : onset + int(1.5 * sr)]
    left, right = segment[:, 0], segment[:, 1]
    mean_power = (np.mean(left**2) + np.mean(right**2)) / 2
    summed = np.mean(((left + right) / 2) ** 2)
    if mean_power <= 0 or len(segment) < 64:
        return empty
    correlation = float(np.sum(left * right) / np.sqrt(np.sum(left**2) * np.sum(right**2) + 1e-30))
    limit = int(0.002 * sr)
    n = 1 << int(np.ceil(np.log2(2 * len(segment))))
    cross = np.fft.irfft(np.fft.rfft(left, n) * np.conj(np.fft.rfft(right, n)), n)
    window = np.concatenate([cross[-limit:], cross[: limit + 1]])
    delay = int(np.argmax(window)) - limit
    return {
        "mono_loss_db": round(10 * np.log10(summed / mean_power + 1e-30), 1),
        "lr_correlation": round(correlation, 2),
        "lr_balance_db": round(db(rms(left)) - db(rms(right)), 1),
        "lr_delay_samples": delay,
    }


def analyze(path: Path) -> dict:
    try:
        info = sf.info(str(path))
        data, sr = sf.read(str(path), always_2d=True)
    except (RuntimeError, ValueError) as error:
        return {"file": path.name, "error": str(error)}
    if len(data) < max(int(0.05 * sr), 1):
        return {"file": path.name, "error": "empty or too short"}
    if not np.isfinite(data).all():
        return {"file": path.name, "error": "non-finite samples"}
    mono = data.mean(axis=1)
    window = max(int(0.01 * sr), 1)
    env = np.sqrt(np.convolve(mono**2, np.ones(window) / window, mode="same"))
    if float(np.max(env)) < 1e-7:
        return {"file": path.name, "error": "silence"}
    peak = float(np.max(np.abs(data)))
    i_peak = int(np.argmax(env))
    threshold = np.max(env) * 10 ** (-40 / 20)
    onset = int(np.argmax(env > threshold))
    pre = mono[: max(onset - int(0.005 * sr), 0)]
    tail = mono[max(i_peak, len(mono) - int(0.3 * sr)) :] if len(mono) - i_peak > int(0.3 * sr) else mono[:0]
    env_peak_db = db(float(np.max(env)))
    t20 = np.argmax(env[i_peak:] < np.max(env) * 0.1)
    t40 = np.argmax(env[i_peak:] < np.max(env) * 0.01)
    t60 = np.argmax(env[i_peak:] < np.max(env) * 0.001)
    attack = mono[onset : onset + int(0.03 * sr)]
    sustain = mono[onset + int(0.3 * sr) : onset + int(0.8 * sr)]
    midi = note_to_midi(path.stem)
    long_enough = midi is not None and len(mono) - onset > sr
    single = single_partial_tuning(mono, sr, midi, onset) if long_enough else (float("nan"), float("nan"))
    fit = partial_fit_tuning(mono, sr, midi, onset) if long_enough else (float("nan"), float("nan"), 0)
    side = (data[:, 0] - data[:, 1]) / 2 if data.shape[1] == 2 else np.zeros(1)
    mid = (data[:, 0] + data[:, 1]) / 2 if data.shape[1] == 2 else mono
    return {
        "file": path.name,
        "sr": sr,
        "format": info.subtype,
        "channels": info.channels,
        "duration_s": round(len(mono) / sr, 2),
        "peak_dbfs": round(db(peak), 1),
        "dc": round(float(np.mean(mono)), 6),
        "noise_before_db": round(db(rms(pre)) - env_peak_db, 1) if len(pre) > sr * 0.01 else None,
        "noise_tail_db": round(db(rms(tail)) - env_peak_db, 1) if len(tail) else None,
        "tail_dbfs": round(db(rms(tail)), 1) if len(tail) else None,
        "onset_ms": round(1000 * onset / sr, 1),
        "t_minus20_s": round(t20 / sr, 2) if t20 else None,
        "t_minus40_s": round(t40 / sr, 2) if t40 else None,
        "t_minus60_s": round(t60 / sr, 2) if t60 else None,
        "attack_centroid_hz": round(centroid(attack, sr)) if len(attack) > 64 else None,
        "sustain_centroid_hz": round(centroid(sustain, sr)) if len(sustain) > 64 else None,
        "attack_band_2_5k": round(band_energy(attack, sr, 2000, 5000), 3) if len(attack) > 64 else None,
        "attack_air_8k": round(band_energy(attack, sr, 8000, 20000), 4) if len(attack) > 64 else None,
        "cents_f0": rounded(single[0], 1),
        "cents_p2": rounded(single[1], 1),
        "cents_fit": rounded(fit[0], 2),
        "inharmonicity_b": rounded(fit[1], 7),
        "partials_used": fit[2],
        "side_to_mid_db": round(db(rms(side)) - db(rms(mid)), 1),
        **stereo_phase(data, sr, onset),
    }


def main() -> None:
    paths = [Path(p) for p in sys.argv[1:]]
    missing = [str(p) for p in paths if not p.exists()]
    if missing:
        sys.exit(f"missing paths: {', '.join(missing)}")
    files = sorted(
        f
        for p in paths
        for f in ([p] if p.is_file() else p.rglob("*"))
        if f.suffix.lower() in EXTENSIONS and not f.name.startswith("._")
    )
    print(json.dumps([analyze(f) for f in files], ensure_ascii=False, indent=1, allow_nan=False))


if __name__ == "__main__":
    main()
