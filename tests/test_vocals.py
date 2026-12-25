"""The voice kits: what the tool refuses, and what the built kits measure."""

import json
import sys
from pathlib import Path
from types import SimpleNamespace

import numpy as np
import pytest
import soundfile as sf

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import vocals

RATE = 44100
KITS = [k for k in sorted((ROOT / "samples" / "built" / "voices").glob("*/map.json")) if json.loads(k.read_text()).get("kind") != "Spoken"]


def tone(hz: float, seconds: float = 1.0, harmonics: tuple[int, ...] = (1, 2, 3, 4)) -> np.ndarray:
    t = np.arange(int(seconds * RATE)) / RATE
    return sum(np.sin(2 * np.pi * hz * h * t) / h for h in harmonics) * 0.2


def test_room_noise_goes_down_and_the_voice_stays():
    voice = np.concatenate([np.zeros(RATE), tone(220), np.zeros(RATE)])
    noisy = voice + np.random.default_rng(1).normal(0, 0.002, len(voice)) + 0.01 * np.sin(2 * np.pi * 40 * np.arange(len(voice)) / RATE)
    clean = vocals.without_room(noisy, RATE)
    before, after = (20 * np.log10(np.std(x[RATE // 4 : RATE // 2])) for x in (noisy, clean))
    assert after < before - 12
    middle = slice(RATE + RATE // 4, 2 * RATE - RATE // 4)
    assert abs(20 * np.log10(np.std(clean[middle]) / np.std(voice[middle]))) < 0.3


def test_an_octave_read_too_low_is_refused():
    assert vocals.sung_at_root(tone(220), RATE, 57)
    assert not vocals.sung_at_root(tone(440), RATE, 57)


def test_clipping_is_refused():
    assert not vocals.clipped(tone(220))
    assert vocals.clipped(np.clip(8 * tone(220), -1, 1))


def test_slides_are_left_out():
    marks = np.array([[i * 200, 60 + max(0.0, 3 - i / 10)] for i in range(200)])
    start, end = vocals.trimmed(marks, 0, 40000, 60.0, keep_start=False)
    assert start == 25 * 200
    assert end == 40000
    assert vocals.trimmed(marks, 0, 40000, 60.0, keep_start=True)[0] == 0


def test_a_kit_never_repeats_a_vowel_on_a_note():
    kit = vocals.KITS[0]
    random = np.random.default_rng(1)
    cuts = [vocals.Cut(random.normal(size=1000 + i), RATE, name, root, 55.0, 0.1, 0.99, 5.0 + i / 100, ("x", i)) for i, (name, root) in enumerate([("Ah", 60.0), ("Ah", 60.2), ("Oh", 60.0), ("Ah", 62.0)])]
    kept = vocals.chosen(cuts, kit)
    assert sorted((c.name, round(c.root)) for c in kept) == [("Ah", 60), ("Ah", 62), ("Oh", 60)]


def test_the_same_take_under_two_names_enters_once():
    kit = next(k for k in vocals.KITS if k.phrases)
    random = np.random.default_rng(2)
    take = random.normal(size=4000)
    cuts = [vocals.Cut(a, RATE, n, 60.0, 55.0, 0.1, 0.99, 5.0, (n, 0)) for n, a in (("Dona", take), ("Caro", take[30:]), ("Row", random.normal(size=4000)))]
    assert sorted(c.name for c in vocals.chosen(cuts, kit)) == ["Dona", "Row"]


def test_a_line_keeps_its_last_note(tmp_path, monkeypatch):
    first = tone(220.0, 1.6)
    x = np.concatenate([np.zeros(RATE // 2), 0.3 * first, 0.3 * tone(196.0, 0.6), np.zeros(RATE // 2)])
    x += np.random.default_rng(3).normal(size=len(x)) * 1e-5
    sf.write(tmp_path / "f0_row_straight.wav", x, RATE)
    start, middle, end = RATE // 2, RATE // 2 + len(first), len(x) - RATE // 2
    marks = [[i, 57.0 if i < middle else 55.0, 200] for i in range(start, end, 200)]
    told = {"marks": marks, "slices": [{"start": start, "end": end, "root": 57.0, "melody": False}]}
    monkeypatch.setattr(vocals.subprocess, "run", lambda *_, **__: SimpleNamespace(stdout=json.dumps(told)))
    kit = next(k for k in vocals.KITS if k.phrases)
    whole = vocals.candidates(tmp_path / "f0_row_straight.wav", kit, Path("unused"))
    assert [len(c.audio) for c in whole] == [end - start]
    note = vocals.candidates(tmp_path / "f0_row_straight.wav", kit._replace(phrases=False), Path("unused"))
    assert len(note[0].audio) < middle - start + 0.03 * RATE


def test_a_misspelt_kit_is_refused(monkeypatch, tmp_path):
    monkeypatch.setattr(sys, "argv", ["vocals.py", "--only", "Rubi", "--out", str(tmp_path)])
    with pytest.raises(SystemExit) as stopped:
        vocals.main()
    assert stopped.value.code != 0


def test_every_kit_is_built():
    assert {json.loads(k.read_text())["name"] for k in KITS} == {k.name for k in vocals.KITS}


@pytest.mark.parametrize("path", KITS, ids=lambda p: p.parent.name)
def test_built_kits_are_even_and_credited(path):
    told = json.loads(path.read_text())
    x, rate = sf.read(path.parent / told["audio"])
    assert "VocalSet" in told["credit"]
    assert 4 <= len(told["cuts"]) <= 16
    assert np.max(np.abs(x)) < 0.95
    loud = []
    last = 0
    for cut in told["cuts"]:
        assert last < cut["start"] < cut["end"] <= len(x)
        last = cut["end"]
        part = x[cut["start"] : cut["end"]]
        loud.append(20 * np.log10(np.sqrt(np.mean(part**2))))
        assert np.max(np.abs(part[:4])) < 0.01
        assert np.max(np.abs(part[-4:])) < 0.01
    assert np.ptp(loud) < 6
    assert np.max(np.abs(x[: told["cuts"][0]["start"]])) < 0.0002
    assert rate == RATE


@pytest.mark.parametrize("path", KITS, ids=lambda p: p.parent.name)
def test_built_kits_hold_no_repeated_take(path):
    told = json.loads(path.read_text())
    x, _ = sf.read(path.parent / told["audio"])
    cuts = [x[c["start"] : c["end"]] for c in told["cuts"]]
    assert not any(vocals.same_take(a, b) for i, a in enumerate(cuts) for b in cuts[:i])
