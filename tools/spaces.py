"""The author reverbs: every place is a recipe in tools/spaces.json, computed offline as a stereo impulse response.

A place has early reflections (a box of mirrored sources, or echoes placed one by one) and a tail of noise whose level is
drawn for every frequency and moment, so it can bloom, darken, open or drift without a single ringing mode.
"""

import argparse
import json
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np
import soundfile as sf
from scipy.signal import butter, istft, sosfilt, stft

ROOT = Path(__file__).resolve().parent.parent
RECIPES = ROOT / "tools" / "spaces.json"
BUILT = ROOT / "samples" / "built" / "spaces"
SR = 48000
FRAME = 1024
HOP = 128
SPEED_OF_SOUND = 343.0
LONGEST = 12.0
DEFAULTS = {
    "seconds": 4.0,
    "ring": [[60, 2.0], [500, 2.0], [2000, 1.6], [8000, 0.7]],
    "bloom": 0.0,
    "bloomHigh": None,
    "late": [0.0, 1.0],
    "color": [[60, 0.0], [16000, 0.0]],
    "drift": 0.0,
    "driftSeconds": 1.5,
    "width": 1.0,
    "monoBelow": 180,
    "predelay": 0.0,
    "density": 0.0,
    "tail": 0.0,
    "box": None,
    "boxDb": -60.0,
    "boxTop": 6000,
    "echoes": [],
    "lowCut": 120,
    "highCut": 14000,
}


def curve(points: list[list[float]], hz: np.ndarray) -> np.ndarray:
    """A value drawn over the frequencies, straight on a logarithmic axis."""
    at = np.array(points, dtype=float)
    return np.interp(np.log2(np.maximum(hz, 20)), np.log2(at[:, 0]), at[:, 1])


def smooth_noise(rng: np.random.Generator, count: int, step: float, seconds: float) -> np.ndarray:
    """Slow random movement around zero, one unit in size and never repeating."""
    anchors = rng.normal(size=int(count * step / seconds) + 4)
    where = np.arange(count) * step / seconds + rng.uniform()
    base = where.astype(int)
    turn = 0.5 - 0.5 * np.cos(np.pi * (where - base))
    return anchors[base] * (1 - turn) + anchors[base + 1] * turn


def tail_level(recipe: dict, hz: np.ndarray, t: np.ndarray, rng: np.random.Generator) -> np.ndarray:
    """Gain of the tail for every frequency, moment and side."""
    ring = curve(recipe["ring"], hz)[:, None]
    share, longer = recipe["late"]
    level = (1 - share) * 10 ** (-3 * t / ring) + share * 10 ** (-3 * t / (ring * longer))
    high = recipe["bloomHigh"] if recipe["bloomHigh"] is not None else recipe["bloom"]
    rise = np.interp(np.log2(np.maximum(hz, 20)), [np.log2(200), np.log2(6000)], [recipe["bloom"], high])[:, None]
    opening = np.where(rise > 1e-4, 1 - np.exp(-((t / np.maximum(rise, 1e-4)) ** 2)), 1.0)
    level = level * opening * 10 ** (curve(recipe["color"], hz)[:, None] / 20)
    sides = np.repeat(level[None], 2, axis=0)
    if recipe["drift"] > 0:
        centres = np.geomspace(150, 9000, 9)
        spread = np.exp(-0.5 * ((np.log2(np.maximum(hz, 20))[:, None] - np.log2(centres)) / 0.45) ** 2)
        for side in range(2):
            motion = np.stack([smooth_noise(rng, t.shape[1], HOP / SR, recipe["driftSeconds"]) for _ in centres])
            sides[side] *= 10 ** (recipe["drift"] * (spread @ motion) / 20)
    return sides


def sparse(rng: np.random.Generator, length: int, density: float) -> np.ndarray:
    """Noise that starts as separate grains and thickens until it is a cloud after `density` seconds."""
    thick = rng.normal(size=length)
    if density <= 0:
        return thick
    t = np.arange(length) / SR
    chance = np.clip(0.004 + (t / density) ** 2, 0, 1)
    return thick * (rng.uniform(size=length) < chance) / np.sqrt(chance)


def tail(recipe: dict, length: int, rng: np.random.Generator) -> np.ndarray:
    """The diffuse part, wide on top and centred in the lows."""
    raw = [stft(sparse(rng, length + FRAME, recipe["density"]), SR, nperseg=FRAME, noverlap=FRAME - HOP)[2] for _ in range(2)]
    hz = np.fft.rfftfreq(FRAME, 1 / SR)
    t = np.arange(raw[0].shape[1])[None] * HOP / SR
    apart = np.clip(np.log2(np.maximum(hz, 1) / recipe["monoBelow"]) / 1.5, 0, 1) * recipe["width"]
    middle, side = (raw[0] + raw[1]) / np.sqrt(2), (raw[0] - raw[1]) / np.sqrt(2)
    near, far = np.cos(np.pi / 4 * apart)[:, None], np.sin(np.pi / 4 * apart)[:, None]
    level = tail_level(recipe, hz, t, rng)
    both = [(near * middle + far * side) * level[0], (near * middle - far * side) * level[1]]
    return np.stack([istft(x, SR, nperseg=FRAME, noverlap=FRAME - HOP)[1][:length] for x in both], 1)


def box(recipe: dict, length: int, rng: np.random.Generator) -> np.ndarray:
    """The first reflections of a room of that size, heard by two ears, thinning into the tail."""
    size = np.array(recipe["box"], dtype=float)
    ring = float(curve(recipe["ring"], np.array([700.0]))[0])
    source, ears = size * np.array([0.31, 0.43, 0.38]), size * np.array([0.62, 0.55, 0.42]) + np.array([[0, -0.17, 0], [0, 0.17, 0]])
    mixing = min(0.16, 1.5e-3 * np.sqrt(np.prod(size)) + 0.02)
    reach = np.ceil(mixing * 2.2 * SPEED_OF_SOUND / (2 * size)).astype(int) + 1
    grid = np.stack(np.meshgrid(*[np.arange(-r, r + 1) for r in reach], indexing="ij"), -1).reshape(-1, 3)
    out = np.zeros((length, 2))
    direct = np.linalg.norm(source - ears.mean(0)) / SPEED_OF_SOUND
    for flip in np.ndindex(2, 2, 2):
        images = 2 * grid * size + (1 - 2 * np.array(flip)) * source
        bounces = np.abs(2 * grid - np.array(flip)).sum(1)
        jitter = 1 + 0.002 * rng.normal(size=len(images)) * (bounces > 1)
        for c in range(2):
            far = np.linalg.norm(images - ears[c], axis=1) * jitter
            at = (far / SPEED_OF_SOUND - direct) * SR + 8
            ok = (at >= 0) & (at < min(length - 2, mixing * 2.2 * SR)) & (bounces > 0)
            place = at[ok].astype(int)
            part = at[ok] - place
            level = 10 ** (-3 * far[ok] / SPEED_OF_SOUND / ring) / far[ok] * rng.choice([1, 1, 1, -1], size=int(ok.sum()))
            np.add.at(out[:, c], place, level * (1 - part))
            np.add.at(out[:, c], place + 1, level * part)
    t = np.arange(length) / SR
    out *= np.cos(np.pi / 2 * np.clip((t - mixing) / mixing, 0, 1))[:, None]
    return sosfilt(butter(1, recipe["boxTop"], "low", fs=SR, output="sos"), out, axis=0)


def echoes(recipe: dict, length: int, rng: np.random.Generator) -> np.ndarray:
    """Repeats placed one by one: seconds, level in dB, side from -1 to 1, brightness in Hz and how long each one is smeared."""
    out = np.zeros((length, 2))
    for seconds, decibels, side, top, smear in recipe["echoes"]:
        start = int(seconds * SR)
        size = max(2, min(int(smear * SR), length - start))
        if start >= length - 4:
            continue
        burst = rng.normal(size=(size, 2)) * np.exp(-4 * np.arange(size) / size)[:, None] * np.minimum(1, np.arange(size) / (0.15 * size + 1))[:, None]
        burst = sosfilt(butter(2, top, "low", fs=SR, output="sos"), burst, axis=0)
        burst *= 10 ** (decibels / 20) / (np.sqrt(np.sum(burst**2) / 2) + 1e-20)
        out[start : start + size] += burst * np.sqrt(np.array([1 - side, 1 + side]))
    return out


def compute(given: dict, name: str) -> np.ndarray:
    """The impulse response of one recipe. The same recipe always gives the same file."""
    recipe = {**DEFAULTS, **{k: v for k, v in given.items() if k in DEFAULTS}}
    rng = np.random.default_rng(int(given.get("seed", sum(name.encode()))))
    length = int(min(LONGEST, recipe["seconds"]) * SR)
    late = tail(recipe, length, rng)
    late *= 10 ** (recipe["tail"] / 20) / (np.sqrt(np.sum(late**2) / 2) + 1e-20)
    out = late
    if recipe["box"]:
        early = box(recipe, length, rng)
        out = out + early * 10 ** (recipe["boxDb"] / 20) / (np.sqrt(np.sum(early**2) / 2) + 1e-20)
    out = out + echoes(recipe, length, rng)
    out = sosfilt(butter(2, recipe["lowCut"], "high", fs=SR, output="sos"), out, axis=0)
    out = sosfilt(butter(2, min(recipe["highCut"], 22000), "low", fs=SR, output="sos"), out, axis=0)
    wait = int(recipe["predelay"] * SR)
    if wait:
        out = np.concatenate([np.zeros((wait, 2)), out[:-wait]])
    out /= np.sqrt(np.mean(out**2, axis=0)) + 1e-20
    closing = int(0.15 * SR)
    out[-closing:] *= np.cos(np.linspace(0, np.pi / 2, closing))[:, None] ** 2
    return 0.95 * out / np.max(np.abs(out))


def build(job: tuple[str, dict, Path]) -> str:
    """Writes one place."""
    name, recipe, folder = job
    sf.write(folder / f"{name.lower()}.flac", compute(recipe, name), SR, subtype="PCM_24")
    return name


def main() -> int:
    """Builds every place of the recipes, or the ones named."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--recipes", type=Path, default=RECIPES)
    parser.add_argument("--only", nargs="*", default=[])
    parser.add_argument("--out", type=Path, default=BUILT)
    args = parser.parse_args()
    recipes = json.loads(args.recipes.read_text())
    if unknown := set(args.only) - set(recipes):
        parser.error(f"not in the recipes: {', '.join(sorted(unknown))}")
    args.out.mkdir(parents=True, exist_ok=True)
    jobs = [(name, recipe, args.out) for name, recipe in recipes.items() if not args.only or name in args.only]
    with ProcessPoolExecutor(4 if args.recipes == RECIPES else 1) as pool:
        print(", ".join(pool.map(build, jobs)))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
