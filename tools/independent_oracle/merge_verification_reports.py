#!/usr/bin/env python3
"""Merge host C++/rwfury and Android instrumentation reports into one release gate."""
from __future__ import annotations

import argparse
import json
from pathlib import Path
from typing import Any

REQUIRED_STAGES = (
    "dff_intake",
    "col3_generation",
    "col3_readback",
    "independent_dff",
    "independent_col3",
    "independent_real_col_fixture",
    "android_runtime",
    "android_dff_parity",
)


def mismatch(code: str, path: str, left: Any, right: Any, message: str) -> dict[str, Any]:
    return {
        "code": code,
        "severity": "CRITICAL",
        "path": path,
        "message": message,
        "cpp_value": left,
        "reference_value": right,
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--host", required=True, type=Path)
    parser.add_argument("--android", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--require-pass", action="store_true")
    args = parser.parse_args()

    host = json.loads(args.host.read_text(encoding="utf-8"))
    android = json.loads(args.android.read_text(encoding="utf-8"))
    if host.get("schema") != "colgen.verification.v1" or android.get("schema") != "colgen.verification.v1":
        raise SystemExit("unsupported verification report schema")

    merged = dict(host)
    merged["fixture"] = dict(host["fixture"])
    merged["engine"] = dict(host["engine"])
    merged["stages"] = dict(host.get("stages", {}))
    merged["stages"].update(android.get("stages", {}))
    merged["differences"] = list(host.get("differences", [])) + list(android.get("differences", []))

    if host["fixture"].get("sha256") != android["fixture"].get("sha256") or host["fixture"].get("byte_size") != android["fixture"].get("byte_size"):
        merged["differences"].append(mismatch(
            "DIFF_FIXTURE_IDENTITY", "$.fixture",
            host["fixture"], android["fixture"],
            "Host and Android reports do not identify identical source bytes.",
        ))
    if host["engine"].get("commit") != android["engine"].get("commit"):
        merged["differences"].append(mismatch(
            "DIFF_ANDROID_COMMIT_PARITY", "$.engine.commit",
            host["engine"].get("commit"), android["engine"].get("commit"),
            "Host and Android reports were not built from the same commit.",
        ))

    merged["engine"]["abi"] = android["engine"].get("abi", "unknown")
    merged["engine"]["device"] = android["engine"].get("device", "unknown")
    statuses = {
        name: merged["stages"].get(name, {}).get("status", "NOT_RUN")
        for name in REQUIRED_STAGES
    }
    if any(status == "FAIL" for status in statuses.values()) or merged["differences"]:
        gate = "FAIL"
        message = "At least one required verification stage failed or reported a critical mismatch."
    elif all(status == "PASS" for status in statuses.values()):
        gate = "PASS"
        message = "C++ host, rwfury differential, COL3 readback, and Android runtime parity all passed."
    else:
        gate = "BLOCKED"
        blocked = [name for name, status in statuses.items() if status != "PASS"]
        message = "Required verification evidence is incomplete: " + ", ".join(blocked)

    merged["release_gate"] = {"status": gate, "message": message}
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(merged, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    print(json.dumps({"release_gate": gate, "stages": statuses, "difference_count": len(merged["differences"])}, indent=2))
    if gate == "FAIL" or (args.require_pass and gate != "PASS"):
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
