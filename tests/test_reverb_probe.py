import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))

from reverb_probe import echo_density_time, ringing_db, t60_s, tail_correlation

SR = 48000


def _diffuse(seconds: float = 4.0, t60: float = 3.0, seed: int = 1) -> np.ndarray:
    rng = np.random.default_rng(seed)
    t = np.arange(int(seconds * SR)) / SR
    decay = 10 ** (-3 * t / t60)
    return np.stack([rng.standard_normal(len(t)) * decay, rng.standard_normal(len(t)) * decay], axis=1)


def test_diffuse_tail_does_not_ring():
    assert ringing_db(_diffuse(), SR) < 8


def test_a_ringing_mode_is_found():
    ir = _diffuse()
    t = np.arange(len(ir)) / SR
    mode = 0.3 * np.sin(2 * np.pi * 1234.0 * t) * 10 ** (-3 * t / 6.0)
    assert ringing_db(ir + mode[:, None], SR) > 15


def test_decay_and_density_of_noise():
    ir = _diffuse(t60=2.0)
    assert abs(t60_s(ir, SR, 1000) - 2.0) < 0.15
    assert echo_density_time(ir, SR) < 0.05
    sparse = np.zeros((SR, 2))
    sparse[:: SR // 50] = 1.0
    assert np.isnan(echo_density_time(sparse, SR))


def test_tail_correlation():
    ir = _diffuse()
    assert abs(tail_correlation(ir, SR)) < 0.05
    same = np.repeat(ir[:, :1], 2, axis=1)
    assert tail_correlation(same, SR) > 0.99
