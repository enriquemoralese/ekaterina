import sys
from pathlib import Path

import numpy as np
import soundfile as sf

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))

from analyze_samples import analyze, note_to_midi


def test_note_to_midi_takes_the_last_note_in_the_name():
    assert note_to_midi("C4v1") == 60
    assert note_to_midi("Player_vl1_rr1_A3") == 57
    assert note_to_midi("glass1_D#4_Slow_1_Main") == 63
    assert note_to_midi("rel40") is None


def _synthetic_note(midi: int, cents: float, sr: int = 48000) -> np.ndarray:
    f0 = 440.0 * 2 ** ((midi - 69 + cents / 100) / 12)
    t = np.arange(int(3 * sr)) / sr
    x = (np.sin(2 * np.pi * f0 * t) + 0.5 * np.sin(2 * np.pi * 2 * f0 * t)) * np.exp(-t / 1.5)
    x[: int(0.01 * sr)] = 0
    return 0.5 * np.stack([x, x], axis=1)


def test_measures_known_detuning(tmp_path):
    path = tmp_path / "A4v1.wav"
    sf.write(path, _synthetic_note(69, 7.0), 48000, subtype="PCM_24")
    r = analyze(path)
    assert abs(r["cents_f0"] - 7.0) < 0.5
    assert abs(r["cents_p2"] - 7.0) < 0.5
    assert r["sr"] == 48000
    assert r["peak_dbfs"] < 0


def test_identical_stereo_has_no_side(tmp_path):
    path = tmp_path / "C4v1.wav"
    sf.write(path, _synthetic_note(60, 0.0), 48000, subtype="PCM_24")
    assert analyze(path)["side_to_mid_db"] < -100


def test_flats_and_negative_octaves():
    assert note_to_midi("Eb3") == 51
    assert note_to_midi("Player_rel_rr1_A-1") == 9


def test_tuning_after_long_silence(tmp_path):
    path = tmp_path / "A3v1.wav"
    note = _synthetic_note(57, 0.0)
    sf.write(path, np.concatenate([np.zeros((int(1.5 * 48000), 2)), note]), 48000, subtype="PCM_24")
    r = analyze(path)
    assert abs(r["cents_f0"]) < 0.5
    assert abs(r["cents_p2"]) < 0.5


def test_silence_and_corrupt_file_do_not_stop_the_batch(tmp_path):
    sf.write(tmp_path / "silent_A3.wav", np.zeros((48000, 2)), 48000)
    (tmp_path / "broken_C4.wav").write_bytes(b"not audio")
    assert analyze(tmp_path / "silent_A3.wav")["error"] == "silence"
    assert "error" in analyze(tmp_path / "broken_C4.wav")


def test_no_note_gives_null_in_json(tmp_path):
    import json

    path = tmp_path / "rel40.wav"
    sf.write(path, _synthetic_note(60, 0.0), 48000)
    r = analyze(path)
    assert r["cents_f0"] is None
    json.dumps(r, allow_nan=False)


def test_non_finite_samples_are_reported(tmp_path):
    x = _synthetic_note(60, 0.0)
    x[1000, 0] = np.nan
    sf.write(tmp_path / "nan_C4.wav", x, 48000, subtype="FLOAT")
    assert analyze(tmp_path / "nan_C4.wav")["error"] == "non-finite samples"


def test_short_sample_does_not_invent_a_tail(tmp_path):
    sf.write(tmp_path / "short_C4.wav", _synthetic_note(60, 0.0)[: int(0.2 * 48000)], 48000)
    assert analyze(tmp_path / "short_C4.wav")["noise_tail_db"] is None


def test_stereo_phase_detects_inversion_and_delay(tmp_path):
    x = _synthetic_note(57, 0.0)
    inverted = np.stack([x[:, 0], -0.5 * x[:, 0]], axis=1)
    sf.write(tmp_path / "A3v1.wav", inverted, 48000, subtype="PCM_24")
    r = analyze(tmp_path / "A3v1.wav")
    assert r["lr_correlation"] < -0.99
    assert r["mono_loss_db"] < -8
    assert abs(r["lr_balance_db"] - 6.0) < 0.2

    delayed = np.stack([x[:, 0], np.roll(x[:, 0], 7)], axis=1)
    sf.write(tmp_path / "A3v2.wav", delayed, 48000, subtype="PCM_24")
    assert analyze(tmp_path / "A3v2.wav")["lr_delay_samples"] == -7

    sf.write(tmp_path / "A3v3.wav", x, 48000, subtype="PCM_24")
    r = analyze(tmp_path / "A3v3.wav")
    assert r["mono_loss_db"] == 0.0
    assert r["lr_delay_samples"] == 0


def test_partial_fit_with_inharmonicity_and_beating(tmp_path):
    from analyze_samples import partial_fit_tuning

    sr, midi, cents, b = 48000, 45, 5.0, 3e-4
    f = 440.0 * 2 ** ((midi - 69 + cents / 100) / 12) / np.sqrt(1 + b)
    t = np.arange(3 * sr) / sr
    x = np.zeros_like(t)
    for k in range(1, 9):
        fk = k * f * np.sqrt(1 + b * k * k)
        x += (1 / k) * (np.sin(2 * np.pi * fk * t) + 0.6 * np.sin(2 * np.pi * fk * 1.0015 * t))
    x *= np.exp(-t / 2)
    measured, b_measured, used = partial_fit_tuning(x, sr, midi, 0)
    assert used >= 5
    assert abs(measured - cents) < 1.5
    assert abs(b_measured - b) / b < 0.5
