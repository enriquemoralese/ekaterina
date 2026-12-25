"""Measure presets: loudness, peak, CPU, range, tuning, crest and what drive takes from it, tail, attack, movement, width,
bell inharmonicity and how different the sounds are. Each family plays its own phrase in its own register.
"""

import argparse
import json
import struct
import subprocess
import sys
import tempfile
import zlib
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np
import soundfile as sf
from scipy.signal import butter, sosfilt

sys.path.insert(0, str(Path(__file__).resolve().parent))
from loudness import integrated_lufs, true_peak_dbtp
from midi_kit import Note, write_midi
from tuning_curve import curve_cents

ROOT = Path(__file__).resolve().parent.parent
RENDERER = ROOT / "build" / "render" / "ekaterina_render_artefacts" / "Release" / "ekaterina_render"
SAMPLES = ROOT / "samples" / "built"
PRESETS = ROOT / "presets"
APPROVED = ("Soft Piano", "Ambient Piano", "Warm Pad", "Glass Pad")
CHORDS = ((57, 60, 64, 71), (53, 57, 60, 67), (48, 55, 60, 64), (55, 59, 62, 69))
RANGE_NOTES = (36, 48, 60, 72, 84, 96)
REGISTERS = {"chords": RANGE_NOTES, "lead": (48, 55, 62, 69, 76, 84), "bass": (28, 34, 40, 46, 52)}
CENTRES = {"chords": 60, "lead": 69, "bass": 40}
BASS_LINE = (33, 33, 45, 40, 29, 29, 41, 36, 28, 40, 35, 43, 31, 43, 38, 52)
LEAD_LINE = (69, 72, 76, 74, 72, 67, 69, 64, 65, 69, 72, 71, 67, 74, 72, 69)
MONO = 1
HELD_SECONDS = 4.5
RANGE_SECONDS = 2.0
WORKERS = 6
BANDS = 32
TARGET_LUFS = -30.0
TARGET_BASS_DB = -24.0
PEAK_LIMIT_DB = -1.0


def phrase() -> list[Note]:
    """Four close chords and a short top line, two seconds per chord."""
    notes = [Note(2.0 * i, 1.9, n, 88) for i, chord in enumerate(CHORDS) for n in chord]
    return notes + [Note(2.0 * i + 1.0, 0.8, chord[-1] + 5, 100) for i, chord in enumerate(CHORDS)]


def bass_phrase() -> list[Note]:
    """Eight seconds of a low line inside E2 to E4 as FL Studio names them, long and short notes, some tied."""
    return [Note(0.5 * i, 0.55 if i % 4 == 0 and BASS_LINE[i + 1] != n else 0.4, n, 100 if i % 4 == 0 else 84) for i, n in enumerate(BASS_LINE)]


def lead_phrase() -> list[Note]:
    """Eight seconds of a singing line with tied notes, for sounds that play one note at a time."""
    return [Note(0.5 * i, 0.56 if i % 4 != 3 else 0.4, n, 92) for i, n in enumerate(LEAD_LINE)]


PHRASES = {"chords": phrase, "lead": lead_phrase, "bass": bass_phrase}


def part_of(info: dict) -> str:
    """Which phrase and register a preset is measured with."""
    if info["category"] == "Bass":
        return "bass"
    return "lead" if info["category"] in ("Synths", "Duets") and info.get("parameters", {}).get("voiceMode", 0) == MONO else "chords"


def flat_level(audio: np.ndarray, sr: int) -> float:
    """Gated level without the ear's weighting, so a sub counts in full: the bass counterpart of LUFS."""
    size, step = int(0.4 * sr), int(0.1 * sr)
    powers = np.array([np.sum(np.mean(audio[s : s + size] ** 2, axis=0)) for s in range(0, len(audio) - size + 1, step)])
    powers = powers[powers > 1e-7]
    if len(powers) == 0:
        return float("-inf")
    return float(10 * np.log10(np.mean(powers[powers > 0.1 * np.mean(powers)])))


def crest_db(audio: np.ndarray, sr: int) -> float:
    """Peak against average level while the phrase plays."""
    played = audio[: 8 * sr]
    return float(20 * np.log10(np.max(np.abs(played)) / (np.sqrt(np.mean(played**2)) + 1e-12) + 1e-12))


def envelope_db(mono: np.ndarray, sr: int, seconds: float = 0.02) -> np.ndarray:
    """Level of consecutive short windows."""
    size = int(seconds * sr)
    frames = mono[: len(mono) // size * size].reshape(-1, size)
    return 10 * np.log10(np.mean(frames**2, axis=1) + 1e-14)


def attack_ms(mono: np.ndarray, sr: int) -> float:
    """Time from the start of a note until it is 3 dB under its loudest moment."""
    level = envelope_db(mono[: int(3 * sr)], sr, 0.005)
    smooth = np.convolve(level, np.ones(5) / 5, mode="valid")
    return float(5 * np.argmax(smooth > smooth.max() - 3))


def movement_db(mono: np.ndarray, sr: int) -> float:
    """How much a held note sways around its own fade, from half a second on."""
    level = envelope_db(mono[int(0.5 * sr) : int(4 * sr)], sr, 0.05)
    t = np.arange(len(level))
    if len(level) < 4:
        return 0.0
    return float(np.std(level - np.polyval(np.polyfit(t, level, 2), t)))


def width_db(audio: np.ndarray) -> float:
    """Level of the side against the middle."""
    mid, side = audio.mean(axis=1), 0.5 * (audio[:, 0] - audio[:, 1])
    return float(10 * np.log10((np.mean(side**2) + 1e-14) / (np.mean(mid**2) + 1e-14)))


def low_width_db(audio: np.ndarray, sr: int) -> float:
    """The same under 100 Hz, where a bass has to be mono."""
    return width_db(sosfilt(butter(4, 100, fs=sr, output="sos"), audio, axis=0) if len(audio) else audio)


def tail_db(audio: np.ndarray, sr: int) -> float:
    """Level one second after the last note against the phrase."""
    after = audio[9 * sr : 10 * sr]
    return float(20 * np.log10((np.sqrt(np.mean(after**2)) if len(after) else 0) / np.sqrt(np.mean(audio[: 8 * sr] ** 2) + 1e-14) + 1e-6))


def cents_off(audio: np.ndarray, sr: int, note: int) -> float:
    """How far a note is from the tuning of the instrument, by the centre of energy of its first partial, or of the next two when they carry the pitch."""
    part = audio.mean(axis=1)[int(0.15 * sr) :]
    size = 1 << 19
    power = np.abs(np.fft.rfft(part * np.hanning(len(part)), size)) ** 2
    f = np.fft.rfftfreq(size, 1 / sr)
    hz = 440 * 2 ** ((note - 69 + curve_cents(note) / 100) / 12)
    partials = [np.abs(f / (hz * n) - 1) < 0.035 for n in (1, 2, 3)]
    energy = [np.sum(power[near]) for near in partials]
    n = 0 if energy[0] > 0.25 * max(energy) else int(np.argmax(energy))
    centre = np.sum(f[partials[n]] * power[partials[n]]) / (energy[n] + 1e-20)
    return float(1200 * np.log2(centre / (hz * (n + 1)) + 1e-9))


def click_db(audio: np.ndarray, sr: int, starts: list[float]) -> float:
    """The sharpest burst above 7 kHz away from the start of any note, against the quarter second around it."""
    level = envelope_db(sosfilt(butter(4, 7000, "highpass", fs=sr, output="sos"), audio.mean(axis=1)), sr, 0.002)
    around = np.array([np.median(level[max(0, i - 60) : i + 60]) for i in range(0, len(level), 10)]).repeat(10)[: len(level)]
    level = np.where(level > -100, level - np.maximum(around, -110), 0)
    for start in starts:
        level[max(0, int(start * 500) - 3) : int(start * 500) + 40] = 0
    return float(level.max())


def spectrogram(audio: np.ndarray, sr: int, out: Path, seconds: float = 10.0) -> None:
    """A PNG of the middle channel: time across with a line per second, 30 Hz to 16 kHz upwards with lines at 100, 1000 and 10000 Hz, 80 dB of range."""
    mono = audio.mean(axis=1)[: int(seconds * sr)]
    mono = np.pad(mono, (4096, max(4096, int(seconds * sr) - len(mono) + 4096)))
    columns, rows, size = 900, 420, 8192
    starts = np.linspace(0, len(mono) - size, columns).astype(int)
    power = np.abs(np.fft.rfft(np.stack([mono[s : s + size] for s in starts]) * np.hanning(size), axis=1)).T ** 2
    hz = np.geomspace(30, 16000, rows)
    f = np.fft.rfftfreq(size, 1 / sr)
    first = np.clip(np.searchsorted(f, hz * (hz[0] / hz[1]) ** 0.5), 0, len(f) - 2)
    level = 10 * np.log10(np.maximum(np.stack([np.interp(hz, f, column) for column in power.T], 1), np.maximum.reduceat(power, first)) + 1e-12)
    shade = np.clip((level - level.max()) / 80 + 1, 0, 1)[::-1]
    colours = np.array([[8, 8, 24], [70, 20, 110], [190, 50, 90], [250, 150, 50], [255, 250, 200]], float)
    image = np.stack([np.interp(shade, np.linspace(0, 1, len(colours)), colours[:, c]) for c in range(3)], 2)
    for line in (100, 1000, 10000):
        image[rows - 1 - np.argmin(np.abs(hz - line))] = 0.6 * image[rows - 1 - np.argmin(np.abs(hz - line))] + 70
    for second in range(1, int(seconds)):
        image[:, int(second / seconds * columns)] = 0.75 * image[:, int(second / seconds * columns)] + 40
    raw = b"".join(b"\0" + row.tobytes() for row in image.astype(np.uint8))
    chunk = lambda kind, data: struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    out.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", columns, rows, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


def single_notes(preset: Path, folder: Path, notes: tuple[int, ...] = RANGE_NOTES) -> list[np.ndarray]:
    """The first two seconds of each range note, rendered alone so no earlier tail can hide a missing one."""
    takes = []
    for note in notes:
        out = folder / f"{preset.stem}-{note}.wav"
        render(preset, folder / f"note-{note}.mid", out)
        audio, sr = sf.read(out, always_2d=True)
        takes.append(audio[: int(RANGE_SECONDS * sr)])
    return takes


def fingerprint(audio: np.ndarray, sr: int, lowest: float = 80) -> np.ndarray:
    """Average level per third-octave-like band in eight time slices, centred so loudness does not count."""
    mono = audio[: 8 * sr].mean(axis=1)
    edges = np.geomspace(lowest, 15000, BANDS + 1)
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


def render(preset: Path, midi: Path, out: Path, *extra: str) -> dict:
    """Render one take and return the renderer's own report. A blended sound is looked up next to the preset first."""
    near = preset.exists() and (preset.parent / f"{json.loads(preset.read_text()).get('blend', '')}.json").exists()
    done = subprocess.run(
        [str(RENDERER), "--preset", str(preset), "--midi", str(midi), "--out", str(out), "--samples", str(SAMPLES), "--presets", str(preset.parent if near else PRESETS), *extra],
        check=True, capture_output=True, text=True,
    )
    return json.loads(done.stdout)


def measure(preset: Path, folder: Path, pictures: Path | None = None) -> dict:
    """All measurements for one preset."""
    info = json.loads(preset.read_text())
    part = part_of(info)
    notes, centre = REGISTERS[part], CENTRES[part]
    out = folder / f"{preset.stem}.wav"
    render(preset, folder / f"{part}.mid", out)
    audio, sr = sf.read(out, always_2d=True)
    crest = crest_db(audio, sr)
    clean = crest
    if info.get("parameters", {}).get("drive", 0) > 0:
        render(preset, folder / f"{part}.mid", out, "--set", "drive=0")
        clean = crest_db(sf.read(out, always_2d=True)[0], sr)
    render(preset, folder / f"held-{part}.mid", out)
    held = sf.read(out, always_2d=True)[0]
    report = render(preset, folder / f"eight-{part}.mid", out)
    if pictures is not None:
        spectrogram(audio, sr, pictures / f"{preset.stem}.png")
    slices = single_notes(preset, folder, notes)
    levels = [20 * np.log10(np.sqrt(np.mean(s**2)) + 1e-9) for s in slices]
    tuned = [cents_off(s, sr, n) for s, n in zip(slices, notes, strict=True)]
    probe = 72 if part == "chords" else centre
    middle = slices[notes.index(probe)]
    mid = audio.mean(axis=1)
    return {
        "path": preset, "name": info["name"], "category": info["category"], "part": part,
        "lufs": flat_level(audio, sr) if part == "bass" else integrated_lufs(audio, sr), "peak": true_peak_dbtp(audio), "cpu": 100 * report["cpu_one_core"],
        "mono_loss": float(10 * np.log10(np.mean(audio**2) / (np.mean(mid**2) + 1e-20))),
        "range_db": float(max(levels) - min(levels)), "lowest": float(min(levels)), "cents": max(tuned, key=abs),
        "crest": crest, "drive_loss": clean - crest, "tail": tail_db(audio, sr), "attack": attack_ms(held.mean(axis=1), sr), "movement": movement_db(held.mean(axis=1), sr),
        "width": width_db(audio), "low_width": low_width_db(audio, sr), "click": click_db(audio, sr, [n.start for n in PHRASES[part]()]),
        "inharmonic": inharmonic_share_db(middle, sr, 440 * 2 ** ((probe - 69) / 12)),
        "print": fingerprint(audio, sr, 30 if part == "bass" else 80),
    }


def catalogue(presets: list[Path], folder: Path, pictures: Path | None = None, others: list[dict] | None = None, workers: int = WORKERS) -> list[dict]:
    """Measure the presets a few at a time and add each one's nearest neighbour among those that play the same phrase."""
    for part, notes in PHRASES.items():
        write_midi(folder / f"{part}.mid", notes())
        write_midi(folder / f"held-{part}.mid", [Note(0, HELD_SECONDS, CENTRES[part], 95)])
        lowest = 28 if part == "bass" else 48
        write_midi(folder / f"eight-{part}.mid", [Note(0, 4, lowest + 5 * i, 95) for i in range(8)])
    for note in sorted({n for notes in REGISTERS.values() for n in notes}):
        write_midi(folder / f"note-{note}.mid", [Note(0, 1.5, note, 95)])
    with ThreadPoolExecutor(max_workers=workers) as pool:
        rows = list(pool.map(lambda p: measure(p, folder, pictures), presets))
    known = [o for o in others or [] if o["name"] not in {r["name"] for r in rows}]
    for row in rows:
        family = [o for o in [*rows, *known] if o is not row and o["part"] == row["part"]]
        near = sorted((float(np.sqrt(np.mean((row["print"] - np.array(o["print"])) ** 2))), o["name"]) for o in family)
        row["distance"], row["nearest"] = near[0] if near else (float("inf"), "-")
        row["neighbours"] = [f"{name} {distance:.1f}" for distance, name in near[:3]]
    return rows


def matched_gain(current: float, lufs: float, peak: float, target: float | None = None) -> float:
    """Master gain that reaches the target loudness without passing the peak limit."""
    if not np.isfinite(lufs):
        raise ValueError("the preset rendered silence")
    change = min((TARGET_LUFS if target is None else target) - lufs, PEAK_LIMIT_DB - peak)
    return float(np.floor(np.clip(current + change, -24, 24) * 10 + 1e-6) / 10)


def partners_first(rows: list[dict]) -> list[dict]:
    """The same sounds with every blend after the ones it plays, so no level changes behind it."""
    partner = {row["name"]: json.loads(row["path"].read_text()).get("blend") for row in rows}

    def depth(name: str, seen: tuple[str, ...] = ()) -> int:
        inner = partner.get(name)
        return 0 if not inner or name in seen else 1 + depth(inner, (*seen, name))

    return sorted(rows, key=lambda row: depth(row["name"]))


def match(row: dict, folder: Path) -> None:
    """Write the master gain that levels a sound. With a blend or a studio layer it moves only part of the sound, so it is rendered again until it arrives."""
    path, part = row["path"], row["part"]
    data = json.loads(path.read_text())
    master = data["patch"].setdefault("master", {"gainDb": 0})
    target = TARGET_BASS_DB if part == "bass" else TARGET_LUFS
    loudness, peak, follows = row["lufs"], row["peak"], 1.0
    partly = data.get("blend") or data.get("parameters", {}).get("studio", 0) > 0

    def listen() -> tuple[float, float]:
        render(path, folder / f"{part}.mid", folder / "match.wav")
        audio, sr = sf.read(folder / "match.wav", always_2d=True)
        return flat_level(audio, sr) if part == "bass" else integrated_lufs(audio, sr), true_peak_dbtp(audio)

    if partly:
        loudness, peak = listen()
    for _ in range(8 if partly else 1):
        before, was = master.get("gainDb", 0), loudness
        master["gainDb"] = matched_gain(before, target + (loudness - target) / follows, peak, target)
        path.write_text(json.dumps(data, indent=1) + "\n")
        if not partly or master["gainDb"] == before:
            break
        loudness, peak = listen()
        if abs(loudness - target) < 0.15:
            break
        follows = float(np.clip((loudness - was) / (master["gainDb"] - before), 0.25, 1.0))


def line(row: dict) -> str:
    """One readable line per sound."""
    return (f"{row['category']:7}{row['name']:20}{row['lufs']:6.1f} {'dB  ' if row['part'] == 'bass' else 'LUFS'} pk {row['peak']:5.1f} cpu {row['cpu']:4.1f} mono {row['mono_loss']:3.1f} "
            f"range {row['range_db']:4.1f} low {row['lowest']:5.1f} cents {row['cents']:+5.1f} crest {row['crest']:4.1f} drive {row['drive_loss']:+4.1f} tail {row['tail']:5.1f} att {row['attack']:5.0f} "
            f"move {row['movement']:3.1f} width {row['width']:5.1f} lowwidth {row['low_width']:5.1f} click {row['click']:4.1f} inh {row['inharmonic']:5.1f} near {', '.join(row['neighbours'])}")


def main() -> int:
    """Print the table; --match writes the master gain of every sound that is not locked."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--match", action="store_true")
    parser.add_argument("--only", nargs="*")
    parser.add_argument("--folder", type=Path, help="measure the presets of another folder, such as candidates in build/")
    parser.add_argument("--pictures", type=Path, help="write a spectrogram of each phrase here")
    parser.add_argument("--save", type=Path, help="write everything measured as JSON")
    parser.add_argument("--against", type=Path, help="JSON written with --save: also look for neighbours there")
    parser.add_argument("--jobs", type=int, help="renders at the same time; one for candidates, so many agents can measure at once")
    args = parser.parse_args()
    args.jobs = args.jobs or (1 if args.folder else WORKERS)
    presets = [p for p in sorted((args.folder or PRESETS).glob("*.json")) if (not args.only or p.stem in args.only)]
    if not args.only:
        presets = [p for p in presets if not json.loads(p.read_text()).get("hidden")]
    others = json.loads(args.against.read_text()) if args.against else []
    if args.pictures:
        args.pictures.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as folder:
        rows = catalogue(presets, Path(folder), args.pictures, others, args.jobs)
        for row in partners_first(rows) if args.match else []:
            if row["name"] not in APPROVED:
                match(row, Path(folder))
    for row in sorted(rows, key=lambda r: (r["category"], r["name"])):
        print(line(row))
    if args.save:
        args.save.write_text(json.dumps([{**row, "path": str(row["path"]), "print": np.round(row["print"], 2).tolist()} for row in rows]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
