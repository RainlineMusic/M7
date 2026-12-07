#!/usr/bin/env python3
"""Empirically identify repeat periods in four measured True Stereo paths.

This analysis reads recordings as identification targets only. It does not
export or embed samples from the recordings in the report.
"""
from __future__ import annotations

import json
from pathlib import Path

import numpy as np
from scipy.io import wavfile
from scipy.signal import butter, find_peaks, sosfilt

from r7search_paths import AUDIO_DIR

FS = 96_000
START = 98_922
CAPTURE_GAIN = 0.89573467
WINDOW = round(2.1 * FS)
CAPTURE_SECONDS = (0, 5, 10, 15)
CAPTURE_LABELS = {"3.1": "holdout_C", "3.2": "train_A", "3.3": "train_B"}
OUTPUT_PATHS = {"output_L": (0, 2), "output_R": (1, 3)}


def load_matrix(role: str) -> np.ndarray:
    rate, audio = wavfile.read(AUDIO_DIR / f"{role} Late Base.wav")
    if rate != FS or audio.ndim != 2 or audio.dtype != np.int32:
        raise ValueError(f"Expected 96 kHz stereo PCM: {role}")
    audio = audio.astype(np.float64) / (2**31)
    takes = np.stack(
        [audio[START + sec * FS : START + sec * FS + WINDOW].T for sec in CAPTURE_SECONDS]
    ) / CAPTURE_GAIN
    if takes.shape[-1] != WINDOW:
        raise ValueError(f"Capture window is incomplete: {role}")

    # Excitations are L, R, M=L+R, S=L-R. Least squares over the four takes
    # yields [input L, input R] x [output L, output R].
    h_in_l = (takes[0] + takes[2] + takes[3]) / 3.0
    h_in_r = (takes[1] + takes[2] - takes[3]) / 3.0
    return np.stack((h_in_l, h_in_r)).reshape(4, -1)


def normalized_autocorrelation(paths: np.ndarray, max_lag: int) -> np.ndarray:
    """Energy-weighted normalized autocorrelation for independent IR paths."""
    numerator = np.zeros(max_lag + 1, dtype=np.float64)
    denominator = np.zeros_like(numerator)
    for path in paths:
        x = path - np.mean(path)
        n = len(x)
        nfft = 1 << (2 * n - 1).bit_length()
        spectrum = np.fft.rfft(x, nfft)
        numerator += np.fft.irfft(spectrum * np.conj(spectrum), nfft)[: max_lag + 1]
        energy_prefix = np.r_[0.0, np.cumsum(x * x)]
        lag = np.arange(max_lag + 1)
        left_energy = energy_prefix[n - lag] - energy_prefix[0]
        right_energy = energy_prefix[n] - energy_prefix[lag]
        denominator += np.sqrt(np.maximum(0.0, left_energy * right_energy))
    return numerator / np.maximum(denominator, 1e-30)


def top_peaks(curve: np.ndarray, low_ms: float = 3.0, high_ms: float = 120.0) -> list[dict]:
    lo = round(low_ms * FS / 1000)
    hi = min(round(high_ms * FS / 1000), len(curve) - 1)
    found, _ = find_peaks(np.abs(curve[lo : hi + 1]), distance=round(0.5 * FS / 1000))
    found = found + lo
    found = found[np.argsort(np.abs(curve[found]))[::-1][:12]]
    return [
        {
            "samples": int(i),
            "delay_ms": round(1000 * int(i) / FS, 6),
            "correlation": round(float(curve[i]), 6),
        }
        for i in found
    ]


def onset_samples(h: np.ndarray) -> list[dict]:
    result = []
    stop = round(0.1 * FS)
    for path_index, path in enumerate(h):
        early = np.abs(path[:stop])
        threshold = float(np.max(early)) * 1e-3  # -60 dB relative to that path's early peak
        active = np.flatnonzero(early >= threshold)
        result.append(
            {
                "path_index": path_index,
                "threshold_db_relative": -60,
                "sample": int(active[0]) if len(active) else None,
                "delay_ms": round(float(active[0]) * 1000 / FS, 6) if len(active) else None,
            }
        )
    return result


def best_in_range(curve: np.ndarray, low: int, high: int) -> dict:
    section = curve[low : high + 1]
    lag = low + int(np.argmax(np.abs(section)))
    return {
        "samples": lag,
        "delay_ms": round(lag * 1000 / FS, 6),
        "correlation": round(float(curve[lag]), 6),
    }


def main() -> None:
    raw = {name: load_matrix(name) for name in ("3.1", "3.2", "3.3")}
    train_mean = 0.5 * (raw["3.2"] + raw["3.3"])
    max_lag = round(0.12 * FS)
    windows = ((0.1, 0.5), (0.5, 1.0), (1.0, 1.6), (0.1, 1.6))
    period_ranges_ms = {
        "short_secondary": (12.0, 16.0),
        "output_L_primary": (35.0, 43.0),
        "output_R_primary": (35.0, 43.0),
        "possible_long_repeat": (75.0, 92.0),
    }

    report: dict = {
        "sample_rate_hz": FS,
        "analysis_window_s": 2.1,
        "method": "per-path normalized autocorrelation after 100 ms; no gain or timing fit",
        "path_order": ["input_L_to_output_L", "input_L_to_output_R", "input_R_to_output_L", "input_R_to_output_R"],
        "shared_output_path_groups": OUTPUT_PATHS,
        "captures": {},
        "frequency_confirmation": {},
        "interpretation": {
            "status": "empirical repeat-period hypotheses, not a unique internal topology identification",
            "limitations": [
                "A transfer response can be realized by multiple FDN and diffuser topologies.",
                "Autocorrelation period is not proof of a single physical delay line.",
                "Low-frequency estimates are less stable because the captured tail has less usable energy there.",
            ],
        },
    }

    for role, h in raw.items():
        label = CAPTURE_LABELS[role]
        report["captures"][label] = {"early_onsets": onset_samples(h), "windows": {}}
        for t0, t1 in windows:
            begin, end = round(t0 * FS), round(t1 * FS)
            row = {}
            for output, path_indices in OUTPUT_PATHS.items():
                curve = normalized_autocorrelation(h[list(path_indices), begin:end], max_lag)
                lo_short, hi_short = (round(v * FS / 1000) for v in period_ranges_ms["short_secondary"])
                lo_fund, hi_fund = (round(v * FS / 1000) for v in period_ranges_ms["output_L_primary"])
                row[output] = {
                    "top_periods": top_peaks(curve)[:8],
                    "short_secondary": best_in_range(curve, lo_short, hi_short),
                    "primary_band_search": best_in_range(curve, lo_fund, hi_fund),
                    "at_3707_samples": round(float(curve[3707]), 6),
                    "at_3822_samples": round(float(curve[3822]), 6),
                    "at_2x_3707": round(float(curve[7414]), 6),
                    "at_2x_3822": round(float(curve[7644]), 6),
                }
            report["captures"][label]["windows"][f"{t0:.1f}-{t1:.1f}s"] = row

    # Check whether the candidate periods persist across frequency bands in the
    # training mean and in the independent holdout. Filter settling is excluded.
    bands = ((80, 250), (250, 1000), (1000, 4000), (4000, 16000), (16000, 30000))
    candidates = {"output_L": (0, 2, 3707), "output_R": (1, 3, 3822)}
    for label, h in (("training_mean", train_mean), ("holdout_C", raw["3.1"])):
        report["frequency_confirmation"][label] = {}
        for low_hz, high_hz in bands:
            sos = butter(4, (low_hz, high_hz), fs=FS, btype="bandpass", output="sos")
            filtered = sosfilt(sos, h, axis=-1)
            section = filtered[:, round(0.2 * FS) : round(0.8 * FS)]
            band_data = {}
            for output, (p0, p1, expected) in candidates.items():
                curve = normalized_autocorrelation(section[[p0, p1]], max_lag)
                band_data[output] = {
                    "expected_samples": expected,
                    "expected_delay_ms": round(expected * 1000 / FS, 6),
                    "best_within_plus_minus_8_samples": best_in_range(curve, expected - 8, expected + 8),
                }
            report["frequency_confirmation"][label][f"{low_hz}-{high_hz}Hz"] = band_data

    # Verify that the output-specific recurrence is present in each of the
    # four independent transfer paths, rather than appearing only after paths
    # have been pooled by output channel.
    path_labels = (
        "input_L_to_output_L",
        "input_L_to_output_R",
        "input_R_to_output_L",
        "input_R_to_output_R",
    )
    path_expected = (3707, 3822, 3707, 3822)
    report["pathwise_recurrence"] = {}
    for role, h in raw.items():
        label = CAPTURE_LABELS[role]
        section = h[:, round(0.1 * FS) : round(1.6 * FS)]
        checks = []
        for path_index, path in enumerate(section):
            expected = path_expected[path_index]
            curve = normalized_autocorrelation(path[None, :], max_lag)
            found = best_in_range(curve, expected - 8, expected + 8)
            checks.append(
                {
                    "path": path_labels[path_index],
                    "expected_output_period_samples": expected,
                    "best_within_plus_minus_8_samples": found,
                }
            )
        report["pathwise_recurrence"][label] = checks

    # A concise derived summary for downstream reports, with no recording names.
    for output, expected in (("output_L", 3707), ("output_R", 3822)):
        values = []
        for label in report["captures"]:
            row = report["captures"][label]["windows"]["0.1-1.6s"][output]
            values.append(row[f"at_{expected}_samples"])
        report.setdefault("summary", {})[output] = {
            "candidate_period_samples_at_96k": expected,
            "candidate_period_ms": round(expected * 1000 / FS, 6),
            "correlation_0p1_to_1p6s_by_capture": values,
        }
    report["summary"]["interpretation"] = (
        "The strongest broadband repeat periods are output-channel-specific: "
        "3707 samples for the L output pair and 3822 for the R output pair. "
        "The approximately doubled periods are weaker secondary peaks."
    )

    output_path = Path(__file__).resolve().parent / "architecture-search" / "delay-structure-identification.json"
    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report["summary"], indent=2))
    print(f"Wrote {output_path}")


if __name__ == "__main__":
    main()
