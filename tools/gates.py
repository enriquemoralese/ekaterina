"""Measurable quality gates, run on real renders of the engine."""

import argparse
import json
import subprocess
import sys
from pathlib import Path

import numpy as np
import soundfile as sf
from scipy.signal import butter, resample_poly, sosfilt

sys.path.insert(0, str(Path(__file__).resolve().parent))

from analyze_samples import partial_fit_tuning
from midi_kit import Note, write_midi
from tuning_curve import curve_cents

SPACING = 3.0
MONO_LOSS_LIMIT_DB = 3.0


def render(binary: Path, preset: Path, samples: Path, midi: Path, out: Path, rate: int, block: int = 256, dry: bool = False) -> dict:
    command = [str(binary), "--preset", str(preset), "--midi", str(midi), "--out", str(out), "--samples", str(samples),
               "--rate", str(rate), "--block", str(block)]
    if dry:
        command.append("--dry")
    result = subprocess.run(command, capture_output=True, text=True, check=True)
    return json.loads(result.stdout.strip().splitlines()[-1])


def tuning_error(x: np.ndarray, rate: int, note: int) -> float:
    value, _, _ = partial_fit_tuning(x, rate, note, 0)
    return float(value) - curve_cents(note)


def true_peak_dbtp(data: np.ndarray) -> float:
    return float(20 * np.log10(np.max(np.abs(resample_poly(data, 4, 1, axis=0))) + 1e-12))


def mono_loss_db(x: np.ndarray, rate: int, lowpass_hz: float | None = None) -> float:
    if lowpass_hz is not None:
        sos = butter(4, lowpass_hz, "low", fs=rate, output="sos")
        x = sosfilt(sos, x, axis=0)
    stereo = (np.mean(x[:, 0] ** 2) + np.mean(x[:, 1] ** 2)) / 2
    mono = np.mean(((x[:, 0] + x[:, 1]) / 2) ** 2)
    return float(10 * np.log10(mono / (stereo + 1e-30) + 1e-30))


def aliasing_db(low_rate: np.ndarray, reference: np.ndarray, window: int = 8192, floor_db: float = -70.0, guard_bins: int = 4) -> float:
    """Energy of a 44.1 kHz render that sits outside every partial of a 96 kHz reference, relative to the whole signal.

    Differences in filter shape only change the level of partials that are already there, so they are not counted.
    """
    n = min(len(low_rate), len(reference))
    low = low_rate[:n].reshape(n, -1).mean(axis=1)
    ref = reference[:n].reshape(n, -1).mean(axis=1)
    taper = np.hanning(window)
    alias, total = 0.0, 0.0
    for start in range(0, n - window, window // 2):
        p_low = np.abs(np.fft.rfft(low[start : start + window] * taper)) ** 2
        p_ref = np.abs(np.fft.rfft(ref[start : start + window] * taper)) ** 2
        total += float(p_low.sum())
        if p_ref.max() <= 0:
            alias += float(p_low.sum())
            continue
        present = p_ref > p_ref.max() * 10 ** (floor_db / 10)
        mask = np.convolve(present, np.ones(2 * guard_bins + 1), mode="same") > 0
        alias += float(np.maximum(p_low[~mask] - p_ref[~mask], 0.0).sum())
    return float(10 * np.log10(alias / total + 1e-30)) if total > 0 else float("-inf")


def rate_difference_db(low_rate: np.ndarray, reference: np.ndarray, sr: int, below_hz: float) -> float:
    """Waveform difference between two sample rates below a frequency: catches timing, tuning and level errors, not aliasing."""
    n = min(len(low_rate), len(reference))
    sos = butter(8, below_hz, "low", fs=sr, output="sos")
    a = sosfilt(sos, low_rate[:n], axis=0)
    b = sosfilt(sos, reference[:n], axis=0)
    return float(10 * np.log10(np.mean((a - b) ** 2) / (np.mean(a**2) + 1e-30) + 1e-30))


def main() -> None:
    p = argparse.ArgumentParser()
    p.add_argument("--render", type=Path, required=True)
    p.add_argument("--preset", type=Path, required=True)
    p.add_argument("--samples", type=Path, required=True)
    p.add_argument("--out", type=Path, required=True)
    a = p.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)

    centred = json.loads(a.preset.read_text())
    for section, settings in {"halo": ("detuneCents",), "glass": ("detuneCents",), "bell": ("detuneCents", "driftCents"), "pad": ("detuneCents", "driftCents")}.items():
        centred.setdefault("patch", {}).setdefault(section, {}).update(dict.fromkeys(settings, 0))
    centred_preset = a.out / "centred_preset.json"
    centred_preset.write_text(json.dumps(centred))

    def run(name: str, rate: int = 48000, dry: bool = False, preset: Path | None = None) -> tuple[dict, np.ndarray, int]:
        info = render(a.render, preset or a.preset, a.samples, a.out / f"{name}.mid", a.out / f"{name}_{rate}.wav", rate, dry=dry)
        x, r = sf.read(a.out / f"{name}_{rate}.wav", always_2d=True)
        return info, x, r

    sweep = [Note(i * SPACING, 1.5, n, 50) for i, n in enumerate(range(21, 109))]
    write_midi(a.out / "sweep.mid", sweep)
    chords = [Note(i * 4.0, 3.8, base + interval, 100) for i, base in enumerate([45, 41, 48, 43]) for interval in (0, 7, 12, 15, 19, 22, 24, 27)]
    write_midi(a.out / "chords.mid", chords, [(0.0, 64, 127), (15.9, 64, 0)])
    few = [Note(i * SPACING, 1.5, n, 70) for i, n in enumerate((33, 45, 60, 84, 100))]
    write_midi(a.out / "few.mid", few)
    write_midi(a.out / "silence.mid", [Note(0.0, 0.2, 60, 80), Note(29.0, 0.2, 60, 1)])

    results: dict = {}
    info, x, rate = run("sweep", dry=True)
    _, centred_sweep, _ = run("sweep", dry=True, preset=centred_preset)
    errors, losses, per_ear = {}, {}, {}
    for i, n in enumerate(range(21, 109)):
        segment = x[int(i * SPACING * rate) : int((i * SPACING + 1.5) * rate)]
        centred_segment = centred_sweep[int(i * SPACING * rate) : int((i * SPACING + 1.5) * rate)]
        errors[n] = round(tuning_error(centred_segment.mean(axis=1), rate, n), 2)
        per_ear[n] = round(max(tuning_error(segment[:, c], rate, n) for c in (0, 1)), 2), round(min(tuning_error(segment[:, c], rate, n) for c in (0, 1)), 2)
        losses[n] = round(mono_loss_db(segment, rate), 2)
    worst = max(errors, key=lambda k: abs(errors[k]))
    results["tuning"] = {"measured_on": "mid, detuned pairs centred, drift off", "worst_note": worst, "worst_error_cents": errors[worst], "errors": errors}
    ear = max(per_ear, key=lambda k: max(abs(v) for v in per_ear[k]))
    results["tuning_single_channel_worst"] = [ear, max(per_ear[ear], key=abs)]
    worst_mono = min(losses, key=losses.get)
    results["mono_loss"] = {"worst_note": worst_mono, "loss_db": losses[worst_mono], "pass": losses[worst_mono] >= -MONO_LOSS_LIMIT_DB, "per_note": losses}
    results["ram_samples_mb"] = info["ram_samples_mb"]
    results["load_seconds"] = info["load_seconds"]

    info, y, _ = run("chords")
    results["cpu_chords_8_notes_percent"] = round(100 * info["cpu_one_core"], 2)
    results["true_peak_dbtp"] = round(true_peak_dbtp(y), 2)
    results["dc"] = float(np.max(np.abs(y.mean(axis=0))))
    info, _, _ = run("silence")
    results["cpu_silence_percent"] = round(100 * info["cpu_silence_one_core"], 4)

    per_rate = {}
    for test_rate in (44100, 48000, 96000):
        _, z, rz = run("few", test_rate, dry=True, preset=centred_preset)
        per_rate[test_rate] = round(max(abs(tuning_error(z[int(i * SPACING * rz) : int((i * SPACING + 1.5) * rz)].mean(axis=1), rz, n))
                                        for i, n in enumerate((33, 45, 60, 84, 100))), 2)
    results["tuning_per_rate"] = per_rate

    ladder = [Note(i * 1.0, 0.8, 60, v) for i, v in enumerate(range(1, 128, 2))]
    write_midi(a.out / "velocities.mid", ladder)
    _, v, rv = run("velocities", dry=True)
    levels, brightness = [], []
    for i in range(len(ladder)):
        segment = v[int(i * rv) : int((i + 0.3) * rv)].mean(axis=1)
        levels.append(10 * np.log10(np.mean(segment**2) + 1e-30))
        spectrum = np.abs(np.fft.rfft(segment * np.hanning(len(segment))))
        freqs = np.fft.rfftfreq(len(segment), 1 / rv)
        brightness.append(float(np.sum(freqs * spectrum) / (np.sum(spectrum) + 1e-30)))
    results["velocity"] = {
        "max_level_step_db": round(float(np.abs(np.diff(levels)).max()), 2),
        "max_brightness_step_semitones": round(float((np.abs(np.diff(np.log2(brightness))) * 12).max()), 2),
        "dynamic_range_db": round(float(levels[-1] - levels[0]), 1),
    }

    high = [Note(i * 2.0, 1.5, n, 110) for i, n in enumerate((96, 100, 104, 107, 108))]
    write_midi(a.out / "high.mid", high)
    noiseless = json.loads(a.preset.read_text())
    patch = noiseless.setdefault("patch", {})
    patch.setdefault("air", {})["gainDb"] = -96
    patch.setdefault("body", {})["hammer"] = 0
    noiseless_preset = a.out / "noiseless_preset.json"
    noiseless_preset.write_text(json.dumps(noiseless))
    rendered = []
    for test_rate in (44100, 96000):
        render(a.render, noiseless_preset, a.samples, a.out / "high.mid", a.out / f"high_{test_rate}.wav", test_rate, dry=True)
        rendered.append(sf.read(a.out / f"high_{test_rate}.wav", always_2d=True)[0])
    low_rate, high_rate = rendered
    reference = resample_poly(high_rate, 147, 320, axis=0)
    results["aliasing_db"] = round(aliasing_db(low_rate, reference), 1)
    results["rate_difference_db_below_10k"] = round(rate_difference_db(low_rate, reference, 44100, 10000.0), 1)

    (a.out / "gates.json").write_text(json.dumps(results, indent=1))
    summary = {k: v for k, v in results.items() if k not in ("tuning", "mono_loss")}
    summary["tuning_worst"] = [results["tuning"]["worst_note"], results["tuning"]["worst_error_cents"]]
    summary["mono_loss_worst"] = [results["mono_loss"]["worst_note"], results["mono_loss"]["loss_db"], results["mono_loss"]["pass"]]
    print(json.dumps(summary))


if __name__ == "__main__":
    main()
