"""Builds choirs from real singers: the women of VocalSet, tuned, layered and made to hold for ever.

Every held note of each singer is found by its pitch. A choir note takes several singers near that pitch, moves each one
to the exact note and lays pieces of the real voice around a circle with equal-power crossfades, so the loop has no seam.
"""

import argparse
import hashlib
import json
import shutil
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
from typing import NamedTuple

import numpy as np
import soundfile as sf
from scipy.signal import butter, fftconvolve, resample_poly, sosfiltfilt

sys.path.insert(0, str(Path(__file__).resolve().parent))
from studio import highpass, store
from tuning_curve import curve_cents
from vocals import CREDIT, SOURCE, without_room

ROOT = Path(__file__).resolve().parent.parent
BUILT = ROOT / "samples" / "built"
SR = 48000
LOOP_SECONDS = 9.0
ATTACK_SECONDS = 0.35
FRAME = 2048
HOP = 512
LOWEST_HZ, HIGHEST_HZ = 140.0, 1300.0
SHORTEST = 0.75
MOST_SWAY = 0.9
WIDEST = 0.7
SINGERS = tuple(f"female{i}" for i in range(1, 10))
WORKERS = 8


class Choir(NamedTuple):
    name: str
    vowels: str
    techniques: tuple[str, ...]
    voices: int
    roots: tuple[int, ...]
    top_hz: float
    level_db: float


HELD = ("long_tones/straight", "long_tones/forte", "long_tones/pp", "long_tones/messa", "scales/slow_piano", "scales/slow_forte",
        "scales/straight", "scales/vibrato", "arpeggios/straight", "arpeggios/vibrato", "arpeggios/slow_piano")
CHOIRS = {
    "studio_choir": Choir("Women, open", "a", HELD, 9, tuple(range(57, 83, 3)), 15000, -20.0),
    "choir_ooh": Choir("Women, closed", "u", HELD, 8, tuple(range(57, 83, 3)), 15000, -20.0),
    "choir_breath": Choir("Women, breath", "aou", ("scales/breathy", "arpeggios/breathy"), 6, tuple(range(57, 77, 3)), 15000, -20.0),
}


class Held(NamedTuple):
    path: str
    singer: str
    start: float
    end: float
    note: float


def pitch_track(x: np.ndarray, rate: int) -> np.ndarray:
    """MIDI pitch of every hop from the autocorrelation; NaN where there is no clear voice."""
    count = max(0, (len(x) - FRAME) // HOP + 1)
    if count == 0:
        return np.zeros(0)
    frames = np.lib.stride_tricks.sliding_window_view(x, FRAME)[::HOP][:count] * np.hanning(FRAME)
    level = np.sqrt((frames**2).mean(axis=1))
    window = np.fft.irfft(np.abs(np.fft.rfft(np.hanning(FRAME), 2 * FRAME)) ** 2)[:FRAME]
    match = np.fft.irfft(np.abs(np.fft.rfft(frames, 2 * FRAME, axis=1)) ** 2, axis=1)[:, :FRAME]
    low, high = int(rate / HIGHEST_HZ), int(rate / LOWEST_HZ)
    match = match[:, : high + 2] / (match[:, :1] + 1e-12) / (window[: high + 2] / window[0])
    inside = match[:, low:high]
    best = inside.max(axis=1)
    lag = np.argmax(inside > 0.93 * best[:, None], axis=1)
    for i, at in enumerate(lag):
        while at + 1 < inside.shape[1] and inside[i, at + 1] > inside[i, at]:
            at += 1
        lag[i] = at
    rows = np.arange(count)
    place = lag + low
    a, b, c = match[rows, place - 1], match[rows, place], match[rows, place + 1]
    curve = a - 2 * b + c
    exact = place + np.where(np.abs(curve) > 1e-9, 0.5 * (a - c) / np.where(np.abs(curve) > 1e-9, curve, 1), 0)
    notes = 69 + 12 * np.log2(rate / np.maximum(exact, 1) / 440)
    return np.where((best > 0.6) & (level > 0.08 * np.quantile(level, 0.95)), notes, np.nan)


def octave_low(x: np.ndarray, rate: int, note: float) -> bool:
    """Whether there are clear partials halfway between the partials of a note, so the voice sings an octave lower."""
    hz = 440 * 2 ** ((note - 69) / 12)
    power = np.abs(np.fft.rfft(x * np.hanning(len(x)))) ** 2
    f = np.fft.rfftfreq(len(x), 1 / rate) / hz
    near = lambda places: sum(power[np.abs(f / p - 1) < 0.04].sum() for p in places)
    return bool(near((0.5, 1.5, 2.5)) > 0.02 * near((1, 2, 3)))


def held_notes(path: Path) -> list[Held]:
    """Stretches of one recording where the voice stays on a note, vibrato included."""
    x, rate = sf.read(path)
    x = x if x.ndim == 1 else x.mean(axis=1)
    track = pitch_track(x, rate)
    found, start = [], 0
    while start < len(track):
        if np.isnan(track[start]):
            start += 1
            continue
        end = start + 1
        while end < len(track) and not np.isnan(track[end]) and abs(track[end] - np.median(track[start : end + 1])) < MOST_SWAY:
            end += 1
        seconds = (end - start) * HOP / rate
        if seconds >= SHORTEST:
            trim = min(0.12, 0.12 * seconds)
            note = float(np.median(track[start:end]))
            note -= 12 * octave_low(x[start * HOP : end * HOP], rate, note)
            found.append(Held(str(path), path.relative_to(SOURCE).parts[0], start * HOP / rate + trim, end * HOP / rate - trim, note))
        start = max(end, start + 1)
    return found


def survey(choir: Choir, pool: ProcessPoolExecutor) -> list[Held]:
    """Every held note of the wanted vowels and ways of singing."""
    paths = [p for s in SINGERS for t in choir.techniques for v in choir.vowels for p in sorted((SOURCE / s / t).glob(f"*_{v}.wav"))]
    return [h for group in pool.map(held_notes, paths) for h in group]


def chosen(held: list[Held], root: int, voices: int) -> list[Held]:
    """The nearest and longest notes for a root, spread over as many singers as there are."""
    cost = lambda h: abs(h.note - root - 0.4) + 1.2 / (h.end - h.start)
    taken: list[Held] = []
    for turn in range(3):
        for singer in SINGERS:
            mine = sorted((h for h in held if h.singer == singer and h not in taken and abs(h.note - root) < 5.5 + turn), key=cost)
            taken.extend(mine[:1])
    return sorted(taken[: 3 * voices], key=cost)[:voices]


def exact_piece(h: Held, root: int) -> np.ndarray:
    """One sung note, cleaned of its room and moved to a root."""
    x, rate = sf.read(h.path)
    x = without_room(x if x.ndim == 1 else x.mean(axis=1), rate)
    return in_tune(x[int(h.start * rate) : int(h.end * rate), None], rate, h.note, root)[:, 0]


def in_tune(piece: np.ndarray, rate: int, note: float, root: float) -> np.ndarray:
    """A held note, one column per channel, evened out and moved to the exact pitch at 48 kHz, following its slow drift but not its vibrato. Low notes are read four times slower, two octaves up."""
    slower = 4 if note < 54 else 1
    track = pitch_track(resample_poly(piece.mean(axis=1), 1, slower), rate) - 12 * np.log2(slower)
    track = track - 12 * np.round((track - note) / 12)
    good = np.abs(track - note) < 2
    centre = np.interp(np.arange(len(track)), np.nonzero(good)[0], track[good]) if good.sum() > 3 else np.full(max(1, len(track)), note)
    reach = max(1, int(0.45 * rate / (HOP * slower)))
    padded = np.pad(centre, reach, mode="edge")
    slow = np.convolve(padded, np.hanning(2 * reach + 1) / np.hanning(2 * reach + 1).sum(), mode="valid")
    speed = np.interp(np.arange(len(piece)), slower * (np.arange(len(slow)) * HOP + FRAME / 2), 2 ** ((slow - root) / 12))
    fine = resample_poly(piece, 4, 1, axis=0)
    place = np.concatenate([[0], np.cumsum(speed)])
    out = np.interp(np.arange(0, place[-1], rate / SR), place, np.arange(len(place)))
    y = np.stack([np.interp(out * 4, np.arange(len(fine)), column) for column in fine.T], 1)
    envelope = np.sqrt(fftconvolve((y**2).mean(axis=1), np.hanning(int(0.35 * SR)) / np.hanning(int(0.35 * SR)).sum(), mode="same").clip(0)) + 1e-6
    return y / np.maximum(envelope, 0.15 * envelope.max())[:, None]


def endless(piece: np.ndarray, rng: np.random.Generator, hz: float = 0.0) -> np.ndarray:
    """A circle of overlapping takes of the same real note, one column per channel; with a pitch, every take joins in phase."""
    piece = piece if piece.ndim > 1 else piece[:, None]
    loop = int(LOOP_SECONDS * SR)
    size = min(len(piece), int(2.6 * SR))
    steps = max(3, int(np.ceil(loop / (0.55 * size))))
    out = np.zeros((loop, piece.shape[1]))
    starts = (np.arange(steps) * loop / steps + rng.integers(0, loop)).astype(int)
    reach = int(np.ceil(loop / steps))
    width = min(size, int(1.7 * reach))
    fade = width - reach
    window = np.ones(width)
    ramp = np.sin(np.pi / 2 * (np.arange(fade) + 0.5) / fade) ** (2 if hz > 0 else 1)
    window[:fade] = ramp
    window[-fade:] = ramp[::-1]
    for at in starts:
        begin = int(rng.integers(0, max(1, len(piece) - width)))
        if hz > 0:
            begin = max(0, begin - int(np.ceil(SR / hz)))
            here = np.arange(begin, begin + width)
            turn = np.angle(np.sum(piece[here].mean(axis=1) * window * np.exp(-2j * np.pi * hz * (here - begin + at) / SR)))
            begin += int(round((-turn % (2 * np.pi)) / (2 * np.pi) * SR / hz)) if len(piece) - width > 2 * SR / hz else 0
        out[(at + np.arange(width)) % loop] += piece[begin : begin + width] * window[:, None]
    return out


def steady(loop: np.ndarray, amount: float = 0.6, seconds: float = 0.3) -> np.ndarray:
    """A gain around the loop that softens the swells where many equal notes meet."""
    size = int(seconds * SR)
    window = np.hanning(2 * size + 1)
    power = (loop**2).mean(axis=1)
    level = np.sqrt(fftconvolve(np.concatenate([power[-size:], power, power[:size]]), window / window.sum(), mode="valid").clip(1e-12))
    return (level / level.mean()) ** -amount


def choir_note(choir: Choir, held: list[Held], root: int) -> np.ndarray:
    """One note of the choir: an opening where the singers arrive one by one, then the loop."""
    rng = np.random.default_rng([root, choir.voices, len(choir.name)])
    people = chosen(held, root, choir.voices)
    loop = int(LOOP_SECONDS * SR)
    begin = int(ATTACK_SECONDS * SR)
    timeline = np.arange(begin + loop + 64)
    out = np.zeros((len(timeline), 2))
    order = rng.permutation(len(people))
    for place, h in zip(order, people, strict=True):
        piece = exact_piece(h, root)
        detune = 2 ** (rng.uniform(-6, 6) / 1200)
        piece = np.interp(np.arange(0, len(piece) - 1, detune), np.arange(len(piece)), piece)
        voice = endless(piece, rng)[:, 0]
        voice /= np.sqrt(np.mean(voice**2))
        side = (place + 0.5) / len(people) * 2 - 1
        angle = np.pi / 4 * (1 + 0.75 * side)
        arrives = rng.uniform(0.0, 0.12)
        rise = np.clip((timeline / SR - arrives) / rng.uniform(0.06, 0.2), 0, 1)
        late = int(abs(side) * 0.0006 * SR)
        for c, g in enumerate((np.cos(angle), np.sin(angle))):
            behind = late if (c == 0) == (side > 0) else 0
            out[:, c] += g * voice[(timeline - begin - behind) % loop] * rise**1.5
    out *= steady(out[begin : begin + loop])[(timeline - begin) % loop, None]
    top = butter(2, choir.top_hz, fs=SR, output="sos")
    low = butter(2, 0.6 * 440 * 2 ** ((root - 69) / 12), "high", fs=SR, output="sos")
    circle = np.concatenate([out[begin : begin + loop]] * 2)
    clean = sosfiltfilt(low, sosfiltfilt(top, circle, axis=0), axis=0)
    middle = np.concatenate([clean[loop : loop + loop // 2], clean[loop // 2 : loop]])
    opening = sosfiltfilt(low, sosfiltfilt(top, out[: begin + 4 * SR], axis=0), axis=0)[:begin]
    out = np.concatenate([opening, middle, middle[:64]])
    mid = out.mean(axis=1)
    side_signal = highpass(0.5 * (out[:, 0] - out[:, 1]), 260)
    side_signal *= min(1.0, np.sqrt(WIDEST * np.mean(mid**2) / np.mean(side_signal**2)))
    return np.stack([mid + side_signal, mid - side_signal], 1)


def zone(job: tuple) -> dict:
    """Render and store one note."""
    choir, held, folder, root = job
    y = choir_note(choir, held, root)
    begin, loop = int(ATTACK_SECONDS * SR), int(LOOP_SECONDS * SR)
    info = store(folder / f"{root:03d}.flac", y / np.sqrt(np.mean(y[begin : begin + loop] ** 2)))
    peak = info.pop("peak")
    first, last = choir.roots[0], choir.roots[-1]
    return {**info, "root": root, "lowNote": 0 if root == first else root - 1, "highNote": 127 if root == last else root + 1, "lowVelocity": 1, "highVelocity": 127,
            "gainDb": round(20 * np.log10(peak), 3), "cents": round(curve_cents(root), 3), "loopStart": begin, "loopEnd": begin + loop, "singers": sorted({h.singer for h in chosen(held, root, choir.voices)})}


def build(name: str, out: Path, pool: ProcessPoolExecutor) -> Path:
    """Build one choir and its map."""
    choir = CHOIRS[name]
    held = survey(choir, pool)
    if missing := [root for root in choir.roots if not chosen(held, root, choir.voices)]:
        sys.exit(f"{name}: no singer near {missing}; VocalSet goes in {SOURCE}")
    folder = out / name
    shutil.rmtree(folder, ignore_errors=True)
    folder.mkdir(parents=True)
    zones = list(pool.map(zone, [(choir, held, folder, root) for root in choir.roots]))
    (folder / "map.json").write_text(json.dumps({"name": choir.name, "attack": 0.4, "release": 1.6, "levelDb": choir.level_db, "credit": CREDIT, "zones": zones}, indent=1) + "\n")
    return folder


def main() -> int:
    """Build every choir, or only what is named."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--only", nargs="*", choices=list(CHOIRS), default=list(CHOIRS))
    parser.add_argument("--out", type=Path, default=BUILT)
    parser.add_argument("--survey", action="store_true", help="only count the held notes")
    args = parser.parse_args()
    with ProcessPoolExecutor(WORKERS) as pool:
        for name in args.only:
            if args.survey:
                held = survey(CHOIRS[name], pool)
                notes = np.array([h.note for h in held])
                print(name, len(held), "held notes;", {r: sum(abs(notes - r) < 1.6) for r in CHOIRS[name].roots})
                continue
            folder = build(name, args.out, pool)
            digest = hashlib.sha256((folder / "map.json").read_bytes()).hexdigest()[:12]
            print(f"{name}: {sum(f.stat().st_size for f in folder.iterdir()) / 1e6:.1f} MB, map {digest}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
