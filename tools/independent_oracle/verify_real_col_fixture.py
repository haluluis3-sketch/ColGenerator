#!/usr/bin/env python3
"""Hash-pinned independent parsing of a real GTA COL archive/model with rwfury."""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
from typing import Any

from rwfury import Col

RW_FURY_VERSION = "0.6.1"


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--col", required=True, type=Path)
    parser.add_argument("--sha256", required=True)
    parser.add_argument("--report", required=True, type=Path)
    args = parser.parse_args()

    report = json.loads(args.report.read_text(encoding="utf-8"))
    differences: list[dict[str, Any]] = []
    raw = args.col.read_bytes()
    digest = hashlib.sha256(raw).hexdigest()
    stage: dict[str, Any] = {
        "status": "FAIL",
        "reference": f"rwfury=={RW_FURY_VERSION}",
        "byte_size": len(raw),
        "sha256": digest,
    }

    if len(args.sha256) != 64 or any(ch not in "0123456789abcdefABCDEF" for ch in args.sha256):
        stage["error"] = "Expected SHA-256 must contain exactly 64 hexadecimal characters."
        differences.append({
            "code": "DIFF_REAL_COL_FIXTURE_HASH",
            "severity": "CRITICAL",
            "path": "$.independent_real_col_fixture.sha256",
            "message": stage["error"],
            "cpp_value": args.sha256,
            "reference_value": digest,
        })
    elif digest.lower() != args.sha256.lower():
        stage["error"] = "Real COL fixture SHA-256 does not match the supplied immutable digest."
        differences.append({
            "code": "DIFF_REAL_COL_FIXTURE_HASH",
            "severity": "CRITICAL",
            "path": "$.independent_real_col_fixture.sha256",
            "message": stage["error"],
            "cpp_value": args.sha256.lower(),
            "reference_value": digest,
        })
    else:
        try:
            parsed = Col.from_bytes(raw)
            models = list(parsed.models)
            if not models:
                raise ValueError("rwfury parsed the file but returned no COL models.")
            model_summaries = []
            for index, model in enumerate(models):
                model_summaries.append({
                    "index": index,
                    "name": model.name,
                    "version": model.version,
                    "spheres": len(model.spheres),
                    "boxes": len(model.boxes),
                    "vertices": len(model.vertices),
                    "faces": len(model.faces),
                    "face_groups": len(model.face_groups),
                    "shadow_vertices": len(model.shadow_vertices),
                    "shadow_faces": len(model.shadow_faces),
                })
            stage.update({
                "status": "PASS",
                "model_count": len(models),
                "models": model_summaries,
                "message": "Hash-pinned real COL fixture parsed successfully with the independent rwfury reader.",
            })
        except Exception as error:  # A parser failure is an explicit negative result.
            stage["error"] = f"{type(error).__name__}: {error}"
            differences.append({
                "code": "DIFF_REAL_COL_REFERENCE_PARSE",
                "severity": "CRITICAL",
                "path": "$.independent_real_col_fixture",
                "message": stage["error"],
                "cpp_value": "real COL fixture",
                "reference_value": stage["error"],
            })

    report.setdefault("stages", {})["independent_real_col_fixture"] = stage
    report.setdefault("differences", []).extend(differences)
    args.report.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    print(json.dumps(stage, indent=2))
    return 1 if stage["status"] == "FAIL" else 0


if __name__ == "__main__":
    raise SystemExit(main())
