"""Gates medibles de la sección 10 del brief sobre renders reales del motor."""

import argparse
import json
import subprocess
import sys
from pathlib import Path

import numpy as np
import soundfile as sf
from scipy.signal import butter, resample_poly, sosfilt

sys.path.insert(0, str(Path(__file__).resolve().parent))

from analizar_muestras import afinacion_parciales
from curva import curva_cents
from midi_kit import Nota, escribir_midi

SEPARACION = 3.0


def render(binario: Path, preset: Path, muestras: Path, midi: Path, salida: Path, fs: int, bloque: int = 256) -> dict:
    resultado = subprocess.run(
        [str(binario), "--preset", str(preset), "--midi", str(midi), "--salida", str(salida),
         "--muestras", str(muestras), "--fs", str(fs), "--bloque", str(bloque)],
        capture_output=True, text=True, check=True,
    )
    return json.loads(resultado.stdout.strip().splitlines()[-1])


def referencia_cents(x: np.ndarray, fs: int, nota: int) -> float:
    valor, _, _ = afinacion_parciales(x, fs, nota, 0)
    return float(valor)


def pico_real_dbtp(datos: np.ndarray) -> float:
    sobre = resample_poly(datos, 4, 1, axis=0)
    return float(20 * np.log10(np.max(np.abs(sobre)) + 1e-12))


def perdida_mono_graves(x: np.ndarray, fs: int) -> float:
    sos = butter(4, 250, "low", fs=fs, output="sos")
    izq, der = sosfilt(sos, x[:, 0]), sosfilt(sos, x[:, 1])
    estereo = (np.mean(izq**2) + np.mean(der**2)) / 2
    mono = np.mean(((izq + der) / 2) ** 2)
    return float(10 * np.log10(mono / (estereo + 1e-30) + 1e-30))


def main() -> None:
    p = argparse.ArgumentParser()
    p.add_argument("--render", type=Path, required=True)
    p.add_argument("--preset", type=Path, required=True)
    p.add_argument("--muestras", type=Path, required=True)
    p.add_argument("--salida", type=Path, required=True)
    a = p.parse_args()
    a.salida.mkdir(parents=True, exist_ok=True)

    barrido = [Nota(i * SEPARACION, 1.5, n, 50) for i, n in enumerate(range(21, 109))]
    escribir_midi(a.salida / "barrido.mid", barrido)
    acordes = [
        Nota(i * 4.0, 3.8, base + intervalo, 100)
        for i, base in enumerate([45, 41, 48, 43])
        for intervalo in (0, 7, 12, 15, 19, 22, 24, 27)
    ]
    escribir_midi(a.salida / "acordes.mid", acordes, [(0.0, 64, 127), (15.9, 64, 0)])
    pocas = [Nota(i * SEPARACION, 1.5, n, 70) for i, n in enumerate((33, 45, 60, 84, 100))]
    escribir_midi(a.salida / "pocas.mid", pocas)

    resultados: dict = {}
    info = render(a.render, a.preset, a.muestras, a.salida / "barrido.mid", a.salida / "barrido.wav", 48000)
    x, fs = sf.read(a.salida / "barrido.wav", always_2d=True)
    errores, perdidas = {}, {}
    for i, n in enumerate(range(21, 109)):
        tramo = x[int(i * SEPARACION * fs) : int((i * SEPARACION + 1.5) * fs)]
        errores[n] = round(referencia_cents(tramo.mean(axis=1), fs, n) - curva_cents(n), 2)
        if n < 48:
            perdidas[n] = round(perdida_mono_graves(tramo, fs), 1)
    peor = max(errores, key=lambda k: abs(errores[k]))
    resultados["afinacion"] = {"peor_nota": peor, "peor_error_cents": errores[peor], "errores": errores}
    peor_mono = min(perdidas, key=perdidas.get)
    resultados["mono_graves"] = {"peor_nota": peor_mono, "perdida_db": perdidas[peor_mono], "por_nota": perdidas}
    resultados["ram_muestras_mb"] = info["ram_muestras_mb"]
    resultados["segundos_carga"] = info["segundos_carga"]

    info = render(a.render, a.preset, a.muestras, a.salida / "acordes.mid", a.salida / "acordes.wav", 48000, 256)
    y, _ = sf.read(a.salida / "acordes.wav", always_2d=True)
    resultados["cpu_acordes_8_notas"] = info["carga_cpu_1_nucleo"]
    resultados["pico_real_dbtp"] = round(pico_real_dbtp(y), 2)
    resultados["dc"] = float(np.max(np.abs(y.mean(axis=0))))

    por_frecuencia = {}
    for fs_prueba in (44100, 48000, 96000):
        render(a.render, a.preset, a.muestras, a.salida / "pocas.mid", a.salida / f"pocas_{fs_prueba}.wav", fs_prueba)
        z, fz = sf.read(a.salida / f"pocas_{fs_prueba}.wav", always_2d=True)
        errores_fs = []
        for i, n in enumerate((33, 45, 60, 84, 100)):
            tramo = z[int(i * SEPARACION * fz) : int((i * SEPARACION + 1.5) * fz)].mean(axis=1)
            errores_fs.append(abs(referencia_cents(tramo, fz, n) - curva_cents(n)))
        por_frecuencia[fs_prueba] = round(max(errores_fs), 2)
    resultados["afinacion_por_frecuencia"] = por_frecuencia

    escalera = [Nota(i * 1.0, 0.8, 60, v) for i, v in enumerate(range(1, 128, 2))]
    escribir_midi(a.salida / "velocidades.mid", escalera)
    render(a.render, a.preset, a.muestras, a.salida / "velocidades.mid", a.salida / "velocidades.wav", 48000)
    v, fv = sf.read(a.salida / "velocidades.wav", always_2d=True)
    niveles, brillos = [], []
    for i in range(len(escalera)):
        tramo = v[int(i * fv) : int((i + 0.3) * fv)].mean(axis=1)
        niveles.append(10 * np.log10(np.mean(tramo**2) + 1e-30))
        espectro = np.abs(np.fft.rfft(tramo * np.hanning(len(tramo))))
        frecuencias = np.fft.rfftfreq(len(tramo), 1 / fv)
        brillos.append(float(np.sum(frecuencias * espectro) / (np.sum(espectro) + 1e-30)))
    saltos_nivel = np.abs(np.diff(niveles))
    saltos_brillo = np.abs(np.diff(np.log2(brillos))) * 12
    resultados["velocidad"] = {
        "salto_nivel_max_db": round(float(saltos_nivel.max()), 2),
        "salto_brillo_max_semitonos": round(float(saltos_brillo.max()), 2),
        "rango_dinamico_db": round(float(niveles[-1] - niveles[0]), 1),
        "brillo_hz_suave_fuerte": [round(brillos[0]), round(brillos[-1])],
    }

    agudas = [Nota(i * 2.0, 1.5, n, 110) for i, n in enumerate((96, 100, 104, 107, 108))]
    escribir_midi(a.salida / "agudas.mid", agudas)
    render(a.render, a.preset, a.muestras, a.salida / "agudas.mid", a.salida / "agudas_44100.wav", 44100)
    render(a.render, a.preset, a.muestras, a.salida / "agudas.mid", a.salida / "agudas_96000.wav", 96000)
    baja, _ = sf.read(a.salida / "agudas_44100.wav", always_2d=True)
    alta, _ = sf.read(a.salida / "agudas_96000.wav", always_2d=True)
    referencia = resample_poly(alta, 147, 320, axis=0)
    n = min(len(baja), len(referencia))
    sos = butter(8, 18000, "low", fs=44100, output="sos")
    error = sosfilt(sos, baja[:n] - referencia[:n], axis=0)
    resultados["aliasing_db_bajo_senal"] = round(float(10 * np.log10(np.mean(error**2) / np.mean(baja[:n] ** 2))), 1)

    (a.salida / "gates.json").write_text(json.dumps(resultados, indent=1, ensure_ascii=False))
    print(json.dumps({k: v for k, v in resultados.items() if k not in ("afinacion", "mono_graves")} | {
        "afinacion_peor": [resultados["afinacion"]["peor_nota"], resultados["afinacion"]["peor_error_cents"]],
        "mono_graves_peor": [resultados["mono_graves"]["peor_nota"], resultados["mono_graves"]["perdida_db"]],
    }, ensure_ascii=False))


if __name__ == "__main__":
    main()
