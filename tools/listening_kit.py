"""Builds a blind listening kit: renders every candidate, matches loudness and writes a local page with instant switching and scoring."""

import argparse
import base64
import json
import random
import shutil
import subprocess
import sys
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np
import soundfile as sf

sys.path.insert(0, str(Path(__file__).resolve().parent))

from beat import trap_beat
from loudness import integrated_lufs, true_peak_dbtp
from midi_kit import Note, write_midi

RATE = 48000
TARGET_LUFS = -20.0
BEAT_LUFS = -19.0
PEAK_CEILING_DBTP = -1.0
BPM = 140.0
CHORD_ROOTS_808 = [25, 33, 30, 32]


@dataclass
class Candidate:
    name: str
    preset: str
    sample_format: str = "int16"
    samples_folder: str = ""
    renderer: str = ""


@dataclass
class Clip:
    id: str
    title: str
    midi: str
    dry: bool = False
    with_beat: bool = False
    backing_preset: str = ""
    backing_midi: str = ""
    level_lu: float = 0.0


@dataclass
class Test:
    id: str
    title: str
    question: str
    candidates: list[Candidate]
    clips: list[Clip]
    notes: list[str] = field(default_factory=list)


def single_notes(velocity: int) -> list[Note]:
    return [Note(i * 3.5, 2.6, n, velocity) for i, n in enumerate((45, 62, 69, 76))]


def slow_minor_chords() -> tuple[list[Note], list[tuple[float, int, int]]]:
    progression = [[38, 45, 53, 57, 60, 64], [34, 41, 50, 57, 62, 65], [31, 38, 46, 53, 57, 62], [33, 40, 48, 55, 60, 64]]
    notes, controls = [], []
    for i, chord in enumerate(progression):
        start = i * 4.0
        controls += [(max(0.0, start - 0.05), 64, 0), (start + 0.08, 64, 127)]
        for k, n in enumerate(chord):
            notes.append(Note(start + 0.018 * k, 3.9, n, 52 + 4 * (k % 3)))
    controls.append((16.0, 64, 0))
    return notes, controls


def dark_trap_melody() -> tuple[list[Note], list[tuple[float, int, int]]]:
    """Original 8-bar melody in C# minor over i - VI - iv - v, 140 BPM; written for this kit."""
    eighth = 60.0 / BPM / 2
    bar = 8 * eighth
    phrase = [
        [(80, 0, 2), (76, 2, 1), (75, 3, 1), (73, 4, 3), (68, 7, 1)],
        [(76, 0, 2), (75, 2, 1), (73, 3, 1), (71, 4, 2), (73, 6, 2)],
        [(69, 0, 2), (73, 2, 2), (76, 4, 1), (78, 5, 1), (76, 6, 2)],
        [(75, 0, 3), (71, 3, 1), (75, 4, 2), (80, 6, 2)],
    ]
    ending = [(75, 0, 2), (73, 2, 2), (71, 4, 2), (68, 6, 2)]
    left = [[49, 56, 64], [45, 52, 61], [42, 49, 57], [44, 51, 59]]
    bars = phrase + phrase[:3] + [ending]
    notes, controls = [], []
    rng = random.Random(140)
    for b, melody in enumerate(bars):
        start = b * bar
        controls += [(max(0.0, start - 0.03), 64, 0), (start + 0.05, 64, 127)]
        notes.extend(Note(start, bar * 0.98, n, 46 + rng.randint(0, 6)) for n in left[b % 4])
        notes.extend(Note(start + position * eighth + rng.uniform(0, 0.008), length * eighth * 0.95, n, 72 + rng.randint(-8, 10))
                     for n, position, length in melody)
    controls.append((len(bars) * bar, 64, 0))
    return notes, controls


def bell_melody() -> list[Note]:
    """The top line of the dark trap melody on its own, without pedal or left hand."""
    notes, _ = dark_trap_melody()
    return [n for n in notes if n.note >= 66]


def bell_single_notes() -> list[Note]:
    return [Note(i * 4.0, 0.5, n, v) for i, (n, v) in enumerate(((61, 80), (68, 80), (73, 80), (80, 80), (73, 35), (73, 115)))]


def pad_long_notes() -> list[Note]:
    return [Note(0.0, 14.0, 45, 75), Note(18.0, 14.0, 61, 75), Note(36.0, 14.0, 73, 75)]


def pad_chords() -> list[Note]:
    """Original slow i - VI - iv - v in C# minor, 7 s per chord."""
    progression = [[49, 56, 63, 64], [45, 56, 61, 64], [42, 57, 61, 64], [44, 56, 59, 66]]
    return [Note(i * 7.0, 6.9, n, 72) for i, chord in enumerate(progression) for n in chord]


def pad_under_melody() -> list[Note]:
    """One chord per bar under the dark trap melody, kept above the 808."""
    bar = 4 * 60.0 / BPM
    left = [[56, 61, 64], [57, 61, 64], [57, 61, 66], [56, 59, 63]]
    return [Note(b * bar, bar * 0.98, n, 72) for b in range(8) for n in left[b % 4]]


def close_chords() -> tuple[list[Note], list[tuple[float, int, int]]]:
    """Close four-note voicings in the middle register, one per bar under the dark trap melody (i - VI - iv - v)."""
    bar = 4 * 60.0 / BPM
    voicings = [[56, 61, 63, 64], [56, 57, 61, 64], [57, 61, 64, 66], [54, 59, 63, 66]]
    notes, controls = [], []
    for b in range(8):
        start = b * bar
        controls += [(max(0.0, start - 0.03), 64, 0), (start + 0.05, 64, 127)]
        notes.extend(Note(start + 0.012 * k, bar * 0.97, n, 58 + 3 * (k % 2)) for k, n in enumerate(voicings[b % 4]))
    controls.append((8 * bar, 64, 0))
    return notes, controls


def write_compositions(folder: Path) -> dict[str, Path]:
    paths = {}
    for name, velocity in (("soft", 35), ("medium", 75), ("hard", 115)):
        paths[name] = folder / f"notes_{name}.mid"
        write_midi(paths[name], single_notes(velocity))
    notes, controls = slow_minor_chords()
    paths["chords"] = folder / "chords.mid"
    write_midi(paths["chords"], notes, controls)
    notes, controls = dark_trap_melody()
    paths["melody"] = folder / "melody.mid"
    write_midi(paths["melody"], notes, controls)
    notes, controls = close_chords()
    paths["close_chords"] = folder / "close_chords.mid"
    write_midi(paths["close_chords"], notes, controls)
    for name, part in (("bell_notes", bell_single_notes()), ("bell_melody", bell_melody()), ("pad_notes", pad_long_notes()),
                       ("pad_chords", pad_chords()), ("pad_bed", pad_under_melody())):
        paths[name] = folder / f"{name}.mid"
        write_midi(paths[name], part)
    eighth = 60.0 / BPM / 2
    chords8 = [Note(i * 4.0, 3.8, base + interval, 100) for i, base in enumerate([45, 41, 48, 43]) for interval in (0, 7, 12, 15, 19, 22, 24, 27)]
    paths["load"] = folder / "load_chords8.mid"
    write_midi(paths["load"], chords8, [(0.0, 64, 127), (15.9, 64, 0)])
    paths["silence"] = folder / "silence.mid"
    write_midi(paths["silence"], [Note(0.0, eighth, 60, 80), Note(29.0, eighth, 60, 1)])
    return paths


def render(renderer: Path, samples: Path, candidate: Candidate, midi: Path, out: Path, dry: bool) -> dict:
    binary = Path(candidate.renderer) if candidate.renderer else renderer
    command = [str(binary), "--preset", candidate.preset, "--midi", str(midi), "--out", str(out), "--samples", str(samples),
               "--rate", str(RATE), "--sample-format", candidate.sample_format]
    if dry:
        command.append("--dry")
    result = subprocess.run(command, capture_output=True, text=True, check=True)
    return json.loads(result.stdout.strip().splitlines()[-1])


def folder_mb(path: Path) -> float:
    return round(sum(f.stat().st_size for f in path.glob("*") if f.is_file()) / 1e6, 1) if path.is_dir() else 0.0


def measure(renderer: Path, samples: Path, candidate: Candidate, paths: dict[str, Path], scratch: Path) -> dict:
    playing = render(renderer, samples, candidate, paths["load"], scratch / "load.wav", False)
    quiet = render(renderer, samples, candidate, paths["silence"], scratch / "silence.wav", False)
    return {
        "install_mb": folder_mb(samples / candidate.samples_folder) if candidate.samples_folder else 0.0,
        "ram_mb": round(playing["ram_samples_mb"], 1),
        "cpu_playing_percent": round(100 * playing["cpu_one_core"], 2),
        "cpu_silence_percent": round(100 * quiet["cpu_silence_one_core"], 3) if quiet["cpu_silence_one_core"] >= 0 else None,
        "load_seconds": round(playing["load_seconds"], 3),
    }


def at_loudness(x: np.ndarray, lufs: float) -> np.ndarray:
    for _ in range(4):
        x = x * 10 ** ((lufs - integrated_lufs(x, RATE)) / 20)
    return x


def match_clip(takes: dict[str, np.ndarray], beat: np.ndarray | None, level_lu: float = 0.0) -> dict[str, np.ndarray]:
    """Bring every take to the same loudness, add the shared backing and apply one common peak trim."""
    out = {}
    for label, x in takes.items():
        y = at_loudness(x, TARGET_LUFS + level_lu)
        if beat is not None:
            n = max(len(y), len(beat))
            mix = np.zeros((n, 2))
            mix[: len(y)] += y
            mix[: len(beat)] += beat
            y = mix
        out[label] = y
    loudest = max(true_peak_dbtp(y) for y in out.values())
    trim_db = min(0.0, PEAK_CEILING_DBTP - loudest)
    return {label: y * 10 ** (trim_db / 20) for label, y in out.items()}


def build_test(test: Test, renderer: Path, samples: Path, paths: dict[str, Path], kit: Path, rng: random.Random) -> dict:
    labels = ["X", "Y", "Z", "W"][: len(test.candidates)]
    order = test.candidates[:]
    rng.shuffle(order)
    mapping = dict(zip(labels, order, strict=True))
    scratch = kit / "scratch"
    scratch.mkdir(parents=True, exist_ok=True)
    beat = None
    clips = []
    for clip in test.clips:
        takes = {}
        for label, candidate in mapping.items():
            raw = scratch / f"{test.id}_{clip.id}_{label}.wav"
            render(renderer, samples, candidate, paths[clip.midi], raw, clip.dry)
            takes[label], _ = sf.read(raw, always_2d=True)
        if clip.with_beat:
            longest = max(len(x) for x in takes.values())
            raw_beat = trap_beat(8, BPM, CHORD_ROOTS_808, RATE)[:longest]
            beat = raw_beat * 10 ** ((BEAT_LUFS - integrated_lufs(raw_beat, RATE)) / 20)
        backing = beat if clip.with_beat else None
        if clip.backing_preset:
            raw = scratch / f"{test.id}_{clip.id}_backing.wav"
            render(renderer, samples, Candidate("backing", clip.backing_preset), paths[clip.backing_midi], raw, False)
            part = at_loudness(sf.read(raw, always_2d=True)[0], TARGET_LUFS)
            n = max(len(part), len(backing) if backing is not None else 0)
            mix = np.zeros((n, 2))
            mix[: len(part)] += part
            if backing is not None:
                mix[: len(backing)] += backing
            backing = mix
        matched = match_clip(takes, backing, clip.level_lu)
        files = {}
        for label, y in matched.items():
            name = f"audio/{test.id}_{clip.id}_{label}.wav"
            sf.write(kit / name, y.astype(np.float32), RATE, subtype="PCM_24")
            files[label] = name
        clips.append({"id": clip.id, "title": clip.title, "files": files})
    metrics = {label: measure(renderer, samples, c, paths, scratch) for label, c in mapping.items()}
    secret = {label: {"name": c.name, **metrics[label]} for label, c in mapping.items()}
    return {
        "id": test.id, "title": test.title, "question": test.question, "labels": labels, "clips": clips, "notes": test.notes,
        "reveal": base64.b64encode(json.dumps(secret).encode()).decode(),
    }


def main() -> None:
    p = argparse.ArgumentParser()
    p.add_argument("--config", type=Path, required=True)
    p.add_argument("--renderer", type=Path, required=True)
    p.add_argument("--samples", type=Path, required=True)
    p.add_argument("--kit", type=Path, required=True)
    p.add_argument("--seed", type=int, default=20261217)
    a = p.parse_args()

    config = json.loads(a.config.read_text())
    if a.kit.exists():
        shutil.rmtree(a.kit / "audio", ignore_errors=True)
    (a.kit / "audio").mkdir(parents=True, exist_ok=True)
    paths = write_compositions(a.kit / "midi")
    rng = random.Random(a.seed)
    tests = []
    for t in config["tests"]:
        test = Test(t["id"], t["title"], t["question"], [Candidate(**c) for c in t["candidates"]],
                    [Clip(**c) for c in t["clips"]], t.get("notes", []))
        tests.append(build_test(test, a.renderer, a.samples, paths, a.kit, rng))
        print(f"built {test.id}", flush=True)
    shutil.rmtree(a.kit / "scratch", ignore_errors=True)
    template = (Path(__file__).resolve().parent / "listening_page.html").read_text()
    page = template.replace("__KIT__", json.dumps({"round": config["round"], "intro": config["intro"], "tests": tests}))
    (a.kit / "index.html").write_text(page)
    print(json.dumps({"page": str(a.kit / "index.html"), "tests": len(tests)}))


if __name__ == "__main__":
    main()
