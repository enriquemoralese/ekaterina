"""The shipped catalogue: how many of each family, complete presets, and the measuring tool itself."""

import json
import struct
import sys
import zlib
from collections import Counter
from pathlib import Path

import numpy as np
import pytest

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import catalog

EVERY = [json.loads(p.read_text()) for p in sorted((ROOT / "presets").glob("*.json"))]
PRESETS = [p for p in EVERY if not p.get("hidden")]
RETIRED = {"Dust Sampler", "Smoked Wurli", "Worn Cassette", "Lost Signal"}
FAMILIES = {"Keys": 27, "Pads": 30, "Bells": 29, "Synths": 30, "Bass": 5, "Duets": 60}
SR = 48000
EFFECTS = ("drive", "lofi", "tape", "chorus", "echo", "pump")


def test_how_many_of_each_family():
    assert Counter(p["category"] for p in PRESETS) == FAMILIES
    assert len({p["name"] for p in PRESETS}) == sum(FAMILIES.values())


def test_retired_sounds_stay_installed_but_hidden():
    assert {p["name"] for p in EVERY if p.get("hidden")} == RETIRED


def test_every_new_sound_arrives_with_effects_and_a_description():
    for p in PRESETS:
        assert p["description"]
        if p["name"] not in catalog.APPROVED and p["category"] != "Bass":
            assert p["parameters"]["space"] > 0
            sounding = [p, next(e for e in EVERY if e["name"] == p["blend"])] if p["category"] == "Duets" else [p]
            knobs = [s["parameters"] for s in sounding]
            assert any(k.get(e, 0) > 0 for k in knobs for e in EFFECTS) or any(k.get("air", 0) != 0 or "width" in k for k in knobs)


def test_every_duet_joins_two_shipped_sounds():
    whole = {p["name"]: p for p in PRESETS if p["category"] != "Duets"}
    duets = [p for p in PRESETS if p["category"] == "Duets"]
    for p in duets:
        assert p["blend"] in whole, p["name"]
        assert "blend" not in whole[p["blend"]], p["name"]
        assert 0 < p["parameters"]["blend"] <= 1, p["name"]
        assert p["parameters"].get("blendOctave", 0) in range(-2, 3), p["name"]
        assert 4 <= len(p["description"].split()) <= 8, p["name"]
    assert len({p["description"] for p in duets}) == len(duets)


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
    assert catalog.matched_gain(0, -34, -20) == 4.0
    assert catalog.matched_gain(0, -34, -2) == 1.0
    assert catalog.matched_gain(0, -34, -2.06) == 1.0
    assert catalog.matched_gain(0, -34, -20, catalog.TARGET_BASS_DB) == 10.0


def test_silence_is_refused_instead_of_boosted():
    with pytest.raises(ValueError, match="silence"):
        catalog.matched_gain(0, float("-inf"), -240.0)


def test_match_writes_the_file_it_measured(tmp_path, monkeypatch):
    preset = {"name": "Twin", "category": "Bells", "patch": {"master": {"gainDb": 0}}}
    for stem in ("Twin", "Twin copy"):
        (tmp_path / f"{stem}.json").write_text(json.dumps(preset))
    row = {"name": "Twin", "category": "Bells", "part": "chords", "lufs": -34.0, "peak": -20.0, "cpu": 1.0, "mono_loss": 0.0,
           "range_db": 0.0, "inharmonic": 0.0, "distance": 9.0, "nearest": "-", "neighbours": [], "lowest": -40.0, "cents": 0.0, "crest": 12.0, "drive_loss": 0.0, "tail": -20.0,
           "attack": 5.0, "movement": 1.0, "width": -6.0, "low_width": -20.0, "click": 5.0}
    monkeypatch.setattr(catalog, "PRESETS", tmp_path)
    monkeypatch.setattr(catalog, "catalogue", lambda presets, *rest: [{**row, "path": p} for p in presets])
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


def tone(hz: float, seconds: float = 4.0) -> np.ndarray:
    return np.sin(2 * np.pi * hz * np.arange(int(seconds * SR)) / SR)


def test_bass_level_counts_the_sub_in_full():
    low, high = (np.stack([0.1 * tone(hz)] * 2, 1) for hz in (41.2, 500.0))
    assert abs(catalog.flat_level(low, SR) - catalog.flat_level(high, SR)) < 0.1
    assert catalog.integrated_lufs(high, SR) - catalog.integrated_lufs(low, SR) > 3


def test_each_family_plays_its_own_register():
    assert catalog.part_of({"category": "Bass"}) == "bass"
    assert catalog.part_of({"category": "Synths", "parameters": {"voiceMode": 1}}) == "lead"
    assert catalog.part_of({"category": "Duets", "parameters": {"voiceMode": 1}}) == "lead"
    assert catalog.part_of({"category": "Synths", "parameters": {}}) == catalog.part_of({"category": "Keys"}) == "chords"
    assert all(28 <= n.note <= 52 for n in catalog.bass_phrase())


def test_attack_movement_width_and_tail():
    t = np.arange(4 * SR) / SR
    slow = tone(300) * np.minimum(1, t / 1.0)
    assert catalog.attack_ms(tone(300), SR) < 15
    assert 600 < catalog.attack_ms(slow, SR) < 800
    assert catalog.movement_db(tone(300), SR) < 0.1
    assert catalog.movement_db(tone(300) * (1 + 0.5 * np.sin(2 * np.pi * 2 * t)), SR) > 2
    assert catalog.width_db(np.stack([tone(300)] * 2, 1)) < -100
    assert abs(catalog.width_db(np.stack([tone(300), 0 * t], 1))) < 0.1
    ending = np.concatenate([tone(300, 8), 0.1 * tone(300, 2)])
    assert abs(catalog.tail_db(np.stack([ending] * 2, 1), SR) + 20) < 0.1


def test_crest_falls_when_a_tone_is_squashed():
    peaky = tone(300, 8) * np.exp(-(np.arange(8 * SR) % (SR // 2)) / 6000)
    both = lambda x: np.stack([x, x], 1)
    assert catalog.crest_db(both(peaky), SR) - catalog.crest_db(both(np.tanh(4 * peaky)), SR) > 3


def test_a_detuned_note_and_a_click_are_noticed():
    hz = 440 * 2 ** (catalog.curve_cents(69) / 1200)
    both = lambda x: np.stack([x, x], 1)
    assert abs(catalog.cents_off(both(tone(hz, 2)), SR, 69)) < 0.5
    assert abs(catalog.cents_off(both(tone(hz * 2 ** (20 / 1200), 2)), SR, 69) - 20) < 1
    broken = tone(300)
    assert catalog.click_db(both(broken), SR, [0]) < 10
    broken[2 * SR :] = 0
    broken[2 * SR + 40 :] = tone(300)[: len(broken) - 2 * SR - 40]
    assert catalog.click_db(both(broken), SR, [0]) > 25


def test_the_spectrogram_shows_a_tone_where_it_is(tmp_path):
    catalog.spectrogram(np.stack([tone(1000, 10)] * 2, 1), SR, tmp_path / "a.png")
    data = (tmp_path / "a.png").read_bytes()
    columns, rows = struct.unpack(">II", data[16:24])
    size = struct.unpack(">I", data[33:37])[0]
    picture = np.frombuffer(zlib.decompress(data[41 : 41 + size]), np.uint8).reshape(rows, 1 + 3 * columns)[:, 1:].reshape(rows, columns, 3).astype(int)
    row = int(np.argmax(picture[:, 450].sum(axis=1)))
    assert abs(30 * (16000 / 30) ** ((picture.shape[0] - 1 - row) / (picture.shape[0] - 1)) / 1000 - 1) < 0.03


def preset_file(folder: Path, name: str, wave: float, **more) -> Path:
    path = folder / f"{name}.json"
    path.write_text(json.dumps({"name": name, "category": "Synths", "description": "x", "parameters": {"space": 0},
                                "patch": {"sample": {"enabled": 0}, "synth": {"gainDb": -12, "driftCents": 0, "freePhase": 0}, "osc1": {"level": 1, "wave": wave}, "reverb": {"mix": 0}}, **more}))
    return path


def test_the_renderer_plays_the_blend_of_a_preset(tmp_path, monkeypatch):
    monkeypatch.setattr(catalog, "PRESETS", tmp_path)
    first, second = preset_file(tmp_path, "One", 0), preset_file(tmp_path, "Two", 2)
    both = preset_file(tmp_path, "Both", 0, blend="Two")
    catalog.write_midi(tmp_path / "a.mid", [catalog.Note(0, 1, 60, 90), catalog.Note(1, 1, 67, 90)])
    takes = []
    for path in (first, second, both):
        catalog.render(path, tmp_path / "a.mid", tmp_path / "a.wav")
        takes.append(catalog.sf.read(tmp_path / "a.wav", always_2d=True)[0])
    size = min(map(len, takes))
    one, two, pair = (t[:size] for t in takes)
    assert np.abs(two).max() > 0.005
    assert np.abs(pair - one - 0.7 * two)[256:].max() < 2e-4


def test_sounds_are_even_in_level_distinct_and_light(tmp_path):
    rows = catalog.catalogue([p for p in sorted((ROOT / "presets").glob("*.json")) if json.loads(p.read_text())["name"] not in RETIRED], tmp_path)
    for row in rows:
        assert row["peak"] < catalog.PEAK_LIMIT_DB, row["name"]
        assert row["mono_loss"] < 3.0, row["name"]
        assert row["lowest"] > -75, row["name"]
        assert row["distance"] > 4.0, (row["name"], row["nearest"])
        if row["name"] not in catalog.APPROVED:
            assert abs(row["lufs"] - (catalog.TARGET_BASS_DB if row["category"] == "Bass" else catalog.TARGET_LUFS)) < 1.0, row["name"]
        assert row["drive_loss"] < 1.0, row["name"]
        if row["category"] == "Bass":
            assert row["low_width"] < -30, row["name"]
            assert abs(row["cents"]) < 3, row["name"]
            assert row["range_db"] < 3, row["name"]


def test_neighbours_ignore_the_saved_copy_and_blends_look_nearby(tmp_path, monkeypatch):
    monkeypatch.setattr(catalog, "PRESETS", tmp_path / "elsewhere")
    paths = [preset_file(tmp_path, "One", 0, blend="Two"), preset_file(tmp_path, "Two", 2)]
    work = tmp_path / "work"
    work.mkdir()
    first = catalog.catalogue(paths, work)
    again = catalog.catalogue(paths[:1], work, None, first)
    assert [r["nearest"] for r in first] == ["Two", "One"]
    assert again[0]["nearest"] == "Two"
    assert len(again[0]["neighbours"]) == 1


def test_tuning_follows_the_partial_that_carries_the_pitch():
    t = np.arange(2 * 48000) / 48000
    noise = np.random.default_rng(1).normal(0, 1, len(t))
    rumble = catalog.sosfilt(catalog.butter(4, (62, 64), "bandpass", fs=48000, output="sos"), noise)
    note = 0.01 * np.sin(2 * np.pi * 65.406 * t) + 0.3 * np.sin(2 * np.pi * 130.813 * t) + 0.2 * np.sin(2 * np.pi * 196.219 * t) + 0.3 * rumble
    assert abs(catalog.cents_off(np.stack([note, note], 1), 48000, 36)) < 1
    flat = np.sin(2 * np.pi * 261.6256 * 2 ** (-20 / 1200) * t)
    assert abs(catalog.cents_off(np.stack([flat, flat], 1), 48000, 60) + 20) < 1


def test_match_levels_blends_and_studio_layers_too(tmp_path, monkeypatch):
    monkeypatch.setattr(catalog, "PRESETS", tmp_path)
    studio = json.loads((ROOT / "presets" / "Ambient Piano.json").read_text())
    studio["name"] = "Under"
    studio["parameters"].update(studio=0.5, studioSource=5)
    studio["patch"]["master"] = {"gainDb": 8}
    (tmp_path / "Under.json").write_text(json.dumps(studio))
    paths = [preset_file(tmp_path, "One", 0, blend="Two"), preset_file(tmp_path, "Two", 1), tmp_path / "Under.json"]
    monkeypatch.setattr(sys, "argv", ["catalog.py", "--match"])
    assert catalog.main() == 0
    work = tmp_path / "work"
    work.mkdir()
    for row in catalog.catalogue(paths, work):
        assert abs(row["lufs"] - catalog.TARGET_LUFS) < 0.5, row["name"]


def test_a_blend_is_levelled_after_its_partner_changes(tmp_path, monkeypatch):
    monkeypatch.setattr(catalog, "PRESETS", tmp_path)
    paths = [preset_file(tmp_path, "A", 0, blend="B"), preset_file(tmp_path, "B", 1, blend="C"), preset_file(tmp_path, "C", 2)]
    for path, gain in zip(paths, (7.5, -20, 0), strict=True):
        data = json.loads(path.read_text())
        data["patch"]["master"] = {"gainDb": gain}
        path.write_text(json.dumps(data))
    monkeypatch.setattr(sys, "argv", ["catalog.py", "--match"])
    assert catalog.main() == 0
    work = tmp_path / "work"
    work.mkdir()
    for row in catalog.catalogue(paths, work):
        assert abs(row["lufs"] - catalog.TARGET_LUFS) < 0.6, row["name"]


def test_silent_and_very_short_sounds_are_measured(tmp_path):
    paths = [preset_file(tmp_path, "Mute", 0), preset_file(tmp_path, "Short", 0)]
    for path, change in zip(paths, ({"osc1": {"level": 0}}, {"ampEnv": {"attack": 0.001, "decay": 0.05, "sustain": 0, "release": 0.1}}), strict=True):
        data = json.loads(path.read_text())
        data["patch"].update(change)
        path.write_text(json.dumps(data))
    work = tmp_path / "work"
    work.mkdir()
    rows = catalog.catalogue(paths, work)
    assert not np.isfinite(rows[0]["lufs"]) and np.isfinite(rows[1]["lufs"])


@pytest.mark.parametrize("hz", [3970, 4000, 6086, 8091, 10130])
def test_every_partial_shows_in_the_picture(tmp_path, monkeypatch, hz):
    seen = {}
    monkeypatch.setattr(catalog.zlib, "compress", lambda data, level: seen.setdefault("raw", data) and b"")
    t = np.arange(3 * 48000) / 48000
    tone = np.sin(2 * np.pi * 400 * t) + np.sin(2 * np.pi * hz * t)
    catalog.spectrogram(np.stack([tone, tone], 1), 48000, tmp_path / "a.png")
    image = np.frombuffer(seen["raw"], np.uint8).reshape(420, -1)[:, 1:].reshape(420, 900, 3).astype(int).sum(2)
    row = 419 - int(np.argmin(np.abs(np.geomspace(30, 16000, 420) - hz)))
    assert image[row - 2 : row + 3, 100].max() > 550


@pytest.mark.parametrize("part", list(catalog.PHRASES))
def test_no_phrase_strikes_a_key_that_is_still_down(part):
    notes = catalog.PHRASES[part]()
    for a in notes:
        assert not any(b is not a and b.note == a.note and a.start <= b.start < a.start + a.duration for b in notes)
