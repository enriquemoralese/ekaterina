"""Integrated loudness (ITU-R BS.1770-4, LUFS) and true peak, to match listening clips by perceived level."""

import numpy as np
from scipy.signal import lfilter, resample_poly


def _k_weighting(sr: int) -> list[tuple[np.ndarray, np.ndarray]]:
    f0, gain_db, q = 1681.974450955533, 3.999843853973347, 0.7071752369554196
    k = np.tan(np.pi * f0 / sr)
    vh = 10 ** (gain_db / 20)
    vb = vh**0.4996667741545416
    a0 = 1 + k / q + k * k
    shelf = (
        np.array([(vh + vb * k / q + k * k) / a0, 2 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0]),
        np.array([1.0, 2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0]),
    )
    f0, q = 38.13547087602444, 0.5003270373238773
    k = np.tan(np.pi * f0 / sr)
    a0 = 1 + k / q + k * k
    highpass = (np.array([1.0, -2.0, 1.0]), np.array([1.0, 2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0]))
    return [shelf, highpass]


def integrated_lufs(x: np.ndarray, sr: int) -> float:
    """Gated integrated loudness of a mono or stereo signal; -inf for silence."""
    x = np.atleast_2d(x.T).T if x.ndim == 1 else x
    weighted = x.astype(np.float64)
    for b, a in _k_weighting(sr):
        weighted = lfilter(b, a, weighted, axis=0)
    block, step = int(0.4 * sr), int(0.1 * sr)
    if len(weighted) < block:
        return float("-inf")
    starts = range(0, len(weighted) - block + 1, step)
    powers = np.array([np.sum(np.mean(weighted[s : s + block] ** 2, axis=0)) for s in starts])
    loudness = -0.691 + 10 * np.log10(powers + 1e-30)
    gated = powers[loudness > -70]
    if len(gated) == 0:
        return float("-inf")
    relative = -0.691 + 10 * np.log10(np.mean(gated)) - 10
    final = powers[(loudness > -70) & (loudness > relative)]
    return float(-0.691 + 10 * np.log10(np.mean(final)))


def true_peak_dbtp(x: np.ndarray) -> float:
    over = resample_poly(x, 4, 1, axis=0)
    return float(20 * np.log10(np.max(np.abs(over)) + 1e-12))
