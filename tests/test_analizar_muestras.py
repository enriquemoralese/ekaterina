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


def test_fase_estereo_detecta_contrafase_y_retardo(tmp_path):
    x = _nota_sintetica(57, 0.0)
    contrafase = np.stack([x[:, 0], -0.5 * x[:, 0]], axis=1)
    sf.write(tmp_path / "A3v1.wav", contrafase, 48000, subtype="PCM_24")
    r = analizar(tmp_path / "A3v1.wav")
    assert r["correlacion_lr"] < -0.99
    assert r["perdida_mono_db"] < -8
    assert abs(r["desbalance_lr_db"] - 6.0) < 0.2

    retrasada = np.stack([x[:, 0], np.roll(x[:, 0], 7)], axis=1)
    sf.write(tmp_path / "A3v2.wav", retrasada, 48000, subtype="PCM_24")
    assert analizar(tmp_path / "A3v2.wav")["retardo_lr_muestras"] == -7

    sf.write(tmp_path / "A3v3.wav", x, 48000, subtype="PCM_24")
    r = analizar(tmp_path / "A3v3.wav")
    assert r["perdida_mono_db"] == 0.0
    assert r["retardo_lr_muestras"] == 0


def test_ajuste_de_parciales_con_inarmonicidad_y_batido(tmp_path):
    from analizar_muestras import afinacion_parciales

    sr, midi, cents, b = 48000, 45, 5.0, 3e-4
    f = 440.0 * 2 ** ((midi - 69 + cents / 100) / 12) / np.sqrt(1 + b)
    t = np.arange(3 * sr) / sr
    x = np.zeros_like(t)
    for k in range(1, 9):
        fk = k * f * np.sqrt(1 + b * k * k)
        x += (1 / k) * (np.sin(2 * np.pi * fk * t) + 0.6 * np.sin(2 * np.pi * fk * 1.0015 * t))
    x *= np.exp(-t / 2)
    medido, b_medido, usados = afinacion_parciales(x, sr, midi, 0)
    assert usados >= 5
    assert abs(medido - cents) < 1.5
    assert abs(b_medido - b) / b < 0.5
