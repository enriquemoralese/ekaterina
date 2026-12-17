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
from scipy.signal import butter, sosfiltfilt

sys.path.insert(0, str(Path(__file__).resolve().parent))

from analyze_samples import partial_fit_tuning
from tuning_curve import curve_cents

SALAMANDER_FILE = re.compile(r"^(\d{3})_([A-G]#?\d)v(\d{2})\.flac$")
SFZ_REGION = re.compile(r"sample=\S*?(\d{3}_[A-G]#?\dv\d{2}\.flac).*?lokey=(\d+).*?lovel=(\d+)")
PLEYEL_FILE = re.compile(r"^Pleyel Felt-(rr\d)-([pf])-([a-g])(#?)(\d)\.wav$")
PLEYEL_NOTES = {"c": 0, "d": 2, "e": 4, "f": 5, "g": 7, "a": 9, "b": 11}
ONSET_DB = -50.0
END_DB = -72.0
PRE_ROLL_S = 0.001
FADE_IN_S = 0.001
MAX_FADE_OUT_S = 1.0
LOW_CROSSOVER_HZ = 150.0
MAX_MONO_LOSS_DB = 3.0
QUIET_TAKE_DBFS = -40.0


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


def pleyel_root(m: re.Match) -> int:
    return 12 * (int(m.group(5)) + 2) + PLEYEL_NOTES[m.group(3)] + (1 if m.group(4) else 0)


def usable_take(path: Path, root: int) -> bool:
    """A take is usable when it is loud enough to be a note and its pitch can be measured near the expected root."""
    x, sr = sf.read(path, always_2d=True)
    if 20 * np.log10(np.max(np.abs(x)) + 1e-12) < QUIET_TAKE_DBFS:
        return False
    onset = int(np.argmax(np.abs(x[:, 0]) > 0.1 * np.max(np.abs(x[:, 0]))))
    cents, _, _ = partial_fit_tuning(x[:, 0], sr, root, onset)
    return bool(np.isfinite(cents)) and abs(cents) < 50


def pleyel_takes(dspreset: Path) -> dict[int, list[Take]]:
    """Pleyel Felt: two velocity layers (p, f) per root, roots read from the file names; the first round robin unless it is too quiet or not at the named pitch (rr1-f-a#5 plays G#5)."""
    roots: dict[int, dict[str, dict[str, Path]]] = {}
    for f in (dspreset.parent / "Samples").glob("Pleyel Felt-rr*.wav"):
        m = PLEYEL_FILE.match(f.name)
        if m:
            roots.setdefault(pleyel_root(m), {}).setdefault(m.group(2), {})[m.group(1)] = f
    takes: dict[int, list[Take]] = {}
    for root in sorted(roots):
        chosen = []
        for layer, (dynamic, low_velocity) in enumerate((("p", 1), ("f", 81)), start=1):
            options = roots[root].get(dynamic, {})
            path = options.get("rr1") or options.get("rr2")
            if path is None:
                sys.exit(f"Pleyel Felt has no {dynamic} take for note {root}")
            if "rr2" in options and not usable_take(path, root):
                path = options["rr2"]
            chosen.append(Take(path, root, layer, low_velocity))
        takes[root] = chosen
    return takes


def write_flac(path: Path, y: np.ndarray, sr: int, bits: int) -> tuple[float, bytes]:
    """Normalises to -0.3 dBFS peak and writes FLAC; returns the gain in dB that restores the original level."""
    peak = float(np.max(np.abs(y)))
    scale = 10 ** (-0.3 / 20) / peak
    sf.write(path, (y * scale).astype(np.float32), sr, subtype="PCM_16" if bits == 16 else "PCM_24")
    return -20 * np.log10(scale), path.read_bytes()


def main() -> None:
    p = argparse.ArgumentParser()
    p.add_argument("--source", choices=["salamander", "pleyel"], required=True)
    p.add_argument("--origin", type=Path, help="folder of NNN_NoteVxx.flac files (salamander)")
    p.add_argument("--sfz", type=Path, help="original SFZ for velocity floors (salamander)")
    p.add_argument("--dspreset", type=Path, help="Pleyel Felt .dspreset file (pleyel)")
    p.add_argument("--layers", default="1,4,8,12")
    p.add_argument("--stereo", choices=["mono", "aligned"], default="mono")
    p.add_argument("--bits", type=int, choices=[16, 24], default=16)
    p.add_argument("--name", default="Piano")
    p.add_argument("--credit", default="")
    p.add_argument("--out", type=Path, required=True)
    a = p.parse_args()

    if a.source == "salamander":
        layers = [int(c) for c in a.layers.split(",")]
        if layers != sorted(set(layers)) or not all(1 <= c <= 16 for c in layers):
            sys.exit("invalid layers: numbers from 1 to 16, no repeats, in order")
        if a.origin is None or a.sfz is None:
            sys.exit("salamander needs --origin and --sfz")
        takes = salamander_takes(a.origin, a.sfz, layers)
    else:
        if a.dspreset is None:
            sys.exit("pleyel needs --dspreset")
        takes = pleyel_takes(a.dspreset)

    a.out.mkdir(parents=True, exist_ok=True)
    for old in a.out.glob("*.flac"):
        old.unlink()
    roots = sorted(takes)
    channels = smoothed_channels([channel_balance_db(takes[r], max_seconds(r)) for r in roots]) if a.stereo == "mono" else [0] * len(roots)
    zones, report, ram_bytes = [], [], 0
    for root, (low_note, high_note), channel in zip(roots, note_ranges(roots), channels, strict=True):
        audio = []
        for take in takes[root]:
            x, sr = sf.read(take.path, always_2d=True)
            if x.shape[1] == 1:
                x = np.repeat(x, 2, axis=1)
            audio.append((trim(x[:, :2], sr, max_seconds(root)), sr))
        ranges = velocity_ranges([t.low_velocity for t in takes[root]])
        for take, (x, sr), (low_velocity, high_velocity) in zip(takes[root], audio, ranges, strict=True):
            if a.stereo == "mono":
                y = x[:, channel]
                detail = {"channel": "left" if channel == 0 else "right"}
                tuning_signal = y
            else:
                y, delay, width = aligned_stereo(x, sr)
                detail = {"delay_samples": round(delay, 2), "side_width": round(width, 2), "mono_loss_db": round(mono_loss_db(y, sr), 2)}
                tuning_signal = y[:, 0]
            measured = measured_cents(tuning_signal, sr, root)
            name = f"{root:03d}_l{take.layer:02d}.flac"
            gain_db, content = write_flac(a.out / name, y, sr, a.bits)
            ram_bytes += y.size * 2
            zones.append({
                "file": name, "root": root, "lowNote": low_note, "highNote": high_note,
                "lowVelocity": low_velocity, "highVelocity": high_velocity,
                "cents": round(curve_cents(root) - measured, 2), "gainDb": round(gain_db, 3),
                "bytes": len(content), "sha256": hashlib.sha256(content).hexdigest(),
                "measuredCents": round(measured, 2), "seconds": round(len(y) / sr, 2), "source": take.path.name,
            })
            report.append({"root": root, "layer": take.layer, "measured_cents": round(measured, 2), **detail})

    sample_map = {"name": a.name, "credit": a.credit, "stereo": a.stereo, "zones": zones}
    (a.out / "map.json").write_text(json.dumps(sample_map, indent=1, ensure_ascii=False))
    disk = sum(f.stat().st_size for f in a.out.glob("*.flac"))
    print(json.dumps({"zones": len(zones), "ram_mb_int16": round(ram_bytes / 1e6, 1), "disk_mb": round(disk / 1e6, 1), "detail": report}))


if __name__ == "__main__":
    main()
