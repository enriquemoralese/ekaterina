"""Measure how much later each velocity layer of a piano sounds than the next louder one.

Two takes of one note mixed out of phase cancel, so a harder touch could sound softer. The engine uses the lag, written in
the map as `louderLagMs`, only in presets with `sample.aligned`; every other preset plays as before. `waitMs` is how long a
layer waits when it sounds alone, so the start of the note never jumps between two neighbouring velocities.
"""

import argparse
import json
import os
import sys
from pathlib import Path

import numpy as np
import soundfile as sf
from scipy.signal import fftconvolve, resample_poly

SECONDS = 0.8
FINER = 4


def played(folder: Path, zone: dict) -> tuple[np.ndarray, int]:
    """The start of a zone's middle channel at the pitch the engine plays it."""
    x, sr = sf.read(folder / zone["file"], always_2d=True, frames=int(SECONDS * 96000))
    x = x[: int(SECONDS * sr), 0]
    speed = 2 ** (zone["cents"] / 1200)
    return np.interp(np.arange(0, len(x) - 1, speed), np.arange(len(x)), x), sr


def lag_seconds(soft: np.ndarray, loud: np.ndarray, sr: int, root: int) -> tuple[float, float]:
    """How much later the soft take sounds, within half a period of the note, and how alike the two are once moved."""
    n = min(len(soft), len(loud))
    a, b = resample_poly(soft[:n], FINER, 1), resample_poly(loud[:n], FINER, 1)
    match = fftconvolve(a, b[::-1]) / np.sqrt(np.sum(a**2) * np.sum(b**2) + 1e-20)
    centre = len(b) - 1
    reach = int(0.55 * FINER * sr / (440 * 2 ** ((root - 69) / 12))) + 1
    near = match[centre - reach : centre + reach + 1]
    best = int(np.argmax(near))
    return (best - reach) / FINER / sr, float(near[best])


def align(folder: Path) -> dict[int, list[float]]:
    """Write the lag of every layer into the map and return how alike neighbouring layers are, note by note."""
    path = folder / "map.json"
    content = json.loads(path.read_text())
    alike = {}
    for root in sorted({z["root"] for z in content["zones"]}):
        layers = sorted((z for z in content["zones"] if z["root"] == root), key=lambda z: z["lowVelocity"])
        takes = [played(folder, z) for z in layers]
        alike[root] = []
        for zone, (soft, sr), (loud, _) in zip(layers, takes, takes[1:], strict=False):
            lag, match = lag_seconds(soft, loud, sr, root)
            zone["louderLagMs"] = round(1000 * lag, 4)
            alike[root].append(match)
        lags = [z["louderLagMs"] for z in layers[:-1]]
        for zone, before, after in zip(layers, [0.0, *lags], [*lags, 0.0], strict=True):
            zone["waitMs"] = max(0.0, before, -after)
    fresh = path.with_suffix(".new")
    fresh.write_text(json.dumps(content, indent=1) + "\n")
    os.replace(fresh, path)
    return alike


def main() -> int:
    """Align the sets named on the command line."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folders", nargs="+", type=Path)
    for folder in parser.parse_args().folders:
        alike = align(folder)
        print(folder.name, "worst match per note:", *[f"{root}:{min(v):.2f}" for root, v in alike.items() if v])
    return 0


if __name__ == "__main__":
    sys.exit(main())
