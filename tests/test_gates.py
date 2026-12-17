import sys
from pathlib import Path

import numpy as np
from scipy.signal import resample_poly

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))

from gates import aliasing_db, rate_difference_db

LOW, HIGH = 44100, 96000


def _saw(f: float, sr: int, seconds: float, bandlimited: bool) -> np.ndarray:
    t = np.arange(int(seconds * sr)) / sr
    if not bandlimited:
        return 2 * ((f * t) % 1.0) - 1
    harmonics = int(0.45 * sr / f)
    return sum(np.sin(2 * np.pi * k * f * t) * (-1) ** (k + 1) * 2 / (np.pi * k) for k in range(1, harmonics + 1))


def test_aliased_sawtooth_is_detected():
    reference = resample_poly(_saw(1567.98, HIGH, 1.0, True), 147, 320)
    assert aliasing_db(_saw(1567.98, LOW, 1.0, False), reference) > -40


def test_clean_render_reads_very_low():
    reference = resample_poly(_saw(1567.98, HIGH, 1.0, True), 147, 320)
    assert aliasing_db(_saw(1567.98, LOW, 1.0, True), reference) < -60


def test_a_filter_difference_is_not_aliasing():
    reference = resample_poly(_saw(1567.98, HIGH, 1.0, True), 147, 320)
    spectrum = np.fft.rfft(_saw(1567.98, LOW, 1.0, True))
    f = np.fft.rfftfreq(LOW, 1 / LOW)
    darker = np.fft.irfft(spectrum / np.sqrt(1 + (f / 9000) ** 4), LOW)
    assert aliasing_db(darker, reference) < -60
    assert rate_difference_db(darker, reference, LOW, 18000.0) > -30


def test_one_sample_offset_shows_as_rate_difference():
    reference = resample_poly(_saw(440.0, HIGH, 1.0, True), 147, 320)
    shifted = np.roll(_saw(440.0, LOW, 1.0, True), 1)
    assert rate_difference_db(shifted, reference, LOW, 10000.0) > -30
    assert rate_difference_db(_saw(440.0, LOW, 1.0, True), reference, LOW, 10000.0) < -60
