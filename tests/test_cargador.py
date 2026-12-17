import hashlib
import json
import subprocess
import sys
from pathlib import Path

import numpy as np
import pytest
import soundfile as sf

RAIZ = Path(__file__).resolve().parents[1]
RENDER = RAIZ / "build/render/ekaterina_render_artefacts/Release/ekaterina_render"
sys.path.insert(0, str(RAIZ / "tools"))

from midi_kit import Nota, escribir_midi

pytestmark = pytest.mark.skipif(not RENDER.exists(), reason="falta compilar ekaterina_render")


def _preparar(tmp_path: Path, parametros: dict | None = None, truncar: bool = False) -> list[str]:
    muestras = tmp_path / "muestras" / "p"
    muestras.mkdir(parents=True)
    t = np.arange(48000) / 48000
    x = 0.3 * np.sin(2 * np.pi * 261.6256 * t) * np.exp(-t * 3)
    sf.write(muestras / "c4.flac", np.stack([x, x], axis=1), 48000, subtype="PCM_24")
    contenido = (muestras / "c4.flac").read_bytes()
    zona = {"archivo": "c4.flac", "raiz": 60, "notaMin": 0, "notaMax": 127, "velMin": 1, "velMax": 127,
            "bytes": len(contenido), "sha256": hashlib.sha256(contenido).hexdigest()}
    (muestras / "mapa.json").write_text(json.dumps({"nombre": "prueba", "zonas": [zona]}))
    if truncar:
        (muestras / "c4.flac").write_bytes(contenido[: len(contenido) // 3])
    (tmp_path / "preset.json").write_text(json.dumps({"muestras": "p/mapa.json", "parametros": parametros or {}}))
    escribir_midi(tmp_path / "m.mid", [Nota(0.0, 0.5, 60, 100)])
    return [str(RENDER), "--preset", str(tmp_path / "preset.json"), "--midi", str(tmp_path / "m.mid"),
            "--salida", str(tmp_path / "s.wav"), "--muestras", str(tmp_path / "muestras")]


def test_render_correcto(tmp_path):
    r = subprocess.run(_preparar(tmp_path), capture_output=True, text=True, check=False)
    assert r.returncode == 0, r.stderr
    assert json.loads(r.stdout)["pico_dbfs"] < 0
    assert sf.info(tmp_path / "s.wav").samplerate == 48000


def test_flac_truncado_es_error(tmp_path):
    r = subprocess.run(_preparar(tmp_path, truncar=True), capture_output=True, text=True, check=False)
    assert r.returncode != 0
    assert "dañado" in r.stderr


def test_parametro_fuera_de_rango_es_error(tmp_path):
    r = subprocess.run(_preparar(tmp_path, {"tonoHz": 0}), capture_output=True, text=True, check=False)
    assert r.returncode != 0
    assert "fuera de rango" in r.stderr
