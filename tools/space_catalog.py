"""Measures impulse responses side by side: ringing, flutter, decay per band, brightness over time, width, mono loss and nearest neighbours."""

import argparse
import json
import sys
from pathlib import Path

import numpy as np
import soundfile as sf
from scipy.signal import butter, sosfilt

sys.path.insert(0, str(Path(__file__).resolve().parent))

from catalog import spectrogram
from reverb_probe import echo_density_time, ringing_db, t60_s

MOMENTS = (0.0, 0.05, 0.15, 0.4, 0.9, 1.8, 3.5, 6.5, 12.0)
EDGES = (60, 200, 500, 1200, 3000, 7000, 16000)
RINGING_LIMIT_DB = 7.0
FLUTTER_LIMIT = 0.35
MONO_LIMIT_DB = 3.0


def flutter(x: np.ndarray, sr: int) -> float:
    """How strongly the tail repeats itself every 8 to 60 ms, the buzz of two parallel walls."""
    tail = sosfilt(butter(2, (300, 6000), "bandpass", fs=sr, output="sos"), x.mean(axis=1))[int(0.06 * sr) : int(0.7 * sr)]
    if len(tail) < sr // 10:
        return 0.0
    envelope = np.sqrt(np.convolve(tail**2, np.ones(48) / 48, "same"))
    even = envelope / (np.convolve(envelope, np.ones(4801) / 4801, "same") + 1e-12)
    even -= even.mean()
    whole = np.fft.irfft(np.abs(np.fft.rfft(even, 2 * len(even))) ** 2)
    return float(whole[int(0.008 * sr) : int(0.06 * sr)].max() / (whole[0] + 1e-20))


def fingerprint(x: np.ndarray, sr: int) -> np.ndarray:
    """Level of six bands in eight moments, in dB against the whole, with silence held at -60."""
    rows = []
    energy = np.sum(x**2) + 1e-20
    for low, high in zip(EDGES[:-1], EDGES[1:], strict=True):
        band = sosfilt(butter(3, (low, min(high, 0.45 * sr)), "bandpass", fs=sr, output="sos"), x, axis=0) ** 2
        rows.append([10 * np.log10(band[int(a * sr) : int(b * sr)].sum() / energy + 1e-6) for a, b in zip(MOMENTS[:-1], MOMENTS[1:], strict=True)])
    return np.array(rows)


def measure(path: Path) -> dict:
    """Everything known about one place."""
    x, sr = sf.read(path, always_2d=True)
    x = x / np.sqrt(np.sum(x**2) / 2)
    middle, side = x.mean(axis=1), 0.5 * (x[:, 0] - x[:, 1])
    held = np.cumsum(np.sum(x**2, axis=1)[::-1])[::-1]
    spectrum = np.abs(np.fft.rfft(x, axis=0)) ** 2
    hz = np.fft.rfftfreq(len(x), 1 / sr)
    share = lambda low, high: round(float(10 * np.log10(spectrum[(hz >= low) & (hz < high)].sum() / spectrum.sum() + 1e-9)), 1)
    return {
        "name": path.stem,
        "seconds": round(len(x) / sr, 1),
        "ringing_db": round(ringing_db(x, sr, start_s=min(0.25, 0.1 * len(x) / sr)), 1),
        "flutter": round(flutter(x, sr), 2),
        "dense_after_s": round(echo_density_time(x, sr), 3),
        "t60": {b: round(t60_s(x, sr, b), 2) for b in (125, 500, 2000, 8000)},
        "centre_of_energy_s": round(float(np.sum(held[held > 0.5 * held[0]].shape[0]) / sr), 3),
        "lows": share(20, 250),
        "presence": share(2000, 6000),
        "air": share(6000, 20000),
        "side_db": round(float(10 * np.log10(np.mean(side**2) / (np.mean(middle**2) + 1e-20))), 1),
        "mono_loss_db": round(float(10 * np.log10(0.5 * np.mean(np.sum(x**2, axis=1)) / (np.mean(middle**2) + 1e-20))), 2),
        "lean_db": round(float(10 * np.log10(np.sum(x[:, 0] ** 2) / np.sum(x[:, 1] ** 2))), 2),
        "print": fingerprint(x, sr).tolist(),
    }


def distance(a: dict, b: dict) -> float:
    """RMS difference of two fingerprints in dB."""
    return float(np.sqrt(np.mean((np.array(a["print"]) - np.array(b["print"])) ** 2)))


def defects(row: dict) -> list[str]:
    """What makes a place unusable."""
    found = []
    if row["ringing_db"] > RINGING_LIMIT_DB:
        found.append(f"rings {row['ringing_db']} dB")
    if row["flutter"] > FLUTTER_LIMIT:
        found.append(f"flutters {row['flutter']}")
    if row["mono_loss_db"] > MONO_LIMIT_DB:
        found.append(f"loses {row['mono_loss_db']} dB in mono")
    if abs(row["lean_db"]) > 1.5:
        found.append(f"leans {row['lean_db']} dB")
    return found


def main() -> int:
    """Prints one line per place."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--against", type=Path, help="another folder to look for neighbours in")
    parser.add_argument("--pictures", type=Path)
    parser.add_argument("--save", type=Path)
    args = parser.parse_args()
    rows = [measure(p) for p in sorted(args.folder.glob("*.flac"))]
    others = rows + ([measure(p) for p in sorted(args.against.glob("*.flac"))] if args.against else [])
    for row in rows:
        near = sorted((round(distance(row, o), 1), o["name"]) for o in others if o is not row)[:3]
        shown = {k: v for k, v in row.items() if k != "print"}
        print(json.dumps({**shown, "near": near, "defects": defects(row)}))
    if args.pictures:
        args.pictures.mkdir(parents=True, exist_ok=True)
        for p in sorted(args.folder.glob("*.flac")):
            spectrogram(*sf.read(p, always_2d=True), args.pictures / f"{p.stem}.png")
    if args.save:
        args.save.write_text(json.dumps(rows))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
