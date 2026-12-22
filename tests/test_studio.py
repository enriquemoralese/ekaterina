"""The offline studio: pitch, loops, dynamics, mono safety and decay of what it computes."""

import sys
from concurrent.futures import ProcessPoolExecutor
from itertools import product
from pathlib import Path

import numpy as np
import pytest

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import studio

SR = studio.SR


def spectrum(x: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    return np.fft.rfftfreq(len(x), 1 / SR), np.abs(np.fft.rfft(x * np.hanning(len(x)))) ** 2


def share_above(x: np.ndarray, hz: float) -> float:
    f, power = spectrum(x)
    return power[f > 1.5 * hz].sum() / power.sum()


@pytest.mark.parametrize("kind", ["tine", "reed"])
def test_struck_notes_are_in_tune_and_brighten_with_force(kind):
    soft, loud = (studio.struck(kind, 60, s, 0)[SR // 10 : SR // 10 + SR] for s in (0.2, 1.0))
    f, power = spectrum(soft)
    peak = f[np.argmax(power)]
    assert abs(1200 * np.log2(peak / studio.hertz(60))) < 8
    assert share_above(loud, studio.hertz(60)) > 2 * share_above(soft, studio.hertz(60))


def test_two_takes_differ():
    a, b = (studio.struck("tine", 60, 0.5, take)[: SR // 2] for take in (0, 1))
    assert np.sqrt(np.mean((a - b) ** 2)) > 0.02 * np.sqrt(np.mean(a**2))


@pytest.fixture(scope="module")
def held_notes():
    jobs = list(product(("pipe", "strings", "voices"), studio.HELD_ROOTS))
    with ProcessPoolExecutor(4) as pool:
        return dict(zip(jobs, pool.map(studio.held, *zip(*jobs, strict=True)), strict=True))


@pytest.mark.parametrize("note", studio.HELD_ROOTS)
@pytest.mark.parametrize("kind", ["pipe", "strings", "voices"])
def test_held_notes_loop_without_a_seam_and_survive_mono(held_notes, kind, note):
    y = held_notes[kind, note]
    begin = int(studio.ATTACK_SECONDS * SR)
    loop = int(studio.LOOP_SECONDS * SR)
    level = np.sqrt(np.mean(y[begin:] ** 2))
    assert np.max(np.abs(y[begin : begin + 60] - y[begin + loop : begin + loop + 60])) < 0.03 * level
    assert 10 * np.log10(np.mean(y**2) / np.mean(y.mean(axis=1) ** 2)) < 3.0


def test_spaces_decay_as_designed():
    x = studio.room("chapel")
    left = np.cumsum((x**2).sum(axis=1)[::-1])[::-1]
    left /= left[0]
    time = 2.4 * (np.argmax(left < 1e-3) - np.argmax(left < 10**-0.5)) / SR
    assert 2.0 < time < 3.4
    assert abs(np.corrcoef(x[SR // 10 :, 0], x[SR // 10 :, 1])[0, 1]) < 0.2


def test_stored_sound_keeps_its_level(tmp_path):
    y = 3.0 * np.sin(np.arange(4800) / 20)
    info = studio.store(tmp_path / "a.flac", y)
    back, _ = studio.sf.read(tmp_path / "a.flac")
    assert np.max(np.abs(back * info["peak"] - y)) < 1e-3
    assert info["bytes"] == (tmp_path / "a.flac").stat().st_size
