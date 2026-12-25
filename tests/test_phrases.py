"""The spoken kits: what the cleaning does to a voice, and what the built kits hold and measure."""

import json
import sys
from pathlib import Path

import numpy as np
import pytest
import soundfile as sf

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))

import phrases

RATE = phrases.RATE
KITS = json.loads(phrases.LIST.read_text(encoding="utf-8"))["kits"]
FREE = ("Public Domain", "CC0", "CC BY")


def voice(seconds: float) -> np.ndarray:
    """Pulses through a moving throat, four syllables a second."""
    t = np.arange(int(seconds * RATE)) / RATE
    tone = sum(np.sin(2 * np.pi * 130 * h * t) / h for h in range(1, 20))
    return 0.1 * tone * (0.15 + np.abs(np.sin(2 * np.pi * 2 * t)))


def test_a_phrase_comes_out_clean_level_and_closed():
    clip = np.concatenate([np.zeros(RATE), voice(2.0), np.zeros(RATE)]) + np.random.default_rng(1).normal(0, 0.002, 4 * RATE)
    y = phrases.prepared({"start": 60.0, "end": 62.0}, clip)
    assert 2.0 <= len(y) / RATE <= 2.4
    assert abs(phrases.speech_level(y) - phrases.SPEECH_DB) < 0.6
    assert np.max(np.abs(y)) <= 10 ** (phrases.PEAK_DB / 20) + 1e-3
    assert max(abs(y[0]), abs(y[-1])) < 1e-4


def test_the_room_goes_down_and_the_words_stay():
    clean = np.concatenate([np.zeros(RATE), voice(2.0), np.zeros(RATE)])
    quiet = phrases.quieter_room(clean + np.random.default_rng(2).normal(0, 0.002, len(clean)), 10)
    assert 20 * np.log10(np.std(quiet[RATE // 4 : RATE // 2]) / 0.002) < -7
    middle = slice(RATE + 2000, 3 * RATE - 2000)
    assert abs(20 * np.log10(np.std(quiet[middle]) / np.std(clean[middle]))) < 0.5


def test_a_phrase_near_the_start_of_a_recording_keeps_its_place():
    clip = np.concatenate([np.zeros(RATE // 2), voice(1.0), np.zeros(RATE)])
    y = phrases.prepared({"start": 0.5, "end": 1.5, "clean": 0}, clip)
    assert np.std(y[int(0.3 * RATE) : int(0.8 * RATE)]) > 0.02


def test_the_word_starts_with_the_key():
    clip = np.concatenate([np.zeros(RATE // 2), 0.01 * voice(0.5), voice(2.0), np.zeros(RATE)])
    y = phrases.prepared({"start": 60.0, "end": 62.0, "clean": 0}, np.concatenate([clip[: RATE // 2], clip]))
    level = phrases.loudness(y)
    assert np.argmax(level > level.max() - 24) / RATE < 0.07


def test_only_a_hissing_s_is_lowered():
    calm = voice(2.0)
    hiss = np.zeros_like(calm)
    hiss[RATE : RATE + RATE // 10] = phrases.sosfiltfilt(phrases.butter(4, 6000, "high", fs=RATE, output="sos"), np.random.default_rng(3).normal(0, 1.0, RATE // 10))
    assert np.std(phrases.softer_s(calm) - calm) < 0.001
    after = phrases.softer_s(calm + hiss)
    assert np.std(after[RATE : RATE + RATE // 10]) < 0.7 * np.std((calm + hiss)[RATE : RATE + RATE // 10])


def test_a_phrase_can_stay_clear_of_the_words_around_it():
    clip = np.concatenate([voice(0.9), np.zeros(RATE // 10), voice(1.0), np.zeros(RATE // 10), voice(0.9)])
    free = phrases.prepared({"start": 60.0, "end": 61.0, "clean": 0}, clip)
    tight = phrases.prepared({"start": 60.0, "end": 61.0, "clean": 0, "before": 0.0, "after": 0.0}, clip)
    assert 0.97 <= len(tight) / RATE <= 1.02 <= len(free) / RATE


def test_the_list_is_complete_and_free():
    assert (len(KITS), {len(k["phrases"]) for k in KITS}) == (15, {10})
    everything = [p for k in KITS for p in k["phrases"]]
    assert len({p["text"].lower() for p in everything}) == 150
    for p in everything:
        assert p["licence"].startswith(FREE), p
        assert "NC" not in p["licence"] and "ND" not in p["licence"], p
        assert p["url"].startswith("https://") and p["work"] and p["rights"], p
        assert len(p["text"]) <= 105, p


@pytest.mark.parametrize("kit", KITS, ids=[k["name"] for k in KITS])
def test_built_kits_are_even_quiet_and_closed(kit):
    folder = phrases.BUILT / kit["name"]
    info = json.loads((folder / "map.json").read_text(encoding="utf-8"))
    x, rate = sf.read(folder / "voice.flac")
    assert (info["kind"], rate, x.ndim) == ("Spoken", RATE, 1)
    assert [c["name"] for c in info["cuts"]] == [p["text"] for p in kit["phrases"]]
    assert all(c["licence"] and c["url"] for c in info["cuts"])
    assert np.max(np.abs(x)) < 0.9
    for c in info["cuts"]:
        y = x[c["start"] : c["end"]]
        assert 0.6 < len(y) / rate < 12, c["name"]
        assert abs(phrases.speech_level(y) - phrases.SPEECH_DB) < 1.0, c["name"]
        assert max(np.max(np.abs(y[:8])), np.max(np.abs(y[-8:]))) < 1e-3, c["name"]


def test_a_misspelt_kit_is_refused(monkeypatch, tmp_path):
    monkeypatch.setattr(sys, "argv", ["phrases.py", "--only", "Slow Gardn", "--out", str(tmp_path / "out")])
    with pytest.raises(SystemExit) as stopped:
        phrases.main()
    assert stopped.value.code != 0
    assert not (tmp_path / "out").exists()
