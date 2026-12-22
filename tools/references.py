"""Reference renders of approved sounds: write them once, then fail if a render changes."""

import argparse
import json
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np
import soundfile as sf

ROOT = Path(__file__).resolve().parent.parent
MANIFEST = ROOT / "approved" / "approved.json"
RENDERER = ROOT / "build" / "render" / "ekaterina_render_artefacts" / "Release" / "ekaterina_render"
SAMPLES = ROOT / "samples" / "built"
TOLERANCE = 2.0 ** -19
WORKERS = 4


def render(preset: Path, midi: Path, out: Path, renderer: Path = RENDERER, samples: Path = SAMPLES) -> np.ndarray:
    """Render a preset and MIDI file with the offline renderer and return the audio."""
    subprocess.run(
        [str(renderer), "--preset", str(preset), "--midi", str(midi), "--out", str(out), "--samples", str(samples)],
        check=True,
        capture_output=True,
    )
    audio, _ = sf.read(out, dtype="float64", always_2d=True)
    return audio


def difference(rendered: np.ndarray, reference: np.ndarray) -> float:
    """Largest sample difference, or infinity when the lengths differ."""
    if rendered.shape != reference.shape:
        return float("inf")
    return float(np.max(np.abs(rendered - reference))) if rendered.size else 0.0


def entries(manifest: Path = MANIFEST) -> list[dict]:
    """The reference list: sound, tag, preset, MIDI and stored file."""
    return json.loads(manifest.read_text())["references"]


def check(manifest: Path = MANIFEST, renderer: Path = RENDERER, samples: Path = SAMPLES) -> list[str]:
    """Render every reference and return a message for each one that changed."""
    with tempfile.TemporaryDirectory() as folder:

        def compare(numbered: tuple[int, dict]) -> str | None:
            index, entry = numbered
            reference, _ = sf.read(manifest.parent / entry["file"], dtype="float64", always_2d=True)
            take = Path(folder) / f"take_{index}.wav"
            diff = difference(render(ROOT / entry["preset"], ROOT / entry["midi"], take, renderer, samples), reference)
            if diff > TOLERANCE:
                return f"{entry['file']}: changed, largest difference {diff:.3g} (allowed {TOLERANCE:.3g})"
            return None

        with ThreadPoolExecutor(max_workers=WORKERS) as pool:
            problems = [message for message in pool.map(compare, enumerate(entries(manifest))) if message]
    return problems


def write(manifest: Path = MANIFEST, renderer: Path = RENDERER, samples: Path = SAMPLES) -> None:
    """Render and store every reference as 24-bit FLAC."""
    with tempfile.TemporaryDirectory() as folder:
        for entry in entries(manifest):
            audio = render(ROOT / entry["preset"], ROOT / entry["midi"], Path(folder) / "take.wav", renderer, samples)
            sf.write(manifest.parent / entry["file"], audio, 48000, subtype="PCM_24")


def main() -> int:
    """Check the references, or rewrite them with --write after Enrique approves a change."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--write", action="store_true")
    args = parser.parse_args()
    if args.write:
        write()
        return 0
    problems = check()
    for line in problems:
        print(line)
    print("references unchanged" if not problems else f"{len(problems)} references changed")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
