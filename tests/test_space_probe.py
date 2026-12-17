import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))

from space_probe import band_balance, side_to_mid_db, strongest_cycle

SR = 48000


def test_band_balance_finds_the_band_of_a_tone():
    t = np.arange(SR) / SR
    tone = np.sin(2 * np.pi * 3000 * t)
    bands = band_balance(np.stack([tone, tone], axis=1), SR)
    assert bands["presence_2k_6k"] > -0.1
    assert bands["low_mids_150_500"] < -40


def test_side_to_mid_separates_mono_from_uncorrelated():
    rng = np.random.default_rng(2)
    a, b = rng.standard_normal((2, SR))
    assert side_to_mid_db(np.stack([a, a], axis=1), SR, 1000, 6000) < -60
    assert abs(side_to_mid_db(np.stack([a, b], axis=1), SR, 1000, 6000)) < 1


def test_strongest_cycle_tells_an_lfo_from_a_random_walk():
    t = np.arange(0, 40, 0.1)
    lfo = np.sin(2 * np.pi * t / 5)[:, None] * np.ones((1, 5))
    score, period = strongest_cycle(lfo)
    assert score > 0.9
    assert abs(period - 5) < 0.2
    rng = np.random.default_rng(3)
    knots = rng.standard_normal((9, 5))
    drifting = np.stack([np.interp(t, np.linspace(0, 40, 9), knots[:, b]) for b in range(5)], axis=1)
    assert strongest_cycle(drifting)[0] < 0.7
