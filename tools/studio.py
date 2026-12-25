"""The in-house studio: physically modelled instruments and spaces, computed offline and stored as sample sets.

Tine and reed solve the vibration modes of a struck bar and read them through a magnetic or electrostatic pickup.
Pipe, strings and voices are built as signals that repeat exactly over the loop, so they hold without a seam.
The plate sums the bending modes of a steel sheet; the rooms trace mirrored sources and hand over to a diffuse tail.
"""

import argparse
import hashlib
import json
import shutil
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np
import soundfile as sf
from scipy.signal import butter, resample_poly, sosfilt

sys.path.insert(0, str(Path(__file__).resolve().parent))
from tuning_curve import curve_cents

ROOT = Path(__file__).resolve().parent.parent
BUILT = ROOT / "samples" / "built"
SR = 48000
WIDEST = 0.8
LOOP_SECONDS = 7.0
ATTACK_SECONDS = 1.2
STRUCK_ROOTS = tuple(range(28, 101, 4))
HELD_ROOTS = tuple(range(36, 97, 4))
LAYERS = ((1, 50, 0.2), (51, 95, 0.5), (96, 127, 1.0))
TAKES = 2
BAR_MODES = (1.0, 6.267, 17.55)
SPEED_OF_SOUND = 343.0
WORKERS = 6


def hertz(note: float) -> float:
    """Equal temperament frequency."""
    return 440.0 * 2 ** ((note - 69) / 12)


def lowpass(x: np.ndarray, hz: float, order: int = 1) -> np.ndarray:
    """Butterworth low-pass along the first axis."""
    return sosfilt(butter(order, min(hz, 0.45 * SR), fs=SR, output="sos"), x, axis=0)


def highpass(x: np.ndarray, hz: float, order: int = 2) -> np.ndarray:
    """Butterworth high-pass along the first axis."""
    return sosfilt(butter(order, hz, "highpass", fs=SR, output="sos"), x, axis=0)


def struck(kind: str, note: int, strength: float, take: int) -> np.ndarray:
    """One hit on a tine or a reed, seen by its pickup."""
    rng = np.random.default_rng([sum(kind.encode()), note, int(100 * strength), take])
    over = 4
    rate = SR * over
    hz = hertz(note)
    seconds = float(np.clip((7.0 if kind == "tine" else 4.5) * (hz / 130) ** -0.45, 1.6, 6.5))
    t = np.arange(int(seconds * rate)) / rate
    tine = kind == "tine"
    decay = (11.0 if tine else 4.2) * (hz / 130) ** -0.5
    hammer = (350 + 2600 * strength**1.3) * (hz / 130) ** 0.35
    motion = np.zeros_like(t)
    for i, ratio in enumerate(BAR_MODES):
        mode = hz * (ratio if tine or i == 0 else ratio * 0.93)
        if mode > 18000:
            break
        level = (1.0, 0.16, 0.05)[i] / (1 + (mode / hammer) ** 2) * (1 + (hz / hammer) ** 2)
        ring = decay if i == 0 else (0.55, 0.16)[i - 1] * (hz / 130) ** -0.3
        level *= 1 + 0.12 * rng.uniform(-1, 1) * (i > 0)
        motion += level * np.exp(-6.91 * t / ring) * np.sin(2 * np.pi * mode * t + (0 if i == 0 else rng.uniform(-0.4, 0.4)))
    if tine:
        beat = 2 ** (rng.uniform(0.6, 1.4) / 1200)
        motion += 0.09 * np.exp(-6.91 * t / (0.7 * decay)) * np.sin(2 * np.pi * hz * beat * t)
    reach = (0.2 + 0.7 * strength if tine else 0.45 + 0.55 * strength) * min(1.0, (hz / 200) ** (-0.35 if tine else -0.22)) * (1 + 0.05 * rng.uniform(-1, 1))
    x = reach * motion
    if tine:
        rest = 0.42 + 0.05 * rng.uniform(-1, 1)
        flux = (1 + ((x - rest) / 0.9) ** 2) ** -1.5
        y = np.diff(flux, prepend=flux[0]) * rate / (2 * np.pi * hz)
    else:
        y = 1 / (1 - 0.84 * np.clip(x, -1.05, 1.05)) - 1
    y = resample_poly(y, 1, over)
    y = highpass(y, 0.5 * hz if hz < 200 else 90, 1)
    y = lowpass(y, 5200 if tine else 4300)
    knock = rng.normal(size=len(y)) * np.exp(-np.arange(len(y)) / (0.006 * SR))
    knock = lowpass(highpass(knock, 180), 500 + 1500 * strength, 2)
    y = y / np.max(np.abs(y)) + 0.05 * strength * knock / (np.max(np.abs(knock)) + 1e-9)
    fade = int(0.25 * SR)
    y[-fade:] *= np.cos(np.linspace(0, np.pi / 2, fade)) ** 2
    return y


def wander(rng: np.random.Generator, t: np.ndarray, terms: int = 9) -> np.ndarray:
    """Slow random movement that repeats exactly over the loop, about one unit tall."""
    k = np.arange(1, terms + 1)
    weight = rng.normal(size=terms) / np.sqrt(k)
    phase = rng.uniform(0, 2 * np.pi, terms)
    total = sum(w * np.sin(2 * np.pi * n * t / LOOP_SECONDS + p) for n, w, p in zip(k, weight, phase, strict=True))
    return total / (np.std(total) + 1e-9)


def table(hz: float, slope: float, points: int = 4096) -> np.ndarray:
    """One cycle of a tone whose harmonics fall by a power of their number, limited to 15 kHz."""
    k = np.arange(1, max(2, min(points // 4, int(15000 / hz))))
    spectrum = np.zeros(points // 2 + 1, complex)
    spectrum[k] = -1j * k ** (-slope) * np.exp(-((k * hz / 12000) ** 4))
    return np.fft.irfft(spectrum) * points / 2


def peaks(f: np.ndarray, centres: np.ndarray, widths: np.ndarray, gains: np.ndarray) -> np.ndarray:
    """Sum of resonances with their phase."""
    total = np.zeros(len(f), complex)
    for c, w, g in zip(centres, widths, gains, strict=True):
        total += g * (1j * f * w) / (c**2 - f**2 + 1j * f * w)
    return total


def body(kind: str, rng: np.random.Generator, f: np.ndarray, hz: float) -> np.ndarray:
    """The resonances one player's instrument or one singer's mouth adds to the source."""
    if kind == "strings":
        size = 2.4 if hz < 130 else 1.5 if hz < 262 else 1.0
        fixed = np.array([280, 460, 560, 950, 1300, 2400, 3100]) / size * rng.uniform(0.94, 1.06, 7)
        extra = np.sort(rng.uniform(700, 7000, 24))
        centres = np.concatenate([fixed, extra])
        gains = np.concatenate([[1.0, 1.0, 1.1, 0.8, 0.7, 0.9, 0.6], rng.uniform(0.15, 0.5, 24) * rng.choice([-1, 1], 24)])
        shape = 0.35 + peaks(f, centres, centres / rng.uniform(9, 24, len(centres)), gains)
        return shape / np.sqrt(1 + (f / 5500) ** 4)
    scale = rng.uniform(0.93, 1.07) * (1.0 if hz < 262 else 1.13)
    centres = np.array([max(430.0, 1.02 * hz), 880.0, 2650.0, 3400.0]) * scale
    shape = peaks(f, centres, np.array([75.0, 95.0, 150.0, 220.0]), np.array([1.0, 0.55, 0.16, 0.09]))
    return shape / np.sqrt(1 + (f / 4200) ** 4)


def held(kind: str, note: int) -> np.ndarray:
    """A section or a pipe holding one note, in stereo, repeating exactly after the attack."""
    rng = np.random.default_rng([sum(kind.encode()), note])
    loop = int(LOOP_SECONDS * SR)
    t = np.arange(loop) / SR
    cycles = round(hertz(note) * LOOP_SECONDS)
    hz = cycles / LOOP_SECONDS
    f = np.fft.rfftfreq(loop, 1 / SR)
    start = np.arange(int(ATTACK_SECONDS * SR) + loop + 64)
    out = np.zeros((len(start), 2))
    if kind == "pipe":
        wind = 1 + 0.012 * wander(rng, t)
        for rank, (step, share, slope) in enumerate(((1, 1.0, 2.6), (2, 0.35, 2.2), (3, 0.1, 2.0))):
            if step * hz > 9000:
                continue
            tone = np.interp((step * cycles * t / LOOP_SECONDS + 0.0009 * wander(rng, t)) % 1, np.linspace(0, 1, 4097), np.append(wave := table(step * hz, slope), wave[0]))
            breath = np.fft.irfft(np.fft.rfft(rng.normal(size=loop)) * np.abs(peaks(f, np.array([2.0, 3.0]) * step * hz, np.array([0.3, 0.4]) * hz, np.array([1.0, 0.6]))))
            breath /= np.std(breath)
            line = share * wind * (tone / np.std(tone) + 0.02 * breath)
            rise = 1 - np.exp(-start / SR / (0.03 * (1 + 0.6 * rank)))
            chiff = 0.25 * np.exp(-start / SR / 0.05) * share
            angle = np.pi / 4 * (1 + 0.35 * (rank - 1))
            mono = line[start % loop] * rise + chiff * breath[start % loop] * (1 - np.exp(-start / SR / 0.006))
            out += mono[:, None] * np.array([np.cos(angle), np.sin(angle)])
        return out
    count = 16 if kind == "strings" else 14
    source = table(hz, 1.0 if kind == "strings" else 1.45)
    source = np.append(source, source[0])
    for player in range(count):
        rate = round(rng.uniform(4.9, 6.3) * LOOP_SECONDS) / LOOP_SECONDS
        depth = rng.uniform(5, 13) if kind == "strings" else rng.uniform(9, 24)
        slow = (4.5 if kind == "strings" else 7.0) * wander(rng, t)
        sway = depth * (1 + 0.3 * wander(rng, t, 5)) * np.sin(2 * np.pi * rate * t + rng.uniform(0, 2 * np.pi))
        cents = slow + sway + rng.uniform(-5, 5)
        cents -= np.mean(2 ** (cents / 1200) - 1) * 1200 / np.log(2)
        phase = np.cumsum(hz * 2 ** (cents / 1200)) / SR
        phase *= cycles / phase[-1]
        tone = np.interp((phase + rng.uniform()) % 1, np.linspace(0, 1, len(source)), source)
        noise = rng.normal(size=loop) * (0.05 if kind == "strings" else 0.03)
        spectrum = (np.fft.rfft(tone / np.std(tone)) + np.fft.rfft(noise)) * body(kind, rng, f, hz)
        voice = np.fft.irfft(spectrum, loop)
        voice *= (1 + 0.13 * wander(rng, t, 14)) / np.std(voice)
        place = (player + 0.5) / count * 2 - 1
        angle = np.pi / 4 * (1 + 0.5 * place * (1 if player % 2 else -1))
        arrives = rng.uniform(0.0, 0.09)
        rise = np.clip((start / SR - arrives) / rng.uniform(0.18, 0.5), 0, 1)
        late = int(rng.uniform(0, 0.012) * SR)
        for c, g in enumerate((np.cos(angle), np.sin(angle))):
            out[:, c] += g * voice[(start - late * (c == int(place > 0))) % loop] * rise**1.5
    middle = out.mean(axis=1)
    side = highpass(0.5 * (out[:, 0] - out[:, 1]), 260)
    side *= min(1.0, np.sqrt(WIDEST * np.mean(middle**2) / np.mean(side**2)))
    return np.stack([middle + side, middle - side], 1)


def store(path: Path, audio: np.ndarray) -> dict:
    """Write a peak-normalised 16-bit file with dither and return what the loader needs to trust it."""
    peak = np.max(np.abs(audio))
    rng = np.random.default_rng(len(audio))
    dither = (rng.uniform(-0.5, 0.5, audio.shape) + rng.uniform(-0.5, 0.5, audio.shape)) / 32768
    sf.write(path, 0.97 * audio / peak + dither, SR, subtype="PCM_16")
    data = path.read_bytes()
    return {"file": path.name, "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest(), "peak": float(peak / 0.97)}


def struck_zone(job: tuple) -> dict:
    """Render and store one hit, levelled so all notes and layers match."""
    kind, folder, note, (low, high, strength), take = job
    y = struck(kind, note, strength, take)
    body_level = np.sqrt(np.mean(y[: int(0.4 * SR)] ** 2))
    info = store(folder / f"{note:03d}_{low:03d}_{take}.flac", y / body_level)
    peak = info.pop("peak")
    return {**info, "root": note, "lowNote": 0 if note == STRUCK_ROOTS[0] else note - 1, "highNote": 127 if note == STRUCK_ROOTS[-1] else note + 2,
            "lowVelocity": low, "highVelocity": high, "take": take, "gainDb": round(20 * np.log10(peak), 3), "cents": round(curve_cents(note), 4)}


def held_zone(job: tuple) -> dict:
    """Render and store one held note with its loop points."""
    kind, folder, note = job
    y = held(kind, note)
    begin = int(ATTACK_SECONDS * SR)
    loop = int(LOOP_SECONDS * SR)
    info = store(folder / f"{note:03d}.flac", y / np.sqrt(np.mean(y[begin : begin + loop] ** 2)))
    peak = info.pop("peak")
    exact = round(hertz(note) * LOOP_SECONDS) / LOOP_SECONDS
    return {**info, "root": note, "lowNote": 0 if note == HELD_ROOTS[0] else note - 1, "highNote": 127 if note == HELD_ROOTS[-1] else note + 2,
            "lowVelocity": 1, "highVelocity": 127, "gainDb": round(20 * np.log10(peak), 3), "cents": round(curve_cents(note) - 1200 * np.log2(exact / hertz(note)), 4),
            "loopStart": begin, "loopEnd": begin + loop}


SETS = {
    "tine": {"name": "Modelled tine", "spread": 0.35, "levelDb": -19.5},
    "reed": {"name": "Modelled reed", "spread": 0.3, "levelDb": -17.5},
    "pipe": {"name": "Modelled pipes", "attack": 0.02, "release": 0.35, "levelDb": -20.2},
    "strings": {"name": "Modelled strings", "attack": 0.35, "release": 1.4, "levelDb": -21.0},
    "voices": {"name": "Modelled voices", "attack": 0.4, "release": 1.6, "levelDb": -19.8},
}


def build_instrument(kind: str, built: Path, pool: ProcessPoolExecutor) -> Path:
    """Render every note of an instrument and write its map."""
    folder = built / f"studio_{kind}"
    shutil.rmtree(folder, ignore_errors=True)
    folder.mkdir(parents=True)
    if kind in ("tine", "reed"):
        zones = list(pool.map(struck_zone, [(kind, folder, n, layer, take) for n in STRUCK_ROOTS for layer in LAYERS for take in range(TAKES)]))
    else:
        zones = list(pool.map(held_zone, [(kind, folder, n) for n in HELD_ROOTS]))
    (folder / "map.json").write_text(json.dumps({**SETS[kind], "credit": "Computed by tools/studio.py", "zones": zones}, indent=1) + "\n")
    return folder


def plate(seconds: float = 5.0) -> np.ndarray:
    """A 2.0 by 1.05 m steel plate, half a millimetre thick, driven off centre and heard at two points."""
    width, height = 2.0, 1.05
    speed = np.pi / (2 * np.sqrt(3)) * 5200 * 0.0005
    m, n = np.meshgrid(np.arange(1, 260), np.arange(1, 150))
    hz = (speed * ((m / width) ** 2 + (n / height) ** 2)).ravel()
    keep = (hz > 40) & (hz < 11000)
    hz, m, n = hz[keep], m.ravel()[keep], n.ravel()[keep]
    rng = np.random.default_rng(140)
    hz *= 1 + 0.002 * rng.normal(size=len(hz))
    shape = lambda x, y: np.sin(np.pi * m * x) * np.sin(np.pi * n * y)
    drive = shape(0.41, 0.37)
    ring = 1 / (1 / 4.6 + hz / 9000)
    t = np.arange(int(seconds * SR)) / SR
    out = np.zeros((len(t), 2))
    gains = np.stack([drive * shape(0.17, 0.71), drive * shape(0.86, 0.29)], 1) / np.sqrt(1 + (hz[:, None] / 5000) ** 2)
    for start in range(0, len(hz), 128):
        block = slice(start, start + 128)
        z = np.exp((2j * np.pi * hz[block] - 6.91 / ring[block]) / SR)
        chunk = 4800
        ramp = z[None, :] ** np.arange(chunk)[:, None]
        for at in range(0, len(t), chunk):
            now = np.imag(ramp * z[None, :] ** at)
            out[at : at + chunk] += (now @ gains[block])[: len(t) - at]
    return out


ROOMS = {
    "room": ((6.4, 4.7, 2.9), (0.6, 0.55, 0.42, 0.22), 1.0),
    "chapel": ((19.0, 9.5, 8.0), (3.0, 2.8, 2.1, 0.9), 3.8),
    "cathedral": ((62.0, 24.0, 21.0), (8.2, 7.4, 4.6, 1.5), 9.0),
    "garage": ((38.0, 26.0, 2.7), (3.4, 3.6, 2.8, 1.1), 4.6),
}
BANDS = (0, 350, 1400, 5000, 24000)


def bands(x: np.ndarray) -> list[np.ndarray]:
    """Split into four bands that add back to the input."""
    parts, rest = [], x
    for edge in BANDS[1:-1]:
        low = lowpass(rest, edge, 2)
        parts.append(low)
        rest = rest - low
    return [*parts, rest]


def room(name: str) -> np.ndarray:
    """Early reflections from mirrored sources, then a diffuse tail that decays differently in each band."""
    size, ring, seconds = ROOMS[name]
    rng = np.random.default_rng(sum(name.encode()))
    size = np.array(size)
    source = size * np.array([0.31, 0.43, 0.47 if size[2] < 4 else 0.2])
    ears = size * np.array([0.62, 0.55, 0.52 if size[2] < 4 else 0.2]) + np.array([[-0.0, -0.17, 0], [0.0, 0.17, 0]])
    length = int(seconds * SR)
    mixing = min(0.12, 1.5e-3 * np.sqrt(np.prod(size))) + 0.02
    reach = np.ceil(mixing * 2.2 * SPEED_OF_SOUND / (2 * size)).astype(int) + 1
    grid = np.stack(np.meshgrid(*[np.arange(-r, r + 1) for r in reach], indexing="ij"), -1).reshape(-1, 3)
    early = np.zeros((4, length, 2))
    direct = np.linalg.norm(source - ears.mean(0)) / SPEED_OF_SOUND
    for flip in np.ndindex(2, 2, 2):
        sign = 1 - 2 * np.array(flip)
        images = 2 * grid * size + sign * source
        bounces = np.abs(2 * grid - np.array(flip)).sum(1)
        for c in range(2):
            far = np.linalg.norm(images - ears[c], axis=1)
            far_jitter = far * (1 + 0.0015 * rng.normal(size=len(far)) * (bounces > 1))
            at = (far_jitter / SPEED_OF_SOUND - direct) * SR + 8
            ok = (at >= 0) & (at < mixing * 2.2 * SR) & (bounces > 0)
            place = at[ok].astype(int)
            part = at[ok] - place
            for b in range(4):
                level = 1 / far[ok] * 10 ** (-3 * far[ok] / SPEED_OF_SOUND / ring[b])
                np.add.at(early[b, :, c], place, level * (1 - part))
                np.add.at(early[b, :, c], np.minimum(place + 1, length - 1), level * part)
    t = np.arange(length) / SR
    out = np.zeros((length, 2))
    fade_in = np.clip((t - 0.35 * mixing) / (0.65 * mixing), 0, 1)
    fade_out = np.cos(np.pi / 2 * np.clip((t - mixing) / mixing, 0, 1))
    window = slice(int(0.6 * mixing * SR), int(1.4 * mixing * SR))
    for c in range(2):
        noise = bands(rng.normal(size=length))
        for b in range(4):
            first = bands(early[b, :, c])[b]
            tail = noise[b] * 10 ** (-3 * t / ring[b])
            match = np.sqrt(np.sum(first[window] ** 2) / (np.sum(tail[window] ** 2) + 1e-20))
            out[:, c] += first * fade_out + match * tail * np.sin(np.pi / 2 * fade_in)
    return out


def build_space(job: tuple) -> str:
    """Compute one space and store it with a gentle low cut."""
    name, folder = job
    x = highpass(plate() if name == "plate" else lowpass(room(name), 4200), 120, 2)
    x[-int(0.05 * SR) :] *= np.linspace(1, 0, int(0.05 * SR))[:, None]
    sf.write(folder / f"{name}.flac", 0.95 * x / np.max(np.abs(x)), SR, subtype="PCM_24")
    return name


def main() -> int:
    """Build everything, or only what is named."""
    names = [*SETS, "spaces"]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--only", nargs="*", choices=names, default=names)
    parser.add_argument("--out", type=Path, default=BUILT)
    args = parser.parse_args()
    with ProcessPoolExecutor(WORKERS) as pool:
        for name in args.only:
            if name == "spaces":
                folder = args.out / "spaces"
                folder.mkdir(parents=True, exist_ok=True)
                print("spaces:", ", ".join(pool.map(build_space, [(n, folder) for n in ("plate", *ROOMS)])))
            else:
                folder = build_instrument(name, args.out, pool)
                print(f"{name}: {sum(f.stat().st_size for f in folder.iterdir()) / 1e6:.1f} MB on disk")
    return 0


if __name__ == "__main__":
    sys.exit(main())
