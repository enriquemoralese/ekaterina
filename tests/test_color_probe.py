"""The degrade and amp effects against the measurable part of the bar in docs/EFFECTS.md."""

import sys
from pathlib import Path

import numpy as np
import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))

import color_probe  # noqa: E402


@pytest.fixture
def folder(tmp_path: Path) -> Path:
    """A scratch folder for presets and audio."""
    return tmp_path


@pytest.mark.parametrize(
    "patch",
    [
        {"amp": {"on": 1, "preDb": 9, "driveDb": 9, "cabinet": 0}},
        {"degrade": {"driveDb": 9}},
    ],
)
def test_moderate_drive_does_not_alias(folder: Path, patch: dict) -> None:
    """At moderate drive no sine from 1 to 18 kHz leaves a component above -80 dB that is not one of its harmonics."""
    worst = max(color_probe.worst_alias_db(color_probe.run(patch, color_probe.sine(hz, -3), folder)[0], hz) for hz in color_probe.SWEEP_HZ)
    assert worst < -80


def test_full_drive_low_notes_do_not_alias(folder: Path) -> None:
    """At full drive, sines up to 2 kHz still keep aliasing below -80 dB."""
    patch = {"amp": {"on": 1, "preDb": 24, "driveDb": 24, "cabinet": 0}}
    worst = max(color_probe.worst_alias_db(color_probe.run(patch, color_probe.sine(hz, -3), folder)[0], hz) for hz in (1013, 2087))
    assert worst < -80


@pytest.mark.parametrize("rate", [4400.0, 11025.0])
def test_smooth_degrade_removes_everything_above_the_lowered_rate(folder: Path, rate: float) -> None:
    """With smooth at 1, content above half the lowered rate is at least 80 dB down."""
    assert color_probe.above_rate_db({"degrade": {"rateHz": rate, "smooth": 1}}, rate, folder) < -80


def test_degrade_is_silent_in_silence(folder: Path) -> None:
    """Bits, dither and noise add nothing when the input is silent."""
    out, _ = color_probe.run({"degrade": {"rateHz": 4400, "smooth": 0.6, "bits": 8, "noise": 0.5}}, np.zeros(color_probe.RATE), folder)
    assert np.max(np.abs(out)) == 0.0


def test_hold_at_a_fractional_rate_adds_no_timing_noise(folder: Path) -> None:
    """A sine held at 5100 Hz without smoothing keeps its power on the ideal sample-and-hold lines."""
    hz, rate = 1000.0, 5100.0
    out, _ = color_probe.run({"degrade": {"rateHz": rate, "smooth": 0}}, color_probe.sine(hz, -6, 2.0), folder)
    freqs, level = color_probe.spectrum_db(out)
    power = 10 ** (level / 10)
    ideal = np.zeros_like(freqs, dtype=bool)
    for n in range(40):
        for line in (n * rate + hz, n * rate - hz):
            folded = abs((abs(line) + color_probe.RATE / 2) % color_probe.RATE - color_probe.RATE / 2)
            ideal |= np.abs(freqs - folded) < 8 * color_probe.RATE / color_probe.FFT
    assert 10 * np.log10(power[~ideal].sum() / power.sum()) < -50


def test_worst_alias_ignores_harmonics_and_finds_an_alias() -> None:
    """The measure is blind to harmonics but sees a component that is not one."""
    clean = color_probe.sine(1013, -3) + 0.01 * color_probe.sine(3039, 0)
    dirty = clean + 0.001 * color_probe.sine(5501, 0)
    assert color_probe.worst_alias_db(clean, 1013) < -90
    assert color_probe.worst_alias_db(dirty, 1013) > -60
