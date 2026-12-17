import json
import shutil

import numpy as np
import pytest

from tools import references

def test_difference_detects_length_and_sample_changes():
    a = np.zeros((10, 2))
    b = a.copy()
    b[3, 1] = 1e-3
    assert references.difference(a, a) == 0.0
    assert references.difference(a, b) == pytest.approx(1e-3)
    assert references.difference(a, a[:9]) == float("inf")


def test_approved_sounds_render_exactly_as_approved():
    assert references.check() == []


def test_a_changed_preset_fails_the_check(tmp_path):
    entry = references.entries()[0]
    preset = json.loads((references.ROOT / entry["preset"]).read_text())
    preset["patch"]["reverb"]["mix"] *= 0.9
    changed = tmp_path / "changed.json"
    changed.write_text(json.dumps(preset))
    shutil.copy(references.MANIFEST.parent / entry["file"], tmp_path / entry["file"])
    manifest = tmp_path / "references.json"
    manifest.write_text(json.dumps({"references": [{**entry, "preset": str(changed)}]}))
    problems = references.check(manifest)
    assert len(problems) == 1
    assert "changed" in problems[0]
