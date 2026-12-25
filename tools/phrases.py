"""Builds the spoken kits of the Samples page: ten whole phrases each, cut from recordings that are free to use.

`tools/phrases.json` lists every phrase with its words, where it was said, who owns the right to it and under which
licence. The recordings themselves are cut once with `--cut` from the downloaded originals into `samples/raw/speech/clips`,
with a second of context at each side, and everything after that is repeatable.
"""

import argparse
import json
import sys
from concurrent.futures import ProcessPoolExecutor
from math import gcd
from pathlib import Path

import numpy as np
import soundfile as sf
from scipy.ndimage import minimum_filter1d, uniform_filter, uniform_filter1d
from scipy.signal import butter, istft, resample_poly, sosfiltfilt, stft

ROOT = Path(__file__).resolve().parent.parent
LIST = ROOT / "tools" / "phrases.json"
CLIPS = ROOT / "samples" / "raw" / "speech" / "clips"
BUILT = ROOT / "samples" / "built" / "voices"
RATE = 44100
CONTEXT = 1.0
GAP = 0.15
SPEECH_DB = -21.0
PEAK_DB = -1.5
LEAD = 0.03
RELEASE = 0.12
PICKUP = 0.045


def key(phrase: dict) -> str:
    """The name of the clip of a phrase: its recording and where it starts."""
    return f"{phrase['id']}-{round(1000 * phrase['start']):08d}"


def cut(phrase: dict, originals: Path, clips: Path) -> str:
    """Copies the phrase and a second around it out of the downloaded recording, in mono at 44.1 kHz."""
    path = next(iter(sorted(originals.rglob(phrase["file"]))), None)
    if path is None:
        message = f"{phrase['file']} is not in {originals}"
        raise SystemExit(message)
    rate = sf.info(path).samplerate
    begin = max(0, int((phrase["start"] - CONTEXT) * rate))
    x, _ = sf.read(path, start=begin, stop=int((phrase["end"] + CONTEXT) * rate), always_2d=True)
    loudest = int(np.argmax(np.sum(x**2, axis=0)))
    both = x.mean(axis=1)
    x = both if np.sum(both**2) > 0.7 * np.sum(x[:, loudest] ** 2) else x[:, loudest]
    if rate != RATE:
        shared = gcd(RATE, rate)
        x = resample_poly(x, RATE // shared, rate // shared)
    clips.mkdir(parents=True, exist_ok=True)
    sf.write(clips / f"{key(phrase)}.flac", np.clip(x, -1, 1 - 2**-23), RATE, subtype="PCM_24")
    return key(phrase)


def quieter_room(x: np.ndarray, most: float) -> np.ndarray:
    """Lowers steady noise under the voice by up to `most` dB, slowly enough to leave no watery tones."""
    if most <= 0:
        return x
    size, hop = 2048, 512
    _, _, bins = stft(x, RATE, nperseg=size, noverlap=size - hop)
    power = uniform_filter(np.abs(bins) ** 2, size=(5, 5), mode="nearest")
    energy = power.sum(axis=0)
    noise = 1.6 * power[:, energy <= np.quantile(energy, 0.12)].mean(axis=1, keepdims=True) + 1e-14
    clean = np.clip(1 - noise / np.maximum(power, 1e-14), 0, 1)
    gain = np.maximum(clean, 10 ** (-most / 20))
    gain = np.maximum(gain, uniform_filter(gain, size=(7, 5), mode="nearest"))
    _, y = istft(bins * gain, RATE, nperseg=size, noverlap=size - hop)
    return y[: len(x)] if len(y) >= len(x) else np.pad(y, (0, len(x) - len(y)))


def loudness(x: np.ndarray, seconds: float = 0.02) -> np.ndarray:
    """Level in dB around every sample."""
    return 10 * np.log10(uniform_filter1d(x**2, max(1, int(seconds * RATE)), mode="constant") + 1e-10)


def speech_level(x: np.ndarray) -> float:
    """Level of the moments with voice, leaving pauses out."""
    level = loudness(x, 0.05)
    return float(10 * np.log10(np.mean(10 ** (level[level > np.quantile(level, 0.95) - 20] / 10))))


def edges(x: np.ndarray, begin: int, end: int, before: float = 0.12, after: float = 0.25) -> tuple[int, int]:
    """Moves both ends to the quietest moment near them: up to `before` seconds before the first word and `after` seconds after the last."""
    level = loudness(x)
    early, late = max(0, begin - int(before * RATE)), min(len(x), end + int(after * RATE))
    start = early + int(np.argmin(level[early : begin + int(0.02 * RATE)]))
    tail = end - int(0.02 * RATE)
    return start, min(late, tail + int(np.argmin(level[tail:late])) + 1)


def first_word(x: np.ndarray) -> int:
    """Where to start so the key and the word fall together: a breath of silence before the voice first rises to 24 dB under its loudest moment."""
    level = loudness(x)
    return max(0, int(np.argmax(level > level.max() - 24)) - int(PICKUP * RATE))


def softer_s(x: np.ndarray, most: float = 10.0) -> np.ndarray:
    """Lowers what is over 4.5 kHz only while it is louder than the voice itself, which is when an s hisses."""
    high = sosfiltfilt(butter(2, 4500, "high", fs=RATE, output="sos"), x)
    over = np.clip(loudness(high, 0.01) - speech_level(x), 0, most)
    slow = uniform_filter1d(over, int(0.01 * RATE), mode="nearest")
    return x + high * (10 ** (-slow / 20) - 1)


def even(x: np.ndarray, most: float = 6.0) -> np.ndarray:
    """Brings the quiet words closer to the loud ones, a third of the way and slowly, as a hand on a fader."""
    level = loudness(x, 0.3)
    voice = np.quantile(level, 0.9)
    gain = np.clip((voice - level) / 3, 0, most) * (level > voice - 18)
    slow = uniform_filter1d(gain, int(0.25 * RATE), mode="nearest")
    return x * 10 ** (slow / 20)


def limited(x: np.ndarray, ceiling: float) -> np.ndarray:
    """Holds the few peaks that pass the ceiling with a gain that moves over 6 ms."""
    need = np.minimum(1.0, ceiling / np.maximum(np.abs(x), 1e-9))
    width = int(0.006 * RATE) | 1
    return x * uniform_filter1d(minimum_filter1d(need, width, mode="nearest"), width, mode="nearest")


def prepared(phrase: dict, clip: np.ndarray) -> np.ndarray:
    """One phrase ready to play: cleaned, cut in silence, levelled and closed at both ends."""
    start = min(phrase["start"], CONTEXT)
    y = sosfiltfilt(butter(2, phrase.get("lowCut", 80), "high", fs=RATE, output="sos"), clip)
    if phrase.get("highCut"):
        y = sosfiltfilt(butter(2, phrase["highCut"], "low", fs=RATE, output="sos"), y)
    y = quieter_room(y, phrase.get("clean", 10))
    begin, end = edges(y, int(start * RATE), int((start + phrase["end"] - phrase["start"]) * RATE), phrase.get("before", 0.12), phrase.get("after", 0.25))
    y = y[begin:end]
    y = even(softer_s(y[first_word(y) :]))
    y = limited(y * 10 ** ((SPEECH_DB - speech_level(y)) / 20), 10 ** (PEAK_DB / 20))
    front, back = int(LEAD * RATE) // 4, min(len(y) // 4, int(RELEASE * RATE) // 2)
    y[:front] *= np.sin(np.linspace(0, np.pi / 2, front)) ** 2
    y[-back:] *= np.cos(np.linspace(0, np.pi / 2, back)) ** 2
    return y


def credit(phrases: list[dict]) -> str:
    """Every source of a kit once, in the order it is first heard."""
    return "; ".join(dict.fromkeys(f"{p['work']} ({p['licence']})" for p in phrases))


def build(job: tuple[dict, Path, Path]) -> str:
    """Writes one kit: its phrases one after another and its map."""
    kit, clips, out = job
    gap = np.zeros(int(GAP * RATE))
    pieces, cuts, at = [gap], [], len(gap)
    for phrase in kit["phrases"]:
        x, _ = sf.read(clips / f"{key(phrase)}.flac")
        y = prepared(phrase, x)
        cuts.append({"name": phrase["text"], "start": at, "end": at + len(y), **{k: phrase[k] for k in ("speaker", "work", "url", "licence", "rights") if k in phrase}})
        pieces += [y, gap]
        at += len(y) + len(gap)
    folder = out / kit["name"]
    folder.mkdir(parents=True, exist_ok=True)
    noise = np.random.default_rng(7).triangular(-1, 0, 1, at) / 32768
    sf.write(folder / "voice.flac", np.clip(np.concatenate(pieces) + noise, -1, 1 - 1 / 32768), RATE, subtype="PCM_16")
    info = {"name": kit["name"], "kind": "Spoken", "description": kit["description"], "credit": credit(kit["phrases"]), "audio": "voice.flac", "cuts": cuts}
    (folder / "map.json").write_text(json.dumps(info, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")
    return f"{kit['name']}: {len(cuts)} phrases, {at / RATE:.0f} s"


def main() -> int:
    """Cuts the clips, builds the kits, or both."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--list", type=Path, default=LIST)
    parser.add_argument("--cut", type=Path, help="folder with the downloaded recordings; writes the clips first")
    parser.add_argument("--clips", type=Path, default=CLIPS)
    parser.add_argument("--out", type=Path, default=BUILT)
    parser.add_argument("--only", nargs="*", default=[])
    options = parser.parse_args()
    every = json.loads(options.list.read_text(encoding="utf-8"))["kits"]
    if unknown := set(options.only) - {k["name"] for k in every}:
        parser.error(f"not in the list: {', '.join(sorted(unknown))}")
    kits = [k for k in every if not options.only or k["name"] in options.only]
    if options.cut:
        for kit in kits:
            for phrase in kit["phrases"]:
                cut(phrase, options.cut, options.clips)
    with ProcessPoolExecutor(4) as pool:
        for line in pool.map(build, [(k, options.clips, options.out) for k in kits]):
            sys.stdout.write(line + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
