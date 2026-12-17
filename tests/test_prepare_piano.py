import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))

from prepare_piano import aligned_stereo, mid_side, mono_loss_db, note_ranges, smoothed_channels, smoothed_inharmonicity, velocity_ranges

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


def test_mid_side_rebuilds_left_and_right():
    rng = np.random.default_rng(5)
    x = rng.standard_normal((SR, 2)) * 0.1
    mid, side = mid_side(x, 1)
    assert np.allclose(mid + side, x[:, 0]) and np.allclose(mid - side, x[:, 1])
    _, half = mid_side(x, 2)
    assert len(half) == SR // 2


def test_half_rate_side_keeps_everything_below_ten_khz():
    t = np.arange(SR) / SR
    side_tone = 0.2 * np.sin(2 * np.pi * 3000 * t)
    x = np.stack([0.5 * np.sin(2 * np.pi * 440 * t) + side_tone, 0.5 * np.sin(2 * np.pi * 440 * t) - side_tone], axis=1)
    _, side = mid_side(x, 2)
    from scipy.signal import resample_poly

    rebuilt = resample_poly(side, 2, 1)[: len(t)]
    error = rebuilt[1000:-1000] - side_tone[1000:-1000]
    assert 10 * np.log10(np.mean(error**2) / np.mean(side_tone**2)) < -50


def test_smoothed_inharmonicity_fills_gaps_on_the_fitted_line():
    measured = {21: 2e-4, 33: None, 45: 4e-4, 57: 8e-4, 69: None}
    filled = smoothed_inharmonicity(measured)
    assert filled[21] == 2e-4 and filled[57] == 8e-4
    assert 2e-4 < filled[33] < 4e-4
    assert filled[69] > 8e-4
    assert smoothed_inharmonicity({21: None, 33: 1e-4}) == {}
