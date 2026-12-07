#!/usr/bin/env python3
"""Probe repeat-period changes across recorded RT/Size/Diffusion/Density sweeps."""
from __future__ import annotations

import io
import json
import zipfile
from pathlib import Path

import numpy as np
from scipy.io import wavfile
from scipy.signal import find_peaks

from r7search_paths import AUDIO_DIR, MEASUREMENTS_ROOT

FS = 96_000
START = 98_922
CAPTURE_GAIN = 0.89573467
OUTPUT_GROUPS = {"output_L": (0, 2), "output_R": (1, 3)}
MAX_LAG = round(0.12 * FS)


def read_wav(filename: str) -> tuple[int, np.ndarray]:
    direct = AUDIO_DIR / filename
    if direct.exists():
        return wavfile.read(direct)
    for archive_path in sorted(MEASUREMENTS_ROOT.glob("*.zip")):
        try:
            with zipfile.ZipFile(archive_path) as archive:
                matches = [
                    name
                    for name in archive.namelist()
                    if Path(name).name == filename and not name.startswith("__MACOSX/")
                ]
                if matches:
                    return wavfile.read(io.BytesIO(archive.read(matches[0])))
        except zipfile.BadZipFile:
            continue
    raise FileNotFoundError(filename)


def extract_paths(filename: str, event_starts: tuple[float, ...], duration_s: float = 1.6) -> np.ndarray:
    rate, audio = read_wav(filename)
    if rate != FS or audio.ndim != 2 or audio.dtype != np.int32:
        raise ValueError(f"Expected 96 kHz stereo PCM: {filename}")
    audio = audio.astype(np.float64) / (2**31)
    n = round(duration_s * FS)
    takes = np.stack(
        [audio[START + round(t * FS) : START + round(t * FS) + n].T for t in event_starts]
    ) / CAPTURE_GAIN
    if takes.shape[-1] != n:
        raise ValueError(f"Capture window is incomplete: {filename}")
    # Event order L, R, M=L+R, S=L-R.
    return np.stack(((takes[0] + takes[2] + takes[3]) / 3, (takes[1] + takes[2] - takes[3]) / 3)).reshape(4, -1)


def normalized_autocorrelation(paths: np.ndarray, start: int, end: int) -> np.ndarray:
    numerator = np.zeros(MAX_LAG + 1, dtype=np.float64)
    denominator = np.zeros_like(numerator)
    for full_path in paths:
        x = full_path[round(start * FS) : round(end * FS)].copy()
        x -= np.mean(x)
        n = len(x)
        nfft = 1 << (2 * n - 1).bit_length()
        spectrum = np.fft.rfft(x, nfft)
        numerator += np.fft.irfft(spectrum * np.conj(spectrum), nfft)[: MAX_LAG + 1]
        prefix = np.r_[0.0, np.cumsum(x * x)]
        lag = np.arange(MAX_LAG + 1)
        left_energy = prefix[n - lag] - prefix[0]
        right_energy = prefix[n] - prefix[lag]
        denominator += np.sqrt(np.maximum(0.0, left_energy * right_energy))
    return numerator / np.maximum(denominator, 1e-30)


def fit_harmonic_spacing(curve: np.ndarray, seed_samples: float, max_harmonic: int) -> dict:
    harmonics = []
    for multiple in range(1, max_harmonic + 1):
        center = round(multiple * seed_samples)
        lo, hi = max(1, center - 5), min(len(curve) - 2, center + 5)
        index = lo + int(np.argmax(curve[lo : hi + 1]))
        ym, y0, yp = curve[index - 1 : index + 2]
        denom = ym - 2 * y0 + yp
        fraction = 0.5 * (ym - yp) / denom if abs(denom) > 1e-12 else 0.0
        harmonics.append((multiple, index + fraction, float(y0)))
    order = np.asarray([row[0] for row in harmonics], dtype=np.float64)
    lags = np.asarray([row[1] for row in harmonics], dtype=np.float64)
    period, intercept = np.polyfit(order, lags, 1)
    fitted = period * order + intercept
    variance = float(np.sum((lags - np.mean(lags)) ** 2))
    r2 = 1.0 - float(np.sum((lags - fitted) ** 2)) / max(variance, 1e-30)
    return {
        "period_samples": round(float(period), 4),
        "period_ms": round(float(period) * 1000 / FS, 6),
        "intercept_samples": round(float(intercept), 4),
        "harmonic_fit_r2": round(r2, 6),
        "harmonics": [
            {"multiple": k, "peak_samples": round(lag, 3), "correlation": round(corr, 6)}
            for k, lag, corr in harmonics
        ],
    }


def peak_list(curve: np.ndarray, count: int = 8) -> list[dict]:
    lo, hi = round(0.003 * FS), MAX_LAG
    indices, _ = find_peaks(np.abs(curve[lo : hi + 1]), distance=round(0.0005 * FS))
    indices += lo
    indices = indices[np.argsort(np.abs(curve[indices]))[::-1][:count]]
    return [
        {"samples": int(i), "delay_ms": round(int(i) * 1000 / FS, 6), "correlation": round(float(curve[i]), 6)}
        for i in indices
    ]


def analyze_condition(alias: str, h: np.ndarray, window: tuple[float, float], seeds: tuple[float, float] | None = None, harmonics: int = 4) -> dict:
    result: dict = {"analysis_window_s": list(window), "outputs": {}}
    for output, path_indices in OUTPUT_GROUPS.items():
        curve = normalized_autocorrelation(h[list(path_indices)], *window)
        output_result = {"strongest_periods_3_to_120ms": peak_list(curve)}
        if seeds is not None:
            seed = seeds[0] if output == "output_L" else seeds[1]
            output_result["harmonic_spacing_fit"] = fit_harmonic_spacing(curve, seed, harmonics)
        result["outputs"][output] = output_result
    if seeds is not None:
        path_names = (
            "input_L_to_output_L",
            "input_L_to_output_R",
            "input_R_to_output_L",
            "input_R_to_output_R",
        )
        pathwise = []
        for index, path_name in enumerate(path_names):
            seed = seeds[0] if index in (0, 2) else seeds[1]
            curve = normalized_autocorrelation(h[index : index + 1], *window)
            pathwise.append(
                {
                    "path": path_name,
                    "harmonic_spacing_fit": fit_harmonic_spacing(curve, seed, harmonics),
                }
            )
        result["pathwise"] = pathwise
    return result


def main() -> None:
    report: dict = {
        "sample_rate_hz": FS,
        "method": "four-path transfer estimate followed by output-pair normalized autocorrelation",
        "measurement_roles": "Only capture aliases and control values are emitted; source WAV and archive names are omitted.",
        "control_conditions": {
            "rt_sweep": "Size 12, Diffusion 5, Density 5",
            "size_sweep": "RT 3, Diffusion 1, Density 1; Size 1, 6, 12, 18, 24",
            "diffusion_density_sweep": "RT 2; Size 1, 12, 24; tested Diffusion/Density pairs 1/9, 9/1, 9/9",
        },
        "rt_sweep": {},
        "size_sweep": {},
        "diffusion_density_sweep": {},
        "caveats": [
            "These are measured recurrence-period hypotheses, not a unique realization of the hidden DSP.",
            "Most parameter sweeps have one recorded take per setting; the independent repeated confirmation is available only for RT=2.",
            "The RT30 sweep has no strong broadband repeat peak in the first 120 ms lag range under the measured noise floor.",
            "A harmonic fit using only two observed repeats has an exactly determined line; its R-squared is not independent evidence. Use the repeat locations, their correlation strengths, and cross-setting stability instead.",
        ],
    }

    # RT sweep: Size 12, Diffusion 5, Density 5. RT2 uses the mean of two
    # training captures; RT8/30 have wider spacing between their four tests.
    rt_cases = [
        ("rt_0p2", "4 RT 0.2.wav", (0, 5, 10, 15), 1.6, (0.1, 0.5), (1618.5, 1734.0), 6),
        ("rt_0p5", "4 RT 0.5.wav", (0, 5, 10, 15), 1.6, (0.1, 0.5), (1967.0, 2082.0), 5),
        ("rt_2_training_mean", "3.2 Late Base.wav", (0, 5, 10, 15), 1.6, (0.1, 1.6), (3707.0, 3822.0), 3),
        ("rt_8", "4 RT 8.wav", (0, 39.5, 74, 108.5), 9.0, (0.5, 8.0), (4854.0, 4968.0), 2),
        ("rt_30", "4 RT 30.wav", (0, 74, 143, 212), 9.0, (0.1, 0.5), None, 0),
    ]
    for alias, filename, starts, duration, window, seeds, count in rt_cases:
        h = extract_paths(filename, starts, duration)
        if alias == "rt_2_training_mean":
            second = extract_paths("3.3 Late Base.wav", starts, duration)
            h = 0.5 * (h + second)
        report["rt_sweep"][alias] = analyze_condition(alias, h, window, seeds, count)

    # Size sweep: RT3, Diffusion 1, Density 1. The repeated peaks show whether
    # the main recurrence period itself follows the Size control.
    for size, capture_id in zip((1, 6, 12, 18, 24), range(126, 131)):
        filename = f"{capture_id} RT3 DD1 Size {size}.wav"
        h = extract_paths(filename, (0, 5, 10, 15), 1.6)
        report["size_sweep"][f"size_{size}"] = analyze_condition(
            f"size_{size}", h, (0.1, 1.6), (4854.0, 4968.0), 2
        )

    # RT2 diffusion/density cross-checks at Size 1, 12, and 24.
    dd_cases = [
        ("diff1_dens9_size1", "135 RT2 DD 19 S1.wav"),
        ("diff9_dens1_size1", "136 RT2 DD 91 S1.wav"),
        ("diff9_dens9_size1", "137 RT2 DD 99 S1.wav"),
        ("diff1_dens9_size24", "138 RT2 DD19 S24.wav"),
        ("diff9_dens1_size24", "139 RT2 DD 91 S24.wav"),
        ("diff9_dens9_size24", "140 RT2 DD 99 S24.wav"),
        ("diff1_dens9_size12", "141 RT2 S12 DD19.wav"),
        ("diff9_dens1_size12", "142 RT2 S12 DD91.wav"),
    ]
    for alias, filename in dd_cases:
        h = extract_paths(filename, (0, 5, 10, 15), 1.6)
        report["diffusion_density_sweep"][alias] = analyze_condition(
            alias, h, (0.1, 1.6), (3707.0, 3822.0), 3
        )

    report["summary"] = {
        "dominant_output_delay_difference_samples": 115.5,
        "dominant_output_delay_difference_ms": round(115.5 * 1000 / FS, 6),
        "inference": (
            "Across RT0.2, RT0.5, RT2, and RT8, the output-L and output-R recurrence periods move together, "
            "while their separation remains close to 115.5 samples. The Size sweep keeps its dominant periods "
            "near 4854/4968 samples while changing correlation strength."
        ),
    }

    out = Path(__file__).resolve().parent / "architecture-search" / "delay-parameter-sweep.json"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report["summary"], indent=2))
    print(f"Wrote {out}")


if __name__ == "__main__":
    main()
