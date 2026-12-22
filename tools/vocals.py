"""Builds the voice kits of the Samples page from VocalSet.

Every cut is measured and most are thrown away: it stays only when the voice is far above the room, holds its pitch,
is not clipped and is not a repeat of another cut. Each kit is one singer, so its cuts belong together.
"""

import argparse
import json
import subprocess
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from typing import NamedTuple

import numpy as np
import soundfile as sf
from scipy.ndimage import uniform_filter
from scipy.signal import butter, istft, sosfiltfilt, stft

ROOT = Path(__file__).resolve().parent.parent
SOURCE = ROOT / "samples" / "raw" / "vocalset" / "FULL"
VOCAL = ROOT / "build" / "render" / "ekaterina_vocal_artefacts" / "Release" / "ekaterina_vocal"
CREDIT = "VocalSet by Julia Wilkins, Prem Seetharaman, Alison Wahl and Bryan Pardo, CC BY 4.0"
VOWELS = {"a": "Ah", "e": "Eh", "i": "Ee", "o": "Oh", "u": "Oo"}
MISLABELLED = {"f3_caro_straight"}
SONGS = {"row": "Row", "dona": "Dona", "caro": "Caro"}
MOST_REDUCTION = 10 ** (-14 / 20)
GAP = 0.12


class Kit(NamedTuple):
    name: str
    kind: str
    description: str
    singer: str
    techniques: tuple[str, ...]
    seconds: tuple[float, float]
    snr: float
    spread: float
    most: int
    words: bool = False
    phrases: bool = False


KITS = (
    Kit("Ruby", "Chops", "Strong, bright voice on open vowels", "female6", ("arpeggios/belt", "scales/belt"), (0.28, 1.6), 54, 0.22, 16),
    Kit("Coral", "Chops", "Big voice with an edge", "female2", ("arpeggios/belt", "scales/belt"), (0.28, 1.6), 52, 0.22, 16),
    Kit("Sable", "Chops", "Warm low voice, chest notes", "male3", ("arpeggios/belt", "scales/belt"), (0.28, 1.6), 54, 0.25, 16),
    Kit("Pearl Words", "Chops", "Sung syllables, clear and straight", "female3", ("excerpts/straight",), (0.22, 1.4), 50, 0.3, 16, words=True),
    Kit("Onyx Words", "Chops", "Low sung syllables", "male3", ("excerpts/straight",), (0.22, 1.4), 50, 0.3, 16, words=True),
    Kit("Ivory", "Oohs & Aahs", "Long still notes, high", "female5", ("long_tones/straight", "long_tones/forte", "long_tones/messa", "arpeggios/straight"), (1.0, 8.0), 51, 0.18, 12),
    Kit("Amber", "Oohs & Aahs", "Long rounded notes, middle", "female8", ("long_tones/straight", "long_tones/forte", "long_tones/messa", "arpeggios/straight"), (1.0, 8.0), 49, 0.18, 12),
    Kit("Cedar", "Oohs & Aahs", "Long deep notes", "male6", ("long_tones/straight", "long_tones/forte", "long_tones/pp"), (1.4, 8.0), 50, 0.18, 12),
    Kit("Pearl Lines", "Phrases", "Whole lines, straight and close", "female3", ("excerpts/straight",), (1.2, 7.0), 48, 9.0, 10, words=True, phrases=True),
    Kit("Opal Lines", "Phrases", "Whole lines, soft and plain", "female7", ("excerpts/straight",), (1.2, 7.0), 45, 9.0, 10, words=True, phrases=True),
    Kit("Onyx Lines", "Phrases", "Whole lines, low voice", "male3", ("excerpts/straight",), (1.2, 7.0), 48, 9.0, 10, words=True, phrases=True),
    Kit("Pearl Breath", "Textures", "Half air, half voice", "female3", ("arpeggios/breathy", "scales/breathy"), (0.5, 3.0), 48, 0.2, 12),
    Kit("Opal Breath", "Textures", "Whispered notes, high and thin", "female7", ("arpeggios/breathy", "scales/breathy"), (0.5, 3.0), 45, 0.2, 12),
    Kit("Smoke Breath", "Textures", "Low air, almost a whisper", "male8", ("arpeggios/breathy", "scales/breathy"), (0.5, 3.0), 44, 0.2, 12),
)


class Cut(NamedTuple):
    audio: np.ndarray
    rate: int
    name: str
    root: float
    snr: float
    spread: float
    periodic: float
    score: float
    place: tuple[str, int]


def without_room(x: np.ndarray, rate: int) -> np.ndarray:
    """Removes rumble and lowers the steady noise of the room, never by more than 14 dB."""
    y = sosfiltfilt(butter(2, 75 / (rate / 2), "high", output="sos"), x)
    size = 2048
    _, _, bins = stft(y, rate, nperseg=size, noverlap=size * 3 // 4)
    power = np.abs(bins) ** 2
    energy = power.sum(axis=0)
    quiet = power[:, energy <= np.quantile(energy, 0.06)]
    noise = np.maximum(quiet.mean(axis=1, keepdims=True), 1e-14)
    smooth = uniform_filter(power, size=(3, 3), mode="nearest")
    gain = np.clip(1.0 - 2.0 * noise / np.maximum(smooth, 1e-14), 0.0, 1.0) ** 0.5
    gain = uniform_filter(np.maximum(gain, MOST_REDUCTION), size=(3, 3), mode="nearest")
    _, out = istft(bins * gain, rate, nperseg=size, noverlap=size * 3 // 4)
    return out[: len(x)] if len(out) >= len(x) else np.pad(out, (0, len(x) - len(out)))


def levels(x: np.ndarray, rate: int, seconds: float = 0.02) -> np.ndarray:
    """RMS in dB of consecutive blocks."""
    block = max(1, int(seconds * rate))
    count = max(1, len(x) // block)
    padded = np.resize(x, count * block) if len(x) < block else x[: count * block]
    return 20 * np.log10(np.sqrt((padded.reshape(count, block) ** 2).mean(axis=1)) + 1e-9)


def periodicity(x: np.ndarray, rate: int, midi: float) -> float:
    """How much one cycle of the voice looks like the next."""
    middle = x[len(x) // 4 : 3 * len(x) // 4][:4096]
    period = rate / (440 * 2 ** ((midi - 69) / 12))
    lags = range(max(2, int(period * 0.95)), int(period * 1.05) + 2)
    if len(middle) < 3 * period:
        return 0.0
    return max(float(np.corrcoef(middle[:-lag], middle[lag:])[0, 1]) for lag in lags)


def sung_at_root(x: np.ndarray, rate: int, midi: float) -> bool:
    """False when only the even harmonics are there, which means the note was read an octave low."""
    size = 1 << 16
    power = np.abs(np.fft.rfft(x[len(x) // 4 : 3 * len(x) // 4][:16384] * np.hanning(min(16384, 3 * len(x) // 4 - len(x) // 4)), size))
    hz = 440 * 2 ** ((midi - 69) / 12) * size / rate

    def around(harmonic: int) -> float:
        """The strongest bin near a harmonic."""
        return float(np.max(power[int(hz * harmonic * 0.97) : int(hz * harmonic * 1.03) + 2]))

    return max(around(1), around(3)) > 0.03 * max(around(2), around(4))


def clipped(x: np.ndarray) -> bool:
    """Three samples in a row at full scale."""
    full = np.abs(x) >= 0.999
    return bool(np.any(full[:-2] & full[1:-1] & full[2:]))


def trimmed(marks: np.ndarray, start: int, end: int, root: float, *, keep_start: bool) -> tuple[int, int]:
    """Leaves out the slides from and to the neighbouring notes."""
    inside = marks[(marks[:, 0] >= start) & (marks[:, 0] < end)]
    steady = inside[(inside[:, 1] > 0) & (np.abs(inside[:, 1] - root) < 0.6), 0]
    if len(steady) < 4:
        return start, start
    return (start if keep_start else int(steady[0])), int(min(end, steady[-1] + 0.02 * 44100))


def shaped(x: np.ndarray, rate: int, *, soft: bool) -> np.ndarray:
    """Fades both edges."""
    y = x.copy()
    opening = min(len(y) // 4, int(0.004 * rate))
    closing = min(len(y) // 3, int((0.06 if soft else 0.025) * rate))
    y[:opening] *= np.sin(np.linspace(0, np.pi / 2, opening)) ** 2
    y[len(y) - closing :] *= np.cos(np.linspace(0, np.pi / 2, closing)) ** 2
    return y


def candidates(path: Path, kit: Kit, vocal: Path) -> list[Cut]:
    """Every cut of one recording that passes the kit's limits."""
    options = ["--phrases"] if kit.phrases else []
    told = json.loads(subprocess.run([str(vocal), str(path), *options, "--describe"], capture_output=True, text=True, check=True).stdout)
    x, rate = sf.read(path, dtype="float64", always_2d=True)
    x = x[:, 0]
    clean = without_room(x, rate)
    marks = np.array(told["marks"], dtype=float)
    room = np.percentile(levels(sosfiltfilt(butter(2, 75 / (rate / 2), "high", output="sos"), x), rate), 3)
    label = path.stem.split("_")
    name = next((SONGS[p] for p in label if p in SONGS), VOWELS.get(label[-1][:1], "Ah"))
    found = []
    for index, s in enumerate(told["slices"]):
        start, end, root = s["start"], s["end"], s["root"]
        if root < 0:
            continue
        held = (start, end) if s["melody"] else trimmed(marks, start, end, root, keep_start=kit.words)
        if not kit.phrases:
            start, end = held
        seconds = (end - start) / rate
        if not kit.seconds[0] <= seconds <= kit.seconds[1] or clipped(x[start:end]):
            continue
        inside = marks[(marks[:, 0] >= start) & (marks[:, 0] < end)]
        voiced = inside[inside[:, 1] > 0, 1]
        core = voiced[len(voiced) // 6 : max(len(voiced) // 6 + 1, 5 * len(voiced) // 6)]
        spread = float(np.std(core)) if len(core) else 9.0
        snr = float(np.percentile(levels(x[start:end], rate), 85) - room)
        periodic = 1.0 if s["melody"] else periodicity(clean[held[0] : held[1]], rate, root)
        if snr < kit.snr or spread > kit.spread or periodic < 0.93 or np.max(voiced) > 78.5:
            continue
        if not s["melody"] and not sung_at_root(clean[held[0] : held[1]], rate, root):
            continue
        level = levels(clean[start:end], rate)
        dips = float(np.percentile(level, 85) - np.percentile(level, 15)) if not kit.words else 0.0
        if dips > 14:
            continue
        score = min(snr, 62) / 10 + 4 * periodic - (0 if kit.phrases else 6 * spread) - dips / 12 + 0.8 * min(1.0, seconds / kit.seconds[1])
        found.append(Cut(shaped(clean[start:end], rate, soft=kit.phrases or kit.kind != "Chops"), rate, name, root, snr, spread, periodic, score, (path.stem, index)))
    return found


def same_take(a: np.ndarray, b: np.ndarray) -> bool:
    """Whether two cuts are the same moment of the same recording."""
    size = 2 ** int(np.ceil(np.log2(len(a) + len(b))))
    match = np.fft.irfft(np.fft.rfft(a, size) * np.conj(np.fft.rfft(b, size)), size).max()
    return bool(match > 0.95 * np.sqrt(np.sum(a**2) * np.sum(b**2)))


def chosen(cuts: list[Cut], kit: Kit) -> list[Cut]:
    """The best cuts, without two that say the same thing."""
    left = sorted(cuts, key=lambda c: -c.score)
    kept: list[Cut] = []
    while left and len(kept) < kit.most:
        def worth(c: Cut) -> float:
            """Its score, less when the kit already has its vowel or its note."""
            same_name = sum(k.name == c.name for k in kept)
            same_note = sum(round(k.root) == round(c.root) for k in kept)
            return c.score - 0.25 * same_name - (0.0 if kit.phrases else 0.5 * same_note)

        best = max(left, key=worth)
        left = [c for c in left if c is not best]
        repeated = not kit.phrases and any(k.name == best.name and round(k.root) == round(best.root) and (not kit.words or abs(len(k.audio) - len(best.audio)) < 0.1 * len(best.audio)) for k in kept)
        if not repeated and not any(same_take(k.audio, best.audio) for k in kept):
            kept.append(best)
    if kit.words:
        return sorted(kept, key=lambda c: c.place)
    return sorted(kept, key=lambda c: (round(c.root), list(VOWELS.values()).index(c.name) if c.name in VOWELS.values() else 9))


def build(kit: Kit, source: Path, out: Path, vocal: Path) -> dict[str, object]:
    """Writes one kit: a single recording with its cuts one after another, and its map."""
    files = [f for t in kit.techniques for f in sorted((source / kit.singer / t).glob("*.wav")) if f.stem not in MISLABELLED]
    with ThreadPoolExecutor(8) as pool:
        everything = [c for found in pool.map(lambda f: candidates(f, kit, vocal), files) for c in found]
    kept = chosen(everything, kit)
    if len(kept) < 4:
        message = f"{kit.name}: only {len(kept)} cuts pass"
        raise SystemExit(message)
    rate = kept[0].rate
    gap = np.zeros(int(GAP * rate))
    pieces, cuts, at = [gap], [], len(gap)
    seen: dict[str, int] = {}
    for c in kept:
        level = np.sqrt(np.mean(c.audio**2))
        audio = c.audio * min(0.1 / level, 0.89 / np.max(np.abs(c.audio)))
        seen[c.name] = seen.get(c.name, 0) + 1
        cuts.append({"name": f"{c.name} {seen[c.name]}" if kit.words else c.name, "start": at, "end": at + len(audio)})
        pieces += [audio, gap]
        at += len(audio) + len(gap)
    folder = out / kit.name
    folder.mkdir(parents=True, exist_ok=True)
    noise = np.random.default_rng(7).triangular(-1, 0, 1, at) / 32768
    sf.write(folder / "voice.flac", np.clip(np.concatenate(pieces) + noise, -1, 1 - 1 / 32768), rate, subtype="PCM_16")
    (folder / "map.json").write_text(json.dumps({"name": kit.name, "kind": kit.kind, "description": kit.description, "credit": CREDIT, "audio": "voice.flac", "cuts": cuts}, indent=1), encoding="utf-8")
    return {"kit": kit.name, "tried": sum(1 for _ in everything), "kept": len(kept), "seconds": round(at / rate, 1), "snr": round(float(np.median([c.snr for c in kept])), 1), "worst": round(min(c.snr for c in kept), 1)}


def main() -> None:
    """Builds every kit, or the ones named."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--only", nargs="*", default=[], choices=[k.name for k in KITS])
    parser.add_argument("--source", type=Path, default=SOURCE)
    parser.add_argument("--out", type=Path, default=ROOT / "samples" / "built" / "voices")
    parser.add_argument("--vocal", type=Path, default=VOCAL)
    options = parser.parse_args()
    for kit in KITS:
        if not options.only or kit.name in options.only:
            print(json.dumps(build(kit, options.source, options.out, options.vocal)), flush=True)


if __name__ == "__main__":
    main()
