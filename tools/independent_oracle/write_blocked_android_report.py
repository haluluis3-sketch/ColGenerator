#!/usr/bin/env python3
"""Create an explicit BLOCKED Android report when emulator instrumentation cannot run."""
from __future__ import annotations

import argparse
import json
from pathlib import Path
from typing import Any


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--host", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--commit", required=True)
    parser.add_argument("--reason", required=True)
    args = parser.parse_args()

    if args.output.exists() and args.output.stat().st_size:
        existing = json.loads(args.output.read_text(encoding="utf-8"))
        if existing.get("schema") != "colgen.verification.v1":
            raise SystemExit("existing Android report has an unsupported schema")
        print("Preserving instrumentation-produced Android report.")
        return 0

    if args.host.exists():
        host = json.loads(args.host.read_text(encoding="utf-8"))
    else:
        host = {
            "schema": "colgen.verification.v1",
            "contract_version": "1.0.0",
            "fixture": {"sha256": "", "byte_size": 0, "name": "unavailable"},
            "engine": {"commit": args.commit},
            "stages": {},
            "differences": [],
        }
    if host.get("schema") != "colgen.verification.v1" or host.get("contract_version") != "1.0.0":
        raise SystemExit("host report has an unsupported schema or contract version")

    engine = dict(host.get("engine", {}))
    engine["commit"] = args.commit
    stages = dict(host.get("stages", {}))
    stages["android_runtime"] = {
        "status": "BLOCKED",
        "message": args.reason,
    }
    stages["android_dff_parity"] = {
        "status": "BLOCKED",
        "message": "Android runtime did not execute; real DFF parity cannot be claimed.",
    }
    report: dict[str, Any] = {
        "schema": "colgen.verification.v1",
        "contract_version": "1.0.0",
        "fixture": dict(host.get("fixture", {})),
        "engine": engine,
        "stages": stages,
        "differences": list(host.get("differences", [])),
        "release_gate": {
            "status": "BLOCKED",
            "message": "Android instrumentation report was synthesized as BLOCKED because runtime evidence is absent.",
        },
    }
    if isinstance(host.get("execution_id"), str) and host["execution_id"]:
        report["execution_id"] = host["execution_id"]
    if isinstance(host.get("provenance"), dict):
        report["provenance"] = dict(host["provenance"])
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    print(json.dumps(report["release_gate"], indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
