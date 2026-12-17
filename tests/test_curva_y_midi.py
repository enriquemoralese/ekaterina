import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))

import pytest

from curva import CENTS_MAXIMOS, NOTA_FIN, NOTA_INICIO, curva_cents
from midi_kit import Nota, _variable, escribir_midi


def test_curva_igual_a_la_del_motor():
    cabecera = (Path(__file__).resolve().parents[1] / "engine" / "Afinacion.h").read_text()
    assert int(re.search(r"notaInicioEstiramiento = (\d+)", cabecera).group(1)) == NOTA_INICIO
    assert int(re.search(r"notaFinEstiramiento = (\d+)", cabecera).group(1)) == NOTA_FIN
    assert float(re.search(r"centsMaximos = ([\d.]+)", cabecera).group(1)) == CENTS_MAXIMOS
    assert curva_cents(60) == 0.0
    assert curva_cents(84) == 4.0
    assert curva_cents(120) == 8.0


def test_cantidad_variable_midi():
    assert _variable(0) == b"\x00"
    assert _variable(127) == b"\x7f"
    assert _variable(128) == b"\x81\x00"
    assert _variable(0x0FFFFFFF) == b"\xff\xff\xff\x7f"


def test_midi_valido_y_ordenado(tmp_path):
    ruta = tmp_path / "x.mid"
    escribir_midi(ruta, [Nota(1.0, 0.5, 60, 100), Nota(0.0, 1.0, 64, 80)], [(0.0, 64, 127)])
    datos = ruta.read_bytes()
    assert datos[:4] == b"MThd"
    assert datos[14:18] == b"MTrk"
    assert datos.endswith(b"\x00\xff\x2f\x00")
    assert b"\x90\x40\x50" in datos and b"\xb0\x40\x7f" in datos


def test_nota_invalida():
    with pytest.raises(ValueError):
        escribir_midi(Path("/nonexistent/x.mid"), [Nota(0.0, 1.0, 130, 100)])
