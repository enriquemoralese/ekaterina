"""The author reverbs: complete, as long as the plugin says, free of ringing, flutter and mono loss, and apart from each other."""

import json
import re
import sys
from concurrent.futures import ProcessPoolExecutor
from itertools import combinations
from pathlib import Path

import numpy as np
import pytest
import soundfile as sf

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))

import space_catalog
import spaces

RECIPES = json.loads(spaces.RECIPES.read_text())
SHIPPED = [(name, float(seconds)) for name, seconds in re.findall(r'\{ "([^"]+)", "[^"]+", ([\d.]+)f \}', (ROOT / "engine/loading/SampleLoader.h").read_text())]
CLOSEST_DB = 2.5


@pytest.fixture(scope="module")
def places(tmp_path_factory):
    folder = tmp_path_factory.mktemp("spaces")
    with ProcessPoolExecutor(4) as pool:
        list(pool.map(spaces.build, [(name, recipe, folder) for name, recipe in RECIPES.items()]))
        return dict(zip(RECIPES, pool.map(space_catalog.measure, [folder / f"{name.lower()}.flac" for name in RECIPES]), strict=True)), folder


def natural_length(x: np.ndarray) -> float:
    """The length the loader reads from a recording: 2.4 times what it takes to go from -5 to -30 dB."""
    left = np.cumsum(np.sum(x**2, axis=1)[::-1])[::-1]
    return 2.4 * (np.argmax(left < 1e-3 * left[0]) - np.argmax(left < 10**-0.5 * left[0])) / spaces.SR


def test_the_plugin_lists_the_same_places():
    assert [name for name, _ in SHIPPED] == list(RECIPES)
    assert len(SHIPPED) == 25


def test_every_place_opens_at_its_own_length(places):
    for name, seconds in SHIPPED:
        x, _ = sf.read(places[1] / f"{name.lower()}.flac", always_2d=True)
        assert abs(natural_length(x) - seconds) <= max(0.1, 0.05 * seconds), name


def test_no_place_has_a_defect(places):
    assert {name: found for name, row in places[0].items() if (found := space_catalog.defects(row))} == {}


def test_no_two_places_are_the_same(places):
    near = {(a, b): round(d, 1) for a, b in combinations(places[0], 2) if (d := space_catalog.distance(places[0][a], places[0][b])) < CLOSEST_DB}
    assert near == {}


def test_ringing_is_caught(tmp_path):
    t = np.arange(2 * spaces.SR) / spaces.SR
    noise = np.random.default_rng(1).normal(size=(len(t), 2)) * np.exp(-4 * t)[:, None]
    bell = 0.5 * np.sin(2 * np.pi * 2310 * t)[:, None] * np.exp(-2 * t)[:, None]
    sf.write(tmp_path / "bad.flac", 0.1 * (noise + bell), spaces.SR, subtype="PCM_24")
    assert any("rings" in d for d in space_catalog.defects(space_catalog.measure(tmp_path / "bad.flac")))


def test_a_misspelt_place_is_refused(monkeypatch, tmp_path):
    monkeypatch.setattr(sys, "argv", ["spaces.py", "--only", "Bedrom", "--out", str(tmp_path / "out")])
    with pytest.raises(SystemExit) as stopped:
        spaces.main()
    assert stopped.value.code != 0
    assert not (tmp_path / "out").exists()
