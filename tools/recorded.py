"""Builds the sample sets that come from real CC0 recordings: string sections, horns, wine glasses, struck metal and an upright piano.

The held ones loop without a seam, with the same machinery as the choirs. The struck ones ring until they end.
"""

import argparse
import json
import re
import shutil
import subprocess
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
from typing import NamedTuple

import numpy as np
import soundfile as sf
from scipy.ndimage import median_filter, minimum_filter1d, uniform_filter1d
from scipy.signal import butter, resample_poly, sosfiltfilt

sys.path.insert(0, str(Path(__file__).resolve().parent))
from choir import ATTACK_SECONDS, LOOP_SECONDS, endless, in_tune, steady
from prepare_piano import aligned_stereo, note_ranges, trim
from studio import SR, highpass, store
from tuning_curve import curve_cents

ROOT = Path(__file__).resolve().parent.parent
RAW = ROOT / "samples" / "raw"
VCSL = RAW / "vcsl_sel"
VSCO = RAW / "vsco2"
BUILT = ROOT / "samples" / "built"
STRUCK = VCSL / "Idiophones" / "Struck Idiophones"
GLASSES = VCSL / "Idiophones" / "Friction Idiophones" / "Wine Glasses" / "Sustains"
KNIGHT = VCSL / "Chordophones" / "Zithers" / "Upright Piano, Knight" / "Sustains"
PITCH = re.compile(r"_([A-G]#?)(-?\d)(?=[_.])")
NAMES = ("C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B")
WIDEST = 0.7
WORKERS = 8
VCSL_CREDIT = "VCSL, Versilian Studios, CC0 1.0"
VSCO_CREDIT = "VSCO 2 Community Edition, Versilian Studios, CC0 1.0"


class HeldSet(NamedTuple):
    name: str
    sources: tuple[tuple[Path, str], ...]
    roots: tuple[int, ...]
    together: int
    skip: float
    top_hz: float
    level_db: float
    release: float
    credit: str


class StruckSet(NamedTuple):
    name: str
    source: Path
    layers: tuple[tuple[str, int, int], ...]
    seconds: float
    top_hz: float
    level_db: float
    release: float
    strike_db: float
    above: int = 0


HELD = {
    "studio_ensemble": HeldSet("Recorded string sections", ((VSCO / "Strings/Cello Section/susvib", "*.wav"), (VSCO / "Strings/Viola Section/susvib", "*.wav"),
                               (VSCO / "Strings/Violin Section/susVib", "*.wav")), tuple(range(36, 88, 3)), 3, 0.7, 12000, -20.5, 1.2, VSCO_CREDIT),
    "studio_glass": HeldSet("Bowed wine glasses", ((GLASSES / "Fast", "*.wav"),), (75, 78, 82, 86), 1, 1.5, 12000, -20.0, 1.4, VCSL_CREDIT),
    "horns": HeldSet("Recorded horns", ((VSCO / "Brass/F Horn/sus", "*.wav"),), tuple(range(36, 78, 3)), 2, 0.5, 9000, -20.0, 0.7, VSCO_CREDIT),
    "bowed_vibes": HeldSet("Bowed vibraphone", ((STRUCK / "Vibraphone/Bowed", "*.wav"),), (57, 64, 67, 74, 81, 88), 1, 2.0, 12000, -20.0, 1.6, VCSL_CREDIT),
}
RINGING = {
    "vibraphone": StruckSet("Vibraphone, soft mallets", STRUCK / "Vibraphone" / "Soft Mallets", (("_v2_", 1, 127),), 11.0, 12000, -19.0, 0.6, 10.0, 57),
    "hand_chimes": StruckSet("Hand chimes", STRUCK / "Hand Chimes", (("_main", 1, 127),), 9.0, 12000, -19.0, 0.8, 13.0),
    "glockenspiel": StruckSet("Glockenspiel", STRUCK / "Glockenspiel", (("glock_medium", 1, 127),), 6.5, 14000, -20.0, 0.8, 18.0),
    "tubular_bells": StruckSet("Tubular bells", STRUCK / "Tubular Bells 2", (("_v2_", 1, 95), ("_v4_", 96, 127)), 14.0, 12000, -19.0, 1.2, 14.0),
}
KNIGHT_SPLIT = 72


def named_note(path: Path) -> int:
    """MIDI note in the name of a Versilian file, where middle C is C3."""
    pitch, octave = PITCH.findall(path.name)[-1]
    return 12 * (int(octave) + 2) + NAMES.index(pitch)


def true_note(x: np.ndarray, rate: int, note: int) -> float:
    """Exact pitch of a recording near its name, from its first partial, or the second when the first is weak."""
    piece = x[int(0.15 * rate) : int(2.5 * rate)].mean(axis=1)
    size = 1 << 20
    level = np.abs(np.fft.rfft(piece * np.hanning(len(piece)), size))
    f = np.fft.rfftfreq(size, 1 / rate)
    found = []
    for partial in (1, 2):
        hz = partial * 440 * 2 ** ((note - 69) / 12)
        near = np.nonzero(np.abs(f / hz - 1) < 0.035)[0]
        i = near[np.argmax(level[near])]
        found.append((level[i], 69 + 12 * np.log2(f[i] / partial / 440)))
    return found[0][1] if found[0][0] > 0.05 * found[1][0] else found[1][1]


def read(path: Path) -> tuple[np.ndarray, int]:
    """Two channels, whatever the file has."""
    x, rate = sf.read(path, always_2d=True)
    return (np.repeat(x, 2, axis=1) if x.shape[1] == 1 else x[:, :2]), rate


def narrowed(y: np.ndarray, below: float = 260) -> np.ndarray:
    """Mono below a frequency, the same energy on both sides and a side that never costs more than about 2.3 dB in mono."""
    above = butter(2, below, "highpass", fs=SR, output="sos")
    middle = y.mean(axis=1)
    side = sosfiltfilt(above, 0.5 * (y[:, 0] - y[:, 1]))
    upper = sosfiltfilt(above, middle)
    side -= upper * np.dot(middle, side) / (np.dot(middle, upper) + 1e-12)
    side *= min(1.0, np.sqrt(WIDEST * np.mean(middle**2) / (np.mean(side**2) + 1e-12)))
    return np.stack([middle + side, middle - side], 1)


def without_ticks(y: np.ndarray) -> np.ndarray:
    """The bow catches on glass and metal: bursts over 4 kHz that stand out from their surroundings, brought back to them."""
    step = SR // 1000
    count = len(y) // step
    for edge in (7000, 4000):
        high = sosfiltfilt(butter(4, edge, "high", fs=SR, output="sos"), y, axis=0)
        level = np.sqrt((high[: count * step] ** 2).reshape(count, step, -1).mean(axis=(1, 2))) + 1e-9
        least = minimum_filter1d(np.minimum(1.0, 1.4 * median_filter(level, 201, mode="nearest") / level), 5)
        gain = np.interp(np.arange(len(y)), (np.arange(count) + 0.5) * step, uniform_filter1d(least, 3))
        y = y - high * (1 - gain)[:, None]
    return y


def off_cents(loop: np.ndarray, hz: float) -> float:
    """How far the first partials of a loop are from its note, weighted by their power."""
    power = np.abs(np.fft.rfft(loop.mean(axis=1) * np.hanning(len(loop)))) ** 2
    f = np.fft.rfftfreq(len(loop), 1 / SR)
    away, weight = 0.0, 0.0
    for partial in (1, 2, 3, 4):
        near = np.abs(f / (partial * hz) - 1) < 0.02
        amount = np.sqrt(power[near].sum())
        away += amount * 1200 * np.log2(np.sum(f[near] * power[near]) / power[near].sum() / (partial * hz))
        weight += amount
    return float(away / weight)


def held_zone(job: tuple) -> dict:
    """One held note made of the nearest recordings, each looped on its own."""
    name, folder, root, paths = job
    kind = HELD[name]
    loop, begin = int(LOOP_SECONDS * SR), int(ATTACK_SECONDS * SR)
    rng = np.random.default_rng([root, len(name), sum(name.encode())])
    hz = round(440 * 2 ** ((root - 69) / 12) * LOOP_SECONDS) / LOOP_SECONDS
    exact = 69 + 12 * np.log2(hz / 440)
    near = sorted(paths, key=lambda p: (abs(named_note(p) - root), str(p)))[: kind.together]
    out = np.zeros((loop, 2))
    for order, path in enumerate(near):
        x, rate = read(path)
        note = true_note(x, rate, named_note(path))
        level = np.sqrt(np.convolve((x[:: rate // 1000] ** 2).mean(axis=1), np.ones(200) / 200, mode="same"))
        loud = np.nonzero(level > 0.25 * np.quantile(level, 0.9))[0] / (rate // (rate // 1000))
        piece = in_tune(x[int((loud[0] + kind.skip) * rate) : int((loud[-1] - 0.3) * rate)], rate, note, exact)
        voice = endless(piece, rng, hz if kind.together == 1 else 0.0)
        voice /= np.sqrt(np.mean(voice**2))
        out += voice if order % 2 == 0 else voice[:, ::-1]
    out *= (steady(out) if name == "studio_ensemble" else steady(out, 1.0, 0.1))[:, None]
    top = butter(2, kind.top_hz, fs=SR, output="sos")
    low = butter(2, 0.6 * hz, "high", fs=SR, output="sos")
    circle = np.concatenate([out] * 3)
    circle = sosfiltfilt(low, sosfiltfilt(top, circle, axis=0), axis=0)
    clean = narrowed(without_ticks(circle) if kind.together == 1 else circle)[loop : 2 * loop]
    if kind.together == 1:
        clean *= steady(clean, 1.0, 0.1)[:, None]
    timeline = np.arange(begin + loop + 64)
    y = clean[(timeline - begin) % loop] * (np.clip(timeline / (0.12 * SR), 0, 1) ** 1.5)[:, None]
    info = store(folder / f"{root:03d}.flac", y / np.sqrt(np.mean(y[begin : begin + loop] ** 2)))
    peak = info.pop("peak")
    low_note, high_note = dict(zip(kind.roots, note_ranges(list(kind.roots)), strict=True))[root]
    return {**info, "root": root, "lowNote": 0 if root == kind.roots[0] else low_note, "highNote": 127 if root == kind.roots[-1] else high_note,
            "lowVelocity": 1, "highVelocity": 127, "gainDb": round(20 * np.log10(peak), 3), "cents": round(curve_cents(root) + 100 * (root - exact) - off_cents(y[begin : begin + loop], hz), 2),
            "loopStart": begin, "loopEnd": begin + loop, "sources": [p.name for p in near]}


def opening_level(y: np.ndarray) -> float:
    """How loud the first 0.4 s are."""
    return float(np.sqrt(np.mean(y[: int(0.4 * SR)] ** 2)))


def even_strike(y: np.ndarray, most_db: float) -> np.ndarray:
    """The first 0.4 s at one level, and a hit that stands out more than `most_db` over it held down until it has passed."""
    hit = np.abs(y[: int(0.06 * SR)]).max(axis=1)
    peak = int(np.argmax(hit))
    seconds = np.arange(len(y)) / SR
    past = np.clip((seconds - peak / SR - 0.004) / 0.07, 0, 1)
    opening = (0.5 - 0.5 * np.cos(np.pi * past))[:, None]
    held = y
    for _ in range(4):
        least = min(1.0, 10 ** (most_db / 20) * opening_level(held) / hit[peak])
        held = y * (least + (1 - least) * opening)
    return held / opening_level(held)


def struck_zone(job: tuple) -> dict:
    """One ringing hit, tuned by its zone, aligned in phase and levelled so every note matches, with its fundamental in the middle."""
    name, folder, path, low, high, roots = job
    kind = RINGING[name]
    root = named_note(path)
    x, rate = read(path)
    note = true_note(x, rate, root)
    y = trim(x, rate, kind.seconds)
    if rate != SR:
        y = resample_poly(y, 160, 147, axis=0)
    hz = 440 * 2 ** ((root - 69) / 12)
    y = highpass(sosfiltfilt(butter(2, kind.top_hz, fs=SR, output="sos"), y, axis=0), 0.6 * hz)
    y = narrowed(aligned_stereo(y, SR)[0], max(260, 1.6 * hz))
    for _ in range(3):
        y = even_strike(y, kind.strike_db)
    info = store(folder / f"{root:03d}_{low:03d}.flac", y)
    peak = info.pop("peak")
    low_note, high_note = dict(zip(roots, note_ranges(roots), strict=True))[root]
    return {**info, "root": root, "lowNote": 0 if root == roots[0] else low_note, "highNote": 127 if root == roots[-1] else high_note,
            "lowVelocity": low, "highVelocity": high, "gainDb": round(20 * np.log10(peak), 3), "cents": round(curve_cents(root) + 100 * (root - note), 2), "source": path.name}


def build_held(name: str, folder: Path, pool: ProcessPoolExecutor) -> dict:
    """Every root of a held set."""
    kind = HELD[name]
    paths = [p for source, pattern in kind.sources for p in sorted(source.glob(pattern))]
    zones = list(pool.map(held_zone, [(name, folder, root, paths) for root in kind.roots]))
    return {"name": kind.name, "attack": 0.15, "release": kind.release, "levelDb": kind.level_db, "credit": kind.credit, "zones": zones}


def build_struck(name: str, folder: Path, pool: ProcessPoolExecutor) -> dict:
    """Every root and layer of a struck set, one take for each."""
    kind = RINGING[name]
    jobs = []
    for mark, low, high in kind.layers:
        takes: dict[int, Path] = {}
        for path in sorted(kind.source.glob(f"*{mark}*.wav")):
            takes.setdefault(named_note(path), path)
        roots = sorted(r for r in takes if r > kind.above)
        jobs += [(name, folder, takes[r], low, high, roots) for r in roots]
    return {"name": kind.name, "release": kind.release, "levelDb": kind.level_db, "credit": VCSL_CREDIT, "zones": list(pool.map(struck_zone, jobs))}


def build_knight(out: Path) -> Path:
    """The upright, renamed the way prepare_piano.py expects and prepared like the grands."""
    stage = ROOT / "build" / "knight"
    shutil.rmtree(stage, ignore_errors=True)
    stage.mkdir(parents=True)
    lines = []
    for path in sorted(KNIGHT.glob("*.wav")):
        note = named_note(path)
        layer = 1 if "_vl1_" in path.name else 2
        if (note - 21) % 4:
            continue
        name = f"{note:03d}_{NAMES[note % 12]}{note // 12 - 1}v{layer:02d}.flac"
        x, rate = read(path)
        sf.write(stage / name, resample_poly(x, 160, 147, axis=0) if rate != SR else x, SR, subtype="PCM_24")
        lines.append(f"<region> sample={name} lokey={note} hikey={note} lovel={1 if layer == 1 else KNIGHT_SPLIT} hivel=127")
    (stage / "map.sfz").write_text("\n".join(lines) + "\n")
    subprocess.run([sys.executable, "-I", str(ROOT / "tools" / "prepare_piano.py"), "--origin", str(stage), "--sfz", str(stage / "map.sfz"), "--layers", "1,2", "--stereo", "aligned",
                    "--name", "Knight upright, aligned mid/side", "--credit", VCSL_CREDIT, "--out", str(out / "knight_ms")], check=True, stdout=subprocess.DEVNULL)
    shutil.rmtree(stage)
    return out / "knight_ms"


def main() -> int:
    """Build every set, or only what is named."""
    names = [*HELD, *RINGING, "knight_ms"]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--only", nargs="*", choices=names, default=names)
    parser.add_argument("--out", type=Path, default=BUILT)
    args = parser.parse_args()
    sources = {**{n: [s for s, _ in HELD[n].sources] for n in HELD}, **{n: [RINGING[n].source] for n in RINGING}, "knight_ms": [KNIGHT]}
    if missing := [str(s) for n in args.only for s in sources[n] if not any(s.glob("*.wav"))]:
        sys.exit("no recordings in " + ", ".join(missing))
    with ProcessPoolExecutor(WORKERS) as pool:
        for name in args.only:
            folder = args.out / name
            if name == "knight_ms":
                build_knight(args.out)
            else:
                shutil.rmtree(folder, ignore_errors=True)
                folder.mkdir(parents=True)
                content = build_held(name, folder, pool) if name in HELD else build_struck(name, folder, pool)
                (folder / "map.json").write_text(json.dumps(content, indent=1) + "\n")
            print(f"{name}: {sum(f.stat().st_size for f in folder.iterdir()) / 1e6:.1f} MB", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
