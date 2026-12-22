"""Measure every shipped preset: loudness, peak, CPU, playable range, bell inharmonicity and how different the sounds are."""

import argparse
import json
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np
import soundfile as sf

sys.path.insert(0, str(Path(__file__).resolve().parent))
from loudness import integrated_lufs, true_peak_dbtp
from midi_kit import Note, write_midi

ROOT = Path(__file__).resolve().parent.parent
RENDERER = ROOT / "build" / "render" / "ekaterina_render_artefacts" / "Release" / "ekaterina_render"
SAMPLES = ROOT / "samples" / "built"
PRESETS = ROOT / "presets"
APPROVED = ("Soft Piano", "Ambient Piano", "Warm Pad", "Glass Pad")
CHORDS = ((57, 60, 64, 71), (53, 57, 60, 67), (48, 55, 60, 64), (55, 59, 62, 69))
RANGE_NOTES = (36, 48, 60, 72, 84, 96)
RANGE_SECONDS = 2.0
WORKERS = 4
BANDS = 32
TARGET_LUFS = -26.0
PEAK_LIMIT_DB = -1.0


def phrase() -> list[Note]:
    """Four close chords and a short top line, two seconds per chord."""
    notes = [Note(2.0 * i, 1.9, n, 88) for i, chord in enumerate(CHORDS) for n in chord]
    return notes + [Note(2.0 * i + 1.0, 0.8, chord[-1] + 5, 100) for i, chord in enumerate(CHORDS)]


def single_notes(preset: Path, folder: Path) -> list[np.ndarray]:
    """The first two seconds of each range note, rendered alone so no earlier tail can hide a missing one."""
    takes = []
    for note in RANGE_NOTES:
        out = folder / f"{preset.stem}-{note}.wav"
        render(preset, folder / f"note-{note}.mid", out)
        audio, sr = sf.read(out, always_2d=True)
        takes.append(audio[: int(RANGE_SECONDS * sr)])
    return takes


def fingerprint(audio: np.ndarray, sr: int) -> np.ndarray:
    """Average level per third-octave-like band in eight time slices, centred so loudness does not count."""
    mono = audio[: 8 * sr].mean(axis=1)
    edges = np.geomspace(80, 15000, BANDS + 1)
    rows = []
    for part in np.array_split(mono, 8):
        power = np.abs(np.fft.rfft(part * np.hanning(len(part)))) ** 2
        hz = np.fft.rfftfreq(len(part), 1 / sr)
        rows.append([10 * np.log10(power[(hz >= a) & (hz < b)].sum() + 1e-9) for a, b in zip(edges[:-1], edges[1:], strict=True)])
    levels = np.array(rows)
    levels = np.maximum(levels, levels.max() - 70)
    return levels - levels.mean()


def inharmonic_share_db(audio: np.ndarray, sr: int, hz: float) -> float:
    """Energy away from the harmonics of a note against all its energy, in dB."""
    part = audio.mean(axis=1)[int(0.3 * sr) : int(1.5 * sr)]
    power = np.abs(np.fft.rfft(part * np.blackman(len(part)))) ** 2
    f = np.fft.rfftfreq(len(part), 1 / sr)
    distance = np.abs(f - hz * np.round(f / hz))
    audible = f > 0.4 * hz
    return float(10 * np.log10(power[audible & (distance > 0.04 * hz)].sum() / power[audible].sum() + 1e-12))


def render(preset: Path, midi: Path, out: Path) -> dict:
    """Render one take and return the renderer's own report."""
    done = subprocess.run(
        [str(RENDERER), "--preset", str(preset), "--midi", str(midi), "--out", str(out), "--samples", str(SAMPLES)],
        check=True, capture_output=True, text=True,
    )
    return json.loads(done.stdout)


def measure(preset: Path, folder: Path) -> dict:
    """All measurements for one preset."""
    info = json.loads(preset.read_text())
    report = render(preset, folder / "phrase.mid", folder / f"{preset.stem}.wav")
    audio, sr = sf.read(folder / f"{preset.stem}.wav", always_2d=True)
    slices = single_notes(preset, folder)
    levels = [20 * np.log10(np.sqrt(np.mean(s**2)) + 1e-9) for s in slices]
    middle = slices[RANGE_NOTES.index(72)]
    mid = audio.mean(axis=1)
    return {
        "path": preset, "name": info["name"], "category": info["category"],
        "lufs": integrated_lufs(audio, sr), "peak": true_peak_dbtp(audio), "cpu": 100 * report["cpu_one_core"],
        "mono_loss": float(10 * np.log10(np.mean(audio**2) / (np.mean(mid**2) + 1e-20))),
        "range_db": float(max(levels) - min(levels)), "lowest": float(min(levels)),
        "inharmonic": inharmonic_share_db(middle, sr, 440 * 2 ** ((72 - 69) / 12)),
        "print": fingerprint(audio, sr),
    }


def catalogue(presets: list[Path], folder: Path) -> list[dict]:
    """Measure the presets a few at a time and add each one's nearest neighbour."""
    write_midi(folder / "phrase.mid", phrase())
    for note in RANGE_NOTES:
        write_midi(folder / f"note-{note}.mid", [Note(0, 1.5, note, 95)])
    with ThreadPoolExecutor(max_workers=WORKERS) as pool:
        rows = list(pool.map(lambda p: measure(p, folder), presets))
    for row in rows:
        others = [(float(np.sqrt(np.mean((row["print"] - o["print"]) ** 2))), o["name"]) for o in rows if o is not row]
        row["distance"], row["nearest"] = min(others, default=(float("inf"), "-"))
    return rows


def matched_gain(current: float, lufs: float, peak: float) -> float:
    """Master gain that reaches the target loudness without passing the peak limit."""
    if not np.isfinite(lufs):
        raise ValueError("the preset rendered silence")
    change = min(TARGET_LUFS - lufs, PEAK_LIMIT_DB - peak)
    return float(np.floor(np.clip(current + change, -24, 24) * 10 + 1e-6) / 10)


def main() -> int:
    """Print the table; --match writes the master gain of every sound that is not locked."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--match", action="store_true")
    parser.add_argument("--only", nargs="*")
    args = parser.parse_args()
    presets = [p for p in sorted(PRESETS.glob("*.json")) if not args.only or p.stem in args.only]
    with tempfile.TemporaryDirectory() as folder:
        rows = catalogue(presets, Path(folder))
    for row in sorted(rows, key=lambda r: (r["category"], r["name"])):
        print(f"{row['category']:6}{row['name']:18}{row['lufs']:7.1f} LUFS {row['peak']:6.1f} dBTP {row['cpu']:5.1f} % "
              f"mono {row['mono_loss']:4.1f} range {row['range_db']:5.1f} inh {row['inharmonic']:6.1f} "
              f"near {row['distance']:5.1f} {row['nearest']}")
    if args.match:
        for row in rows:
            if row["name"] in APPROVED:
                continue
            path = row["path"]
            data = json.loads(path.read_text())
            master = data["patch"].setdefault("master", {"gainDb": 0})
            master["gainDb"] = matched_gain(master.get("gainDb", 0), row["lufs"], row["peak"])
            path.write_text(json.dumps(data, indent=1) + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
