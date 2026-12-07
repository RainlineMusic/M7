#!/usr/bin/env python3
"""Export V4 search coefficients only; no measured audio is written."""
from __future__ import annotations

import json
import os
from pathlib import Path

import numpy as np

from r7search_paths import REPO_ROOT

HERE = Path(__file__).resolve().parent
WORK = HERE / "architecture-search"


def main() -> None:
    checkpoint = Path(
        os.environ.get(
            "R7_V4_CHECKPOINT",
            REPO_ROOT.parent / "r7-lab" / "architecture-search" / "v4-leaders.npz",
        )
    ).expanduser().resolve()
    data = np.load(checkpoint)
    index = int(np.argmin(data["scores"]))
    record = {
        "candidate_id": int(data["ids"][index]),
        "training_search_score": float(data["scores"][index]),
        "parameter_layout": {
            "global_header_floats": 12,
            "networks": 8,
            "network_header_floats": 12,
            "max_lines_per_network": 32,
            "floats_per_line": 6,
            "network_stride_floats": 204,
            "candidate_floats": int(data["candidates"][index].size),
            "delay_unit": "seconds",
        },
        "note": "Coefficients from an algorithmic FDN candidate. Contains no measured WAV/IR samples.",
        "candidate_values": [float(x) for x in data["candidates"][index]],
    }
    output = WORK / "v4-fixed-geometry-candidate.json"
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(record, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({k: record[k] for k in ("candidate_id", "training_search_score", "parameter_layout")}, indent=2))
    print(f"Wrote {output}")


if __name__ == "__main__":
    main()
