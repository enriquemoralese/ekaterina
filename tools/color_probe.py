"""Measures the degrade and amp effects against the bar in docs/EFFECTS.md: aliasing, content above the lowered rate, harmonics, loudness and CPU."""

import argparse
import json
import subprocess
import tempfile
from pathlib import Path

import numpy as np
import soundfile as sf
from scipy.signal.windows import blackmanharris

ROOT = Path(__file__).resolve().parent.parent
RENDERER = ROOT / "build" / "render" / "ekaterina_render_artefacts" / "Release" / "ekaterina_render"
RATE = 48000
FFT = 32768
SWEEP_HZ = (1013, 2087, 3163, 4517, 6311, 8017, 10007, 12503, 15013, 18013)


def run(patch: dict, audio: np.ndarray, folder: Path, renderer: Path = RENDERER) -> tuple[np.ndarray, dict]:
    """Process mono audio through the effects of a patch and return the left channel and the renderer report."""
    preset = folder / "probe.json"
    preset.write_text(json.dumps({"name": "Probe", "patch": {"sample": {"enabled": 0}, **patch}}))
    source = folder / "in.wav"
    out = folder / "out.wav"
    sf.write(source, np.stack([audio, audio], axis=1), RATE, subtype="FLOAT")
    done = subprocess.run(
        [str(renderer), "--preset", str(preset), "--color-input", str(source), "--out", str(out), "--rate", str(RATE)],
        check=True,
        capture_output=True,
        text=True,
    )
    processed, _ = sf.read(out, dtype="float64", always_2d=True)
    return processed[:, 0], json.loads(done.stdout.strip().splitlines()[-1])


def sine(hz: float, level_db: float, seconds: float = 1.2) -> np.ndarray:
    """A sine at a level in dBFS peak."""
    t = np.arange(int(seconds * RATE)) / RATE
    return 10 ** (level_db / 20) * np.sin(2 * np.pi * hz * t)


def spectrum_db(signal: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """Power spectrum in dB of the last FFT-length stretch, Blackman-Harris windowed."""
    piece = signal[-FFT:]
    window = blackmanharris(FFT)
    power = np.abs(np.fft.rfft(piece * window)) ** 2 / (window.sum() ** 2 / 4)
    return np.fft.rfftfreq(FFT, 1 / RATE), 10 * np.log10(power + 1e-30)


def worst_alias_db(signal: np.ndarray, hz: float) -> float:
    """Strongest component that is not the fundamental, a harmonic below Nyquist or DC, relative to the fundamental."""
    freqs, level = spectrum_db(signal)
    keep = np.ones_like(level, dtype=bool)
    width = 8 * RATE / FFT
    keep &= freqs > 20
    for k in range(1, int((RATE / 2) // hz) + 1):
        keep &= np.abs(freqs - k * hz) > width
    fundamental = level[np.argmin(np.abs(freqs - hz))]
    return float(level[keep].max() - fundamental)


def harmonics_db(signal: np.ndarray, hz: float, count: int = 9) -> list[float]:
    """Level of harmonics 2 to count relative to the fundamental."""
    freqs, level = spectrum_db(signal)
    fundamental = level[np.argmin(np.abs(freqs - hz))]
    return [round(float(level[np.argmin(np.abs(freqs - k * hz))] - fundamental), 1) for k in range(2, count + 1)]


def above_rate_db(patch: dict, rate_hz: float, folder: Path, renderer: Path = RENDERER) -> float:
    """Average level above half the lowered rate, relative to the average level below 0.35 of it, on white noise."""
    rng = np.random.default_rng(7)
    noise = 0.25 * rng.standard_normal(int(2.0 * RATE))
    out, _ = run(patch, noise, folder, renderer)
    freqs, level = spectrum_db(out)
    passband = level[(freqs > 50) & (freqs < 0.35 * rate_hz)].mean()
    stop = level[(freqs > 0.5 * rate_hz) & (freqs < 0.49 * RATE)].max()
    return float(stop - passband)


def measure(renderer: Path = RENDERER) -> dict:
    """Every measurement the bar asks for, on the worst-case settings."""
    hot_amp = {"amp": {"on": 1, "preDb": 24, "driveDb": 24, "sag": 0.3, "cabinet": 0}}
    hot_degrade = {"degrade": {"driveDb": 24}}
    report = {}
    with tempfile.TemporaryDirectory() as name:
        folder = Path(name)
        for label, patch in (("amp_full_drive", hot_amp), ("degrade_full_drive", hot_degrade)):
            worst = max(worst_alias_db(run(patch, sine(hz, -3), folder, renderer)[0], hz) for hz in SWEEP_HZ)
            report[f"{label}_worst_alias_db"] = round(worst, 1)
        for rate in (4400.0, 11025.0):
            patch = {"degrade": {"rateHz": rate, "smooth": 1}}
            report[f"degrade_{int(rate)}_above_rate_db"] = round(above_rate_db(patch, rate, folder, renderer), 1)
        moderate = {"amp": {"on": 1, "preDb": 9, "driveDb": 9, "cabinet": 0}}
        report["amp_moderate_harmonics_db"] = harmonics_db(run(moderate, sine(220, -12), folder, renderer)[0], 220)
        _, info = run({"amp": {"on": 1}}, sine(440, -18, 4.0), folder, renderer)
        report["amp_default_makeup_db"] = round(info["amp_makeup_db"], 2)
        report["amp_cpu_one_core"] = round(info["cpu_one_core"], 5)
        _, info = run({"degrade": {"rateHz": 4400, "smooth": 0.6, "bits": 12, "driveDb": 6, "noise": 0.1}}, sine(440, -18, 4.0), folder, renderer)
        report["degrade_cpu_one_core"] = round(info["cpu_one_core"], 5)
        silent, _ = run({"degrade": {"rateHz": 4400, "smooth": 0.6, "bits": 8, "noise": 0.5}}, np.zeros(RATE), folder, renderer)
        report["degrade_silence_peak"] = float(np.max(np.abs(silent)))
    return report


def main() -> int:
    """Print the measurements as JSON."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--render", type=Path, default=RENDERER)
    args = parser.parse_args()
    print(json.dumps(measure(args.render), indent=1))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
