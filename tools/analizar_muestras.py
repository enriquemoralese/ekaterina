"""Mide calidad técnica de muestras: ruido, afinación, brillo, ataque y decaimiento."""

import json
import re
import sys
from pathlib import Path

import numpy as np
import soundfile as sf

NOTAS = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}
ALTERACIONES = {"": 0, "#": 1, "b": -1}
EXTENSIONES = {".wav", ".flac", ".aif", ".aiff"}


def nota_a_midi(nombre: str) -> int | None:
    hallados = re.findall(r"([A-G])([#b]?)(-?\d)", nombre)
    if not hallados:
        return None
    letra, alteracion, octava = hallados[-1]
    return 12 * (int(octava) + 1) + NOTAS[letra] + ALTERACIONES[alteracion]


def redondear(x: float | None, digitos: int) -> float | None:
    if x is None or not np.isfinite(x):
        return None
    return round(float(x), digitos)


def db(x: float) -> float:
    return 20 * np.log10(max(x, 1e-12))


def rms(x: np.ndarray) -> float:
    return float(np.sqrt(np.mean(x**2))) if len(x) else 0.0


def pico_parabolico(espectro: np.ndarray, i: int) -> float:
    if i <= 0 or i >= len(espectro) - 1:
        return float(i)
    a, b, c = np.log(espectro[i - 1] + 1e-20), np.log(espectro[i] + 1e-20), np.log(espectro[i + 1] + 1e-20)
    den = a - 2 * b + c
    return i + (0.5 * (a - c) / den if den != 0 else 0.0)


def afinacion(x: np.ndarray, sr: int, midi: int, inicio_nota: int) -> tuple[float, float]:
    """Desviación en cents de la fundamental y del segundo parcial respecto a la nota nominal."""
    f0 = 440.0 * 2 ** ((midi - 69) / 12)
    inicio = inicio_nota + int(0.15 * sr)
    largo = min(len(x) - inicio, int(max(1.0, 40 / f0) * sr))
    if largo < int(0.1 * sr):
        return float("nan"), float("nan")
    seg = x[inicio : inicio + largo] * np.hanning(largo)
    n = 1 << int(np.ceil(np.log2(largo * 8)))
    esp = np.abs(np.fft.rfft(seg, n))
    res = sr / n
    out = []
    for k in (1, 2):
        lo, hi = int(f0 * k * 2 ** (-0.6 / 12) / res), int(f0 * k * 2 ** (0.6 / 12) / res)
        if hi >= len(esp) or hi <= lo:
            out.append(float("nan"))
            continue
        i = lo + int(np.argmax(esp[lo:hi]))
        f = pico_parabolico(esp, i) * res
        out.append(1200 * np.log2(f / (f0 * k)))
    return out[0], out[1]


def afinacion_parciales(x: np.ndarray, sr: int, midi: int, inicio_nota: int, parciales: int = 6) -> tuple[float, float, int]:
    """Ajusta f_k = k F sqrt(1 + B k^2) a los primeros parciales; devuelve cents del primer parcial ajustado, B y cuántos se usaron."""
    nominal = 440.0 * 2 ** ((midi - 69) / 12)
    inicio = inicio_nota + int(0.15 * sr)
    largo = min(len(x) - inicio, int(max(1.0, 40 / nominal) * sr))
    if largo < int(0.1 * sr):
        return float("nan"), float("nan"), 0
    seg = x[inicio : inicio + largo] * np.hanning(largo)
    n = 1 << int(np.ceil(np.log2(largo * 8)))
    esp = np.abs(np.fft.rfft(seg, n))
    res = sr / n
    piso = np.median(esp) * 30
    medidos: list[tuple[int, float, float]] = []
    for k in range(1, parciales + 1):
        estimado = k * nominal * np.sqrt(1 + 4e-4 * k * k) if midi < 60 else k * nominal * np.sqrt(1 + 2e-3 * k * k)
        lo = int(min(k * nominal, estimado) * 2 ** (-0.7 / 12) / res)
        hi = int(max(k * nominal, estimado) * 2 ** (0.7 / 12) / res)
        if hi >= len(esp) - 1 or k * nominal > 0.45 * sr:
            break
        i = lo + int(np.argmax(esp[lo:hi]))
        if esp[i] < piso:
            continue
        medidos.append((k, pico_parabolico(esp, i) * res, float(esp[i])))
    if not medidos:
        return float("nan"), float("nan"), 0
    ks = np.array([m[0] for m in medidos], dtype=float)
    fs_ = np.array([m[1] for m in medidos])
    pesos = np.array([m[2] for m in medidos])
    mejor = (np.inf, 0.0, 0.0)
    for b in np.concatenate([[0.0], np.geomspace(1e-6, 2e-2, 500)]):
        modelo = ks * np.sqrt(1 + b * ks * ks)
        f = np.exp(np.sum(pesos * np.log(fs_ / modelo)) / np.sum(pesos))
        error = np.sum(pesos * np.log(fs_ / (f * modelo)) ** 2)
        if error < mejor[0]:
            mejor = (error, f, b)
    _, f, b = mejor
    primer_parcial = f * np.sqrt(1 + b)
    return float(1200 * np.log2(primer_parcial / nominal)), float(b), len(medidos)


def centroide(x: np.ndarray, sr: int) -> float:
    esp = np.abs(np.fft.rfft(x * np.hanning(len(x))))
    f = np.fft.rfftfreq(len(x), 1 / sr)
    return float(np.sum(f * esp) / (np.sum(esp) + 1e-20))


def energia_banda(x: np.ndarray, sr: int, lo: float, hi: float) -> float:
    esp = np.abs(np.fft.rfft(x * np.hanning(len(x)))) ** 2
    f = np.fft.rfftfreq(len(x), 1 / sr)
    total = np.sum(esp) + 1e-20
    return float(np.sum(esp[(f >= lo) & (f < hi)]) / total)


def fase_estereo(datos: np.ndarray, sr: int, inicio: int) -> dict:
    """Pérdida al sumar a mono, correlación, desbalance y retardo entre canales en el primer segundo y medio."""
    if datos.shape[1] != 2:
        return {"perdida_mono_db": None, "correlacion_lr": None, "desbalance_lr_db": None, "retardo_lr_muestras": None}
    seg = datos[inicio + int(0.03 * sr) : inicio + int(1.5 * sr)]
    izq, der = seg[:, 0], seg[:, 1]
    potencia_media = (np.mean(izq**2) + np.mean(der**2)) / 2
    suma = np.mean(((izq + der) / 2) ** 2)
    if potencia_media <= 0 or len(seg) < 64:
        return {"perdida_mono_db": None, "correlacion_lr": None, "desbalance_lr_db": None, "retardo_lr_muestras": None}
    correlacion = float(np.sum(izq * der) / np.sqrt(np.sum(izq**2) * np.sum(der**2) + 1e-30))
    maximo = int(0.002 * sr)
    n = 1 << int(np.ceil(np.log2(2 * len(seg))))
    cruzada = np.fft.irfft(np.fft.rfft(izq, n) * np.conj(np.fft.rfft(der, n)), n)
    ventana = np.concatenate([cruzada[-maximo:], cruzada[: maximo + 1]])
    retardo = int(np.argmax(ventana)) - maximo
    return {
        "perdida_mono_db": round(10 * np.log10(suma / potencia_media + 1e-30), 1),
        "correlacion_lr": round(correlacion, 2),
        "desbalance_lr_db": round(db(rms(izq)) - db(rms(der)), 1),
        "retardo_lr_muestras": retardo,
    }


def analizar(ruta: Path) -> dict:
    try:
        info = sf.info(str(ruta))
        datos, sr = sf.read(str(ruta), always_2d=True)
    except (RuntimeError, ValueError) as error:
        return {"archivo": ruta.name, "error": str(error)}
    if len(datos) < max(int(0.05 * sr), 1):
        return {"archivo": ruta.name, "error": "archivo vacío o demasiado corto"}
    if not np.isfinite(datos).all():
        return {"archivo": ruta.name, "error": "muestras no finitas"}
    mono = datos.mean(axis=1)
    ventana = max(int(0.01 * sr), 1)
    env = np.sqrt(np.convolve(mono**2, np.ones(ventana) / ventana, mode="same"))
    if float(np.max(env)) < 1e-7:
        return {"archivo": ruta.name, "error": "silencio"}
    pico = float(np.max(np.abs(datos)))
    i_pico = int(np.argmax(env))
    umbral = np.max(env) * 10 ** (-40 / 20)
    inicio = int(np.argmax(env > umbral))
    pre = mono[: max(inicio - int(0.005 * sr), 0)]
    cola = mono[max(i_pico, len(mono) - int(0.3 * sr)) :] if len(mono) - i_pico > int(0.3 * sr) else mono[:0]
    nivel_pico_env = db(float(np.max(env)))
    t20 = np.argmax(env[i_pico:] < np.max(env) * 0.1)
    t40 = np.argmax(env[i_pico:] < np.max(env) * 0.01)
    t60 = np.argmax(env[i_pico:] < np.max(env) * 0.001)
    ataque = mono[inicio : inicio + int(0.03 * sr)]
    sosten = mono[inicio + int(0.3 * sr) : inicio + int(0.8 * sr)]
    nombre = ruta.stem
    midi = nota_a_midi(nombre)
    cents = afinacion(mono, sr, midi, inicio) if midi is not None and len(mono) - inicio > sr else (float("nan"), float("nan"))
    ajuste = afinacion_parciales(mono, sr, midi, inicio) if midi is not None and len(mono) - inicio > sr else (float("nan"), float("nan"), 0)
    lado = (datos[:, 0] - datos[:, 1]) / 2 if datos.shape[1] == 2 else np.zeros(1)
    medio = (datos[:, 0] + datos[:, 1]) / 2 if datos.shape[1] == 2 else mono
    return {
        "archivo": ruta.name,
        "sr": sr,
        "formato": info.subtype,
        "canales": info.channels,
        "duracion_s": round(len(mono) / sr, 2),
        "pico_dbfs": round(db(pico), 1),
        "dc": round(float(np.mean(mono)), 6),
        "ruido_previo_db": round(db(rms(pre)) - nivel_pico_env, 1) if len(pre) > sr * 0.01 else None,
        "ruido_cola_db": round(db(rms(cola)) - nivel_pico_env, 1) if len(cola) else None,
        "cola_db_absoluto": round(db(rms(cola)), 1) if len(cola) else None,
        "silencio_inicial_ms": round(1000 * inicio / sr, 1),
        "t_menos20_s": round(t20 / sr, 2) if t20 else None,
        "t_menos40_s": round(t40 / sr, 2) if t40 else None,
        "t_menos60_s": round(t60 / sr, 2) if t60 else None,
        "centroide_ataque_hz": round(centroide(ataque, sr)) if len(ataque) > 64 else None,
        "centroide_sosten_hz": round(centroide(sosten, sr)) if len(sosten) > 64 else None,
        "banda_2_5k_ataque": round(energia_banda(ataque, sr, 2000, 5000), 3) if len(ataque) > 64 else None,
        "aire_8k_ataque": round(energia_banda(ataque, sr, 8000, 20000), 4) if len(ataque) > 64 else None,
        "cents_f0": redondear(cents[0], 1),
        "cents_p2": redondear(cents[1], 1),
        "cents_ajuste": redondear(ajuste[0], 2),
        "inarmonicidad_b": redondear(ajuste[1], 7),
        "parciales_usados": ajuste[2],
        "ancho_lado_medio_db": round(db(rms(lado)) - db(rms(medio)), 1),
        **fase_estereo(datos, sr, inicio),
    }


def main() -> None:
    rutas = [Path(p) for p in sys.argv[1:]]
    faltantes = [str(r) for r in rutas if not r.exists()]
    if faltantes:
        sys.exit(f"rutas inexistentes: {', '.join(faltantes)}")
    archivos = sorted(
        f
        for r in rutas
        for f in ([r] if r.is_file() else r.rglob("*"))
        if f.suffix.lower() in EXTENSIONES and not f.name.startswith("._")
    )
    print(json.dumps([analizar(f) for f in archivos], ensure_ascii=False, indent=1, allow_nan=False))


if __name__ == "__main__":
    main()
