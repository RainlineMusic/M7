"""Locate the R7 repository and external measurement folder."""
from __future__ import annotations
import os
from pathlib import Path

HERE = Path(__file__).resolve().parent

def _repo_root() -> Path:
    configured = os.environ.get("R7_REPO")
    if configured:
        return Path(configured).expanduser().resolve()
    for parent in (HERE, *HERE.parents):
        if (parent / "Calibration" / "targets.json").is_file():
            return parent
    for parent in HERE.parents:
        candidate = parent / "M7"
        if (candidate / "Calibration" / "targets.json").is_file():
            return candidate
    raise FileNotFoundError("Set R7_REPO to the R7 repository root")

REPO_ROOT = _repo_root()
MEASUREMENTS_ROOT = Path(os.environ.get("R7_MEASUREMENTS", REPO_ROOT.parent / "r7-measurements")).expanduser().resolve()
AUDIO_DIR = MEASUREMENTS_ROOT / "audio"
