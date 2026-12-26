#!/usr/bin/env python3
"""Merge host C++/rwfury and Android instrumentation reports into one release gate."""
from __future__ import annotations

import argparse
import json
from pathlib import Path
from typing import Any

CONTRACT_PATH = Path(__file__).with_name("verification_contract.v1.json")
VERIFICATION_CONTRACT = json.loads(CONTRACT_PATH.read_text(encoding="utf-8"))
if VERIFICATION_CONTRACT.get("schema") != "colgen.verification.v1" or VERIFICATION_CONTRACT.get("contract_version") != "1.0.0":
    raise RuntimeError("unsupported verification contract")
REQUIRED_STAGES = tuple(VERIFICATION_CONTRACT["required_stages"])
VALID_STATUSES = frozenset(VERIFICATION_CONTRACT["allowed_statuses"])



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
    if host.get("schema") != VERIFICATION_CONTRACT["schema"] or android.get("schema") != VERIFICATION_CONTRACT["schema"]:
        raise SystemExit("unsupported verification report schema")
    for label, report in (("host", host), ("android", android)):
        if report.get("contract_version") != VERIFICATION_CONTRACT["contract_version"]:
            raise SystemExit(f"{label} report has an unsupported or missing contract version")
    for label, report in (("host", host), ("android", android)):
        if not isinstance(report.get("fixture"), dict) or not isinstance(report.get("engine"), dict):
            raise SystemExit(f"{label} report is missing fixture or engine identity")
        if not isinstance(report.get("stages"), dict) or not isinstance(report.get("differences"), list):
            raise SystemExit(f"{label} report has invalid stages or differences")
        fixture_sha = report["fixture"].get("sha256")
        if not isinstance(fixture_sha, str):
            raise SystemExit(f"{label} report has an invalid fixture SHA-256 field")
        intake = report["stages"].get("dff_intake", {})
        if intake.get("status") == "PASS" and not fixture_sha:
            raise SystemExit(f"{label} report claims DFF intake PASS without fixture identity")
        if not isinstance(report["engine"].get("commit"), str) or not report["engine"]["commit"]:
            raise SystemExit(f"{label} report is missing engine commit identity")

    merged = dict(host)
    merged["fixture"] = dict(host["fixture"])
    merged["engine"] = dict(host["engine"])
    merged["stages"] = dict(host.get("stages", {}))
    merged["differences"] = [
        {**item, "provenance": item.get("provenance", "cpp_host")}
        for item in host.get("differences", [])
    ] + [
        {**item, "provenance": item.get("provenance", "android_runtime")}
        for item in android.get("differences", [])
    ]

    known_stages = set(REQUIRED_STAGES) | set(VERIFICATION_CONTRACT.get("optional_stages", []))
    host_stages = host.get("stages", {})
    android_stages = android.get("stages", {})
    for label, stage_map in (("host", host_stages), ("android", android_stages)):
        if not isinstance(stage_map, dict):
            merged["differences"].append(mismatch(
                "DIFF_INVALID_STAGE_MAP", f"$.{label}.stages",
                "object mapping stage names to stage reports", stage_map,
                "Verification stage collection is malformed.",
            ))
            continue
        for stage_name in sorted(set(stage_map) - known_stages):
            merged["differences"].append(mismatch(
                "DIFF_UNKNOWN_STAGE", f"$.{label}.stages.{stage_name}",
                sorted(known_stages), stage_name,
                "Report contains a stage not defined by the unified contract.",
            ))
    android_owned_stages = {"android_runtime", "android_dff_parity"}
    for stage_name in android_owned_stages:
        merged["stages"].pop(stage_name, None)
    if isinstance(host_stages, dict) and isinstance(android_stages, dict):
        for stage_name in sorted((set(host_stages) & set(android_stages)) - android_owned_stages):
            if host_stages[stage_name] != android_stages[stage_name]:
                merged["differences"].append(mismatch(
                    "DIFF_HOST_STAGE_PARITY", f"$.stages.{stage_name}",
                    host_stages[stage_name], android_stages[stage_name],
                    "Android report changed a host-owned stage; host evidence is retained.",
                ))
        for stage_name in android_owned_stages:
            if stage_name in android_stages:
                merged["stages"][stage_name] = android_stages[stage_name]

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
    for identity_field in ("run_id", "run_attempt"):
        host_value = host["engine"].get(identity_field)
        android_value = android["engine"].get(identity_field)
        if host_value or android_value:
            if not host_value or not android_value or host_value != android_value:
                merged["differences"].append(mismatch(
                    "DIFF_ANDROID_RUN_IDENTITY", f"$.engine.{identity_field}",
                    host_value, android_value,
                    "Host and Android reports do not belong to the same CI run attempt.",
                ))
    host_provenance_stage = host["stages"].get("provenance", {})
    if isinstance(host_provenance_stage, dict) and host_provenance_stage.get("status") == "PASS":
        host_provenance = host.get("provenance")
        android_provenance = android.get("provenance")
        host_col_stage = host["stages"].get("col3_generation", {})
        if isinstance(host_provenance, dict):
            expected_pairs = {
                "fixture_sha256": host.get("fixture", {}).get("sha256"),
                "col3_sha256": host_col_stage.get("sha256") if isinstance(host_col_stage, dict) else None,
                "cpp_commit": host.get("engine", {}).get("commit"),
                "execution_id": host.get("execution_id"),
            }
            for field, expected in expected_pairs.items():
                if not expected or host_provenance.get(field) != expected:
                    merged["differences"].append(mismatch(
                        "DIFF_PROVENANCE_IDENTITY", f"$.provenance.{field}",
                        expected, host_provenance.get(field),
                        "Host provenance does not match the host report identity fields.",
                    ))
            config_sha = host_provenance.get("processing_config_sha256")
            if not isinstance(config_sha, str) or len(config_sha) != 64 or any(ch not in "0123456789abcdef" for ch in config_sha):
                merged["differences"].append(mismatch(
                    "DIFF_PROVENANCE_IDENTITY", "$.provenance.processing_config_sha256",
                    "64 lowercase hexadecimal SHA-256", config_sha,
                    "Host processing configuration fingerprint is malformed.",
                ))
        required_provenance_fields = (
            "processing_config_sha256", "fixture_sha256", "col3_sha256",
            "rwfury_version", "rwfury_source_revision",
        )
        if not isinstance(host_provenance, dict) or not isinstance(android_provenance, dict):
            merged["differences"].append(mismatch(
                "DIFF_PROVENANCE_PARITY", "$.provenance",
                "matching host and Android provenance objects",
                {"host": host_provenance, "android": android_provenance},
                "Android report is missing provenance required by a verified host run.",
            ))
        else:
            for field in required_provenance_fields:
                if host_provenance.get(field) != android_provenance.get(field):
                    merged["differences"].append(mismatch(
                        "DIFF_PROVENANCE_PARITY", f"$.provenance.{field}",
                        host_provenance.get(field), android_provenance.get(field),
                        "Host and Android provenance values differ.",
                    ))

    host_intake = host["stages"].get("dff_intake", {})
    host_execution = host.get("execution_id")
    android_execution = android.get("execution_id")
    intake_passed = isinstance(host_intake, dict) and host_intake.get("status") == "PASS"
    if intake_passed or host_execution or android_execution:
        if not isinstance(host_execution, str) or not host_execution:
            merged["differences"].append(mismatch(
                "DIFF_MISSING_EXECUTION_ID", "$.execution_id",
                "non-empty deterministic execution identity", host_execution,
                "Host report is missing the execution identity required to correlate lanes.",
            ))
        if not isinstance(android_execution, str) or not android_execution:
            merged["differences"].append(mismatch(
                "DIFF_MISSING_EXECUTION_ID", "$.execution_id",
                "non-empty deterministic execution identity", android_execution,
                "Android report is missing the host execution identity.",
            ))
        elif isinstance(host_execution, str) and host_execution != android_execution:
            merged["differences"].append(mismatch(
                "DIFF_EXECUTION_IDENTITY", "$.execution_id",
                host_execution, android_execution,
                "Host and Android reports belong to different verification executions.",
            ))

    merged["engine"]["abi"] = android["engine"].get("abi", "unknown")
    merged["engine"]["device"] = android["engine"].get("device", "unknown")
    valid_statuses = VALID_STATUSES
    statuses: dict[str, str] = {}
    for name in REQUIRED_STAGES:
        stage = merged["stages"].get(name)
        if not isinstance(stage, dict) or "status" not in stage:
            statuses[name] = "NOT_RUN"
            continue
        status = stage["status"]
        if not isinstance(status, str) or status not in valid_statuses:
            merged["differences"].append(mismatch(
                "DIFF_INVALID_STAGE_STATUS", f"$.stages.{name}.status",
                status, sorted(valid_statuses),
                "A required stage contains an unknown or non-string status.",
            ))
            statuses[name] = "FAIL"
        else:
            statuses[name] = status
    allowed_severities = {"CRITICAL", "WARNING", "INFO"}
    critical_differences = [
        item for item in merged["differences"]
        if not isinstance(item, dict)
        or item.get("severity", "CRITICAL") not in allowed_severities
        or item.get("severity", "CRITICAL") == "CRITICAL"
    ]
    if any(status == "FAIL" for status in statuses.values()) or critical_differences:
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
    if args.output.exists():
        raise SystemExit(f"refusing to overwrite existing verification report: {args.output}")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(merged, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    print(json.dumps({"release_gate": gate, "stages": statuses, "difference_count": len(merged["differences"])}, indent=2))
    if gate == "FAIL" or (args.require_pass and gate != "PASS"):
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
