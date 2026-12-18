import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))

from beat import bass_808, trap_beat
from listening_kit import BPM, RATE, bell_melody, close_chords, dark_trap_melody, match_clip, pad_under_melody, slow_minor_chords
from loudness import integrated_lufs, true_peak_dbtp


def _sine(f: float, seconds: float, amplitude: float, sr: int = 48000) -> np.ndarray:
    t = np.arange(int(seconds * sr)) / sr
    return amplitude * np.sin(2 * np.pi * f * t)


def test_lufs_of_a_full_scale_1k_sine():
    x = _sine(1000.0, 5.0, 1.0)
    assert abs(integrated_lufs(np.stack([x, x], axis=1), 48000) - 0.0) < 0.2
    assert abs(integrated_lufs(x, 48000) + 3.0) < 0.2


def test_lufs_gates_silence():
    x = _sine(1000.0, 5.0, 0.1)
    padded = np.concatenate([x, np.zeros(10 * 48000)])
    assert abs(integrated_lufs(padded, 48000) - integrated_lufs(x, 48000)) < 0.2
    assert integrated_lufs(np.zeros(48000), 48000) == float("-inf")


def test_true_peak_sees_intersample_overs():
    t = np.arange(48000)
    x = np.sin(np.pi / 2 * t + np.pi / 4)
    assert np.max(np.abs(x)) < 0.75
    assert true_peak_dbtp(x) > -0.2


def test_match_clip_equal_loudness_and_peak_ceiling():
    loud = np.stack([_sine(220.0, 4.0, 0.9)] * 2, axis=1)
    quiet = np.stack([_sine(330.0, 4.0, 0.05)] * 2, axis=1)
    matched = match_clip({"X": loud, "Y": quiet}, None)
    levels = [integrated_lufs(y, RATE) for y in matched.values()]
    assert abs(levels[0] - levels[1]) < 0.1
    assert max(true_peak_dbtp(y) for y in matched.values()) <= -0.99


def test_melody_and_chords_are_playable():
    notes, controls = dark_trap_melody()
    assert all(21 <= n.note <= 108 and 1 <= n.velocity <= 127 for n in notes)
    assert max(n.start for n in notes) < 8 * 4 * 60 / BPM
    chords, pedal = slow_minor_chords()
    assert len(chords) == 24
    assert pedal[-1][2] == 0


def test_808_is_tuned_and_beat_is_finite():
    x = bass_808(33, 2.0, 48000)
    tail = x[24000:72000]
    spectrum = np.abs(np.fft.rfft(tail * np.hanning(len(tail))))
    peak = np.argmax(spectrum) * 48000 / len(tail)
    assert abs(peak - 55.0) < 1.5
    beat = trap_beat(2, BPM, [33, 30], 48000)
    assert beat.shape[1] == 2 and np.all(np.isfinite(beat))


def test_match_clip_converges_for_very_quiet_takes():
    t = np.arange(10 * 48000) / 48000
    decaying = np.sin(2 * np.pi * 220 * t) * 10 ** (-3 * t / 4) * 10 ** (-55 / 20)
    quiet = np.stack([decaying] * 2, axis=1)
    loud = np.stack([_sine(330.0, 10.0, 0.1)] * 2, axis=1)
    matched = match_clip({"X": quiet, "Y": loud}, None)
    levels = [integrated_lufs(y, RATE) for y in matched.values()]
    assert abs(levels[0] - levels[1]) < 0.1


def test_level_offset_places_a_take_under_the_backing():
    take = np.stack([_sine(330.0, 4.0, 0.05)] * 2, axis=1)
    silent = np.zeros((6 * RATE, 2))
    mixed = match_clip({"X": take}, silent, -4.0)["X"]
    assert len(mixed) == len(silent)
    assert abs(integrated_lufs(mixed[: len(take)], RATE) + 24.0) < 0.1


def test_bell_line_is_monophonic_enough_and_pad_stays_above_the_808():
    assert min(n.note for n in bell_melody()) >= 66
    assert min(n.note for n in pad_under_melody()) >= 56


def test_close_chords_are_four_close_notes_in_the_middle_under_the_melody():
    notes, controls = close_chords()
    bar = 4 * 60.0 / BPM
    starts = sorted({round(n.start / bar) for n in notes})
    assert starts == list(range(8))
    for b in starts:
        chord = sorted(n.note for n in notes if round(n.start / bar) == b)
        assert len(chord) == 4
        assert chord[-1] - chord[0] <= 12
        assert 54 <= chord[0] and chord[-1] <= 66
    melody = [n for n in bell_melody()]
    assert max(n.note for n in notes) < min(n.note for n in melody)
    assert controls[-1][2] == 0
