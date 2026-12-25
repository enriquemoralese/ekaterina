"""The lag between the velocity layers of the pianos."""

import json
import sys
from pathlib import Path

import numpy as np
import pytest
import soundfile as sf

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))

import align_layers

BUILT = ROOT / "samples" / "built"


def test_the_lag_of_a_late_take_is_found(tmp_path):
    sr = 48000
    t = np.arange(sr) / sr
    note = lambda late: sum(np.sin(2 * np.pi * 220 * k * (t - late)) / k for k in range(1, 6)) * 0.2
    zones = []
    for i, late in enumerate((0.0011, 0.0)):
        sf.write(tmp_path / f"{i}.flac", np.stack([note(late)] * 2, 1), sr)
        zones.append({"file": f"{i}.flac", "root": 57, "lowVelocity": 1 + 64 * i, "highVelocity": 64 + 63 * i, "cents": 0.0, "gainDb": -3.5})
    (tmp_path / "map.json").write_text(json.dumps({"name": "x", "zones": zones}))
    alike = align_layers.align(tmp_path)
    found = json.loads((tmp_path / "map.json").read_text())["zones"]
    assert abs(found[0]["louderLagMs"] - 1.1) < 0.02
    assert "louderLagMs" not in found[1]
    assert found[0]["waitMs"] == 0.0
    assert found[1]["waitMs"] == found[0]["louderLagMs"]
    assert found[0]["gainDb"] == -3.5
    assert alike[57][0] > 0.99


@pytest.mark.parametrize("name", ["accurate_ms", "noct_ms", "knight_ms"])
def test_every_piano_knows_its_lags(name):
    zones = json.loads((BUILT / name / "map.json").read_text())["zones"]
    for root in {z["root"] for z in zones}:
        layers = sorted((z for z in zones if z["root"] == root), key=lambda z: z["lowVelocity"])
        half = 500 / (440 * 2 ** ((root - 69) / 12))
        assert all(abs(z["louderLagMs"]) < 1.2 * half + 0.1 for z in layers[:-1])
