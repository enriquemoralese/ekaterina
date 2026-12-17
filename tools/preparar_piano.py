"""Prepara el piano de Accurate-Salamander: recorte, fundidos, afinación a la curva única y mapa de zonas."""

import argparse
import hashlib
import json
import re
import sys
from pathlib import Path

import numpy as np
import soundfile as sf

sys.path.insert(0, str(Path(__file__).resolve().parent))

from analizar_muestras import afinacion_parciales
from curva import curva_cents

PATRON = re.compile(r"^(\d{3})_([A-G]#?\d)v(\d{2})\.flac$")
REGION = re.compile(r"sample=\S*?(\d{3}_[A-G]#?\dv\d{2}\.flac).*?lokey=(\d+).*?lovel=(\d+)")
UMBRAL_INICIO_DB = -50.0
UMBRAL_FINAL_DB = -72.0
PREVIO_S = 0.001
FUNDIDO_ENTRADA_S = 0.001
FUNDIDO_SALIDA_MAX_S = 1.0


def envolvente_db(x: np.ndarray, sr: int) -> np.ndarray:
    ventana = max(int(0.01 * sr), 1)
    potencia = np.convolve((x**2).mean(axis=1), np.ones(ventana) / ventana, mode="same")
    return 10 * np.log10(potencia + 1e-30)


def recortar(x: np.ndarray, sr: int, max_segundos: float) -> np.ndarray:
    """Quita el silencio previo, corta la cola bajo -72 dB del pico y aplica fundidos coseno."""
    env = envolvente_db(x, sr)
    pico = float(env.max())
    inicio = max(int(np.argmax(env > pico + UMBRAL_INICIO_DB)) - int(PREVIO_S * sr), 0)
    sobre = np.nonzero(env > pico + UMBRAL_FINAL_DB)[0]
    fin = min(int(sobre[-1]) + 1, inicio + int(max_segundos * sr), len(x))
    y = x[inicio:fin].copy()
    entrada = min(int(FUNDIDO_ENTRADA_S * sr), len(y))
    y[:entrada] *= (0.5 - 0.5 * np.cos(np.linspace(0, np.pi, entrada)))[:, None]
    salida = min(int(FUNDIDO_SALIDA_MAX_S * sr), len(y) // 10)
    if salida > 0:
        y[-salida:] *= (0.5 + 0.5 * np.cos(np.linspace(0, np.pi, salida)))[:, None]
    return y


def referencia_cents(x: np.ndarray, sr: int, nota: int) -> float:
    valor, _, _ = afinacion_parciales(x.mean(axis=1), sr, nota, 0)
    if not np.isfinite(valor):
        raise ValueError(f"no se pudo medir la afinación de la nota {nota}")
    return float(valor)


def velocidades_minimas(sfz: Path) -> dict[str, int]:
    """Velocidad mínima de cada archivo en su propia tecla, según el SFZ original."""
    minimas: dict[str, int] = {}
    for linea in sfz.read_text(errors="replace").splitlines():
        m = REGION.search(linea)
        if m and int(m.group(1)[:3]) == int(m.group(2)):
            minimas[m.group(1)] = int(m.group(3))
    return minimas


def rangos_velocidad(capas: list[int], minimas: list[int]) -> list[tuple[int, int]]:
    """Reparte 1..127 entre las capas elegidas usando el inicio original de cada una."""
    inicios = [1] + minimas[1:]
    return [(inicios[i], (inicios[i + 1] - 1) if i + 1 < len(capas) else 127) for i in range(len(capas))]


def rangos_notas(raices: list[int]) -> list[tuple[int, int]]:
    rangos = []
    for i, r in enumerate(raices):
        bajo = raices[i - 1] + (r - raices[i - 1]) // 2 + 1 if i > 0 else max(r - 1, 0)
        alto = r + (raices[i + 1] - r) // 2 if i + 1 < len(raices) else min(r + 1, 127)
        rangos.append((bajo, alto))
    return rangos


def max_segundos(nota: int) -> float:
    return 12.0 if nota < 48 else 9.0 if nota < 72 else 6.0


def main() -> None:
    p = argparse.ArgumentParser()
    p.add_argument("--origen", type=Path, required=True)
    p.add_argument("--sfz", type=Path, required=True)
    p.add_argument("--destino", type=Path, required=True)
    p.add_argument("--capas", default="1,3,5,7,9,11,13,16")
    p.add_argument("--solo-estimar", action="store_true")
    a = p.parse_args()

    capas = [int(c) for c in a.capas.split(",")]
    if capas != sorted(set(capas)) or not all(1 <= c <= 16 for c in capas):
        sys.exit("capas inválidas: deben ser números del 1 al 16, sin repetir y en orden")
    archivos: dict[tuple[int, int], Path] = {}
    for f in a.origen.iterdir():
        m = PATRON.match(f.name)
        if m:
            archivos[(int(m.group(1)), int(m.group(3)))] = f
    raices = sorted({n for n, _ in archivos})
    minimas = velocidades_minimas(a.sfz)
    zonas, total_bytes = [], 0
    if not a.solo_estimar:
        a.destino.mkdir(parents=True, exist_ok=True)

    for raiz, (bajo, alto) in zip(raices, rangos_notas(raices), strict=True):
        faltan = [c for c in capas if (raiz, c) not in archivos]
        if faltan:
            sys.exit(f"faltan capas {faltan} de la nota {raiz}")
        vel_min = [minimas.get(archivos[(raiz, c)].name, 1) for c in capas]
        for capa, (vmin, vmax) in zip(capas, rangos_velocidad(capas, vel_min), strict=True):
            x, sr = sf.read(archivos[(raiz, capa)], always_2d=True)
            y = recortar(x, sr, max_segundos(raiz))
            total_bytes += y.size * 4
            if a.solo_estimar:
                continue
            medido = referencia_cents(y, sr, raiz)
            nombre = f"{raiz:03d}_v{capa:02d}.flac"
            sf.write(a.destino / nombre, y.astype(np.float32), sr, subtype="PCM_24")
            contenido = (a.destino / nombre).read_bytes()
            zonas.append({
                "bytes": len(contenido), "sha256": hashlib.sha256(contenido).hexdigest(),
                "archivo": nombre, "raiz": raiz, "notaMin": bajo, "notaMax": alto, "velMin": vmin, "velMax": vmax,
                "cents": round(curva_cents(raiz) - medido, 2), "gananciaDb": 0.0,
                "medidoCents": round(medido, 2), "segundos": round(len(y) / sr, 2),
                "origen": archivos[(raiz, capa)].name,
            })

    print(json.dumps({"zonas": len(raices) * len(capas), "ram_mb": round(total_bytes / 1e6, 1)}))
    if not a.solo_estimar:
        mapa = {"nombre": "Piano Fase 1", "fuente": "Accurate-Salamander V6.3 (CC BY 3.0)", "zonas": zonas}
        (a.destino / "mapa.json").write_text(json.dumps(mapa, indent=1, ensure_ascii=False))


if __name__ == "__main__":
    main()
