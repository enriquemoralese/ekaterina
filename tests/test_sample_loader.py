import hashlib
import json
import subprocess
import sys
from pathlib import Path

import numpy as np
import pytest
import soundfile as sf

ROOT = Path(__file__).resolve().parents[1]
RENDER = ROOT / "build/render/ekaterina_render_artefacts/Release/ekaterina_render"
sys.path.insert(0, str(ROOT / "tools"))

from midi_kit import Note, write_midi

pytestmark = pytest.mark.skipif(not RENDER.exists(), reason="ekaterina_render is not built")


def _prepare(tmp_path: Path, parameters: dict | None = None, patch: dict | None = None, truncate: bool = False) -> list[str]:
    samples = tmp_path / "samples" / "p"
    samples.mkdir(parents=True)
    t = np.arange(48000) / 48000
    x = 0.3 * np.sin(2 * np.pi * 261.6256 * t) * np.exp(-t * 3)
    sf.write(samples / "c4.flac", np.stack([x, x], axis=1), 48000, subtype="PCM_24")
    content = (samples / "c4.flac").read_bytes()
    zone = {"file": "c4.flac", "root": 60, "lowNote": 0, "highNote": 127, "lowVelocity": 1, "highVelocity": 127,
            "bytes": len(content), "sha256": hashlib.sha256(content).hexdigest()}
    (samples / "map.json").write_text(json.dumps({"name": "test", "zones": [zone]}))
    if truncate:
        (samples / "c4.flac").write_bytes(content[: len(content) // 3])
    preset = {"name": "Test", "samples": "p/map.json", "parameters": parameters or {}, "patch": patch or {}}
    (tmp_path / "preset.json").write_text(json.dumps(preset))
    write_midi(tmp_path / "m.mid", [Note(0.0, 0.5, 60, 100)])
    return [str(RENDER), "--preset", str(tmp_path / "preset.json"), "--midi", str(tmp_path / "m.mid"),
            "--out", str(tmp_path / "s.wav"), "--samples", str(tmp_path / "samples")]


def _run(command: list[str]) -> subprocess.CompletedProcess:
    return subprocess.run(command, capture_output=True, text=True, check=False)


def test_render_works(tmp_path):
    r = _run(_prepare(tmp_path))
    assert r.returncode == 0, r.stderr
    report = json.loads(r.stdout)
    assert report["peak_dbfs"] < 0
    assert report["ram_samples_mb"] > 0
    assert sf.info(tmp_path / "s.wav").samplerate == 48000


def test_truncated_flac_is_an_error(tmp_path):
    r = _run(_prepare(tmp_path, truncate=True))
    assert r.returncode != 0
    assert "damaged" in r.stderr


def test_parameter_out_of_range_is_an_error(tmp_path):
    r = _run(_prepare(tmp_path, {"tone": 0}))
    assert r.returncode != 0
    assert "out of range" in r.stderr


def test_unknown_parameter_is_an_error(tmp_path):
    r = _run(_prepare(tmp_path, {"tonoHz": 5000}))
    assert r.returncode != 0
    assert "unknown parameter" in r.stderr


def test_unknown_patch_setting_is_an_error(tmp_path):
    r = _run(_prepare(tmp_path, patch={"halo": {"brillo": 1}}))
    assert r.returncode != 0
    assert "unknown patch setting" in r.stderr


def test_int16_and_float32_storage(tmp_path):
    command = _prepare(tmp_path)
    small = json.loads(_run([*command, "--sample-format", "int16"]).stdout)
    large = json.loads(_run([*command, "--sample-format", "float32"]).stdout)
    assert abs(large["ram_samples_mb"] / small["ram_samples_mb"] - 2.0) < 0.05
