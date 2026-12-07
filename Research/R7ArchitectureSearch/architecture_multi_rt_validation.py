#!/usr/bin/env python3
"""Test whether the current fixed-delay FDN extrapolates across RT settings.

No per-condition gain, timing, delay, or coefficient fitting is performed.
Only each network's T60 coefficient is optionally scaled by RT / 2 relative
to the RT=2 checkpoint candidate.
"""
from __future__ import annotations

import ctypes
import json
import os
from pathlib import Path

import numpy as np

from delay_parameter_sweep import extract_paths, normalized_autocorrelation, FS
from r7search_paths import REPO_ROOT

HERE = Path(__file__).resolve().parent
WORK = HERE / "architecture-search"
GH = 12
NET_HEADER = 12
LINES = 32
NET_STRIDE = NET_HEADER + 6 * LINES
FRAMES = round(2.1 * FS)


def load_engine() -> ctypes.CDLL:
    library_path = Path(
        os.environ.get("R7_SEARCH_LIB", HERE / "architecture-search-v4.so")
    ).expanduser().resolve()
    if not library_path.is_file():
        raise FileNotFoundError(
            f"Build the V4 engine first or set R7_SEARCH_LIB: {library_path}"
        )
    library = ctypes.CDLL(str(library_path))
    f32 = np.ctypeslib.ndpointer(np.float32, flags="C_CONTIGUOUS")
    library.r7_architecture_render.argtypes = [
        ctypes.c_double,
        f32,
        f32,
        ctypes.c_int,
        f32,
    ]
    library.r7_architecture_render.restype = ctypes.c_int
    return library


def load_candidate() -> tuple[int, np.ndarray]:
    checkpoint = Path(
        os.environ.get(
            "R7_V4_CHECKPOINT",
            REPO_ROOT.parent / "r7-lab" / "architecture-search" / "v4-leaders.npz",
        )
    ).expanduser().resolve()
    if checkpoint.is_file():
        data = np.load(checkpoint)
        index = int(np.argmin(data["scores"]))
        return int(data["ids"][index]), np.ascontiguousarray(data["candidates"][index].copy())
    coefficient_file = WORK / "v4-fixed-geometry-candidate.json"
    if coefficient_file.is_file():
        data = json.loads(coefficient_file.read_text(encoding="utf-8"))
        return int(data["candidate_id"]), np.ascontiguousarray(data["candidate_values"], dtype=np.float32)
    raise FileNotFoundError(
        "Set R7_V4_CHECKPOINT to a V4 leaders checkpoint or export the candidate coefficients first"
    )


def target_capture(role: str, duration: float = 2.1) -> np.ndarray:
    if role == "rt_0p2":
        h = extract_paths("4 RT 0.2.wav", (0, 5, 10, 15), duration)
    elif role == "rt_0p5":
        h = extract_paths("4 RT 0.5.wav", (0, 5, 10, 15), duration)
    elif role == "rt_2":
        a = extract_paths("3.2 Late Base.wav", (0, 5, 10, 15), duration)
        b = extract_paths("3.3 Late Base.wav", (0, 5, 10, 15), duration)
        h = 0.5 * (a + b)
    elif role == "rt_8":
        h = extract_paths("4 RT 8.wav", (0, 39.5, 74, 108.5), duration)
    else:
        raise ValueError(role)
    return np.ascontiguousarray(h[:, :FRAMES], dtype=np.float32)


def render_paths(engine: ctypes.CDLL, candidate: np.ndarray) -> np.ndarray:
    result = np.empty((4, FRAMES), dtype=np.float32)
    input_audio = np.zeros((FRAMES, 2), dtype=np.float32)
    output_audio = np.empty_like(input_audio)
    for channel in range(2):
        input_audio.fill(0.0)
        input_audio[0, channel] = 1.0
        rc = engine.r7_architecture_render(
            float(FS),
            candidate,
            np.ascontiguousarray(input_audio).reshape(-1),
            FRAMES,
            output_audio.reshape(-1),
        )
        if rc:
            raise RuntimeError(f"V4 render failed: {rc}")
        result[channel * 2] = output_audio[:, 0]
        result[channel * 2 + 1] = output_audio[:, 1]
    return result


def scale_t60(candidate: np.ndarray, rt_seconds: float, limit_feedback: bool = False) -> tuple[np.ndarray, int]:
    result = candidate.copy()
    divisor = int(round(result[11]))
    dsp_fs = FS / divisor
    clipped_lines = 0
    for network in range(8):
        offset = GH + network * NET_STRIDE
        if result[offset] >= 4:
            t60 = float(np.clip(result[offset + 3] * (rt_seconds / 2.0), 0.08, 12.0))
            result[offset + 3] = np.float32(t60)
            if limit_feedback:
                lines = int(round(result[offset]))
                delays = result[offset + NET_HEADER : offset + NET_HEADER + lines]
                delay_samples = np.floor(delays.astype(np.float64) * dsp_fs + 0.5)
                low_t60 = float(np.clip(result[offset + 4], 0.15, 3.0))
                high_t60 = float(np.clip(result[offset + 5], 0.12, 2.0))
                factors = np.stack(
                    (
                        np.exp(-6.907755278982137 * delay_samples / (dsp_fs * t60)),
                        np.exp(-6.907755278982137 * delay_samples / (dsp_fs * t60 * low_t60)),
                        np.exp(-6.907755278982137 * delay_samples / (dsp_fs * t60 * high_t60)),
                    )
                )
                scale = result[offset + NET_HEADER + LINES : offset + NET_HEADER + 2 * LINES]
                max_base = np.max(factors, axis=0)
                ceiling = 0.9990 / max_base
                before = np.clip(scale[:lines], 0.45, 1.5)
                after = np.minimum(before, ceiling)
                clipped_lines += int(np.sum(after < before - 1.0e-8))
                scale[:lines] = after.astype(np.float32)
    return np.ascontiguousarray(result), clipped_lines


def db(value: float) -> float:
    return float(20.0 * np.log10(max(float(value), 1.0e-30)))


def metrics(target: np.ndarray, prediction: np.ndarray) -> dict:
    residual = prediction.astype(np.float64) - target.astype(np.float64)
    target_rms = float(np.sqrt(np.mean(target.astype(np.float64) ** 2)))
    residual_rms = float(np.sqrt(np.mean(residual**2)))
    target_peak = float(np.max(np.abs(target)))
    residual_peak = float(np.max(np.abs(residual)))
    return {
        "relative_rms_residual_db": db(residual_rms / max(target_rms, 1.0e-30)),
        "absolute_rms_residual_dbfs": db(residual_rms),
        "relative_peak_residual_db": db(residual_peak / max(target_peak, 1.0e-30)),
        "absolute_peak_residual_dbfs": db(residual_peak),
        "target_peak_dbfs": db(target_peak),
    }


def recurrence_summary(paths: np.ndarray, expected: dict[str, float]) -> dict:
    result = {}
    for output, indices in (("output_L", (0, 2)), ("output_R", (1, 3))):
        curve = normalized_autocorrelation(paths[list(indices)], 0.1, 1.6)
        center = int(round(expected[output]))
        lo, hi = max(1, center - 200), min(len(curve) - 2, center + 200)
        index = lo + int(np.argmax(np.abs(curve[lo : hi + 1])))
        result[output] = {
            "measured_period_samples": center,
            "best_period_within_plus_minus_200_samples": index,
            "period_error_samples": index - center,
            "correlation_at_best_period": float(curve[index]),
        }
    return result


def main() -> None:
    candidate_id, base = load_candidate()
    engine = load_engine()
    measured = json.loads((WORK / "delay-parameter-sweep.json").read_text())
    conditions = (
        ("rt_0p2", 0.2, "rt_0p2"),
        ("rt_0p5", 0.5, "rt_0p5"),
        ("rt_2", 2.0, "rt_2_training_mean"),
        ("rt_8", 8.0, "rt_8"),
    )
    report = {
        "sample_rate_hz": FS,
        "frames": FRAMES,
        "candidate_id": candidate_id,
        "candidate_family": "V4 fixed delay geometry; originally selected against RT2, Size12, Diffusion5, Density5",
        "alignment_and_gain": "Fixed capture origin and transfer reconstruction; no timing or gain fitting",
        "variants": {
            "unchanged": "Same V4 candidate coefficients at every target setting",
            "linear_rt_mapping": "Same candidate geometry and all coefficients except per-network T60 scaled by target RT / 2; no additional stability correction",
            "stable_rt_mapping": "Same linear T60 mapping, with per-line feedback multipliers reduced only as needed to keep every loop coefficient below 0.999",
        },
        "conditions": {},
        "interpretation": [
            "This is an extrapolation check, not an additional search generation.",
            "A changed dominant autocorrelation peak does not by itself prove a changed physical delay; feedback gain changes can change which fixed-delay recurrence dominates.",
        ],
    }
    for role, rt, measured_role in conditions:
        target = target_capture(role)
        same = render_paths(engine, base)
        mapped_candidate, _ = scale_t60(base, rt)
        stable_candidate, clipped_lines = scale_t60(base, rt, limit_feedback=True)
        expected = {
            output: measured["rt_sweep"][measured_role]["outputs"][output]["harmonic_spacing_fit"]["period_samples"]
            for output in ("output_L", "output_R")
        }
        mapped_metrics = None
        mapped_error = None
        mapped = None
        try:
            mapped = render_paths(engine, mapped_candidate)
            mapped_metrics = metrics(target, mapped)
            mapped_error = None
        except RuntimeError as error:
            mapped_error = str(error)
        stable_prediction = render_paths(engine, stable_candidate)
        stable_metrics = metrics(target, stable_prediction)
        report["conditions"][role] = {
            "rt_control_seconds": rt,
            "unchanged": metrics(target, same),
            "linear_rt_mapping": mapped_metrics,
            "linear_rt_mapping_status": "ok" if mapped_metrics is not None else mapped_error,
            "stable_rt_mapping": stable_metrics,
            "feedback_lines_clipped_for_stability": clipped_lines,
            "target_recurrence": recurrence_summary(target, expected),
            "unchanged_recurrence": recurrence_summary(same, expected),
            "stable_rt_mapping_recurrence": recurrence_summary(stable_prediction, expected),
        }
        if mapped is not None:
            report["conditions"][role]["linear_rt_mapping_recurrence"] = recurrence_summary(mapped, expected)
        print(
            role,
            "unchanged peak/rms",
            round(report["conditions"][role]["unchanged"]["absolute_peak_residual_dbfs"], 2),
            round(report["conditions"][role]["unchanged"]["relative_rms_residual_db"], 2),
            "scaled peak/rms",
            "unstable" if mapped_metrics is None else round(mapped_metrics["absolute_peak_residual_dbfs"], 2),
            "stability-limited peak/rms",
            round(stable_metrics["absolute_peak_residual_dbfs"], 2),
            round(stable_metrics["relative_rms_residual_db"], 2),
            flush=True,
        )
    output = WORK / "multi-rt-fixed-geometry-validation.json"
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"Wrote {output}")


if __name__ == "__main__":
    main()
