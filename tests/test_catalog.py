"""The shipped catalogue: ten of each family, complete presets, and the measuring tool itself."""

import json
import sys
from collections import Counter
from pathlib import Path

import numpy as np
import pytest

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import catalog

PRESETS = [json.loads(p.read_text()) for p in sorted((ROOT / "presets").glob("*.json"))]
EFFECTS = ("drive", "lofi", "tape", "chorus", "echo", "pump")


def test_ten_of_each_family():
    assert Counter(p["category"] for p in PRESETS) == {"Keys": 10, "Pads": 10, "Bells": 10}
    assert len({p["name"] for p in PRESETS}) == 30


def test_every_new_sound_arrives_with_effects_and_a_description():
    for p in PRESETS:
        assert p["description"]
        if p["name"] not in catalog.APPROVED:
            assert p["parameters"]["space"] > 0
            assert any(p["parameters"].get(e, 0) > 0 for e in EFFECTS) or p["parameters"].get("air", 0) != 0 or "width" in p["parameters"]


def test_fingerprint_ignores_level_but_not_brightness():
    sr = 48000
    noise = np.random.default_rng(1).normal(size=(8 * sr, 2))
    dark = np.cumsum(noise, axis=0)
    dark -= dark.mean(axis=0)
    base = catalog.fingerprint(noise, sr)
    assert np.sqrt(np.mean((base - catalog.fingerprint(0.1 * noise, sr)) ** 2)) < 0.1
    assert np.sqrt(np.mean((base - catalog.fingerprint(dark, sr)) ** 2)) > 5


def test_inharmonic_share_tells_a_bell_from_a_string():
    sr = 48000
    t = np.arange(2 * sr) / sr
    string = np.sin(2 * np.pi * 500 * t) + 0.5 * np.sin(2 * np.pi * 1000 * t)
    bell = string + np.sin(2 * np.pi * 1380 * t)
    assert catalog.inharmonic_share_db(np.stack([string, string], 1), sr, 500) < -40
    assert catalog.inharmonic_share_db(np.stack([bell, bell], 1), sr, 500) > -6


def test_matched_gain_respects_the_peak_limit():
    assert catalog.matched_gain(0, -30, -20) == 4.0
    assert catalog.matched_gain(0, -30, -2) == 1.0
    assert catalog.matched_gain(0, -30, -2.06) == 1.0


def test_silence_is_refused_instead_of_boosted():
    with pytest.raises(ValueError, match="silence"):
        catalog.matched_gain(0, float("-inf"), -240.0)


def test_match_writes_the_file_it_measured(tmp_path, monkeypatch):
    preset = {"name": "Twin", "category": "Bells", "patch": {"master": {"gainDb": 0}}}
    for stem in ("Twin", "Twin copy"):
        (tmp_path / f"{stem}.json").write_text(json.dumps(preset))
    row = {"name": "Twin", "category": "Bells", "lufs": -30.0, "peak": -20.0, "cpu": 1.0, "mono_loss": 0.0,
           "range_db": 0.0, "inharmonic": 0.0, "distance": 9.0, "nearest": "-"}
    monkeypatch.setattr(catalog, "PRESETS", tmp_path)
    monkeypatch.setattr(catalog, "catalogue", lambda presets, folder: [{**row, "path": p} for p in presets])
    monkeypatch.setattr(sys, "argv", ["catalog.py", "--match", "--only", "Twin copy"])
    catalog.main()
    assert json.loads((tmp_path / "Twin.json").read_text())["patch"]["master"]["gainDb"] == 0
    assert json.loads((tmp_path / "Twin copy.json").read_text())["patch"]["master"]["gainDb"] == 4.0


def test_a_missing_note_is_not_hidden_by_earlier_tails(tmp_path, monkeypatch):
    sr = 48000

    def fake(preset, midi, out):
        level = 0.0 if "72" in midi.name else 0.1
        catalog.sf.write(out, np.full((8 * sr, 2), level), sr)
        return {"cpu_one_core": 0.01}

    monkeypatch.setattr(catalog, "render", fake)
    levels = [float(np.abs(a).max()) for a in catalog.single_notes(tmp_path / "x.json", tmp_path)]
    assert levels[catalog.RANGE_NOTES.index(72)] == 0
    assert all(v > 0.09 for n, v in zip(catalog.RANGE_NOTES, levels, strict=True) if n != 72)


def test_sounds_are_even_in_level_distinct_and_light(tmp_path):
    rows = catalog.catalogue(sorted((ROOT / "presets").glob("*.json")), tmp_path)
    for row in rows:
        assert row["peak"] < catalog.PEAK_LIMIT_DB, row["name"]
        assert row["mono_loss"] < 3.0, row["name"]
        assert row["lowest"] > -75, row["name"]
        assert row["distance"] > 4.0, (row["name"], row["nearest"])
        if row["name"] not in catalog.APPROVED:
            assert abs(row["lufs"] - catalog.TARGET_LUFS) < 1.0, row["name"]
