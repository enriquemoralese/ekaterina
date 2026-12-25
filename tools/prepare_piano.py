"""Prepares a piano sample set: trims, fades, tunes to the instrument curve, fixes stereo phase and writes a zone map."""

import argparse
import hashlib
import json
import re
import sys
from dataclasses import dataclass
from pathlib import Path

import numpy as np
import soundfile as sf
from scipy.signal import butter, resample_poly, sosfiltfilt

sys.path.insert(0, str(Path(__file__).resolve().parent))

from align_layers import align
from analyze_samples import partial_fit_tuning
from tuning_curve import curve_cents

SALAMANDER_FILE = re.compile(r"^(\d{3})_([A-G]#?\d)v(\d{2})\.flac$")
SFZ_REGION = re.compile(r"sample=\S*?(\d{3}_[A-G]#?\dv\d{2}\.flac).*?lokey=(\d+).*?lovel=(\d+)")
ONSET_DB = -50.0
END_DB = -72.0
PRE_ROLL_S = 0.001
FADE_IN_S = 0.001
MAX_FADE_OUT_S = 1.0
LOW_CROSSOVER_HZ = 150.0
MAX_MONO_LOSS_DB = 3.0
MIN_PARTIALS_FOR_INHARMONICITY = 5
INHARMONICITY_RANGE = (1e-5, 0.02)


@dataclass
class Take:
    path: Path
    root: int
    layer: int
    low_velocity: int


def envelope_db(x: np.ndarray, sr: int) -> np.ndarray:
    window = max(int(0.01 * sr), 1)
    power = np.convolve((x**2).mean(axis=1), np.ones(window) / window, mode="same")
    return 10 * np.log10(power + 1e-30)


def trim(x: np.ndarray, sr: int, max_seconds: float) -> np.ndarray:
    """Removes leading silence, cuts the tail below -72 dB from the peak and applies cosine fades."""
    env = envelope_db(x, sr)
    peak = float(env.max())
    start = max(int(np.argmax(env > peak + ONSET_DB)) - int(PRE_ROLL_S * sr), 0)
    above = np.nonzero(env > peak + END_DB)[0]
    end = min(int(above[-1]) + 1, start + int(max_seconds * sr), len(x))
    y = x[start:end].copy()
    fade_in = min(int(FADE_IN_S * sr), len(y))
    y[:fade_in] *= (0.5 - 0.5 * np.cos(np.linspace(0, np.pi, fade_in)))[:, None]
    fade_out = min(int(MAX_FADE_OUT_S * sr), len(y) // 10)
    if fade_out > 0:
        y[-fade_out:] *= (0.5 + 0.5 * np.cos(np.linspace(0, np.pi, fade_out)))[:, None]
    return y


def measured_cents(x: np.ndarray, sr: int, note: int) -> float:
    value, _, _ = partial_fit_tuning(x, sr, note, 0)
    if not np.isfinite(value):
        raise ValueError(f"could not measure the tuning of note {note}")
    return float(value)


def mono_loss_db(x: np.ndarray, sr: int) -> float:
    segment = x[int(0.03 * sr) : int(1.5 * sr)]
    mean_power = (np.mean(segment[:, 0] ** 2) + np.mean(segment[:, 1] ** 2)) / 2
    return float(10 * np.log10(np.mean(((segment[:, 0] + segment[:, 1]) / 2) ** 2) / (mean_power + 1e-30) + 1e-30))


def fractional_delay(x: np.ndarray, delay: float) -> np.ndarray:
    n = 1 << int(np.ceil(np.log2(len(x) + 64)))
    spectrum = np.fft.rfft(x, n) * np.exp(-2j * np.pi * np.fft.rfftfreq(n) * delay)
    return np.fft.irfft(spectrum, n)[: len(x)]


def channel_delay(x: np.ndarray, sr: int) -> float:
    """Delay of the right channel against the left, in samples, with parabolic refinement, within 2 ms."""
    segment = x[int(0.005 * sr) : int(1.5 * sr)]
    limit = int(0.002 * sr)
    n = 1 << int(np.ceil(np.log2(2 * len(segment))))
    cross = np.fft.irfft(np.fft.rfft(segment[:, 1], n) * np.conj(np.fft.rfft(segment[:, 0], n)), n)
    window = np.concatenate([cross[-limit:], cross[: limit + 1]])
    i = int(np.argmax(window))
    offset = 0.0
    if 0 < i < len(window) - 1:
        a, b, c = window[i - 1], window[i], window[i + 1]
        den = a - 2 * b + c
        offset = 0.5 * (a - c) / den if den != 0 else 0.0
    return i - limit + offset


def aligned_stereo(x: np.ndarray, sr: int) -> tuple[np.ndarray, float, float]:
    """Option B: aligns the right channel to the left, makes the lows mono and narrows the side until mono loss is at most 3 dB."""
    delay = channel_delay(x, sr)
    left = x[:, 0]
    right = fractional_delay(x[:, 1], -delay)
    low = butter(4, LOW_CROSSOVER_HZ, "low", fs=sr, output="sos")
    low_mid = sosfiltfilt(low, (left + right) / 2)
    left = left - sosfiltfilt(low, left) + low_mid
    right = right - sosfiltfilt(low, right) + low_mid
    mid, side = (left + right) / 2, (left - right) / 2
    width = 1.0
    y = np.stack([mid + side, mid - side], axis=1)
    while mono_loss_db(y, sr) < -MAX_MONO_LOSS_DB and width > 0.05:
        width *= 0.85
        y = np.stack([mid + width * side, mid - width * side], axis=1)
    return y, float(delay), width


def channel_balance_db(takes: list[Take], max_s: float) -> float:
    """Left minus right energy in dB over the first 1.5 s, summed over every velocity layer of the note."""
    energy = np.zeros(2)
    for take in takes:
        x, sr = sf.read(take.path, always_2d=True)
        if x.shape[1] == 1:
            return 0.0
        segment = trim(x[:, :2], sr, max_s)[: int(1.5 * sr)]
        energy += np.mean(segment**2, axis=0)
    return float(10 * np.log10((energy[0] + 1e-30) / (energy[1] + 1e-30)))


def smoothed_channels(balances: list[float], width: int = 5) -> list[int]:
    """Option A: per note, the channel with more energy, smoothed with a running median over neighbouring notes so the mic does not flip back and forth."""
    half = width // 2
    channels = []
    for i in range(len(balances)):
        window = balances[max(0, i - half) : i + half + 1]
        channels.append(0 if float(np.median(window)) >= 0 else 1)
    return channels


def velocity_floors(sfz: Path) -> dict[str, int]:
    """Lowest velocity of each file on its own key, from the original SFZ."""
    floors: dict[str, int] = {}
    for line in sfz.read_text(errors="replace").splitlines():
        m = SFZ_REGION.search(line)
        if m and int(m.group(1)[:3]) == int(m.group(2)):
            floors[m.group(1)] = int(m.group(3))
    return floors


def velocity_ranges(floors: list[int]) -> list[tuple[int, int]]:
    """Splits 1..127 between the chosen layers using each layer's original lower velocity."""
    starts = [1] + floors[1:]
    return [(starts[i], (starts[i + 1] - 1) if i + 1 < len(starts) else 127) for i in range(len(starts))]


def note_ranges(roots: list[int]) -> list[tuple[int, int]]:
    ranges = []
    for i, r in enumerate(roots):
        low = roots[i - 1] + (r - roots[i - 1]) // 2 + 1 if i > 0 else max(r - 3, 0)
        high = r + (roots[i + 1] - r) // 2 if i + 1 < len(roots) else min(r + 7, 127)
        ranges.append((low, high))
    return ranges


def max_seconds(note: int) -> float:
    return 12.0 if note < 48 else 9.0 if note < 72 else 6.0


def salamander_takes(origin: Path, sfz: Path, layers: list[int]) -> dict[int, list[Take]]:
    files: dict[tuple[int, int], Path] = {}
    for f in origin.iterdir():
        m = SALAMANDER_FILE.match(f.name)
        if m:
            files[(int(m.group(1)), int(m.group(3)))] = f
    floors = velocity_floors(sfz)
    takes: dict[int, list[Take]] = {}
    for root in sorted({n for n, _ in files}):
        missing = [layer for layer in layers if (root, layer) not in files]
        if missing:
            sys.exit(f"layers {missing} of note {root} are missing")
        takes[root] = [Take(files[(root, layer)], root, layer, floors.get(files[(root, layer)].name, 1)) for layer in layers]
    return takes


def mid_side(y: np.ndarray, decimation: int) -> tuple[np.ndarray, np.ndarray]:
    """Mid at full rate and side band-limited and decimated: above about 11 kHz the image becomes mono."""
    mid = (y[:, 0] + y[:, 1]) / 2
    side = (y[:, 0] - y[:, 1]) / 2
    if decimation > 1:
        side = resample_poly(side, 1, decimation)
    return mid, side


def smoothed_inharmonicity(measured: dict[int, float | None]) -> dict[int, float]:
    """Keeps reliable per-root measurements and fills the rest from a straight line in log B fitted to them."""
    good = {r: b for r, b in measured.items() if b is not None}
    if len(good) < 3:
        return {}
    roots = np.array(sorted(good))
    slope, intercept = np.polyfit(roots, np.log10([good[r] for r in roots]), 1)
    return {r: (good[r] if r in good else float(10 ** (intercept + slope * r))) for r in measured}


def reliable_inharmonicity(signal: np.ndarray, sr: int, root: int) -> float | None:
    _, b, used = partial_fit_tuning(signal, sr, root, 0)
    low, high = INHARMONICITY_RANGE
    return float(b) if used >= MIN_PARTIALS_FOR_INHARMONICITY and np.isfinite(b) and low < b < high else None


def write_flac(path: Path, y: np.ndarray, sr: int, bits: int) -> tuple[float, bytes]:
    """Normalises to -0.3 dBFS peak and writes FLAC; returns the gain in dB that restores the original level."""
    peak = float(np.max(np.abs(y)))
    scale = 10 ** (-0.3 / 20) / peak
    sf.write(path, (y * scale).astype(np.float32), sr, subtype="PCM_16" if bits == 16 else "PCM_24")
    return -20 * np.log10(scale), path.read_bytes()


def main() -> None:
    p = argparse.ArgumentParser()
    p.add_argument("--origin", type=Path, required=True, help="folder of NNN_NoteVxx.flac files")
    p.add_argument("--sfz", type=Path, required=True, help="original SFZ, for velocity floors")
    p.add_argument("--layers", default="1,4,8,12")
    p.add_argument("--stereo", choices=["mono", "aligned"], default="mono")
    p.add_argument("--side-decimation", type=int, choices=[1, 2], default=2, help="aligned only: store the side at the full or half sample rate")
    p.add_argument("--bits", type=int, choices=[16, 24], default=16)
    p.add_argument("--name", default="Piano")
    p.add_argument("--credit", default="")
    p.add_argument("--out", type=Path, required=True)
    a = p.parse_args()

    layers = [int(c) for c in a.layers.split(",")]
    if layers != sorted(set(layers)) or not all(1 <= c <= 16 for c in layers):
        sys.exit("invalid layers: numbers from 1 to 16, no repeats, in order")
    takes = salamander_takes(a.origin, a.sfz, layers)

    a.out.mkdir(parents=True, exist_ok=True)
    for old in a.out.glob("*.flac"):
        old.unlink()
    roots = sorted(takes)
    channels = smoothed_channels([channel_balance_db(takes[r], max_seconds(r)) for r in roots]) if a.stereo == "mono" else [0] * len(roots)
    zones, report, ram_bytes, measured_b = [], [], 0, {}
    for root, (low_note, high_note), channel in zip(roots, note_ranges(roots), channels, strict=True):
        audio = []
        for take in takes[root]:
            x, sr = sf.read(take.path, always_2d=True)
            if x.shape[1] == 1:
                x = np.repeat(x, 2, axis=1)
            audio.append((trim(x[:, :2], sr, max_seconds(root)), sr))
        ranges = velocity_ranges([t.low_velocity for t in takes[root]])
        root_b = []
        for take, (x, sr), (low_velocity, high_velocity) in zip(takes[root], audio, ranges, strict=True):
            name = f"{root:03d}_l{take.layer:02d}.flac"
            zone = {"file": name, "root": root, "lowNote": low_note, "highNote": high_note,
                    "lowVelocity": low_velocity, "highVelocity": high_velocity}
            if a.stereo == "mono":
                y = x[:, channel]
                detail = {"channel": "left" if channel == 0 else "right"}
                tuning_signal = y
                zone["gainDb"], content = write_flac(a.out / name, y, sr, a.bits)
                ram_bytes += y.size * 2
            else:
                y, delay, width = aligned_stereo(x, sr)
                detail = {"delay_samples": round(delay, 2), "side_width": round(width, 2), "mono_loss_db": round(mono_loss_db(y, sr), 2)}
                mid, side = mid_side(y, a.side_decimation)
                tuning_signal = mid
                zone["gainDb"], content = write_flac(a.out / name, mid, sr, a.bits)
                ram_bytes += mid.size * 2
                if np.max(np.abs(side)) > 1e-7:
                    side_name = f"{root:03d}_l{take.layer:02d}_side.flac"
                    zone["sideFile"] = side_name
                    zone["sideDecimation"] = a.side_decimation
                    zone["sideGainDb"], side_content = write_flac(a.out / side_name, side, sr // a.side_decimation, a.bits)
                    zone["sideBytes"] = len(side_content)
                    zone["sideSha256"] = hashlib.sha256(side_content).hexdigest()
                    ram_bytes += side.size * 2
            measured = measured_cents(tuning_signal, sr, root)
            root_b.append(reliable_inharmonicity(tuning_signal, sr, root))
            zone["gainDb"] = round(zone["gainDb"], 3)
            if "sideGainDb" in zone:
                zone["sideGainDb"] = round(zone["sideGainDb"], 3)
            zone.update({"cents": round(curve_cents(root) - measured, 2), "bytes": len(content), "sha256": hashlib.sha256(content).hexdigest(),
                         "measuredCents": round(measured, 2), "seconds": round(len(y) / sr, 2), "source": take.path.name})
            zones.append(zone)
            report.append({"root": root, "layer": take.layer, "measured_cents": round(measured, 2), **detail})
        found = [b for b in root_b if b is not None]
        measured_b[root] = float(np.median(found)) if found else None

    inharmonicity = smoothed_inharmonicity(measured_b)
    for zone in zones:
        if zone["root"] in inharmonicity:
            zone["inharmonicity"] = round(inharmonicity[zone["root"]], 7)

    sample_map = {"name": a.name, "credit": a.credit, "stereo": a.stereo, "zones": zones}
    (a.out / "map.json").write_text(json.dumps(sample_map, indent=1, ensure_ascii=False))
    align(a.out)
    disk = sum(f.stat().st_size for f in a.out.glob("*.flac"))
    print(json.dumps({"zones": len(zones), "ram_mb_int16": round(ram_bytes / 1e6, 1), "disk_mb": round(disk / 1e6, 1),
                      "inharmonicity_measured_roots": sum(b is not None for b in measured_b.values()), "detail": report}))


if __name__ == "__main__":
    main()
