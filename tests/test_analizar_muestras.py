import sys
from pathlib import Path

import numpy as np
import soundfile as sf

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))

from analizar_muestras import analizar, nota_a_midi


def test_nota_a_midi_toma_la_ultima_nota_del_nombre():
    assert nota_a_midi("C4v1") == 60
    assert nota_a_midi("Player_vl1_rr1_A3") == 57
    assert nota_a_midi("glass1_D#4_Slow_1_Main") == 63
    assert nota_a_midi("rel40") is None


def _nota_sintetica(midi: int, cents: float, sr: int = 48000) -> np.ndarray:
    f0 = 440.0 * 2 ** ((midi - 69 + cents / 100) / 12)
    t = np.arange(int(3 * sr)) / sr
    x = (np.sin(2 * np.pi * f0 * t) + 0.5 * np.sin(2 * np.pi * 2 * f0 * t)) * np.exp(-t / 1.5)
    x[: int(0.01 * sr)] = 0
    return 0.5 * np.stack([x, x], axis=1)


def test_mide_desafinacion_conocida(tmp_path):
    ruta = tmp_path / "A4v1.wav"
    sf.write(ruta, _nota_sintetica(69, 7.0), 48000, subtype="PCM_24")
    r = analizar(ruta)
    assert abs(r["cents_f0"] - 7.0) < 0.5
    assert abs(r["cents_p2"] - 7.0) < 0.5
    assert r["sr"] == 48000
    assert r["pico_dbfs"] < 0


def test_estereo_identico_no_tiene_lado(tmp_path):
    ruta = tmp_path / "C4v1.wav"
    sf.write(ruta, _nota_sintetica(60, 0.0), 48000, subtype="PCM_24")
    assert analizar(ruta)["ancho_lado_medio_db"] < -100


def test_bemoles_y_octavas_negativas():
    assert nota_a_midi("Eb3") == 51
    assert nota_a_midi("Player_rel_rr1_A-1") == 9


def test_afinacion_tras_silencio_largo(tmp_path):
    ruta = tmp_path / "A3v1.wav"
    nota = _nota_sintetica(57, 0.0)
    sf.write(ruta, np.concatenate([np.zeros((int(1.5 * 48000), 2)), nota]), 48000, subtype="PCM_24")
    r = analizar(ruta)
    assert abs(r["cents_f0"]) < 0.5
    assert abs(r["cents_p2"]) < 0.5


def test_silencio_y_archivo_corrupto_no_tumban_el_lote(tmp_path):
    sf.write(tmp_path / "sil_A3.wav", np.zeros((48000, 2)), 48000)
    (tmp_path / "roto_C4.wav").write_bytes(b"no es audio")
    assert analizar(tmp_path / "sil_A3.wav")["error"] == "silencio"
    assert "error" in analizar(tmp_path / "roto_C4.wav")


def test_sin_nota_da_null_en_json(tmp_path):
    import json

    ruta = tmp_path / "rel40.wav"
    sf.write(ruta, _nota_sintetica(60, 0.0), 48000)
    r = analizar(ruta)
    assert r["cents_f0"] is None
    json.dumps(r, allow_nan=False)


def test_muestras_no_finitas_se_reportan(tmp_path):
    x = _nota_sintetica(60, 0.0)
    x[1000, 0] = np.nan
    sf.write(tmp_path / "nan_C4.wav", x, 48000, subtype="FLOAT")
    assert analizar(tmp_path / "nan_C4.wav")["error"] == "muestras no finitas"


def test_muestra_corta_no_inventa_cola(tmp_path):
    sf.write(tmp_path / "corta_C4.wav", _nota_sintetica(60, 0.0)[: int(0.2 * 48000)], 48000)
    assert analizar(tmp_path / "corta_C4.wav")["ruido_cola_db"] is None
