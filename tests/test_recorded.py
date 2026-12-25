"""The choirs and the recorded sets: pitch detection, tuning, loops without a seam and the maps that reach the instrument."""

import json
import sys
from pathlib import Path

import numpy as np
import pytest
import soundfile as sf
from scipy.signal import butter, sosfiltfilt

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import choir
import recorded

SR = 48000
BUILT = ROOT / "samples" / "built"
SETS = ("studio_choir", "choir_ooh", "choir_breath", "studio_ensemble", "studio_glass", "horns", "bowed_vibes", "vibraphone", "hand_chimes", "glockenspiel", "tubular_bells", "noct_ms", "knight_ms")


def voice(note: float, seconds: float = 3.0, sway: float = 0.0) -> np.ndarray:
    t = np.arange(int(seconds * SR)) / SR
    phase = 2 * np.pi * np.cumsum(440 * 2 ** ((note - 69 + sway * np.sin(2 * np.pi * 5.5 * t)) / 12)) / SR
    return sum(np.sin(k * phase) / k for k in range(1, 9)) * 0.1


def pitch_of(x: np.ndarray) -> float:
    return float(np.nanmedian(choir.pitch_track(x, SR)))


@pytest.mark.parametrize("note", [57.0, 64.3, 72.0, 80.6])
def test_the_pitch_of_a_sung_note_is_found(note):
    assert abs(pitch_of(voice(note)) - note) < 0.06


def test_an_octave_mistake_is_noticed():
    assert choir.octave_low(voice(60), SR, 72)
    assert not choir.octave_low(voice(72), SR, 72)


def test_a_flat_note_lands_on_its_root_and_keeps_its_vibrato():
    moved = choir.in_tune(voice(63.6, sway=0.3)[:, None], SR, 63.6, 65)[:, 0]
    assert abs(pitch_of(moved) - 65) < 0.08
    track = choir.pitch_track(moved, SR)
    assert np.nanstd(track[10:-10]) > 0.1


def test_the_circle_has_no_seam_and_holds_its_level():
    hz = round(440 * choir.LOOP_SECONDS) / choir.LOOP_SECONDS
    t = np.arange(4 * SR) / SR
    loop = choir.endless(np.sin(2 * np.pi * hz * t)[:, None], np.random.default_rng(1), hz)[:, 0]
    twice = np.concatenate([loop, loop])
    bend = np.abs(np.diff(twice, 2))
    assert bend[len(loop) - 100 : len(loop) + 100].max() < 1.2 * np.median(np.sort(bend)[-len(bend) // 10 :])
    level = np.sqrt(np.convolve(loop**2, np.ones(2400) / 2400, mode="valid"))
    assert level.min() > 0.75 * level.max()


def test_versilian_names_give_the_note():
    assert recorded.named_note(Path("VlnEns_susVib_G2_v1.wav")) == 55
    assert recorded.named_note(Path("glass1_D#4_Slow_1_Main.wav")) == 75
    assert recorded.named_note(Path("Player_vl1_rr1_A-1.wav")) == 21


def test_the_exact_pitch_of_a_recording_near_its_name():
    x = np.stack([voice(60.21)] * 2, 1)
    assert abs(recorded.true_note(x, SR, 60) - 60.21) < 0.01


@pytest.mark.parametrize("name", SETS)
def test_built_sets_cover_the_keyboard_and_name_their_licence(name):
    content = json.loads((BUILT / name / "map.json").read_text())
    assert content["credit"]
    covered = {n for z in content["zones"] for n in range(z["lowNote"], z["highNote"] + 1)}
    assert covered >= set(range(24, 104)) if name.endswith("_ms") else covered == set(range(128))
    for z in content["zones"]:
        assert (BUILT / name / z["file"]).stat().st_size == z["bytes"]
        assert abs(z["cents"]) < 100
        if "loopEnd" in z:
            assert z["loopEnd"] - z["loopStart"] == int(choir.LOOP_SECONDS * SR)


@pytest.mark.parametrize("name", [s for s in SETS if not s.endswith("_ms")] + ["studio_tine", "studio_reed", "studio_pipe", "studio_strings", "studio_voices"])
def test_high_notes_follow_the_tuning_of_the_instrument(name):
    zones = [z for z in json.loads((BUILT / name / "map.json").read_text())["zones"] if "source" not in z and "sources" not in z]
    for z in zones:
        assert abs(z["cents"] - recorded.curve_cents(z["root"])) < 2


def test_a_struck_recording_lands_on_the_curve(tmp_path):
    recorded.sf.write(tmp_path / "x_C7_v2_.wav", np.stack([voice(108, 2.0)] * 2, 1), SR)
    zone = recorded.struck_zone(("glockenspiel", tmp_path, tmp_path / "x_C7_v2_.wav", 1, 127, [57, 108]))
    assert abs(zone["cents"] - recorded.curve_cents(108)) < 0.3


def test_missing_recordings_leave_the_old_set_alone(tmp_path, monkeypatch):
    (tmp_path / "horns").mkdir()
    (tmp_path / "horns" / "old").write_text("x")
    monkeypatch.setitem(recorded.HELD, "horns", recorded.HELD["horns"]._replace(sources=((tmp_path / "nowhere", "*.wav"),)))
    monkeypatch.setattr(sys, "argv", ["recorded.py", "--only", "horns", "--out", str(tmp_path)])
    with pytest.raises(SystemExit, match="no recordings"):
        recorded.main()
    assert (tmp_path / "horns" / "old").exists()


def test_low_notes_follow_their_drift_too():
    t = np.arange(6 * SR) / SR
    wander = 36 + 0.35 * np.sin(2 * np.pi * 0.2 * t)
    phase = 2 * np.pi * np.cumsum(440 * 2 ** ((wander - 69) / 12)) / SR
    cello = sum(level * np.sin(n * phase) for n, level in ((1, 0.2), (2, 1.0), (3, 0.8), (4, 0.7)))
    moved = choir.in_tune(cello[:, None], SR, 36, 36)[:, 0]
    want = 2 * 440 * 2 ** ((36 - 69) / 12)
    for second in (1, 2, 3, 4):
        part = moved[second * SR : (second + 1) * SR]
        power = np.abs(np.fft.rfft(part * np.hanning(SR), 1 << 19)) ** 2
        f = np.fft.rfftfreq(1 << 19, 1 / SR)
        near = np.abs(f / want - 1) < 0.03
        assert abs(1200 * np.log2((f[near] * power[near]).sum() / power[near].sum() / want)) < 3


@pytest.mark.parametrize("name", ["studio_choir", "choir_ooh", "choir_breath", "studio_ensemble", "studio_glass", "horns", "bowed_vibes"])
def test_no_loop_has_a_bump(name):
    for z in json.loads((BUILT / name / "map.json").read_text())["zones"]:
        x, sr = recorded.sf.read(BUILT / name / z["file"], always_2d=True)
        loop = x[z["loopStart"] : z["loopEnd"]]
        size = sr // 20
        level = 10 * np.log10((loop[: len(loop) // size * size] ** 2).mean(axis=1).reshape(-1, size).mean(axis=1) + 1e-12)
        assert level.max() - np.median(level) < 6, z["root"]
        middle = loop.mean(axis=1)
        assert 10 * np.log10((loop**2).mean() / (middle**2).mean()) < 3, z["root"]


def struck_note(strike: float) -> np.ndarray:
    t = np.arange(int(1.5 * SR)) / SR
    body = np.sin(2 * np.pi * 440 * t) * np.exp(-t)
    return ((body + strike * np.sin(2 * np.pi * 2400 * t) * np.exp(-t / 0.006)) * np.minimum(t / 0.001, 1))[:, None] * np.ones(2)


def strike_over_body(y: np.ndarray) -> float:
    return 20 * np.log10(np.abs(y[: int(0.06 * SR)]).max() / np.sqrt(np.mean(y[: int(0.4 * SR)] ** 2)))


def test_a_loud_strike_is_held_to_its_limit_and_the_ring_is_kept():
    raw = struck_note(12.0)
    held = recorded.even_strike(raw, 13.0)
    assert strike_over_body(raw) > 16
    assert strike_over_body(held) == pytest.approx(13.0, abs=0.2)
    ring = slice(int(0.12 * SR), None)
    ratio = held[ring][np.abs(raw[ring]) > 0.05] / raw[ring][np.abs(raw[ring]) > 0.05]
    assert np.ptp(ratio) < 1e-9
    assert np.sqrt(np.mean(held[: int(0.4 * SR)] ** 2)) == pytest.approx(1.0)


def test_a_strike_within_the_limit_only_changes_level():
    raw = struck_note(1.0)
    held = recorded.even_strike(raw, 13.0)
    assert np.allclose(held, raw / np.sqrt(np.mean(raw[: int(0.4 * SR)] ** 2)))


def test_a_recording_that_leans_is_centred_and_its_middle_is_kept():
    t = np.arange(2 * SR) / SR
    rng = np.random.default_rng(3)
    note, room = np.sin(2 * np.pi * 523 * t), 0.1 * rng.standard_normal((len(t), 2))
    raw = note[:, None] * np.array([1.0, 0.25]) + room
    even = recorded.narrowed(raw)
    left, right = np.sqrt(np.mean(even**2, axis=0))
    assert abs(20 * np.log10(left / right)) < 0.2
    assert np.allclose(even.mean(axis=1), raw.mean(axis=1))


@pytest.mark.parametrize("name", ["studio_ensemble", "studio_glass", "horns", "bowed_vibes", "vibraphone", "hand_chimes", "glockenspiel", "tubular_bells"])
def test_no_note_of_a_recorded_set_sits_to_one_side(name):
    folder = BUILT / name
    for zone in json.loads((folder / "map.json").read_text())["zones"]:
        left, right = np.sqrt(np.mean(sf.read(folder / zone["file"], always_2d=True)[0] ** 2, axis=0))
        assert abs(20 * np.log10(left / right)) < 1.5, zone["file"]


def test_ticks_of_the_bow_go_and_the_note_stays():
    t = np.arange(2 * SR) / SR
    note = 0.2 * np.sin(2 * np.pi * 880 * t) + 0.002 * np.sin(2 * np.pi * 5280 * t)
    ticks = np.zeros_like(t)
    rng = np.random.default_rng(5)
    for at in (20000, 48000, 70000):
        ticks[at : at + 200] = 0.03 * rng.standard_normal(200) * np.hanning(200)
    over = lambda x: np.abs(recorded.highpass(x, 7000)).max()
    clean = recorded.without_ticks(np.repeat((note + ticks)[:, None], 2, axis=1))
    assert over(clean[:, 0]) < 0.25 * over(note + ticks)
    still = np.ones(len(t), bool)
    for at in (20000, 48000, 70000):
        still[at - 600 : at + 800] = False
    assert np.abs(clean[still, 0] - note[still]).max() < 1e-4


@pytest.mark.parametrize("name", ["studio_glass", "bowed_vibes"])
def test_bowed_sets_have_no_loud_ticks(name):
    folder = BUILT / name
    for zone in json.loads((folder / "map.json").read_text())["zones"]:
        x = recorded.highpass(sf.read(folder / zone["file"], always_2d=True)[0].mean(axis=1), 7000)
        level = np.sqrt(np.mean(x[: len(x) // 96 * 96].reshape(-1, 96) ** 2, axis=1)) + 1e-9
        assert (level / recorded.median_filter(level, 101)).max() < 4, zone["file"]


@pytest.mark.parametrize("name", list(recorded.RINGING))
def test_no_strike_of_a_built_set_passes_its_limit(name):
    folder = BUILT / name
    for zone in json.loads((folder / "map.json").read_text())["zones"]:
        assert strike_over_body(sf.read(folder / zone["file"], always_2d=True)[0]) < recorded.RINGING[name].strike_db + 0.3, zone["file"]


@pytest.mark.parametrize("name", list(recorded.RINGING))
def test_the_fundamental_of_a_strike_stays_in_the_middle(name):
    folder = BUILT / name
    for zone in json.loads((folder / "map.json").read_text())["zones"]:
        y, rate = sf.read(folder / zone["file"], always_2d=True)
        hz = 440 * 2 ** ((zone["root"] - 69) / 12)
        note = sosfiltfilt(butter(2, (0.95 * hz, 1.05 * hz), "bandpass", fs=rate, output="sos"), y[: 3 * rate], axis=0)
        side = 0.5 * (note[:, 0] - note[:, -1])
        assert np.mean(side**2) < 0.03 * np.mean(y[: 3 * rate].mean(axis=1) ** 2), zone["file"]


def test_the_side_never_grows_and_both_sides_match_whatever_the_partials():
    t = np.arange(2 * SR) / SR
    tone = lambda hz: np.sin(2 * np.pi * hz * t)
    balance = lambda y: 10 * np.log10(np.mean(y[:, 0] ** 2) / np.mean(y[:, 1] ** 2))
    for bright in (0.40, 0.43, 0.44):
        middle, side = tone(130) + bright * tone(1000), 0.02 * tone(1000) + 0.05 * tone(1700)
        out = recorded.narrowed(np.stack([middle + side, middle - side], 1))
        assert np.std(out[:, 0] - out[:, 1]) < 1.1 * np.std(2 * side)
        assert abs(balance(out)) < 0.1
    left, right = tone(1046) + 0.8 * tone(1778) + 0.1 * tone(5648), tone(1046) + 0.1 * tone(1778) + 0.8 * tone(5648)
    assert abs(balance(recorded.narrowed(np.stack([left, right], 1), 1.6 * 1046))) < 0.1
