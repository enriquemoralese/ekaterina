import re
import sys
from pathlib import Path

import numpy as np
import soundfile as sf

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))

from prepare_piano import PLEYEL_FILE, aligned_stereo, mono_loss_db, note_ranges, pleyel_root, smoothed_channels, usable_take, velocity_ranges

SR = 48000


def _tone(f: float, seconds: float = 2.0) -> np.ndarray:
    t = np.arange(int(seconds * SR)) / SR
    return sum(np.sin(2 * np.pi * k * f * t) / k for k in range(1, 6)) * np.exp(-t / 1.2)


def test_note_ranges_cover_the_keyboard_without_gaps():
    roots = [21, 24, 27, 30]
    ranges = note_ranges(roots)
    assert ranges[0][0] == 18
    assert ranges[-1][1] == 37
    for (_, high), (low, _) in zip(ranges, ranges[1:], strict=False):
        assert low == high + 1
    assert all(low <= root <= high for root, (low, high) in zip(roots, ranges, strict=True))


def test_velocity_ranges_split_at_the_original_floors():
    assert velocity_ranges([1, 30, 64, 100]) == [(1, 29), (30, 63), (64, 99), (100, 127)]


def test_smoothed_channels_ignore_a_single_flip():
    balances = [2.0, 1.5, -0.5, 2.0, 1.0, -3.0, -2.0, -4.0, -1.0]
    channels = smoothed_channels(balances)
    assert channels[2] == 0
    assert channels[-1] == 1


def test_aligned_stereo_keeps_mono_loss_within_three_db():
    x = np.random.default_rng(3).standard_normal(2 * SR) * np.exp(-np.arange(2 * SR) / SR)
    inverted = np.stack([x, -0.9 * x], axis=1)
    assert mono_loss_db(inverted, SR) < -10
    y, delay, width = aligned_stereo(inverted, SR)
    assert mono_loss_db(y, SR) >= -3.0
    assert abs(delay) <= 0.002 * SR + 1
    assert 0.05 <= width <= 1.0


def test_aligned_stereo_leaves_a_coherent_pair_alone():
    x = _tone(220.0)
    y, _, width = aligned_stereo(np.stack([x, 0.8 * np.roll(x, 3)], axis=1), SR)
    assert width == 1.0
    assert mono_loss_db(y, SR) > -0.5


def test_pleyel_root_from_file_name():
    m = PLEYEL_FILE.match("Pleyel Felt-rr1-p-a#5.wav")
    assert pleyel_root(m) == 94
    assert pleyel_root(PLEYEL_FILE.match("Pleyel Felt-rr2-f-c0.wav")) == 24
    assert re.match(PLEYEL_FILE, "Pleyel Felt-rt-a#5.wav") is None


def test_usable_take_rejects_quiet_and_wrong_pitch(tmp_path):
    f = 440.0 * 2 ** ((94 - 69) / 12)
    sf.write(tmp_path / "good.wav", 0.5 * _tone(f), SR)
    sf.write(tmp_path / "quiet.wav", 0.001 * _tone(f), SR)
    sf.write(tmp_path / "wrong.wav", 0.5 * _tone(440.0 * 2 ** ((92 - 69) / 12)), SR)
    assert usable_take(tmp_path / "good.wav", 94)
    assert not usable_take(tmp_path / "quiet.wav", 94)
    assert not usable_take(tmp_path / "wrong.wav", 94)
