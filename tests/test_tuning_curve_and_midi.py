import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))

import pytest

from midi_kit import Note, _variable, write_midi
from tuning_curve import MAX_STRETCH_CENTS, STRETCH_END_NOTE, STRETCH_START_NOTE, curve_cents


def test_curve_matches_the_engine():
    header = (Path(__file__).resolve().parents[1] / "engine" / "Tuning.h").read_text()
    assert int(re.search(r"stretchStartNote = (\d+)", header).group(1)) == STRETCH_START_NOTE
    assert int(re.search(r"stretchEndNote = (\d+)", header).group(1)) == STRETCH_END_NOTE
    assert float(re.search(r"maxStretchCents = ([\d.]+)", header).group(1)) == MAX_STRETCH_CENTS
    assert curve_cents(60) == 0.0
    assert curve_cents(72) == 0.0
    assert curve_cents(84) == 4.0
    assert curve_cents(120) == 8.0


def test_midi_variable_length():
    assert _variable(0) == b"\x00"
    assert _variable(127) == b"\x7f"
    assert _variable(128) == b"\x81\x00"
    assert _variable(0x0FFFFFFF) == b"\xff\xff\xff\x7f"


def test_midi_valid_and_sorted(tmp_path):
    path = tmp_path / "x.mid"
    write_midi(path, [Note(1.0, 0.5, 60, 100), Note(0.0, 1.0, 64, 80)], [(0.0, 64, 127)])
    data = path.read_bytes()
    assert data[:4] == b"MThd"
    assert data[14:18] == b"MTrk"
    assert data.endswith(b"\x00\xff\x2f\x00")
    assert b"\x90\x40\x50" in data and b"\xb0\x40\x7f" in data


def test_invalid_note():
    with pytest.raises(ValueError):
        write_midi(Path("/nonexistent/x.mid"), [Note(0.0, 1.0, 130, 100)])
