#!/usr/bin/env python3
"""Regression tests for independent-oracle report integrity and release gating."""
from __future__ import annotations

import contextlib
import importlib.util
import io
import json
import sys
import tempfile
import types
import unittest
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[3]
ORACLE = ROOT / "tools" / "independent_oracle"

# The comparison module's pure helpers do not need rwfury installed.
rwfury = types.ModuleType("rwfury")
rwfury.__path__ = []
rwfury.Col = object
rwfury.Dff = object
parts = types.ModuleType("rwfury.dff_parts")
parts.__path__ = []
mesh_export = types.ModuleType("rwfury.dff_parts.mesh_export")
mesh_export.expand_bin_mesh_indices = lambda indices, flags: indices
sys.modules.setdefault("rwfury", rwfury)
sys.modules.setdefault("rwfury.dff_parts", parts)
sys.modules.setdefault("rwfury.dff_parts.mesh_export", mesh_export)

def load_module(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    assert spec and spec.loader
    spec.loader.exec_module(module)
    return module

compare = load_module("colgen_rwfury_compare_test", ORACLE / "rwfury_compare.py")
merge = load_module("colgen_merge_verification_test", ORACLE / "merge_verification_reports.py")


class FloatComparisonTests(unittest.TestCase):
    def test_none_is_not_an_alias_for_nonfinite(self):
        self.assertTrue(compare.float_equal(None, None, 1e-6))
        self.assertFalse(compare.float_equal(None, float("nan"), 1e-6))
        self.assertFalse(compare.float_equal(None, float("inf"), 1e-6))

    def test_nan_and_infinity_semantics_are_explicit(self):
        self.assertTrue(compare.float_equal(float("nan"), float("nan"), 1e-6))
        self.assertTrue(compare.float_equal(float("inf"), float("inf"), 1e-6))
        self.assertFalse(compare.float_equal(float("inf"), float("-inf"), 1e-6))

    def test_numeric_comparison_retains_every_mismatch(self):
        diff = compare.Differential()
        diff.numbers("DIFF", "$.values", [1.0, 2.0, 3.0], [9.0, 8.0, 3.0], "values differ", 1e-6)
        self.assertEqual(2, len(diff.differences))
        self.assertEqual(["$.values[0]", "$.values[1]"], [item["path"] for item in diff.differences])

    def test_material_slot_aliases_are_explicitly_unsupported(self):
        self.assertFalse(compare.material_slots_have_aliases([0, 1, 2], 3))
        self.assertTrue(compare.material_slots_have_aliases([0, 1, 1, 2], 3))
        self.assertTrue(compare.material_slots_have_aliases([0, 2], 2))

    def test_exact_array_diagnostics_are_bounded_without_losing_counts(self):
        diff = compare.Differential()
        diff.exact("DIFF", "$.items", list(range(250)), list(range(250, 500)), "values differ")
        stats = diff.exact_statistics["$.items"]
        self.assertEqual(250, stats["mismatch_count"])
        self.assertEqual(200, stats["detail_count"])
        self.assertTrue(stats["details_truncated"])
        self.assertEqual(200, len(diff.differences))
        self.assertEqual("$.items[0]", stats["first_mismatch"]["path"])

    def test_exact_comparison_distinguishes_integer_and_float_types(self):
        diff = compare.Differential()
        diff.exact("DIFF", "$.value", 1, 1.0, "exact scalar differs")
        self.assertEqual("MISMATCH", diff.field_coverage[-1]["status"])

    def test_numeric_length_mismatch_does_not_hide_overlapping_value_mismatches(self):
        diff = compare.Differential()
        diff.numbers("DIFF", "$.coords", [1.0, 2.0, 3.0], [9.0, 2.0],
                     "coordinate mismatch", 1e-6)
        stats = diff.numerical_statistics["$.coords"]
        self.assertEqual(2, stats["mismatch_count"])
        self.assertEqual("$.coords.length", stats["first_mismatch"]["path"])
        self.assertEqual(["$.coords.length", "$.coords[0]"],
                         [item["path"] for item in diff.differences])

    def test_numeric_statistics_retain_all_mismatches(self):
        diff = compare.Differential()
        diff.numbers("DIFF", "$.coords", [0.0, 2.0, 3.0], [0.0, 2.5, 4.0], "coordinate mismatch", 1e-6)
        stats = diff.numerical_statistics["$.coords"]
        self.assertEqual(3, stats["compared_count"])
        self.assertEqual(2, stats["mismatch_count"])
        self.assertEqual("$.coords[1]", stats["first_mismatch"]["path"])
        self.assertAlmostEqual(1.0, stats["max_absolute_error"])

    def test_raw_float32_identity_distinguishes_signed_zero(self):
        import struct
        diff = compare.Differential()
        negative_zero = struct.unpack("<I", struct.pack("<f", -0.0))[0]
        diff.raw_float32_bits("$.frame", [negative_zero], [-0.0])
        self.assertEqual("VERIFIED", diff.field_coverage[-1]["status"])
        diff.raw_float32_bits("$.frame", [negative_zero], [0.0])
        self.assertEqual("MISMATCH", diff.field_coverage[-1]["status"])

    def test_processing_config_verification_states(self):
        config_json = json.dumps({"x": 1}, separators=(",", ":"))
        digest = __import__("hashlib").sha256(config_json.encode("utf-8")).hexdigest()
        self.assertEqual(("PASS", digest), compare.verify_processing_config({"canonical_json": config_json, "sha256": digest}))
        self.assertEqual(("FAIL", "0" * 64), compare.verify_processing_config({"canonical_json": config_json, "sha256": "0" * 64}))
        self.assertEqual(("NOT_VERIFIED", None), compare.verify_processing_config({}))
        self.assertEqual(("FAIL", "Z" * 64), compare.verify_processing_config({"canonical_json": config_json, "sha256": "Z" * 64}))

    def test_malformed_col3_magic_diagnostic_is_json_serializable(self):
        diff = compare.Differential()
        cpp = {
            "sphere_count": 0, "box_count": 0, "faces": [],
            "line_count": 0, "expected_header_flags": 0,
            "shadow_faces": [], "shadow_vertices": [], "vertices": [],
        }
        compare.compare_col3_header(cpp, b"NOPE" + bytes(116), diff)
        encoded = json.dumps(diff.differences)
        self.assertIn("DIFF_COL3_HEADER", encoded)
        self.assertTrue(any(item["path"] == "$.header.magic" for item in diff.differences))

    def test_processing_config_failure_diagnostic_is_preserved(self):
        diff = compare.Differential()
        compare.record_processing_config_diagnostic(diff, "FAIL", "0" * 64)
        combined = compare.combine_diagnostics([], diff.differences)
        self.assertEqual(1, len(combined))
        self.assertEqual("DIFF_PROCESSING_CONFIG_IDENTITY", combined[0]["code"])
        self.assertEqual("rwfury_compare", combined[0]["provenance"])

    def test_processing_config_identity_is_deterministic(self):
        config = {"a": 1, "b": 2}
        canonical = json.dumps(config, sort_keys=True, separators=(",", ":"))
        digest = __import__("hashlib").sha256(canonical.encode("utf-8")).hexdigest()
        first = compare.compute_execution_identity("schema", "a" * 64, "b" * 64, "commit", digest)
        second = compare.compute_execution_identity("schema", "a" * 64, "b" * 64, "commit", digest)
        self.assertEqual(first, second)
        self.assertNotEqual(first, compare.compute_execution_identity("schema", "a" * 64, "b" * 64, "commit", "0" * 64))

    def test_nan_payload_identity_is_not_claimed(self):
        diff = compare.Differential()
        diff.raw_float32_bits("$.frame", [0x7FC00001], [float("nan")])
        self.assertEqual("UNSUPPORTED", diff.field_coverage[-1]["status"])

    def test_upstream_and_oracle_diagnostics_are_both_retained(self):
        cpp = [{"code": "CPP_WARN", "severity": "WARNING", "message": "upstream warning"}]
        oracle = [{"code": "ORACLE_DIFF", "severity": "CRITICAL", "message": "oracle mismatch"}]
        combined = compare.combine_diagnostics(cpp, oracle)
        self.assertEqual(["CPP_WARN", "ORACLE_DIFF"], [item["code"] for item in combined])
        self.assertEqual(["cpp_host", "rwfury_compare"], [item["provenance"] for item in combined])
        self.assertEqual("rwfury==0.6.1", combined[1]["reference"])
        self.assertNotIn("provenance", cpp[0])


class ReleaseGateTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.host_path = self.root / "host.json"
        self.android_path = self.root / "android.json"
        self.output_path = self.root / "merged.json"
        base = {
            "schema": "colgen.verification.v1",
            "contract_version": "1.0.0",
            "execution_id": "execution-001",
            "fixture": {"sha256": "a" * 64, "byte_size": 4},
            "engine": {"commit": "deadbeef", "run_id": "run-001", "run_attempt": "1"},
            "provenance": {
                "processing_config_sha256": "a" * 64,
                "fixture_sha256": "a" * 64,
                "col3_sha256": "b" * 64,
                "cpp_commit": "deadbeef",
                "execution_id": "execution-001",
                "rwfury_version": "0.6.1",
                "rwfury_source_revision": "24d7460bf3ff1f8171d45e086774aba596fd3bed",
            },
            "stages": {
                "dff_intake": {"status": "PASS"},
                "col3_generation": {"status": "PASS", "sha256": "b" * 64},
                "col3_readback": {"status": "PASS"},
                "independent_dff": {"status": "PASS"},
                "independent_col3": {"status": "PASS"},
                "provenance": {"status": "PASS"},
            },
            "differences": [],
        }
        android = {
            **base,
            "stages": {
                "android_runtime": {"status": "PASS"},
                "android_dff_parity": {"status": "PASS"},
            },
        }
        self.write_reports(base, android)

    def tearDown(self):
        self.tmp.cleanup()

    def write_reports(self, host, android):
        self.host_path.write_text(json.dumps(host), encoding="utf-8")
        self.android_path.write_text(json.dumps(android), encoding="utf-8")

    def run_merge(self):
        argv = [
            "merge_verification_reports.py",
            "--host", str(self.host_path),
            "--android", str(self.android_path),
            "--output", str(self.output_path),
        ]
        with patch.object(sys, "argv", argv), contextlib.redirect_stdout(io.StringIO()):
            return merge.main()

    def test_real_col_fixture_is_not_a_required_stage(self):
        self.assertEqual(0, self.run_merge())
        result = json.loads(self.output_path.read_text(encoding="utf-8"))
        self.assertEqual("PASS", result["release_gate"]["status"])
        self.assertNotIn("independent_real_col_fixture", merge.REQUIRED_STAGES)
        self.assertEqual(compare.REQUIRED_STAGES, merge.REQUIRED_STAGES)
        self.assertEqual(merge.REQUIRED_STAGES, tuple(merge.VERIFICATION_CONTRACT["required_stages"]))
        self.assertEqual(compare.VALID_STATUSES, merge.VALID_STATUSES)

    def test_missing_android_dff_parity_is_blocked(self):
        android = json.loads(self.android_path.read_text(encoding="utf-8"))
        android["stages"].pop("android_dff_parity")
        self.write_reports(json.loads(self.host_path.read_text()), android)
        self.assertEqual(0, self.run_merge())
        result = json.loads(self.output_path.read_text(encoding="utf-8"))
        self.assertEqual("BLOCKED", result["release_gate"]["status"])

    def test_unknown_stage_status_fails(self):
        host = json.loads(self.host_path.read_text(encoding="utf-8"))
        host["stages"]["dff_intake"]["status"] = "MAYBE"
        self.write_reports(host, json.loads(self.android_path.read_text()))
        self.assertEqual(1, self.run_merge())
        result = json.loads(self.output_path.read_text(encoding="utf-8"))
        self.assertEqual("FAIL", result["release_gate"]["status"])
        self.assertTrue(any(x["code"] == "DIFF_INVALID_STAGE_STATUS" for x in result["differences"]))

    def test_missing_fixture_is_allowed_only_when_intake_not_passed(self):
        host = json.loads(self.host_path.read_text(encoding="utf-8"))
        android = json.loads(self.android_path.read_text(encoding="utf-8"))
        host["fixture"]["sha256"] = ""
        android["fixture"]["sha256"] = ""
        host["stages"]["dff_intake"]["status"] = "BLOCKED"
        android["stages"]["dff_intake"] = {"status": "BLOCKED"}
        host["stages"]["provenance"] = {"status": "NOT_VERIFIED"}
        android["stages"]["provenance"] = {"status": "NOT_VERIFIED"}
        host.pop("provenance", None)
        android.pop("provenance", None)
        self.write_reports(host, android)
        self.assertEqual(0, self.run_merge())
        result = json.loads(self.output_path.read_text(encoding="utf-8"))
        self.assertEqual("BLOCKED", result["release_gate"]["status"])

    def test_warning_diagnostic_is_preserved_without_failing_gate(self):
        host = json.loads(self.host_path.read_text(encoding="utf-8"))
        host["differences"] = [{"code": "CPP_WARN", "severity": "WARNING"}]
        self.write_reports(host, json.loads(self.android_path.read_text()))
        self.assertEqual(0, self.run_merge())
        result = json.loads(self.output_path.read_text(encoding="utf-8"))
        self.assertEqual("PASS", result["release_gate"]["status"])
        self.assertEqual("cpp_host", result["differences"][0]["provenance"])

    def test_repeated_merge_is_deterministic(self):
        self.assertEqual(0, self.run_merge())
        first = self.output_path.read_bytes()
        self.output_path.unlink()
        self.assertEqual(0, self.run_merge())
        self.assertEqual(first, self.output_path.read_bytes())

    def test_gate_001_required_stages_match_unified_contract(self):
        self.assertEqual(
            ("dff_intake", "col3_generation", "col3_readback", "independent_dff",
             "independent_col3", "android_runtime", "android_dff_parity", "provenance"),
            merge.REQUIRED_STAGES,
        )

    def test_gate_006_host_android_commit_mismatch_fails(self):
        android = json.loads(self.android_path.read_text(encoding="utf-8"))
        android["engine"]["commit"] = "different-commit"
        self.write_reports(json.loads(self.host_path.read_text()), android)
        self.assertEqual(1, self.run_merge())
        result = json.loads(self.output_path.read_text(encoding="utf-8"))
        self.assertEqual("FAIL", result["release_gate"]["status"])
        self.assertTrue(any(x["code"] == "DIFF_ANDROID_COMMIT_PARITY" for x in result["differences"]))

    def test_gate_007_host_android_fixture_mismatch_fails(self):
        android = json.loads(self.android_path.read_text(encoding="utf-8"))
        android["fixture"]["sha256"] = "b" * 64
        self.write_reports(json.loads(self.host_path.read_text()), android)
        self.assertEqual(1, self.run_merge())
        result = json.loads(self.output_path.read_text(encoding="utf-8"))
        self.assertEqual("FAIL", result["release_gate"]["status"])
        self.assertTrue(any(x["code"] == "DIFF_FIXTURE_IDENTITY" for x in result["differences"]))

    def test_gate_008_missing_required_stage_is_not_run_and_blocks(self):
        host = json.loads(self.host_path.read_text(encoding="utf-8"))
        host["stages"].pop("independent_dff")
        self.write_reports(host, json.loads(self.android_path.read_text()))
        self.assertEqual(0, self.run_merge())
        result = json.loads(self.output_path.read_text(encoding="utf-8"))
        self.assertEqual("BLOCKED", result["release_gate"]["status"])

    def test_gate_010_host_android_execution_id_mismatch_fails(self):
        android = json.loads(self.android_path.read_text(encoding="utf-8"))
        android["execution_id"] = "execution-from-another-run"
        self.write_reports(json.loads(self.host_path.read_text()), android)
        self.assertEqual(1, self.run_merge())
        result = json.loads(self.output_path.read_text(encoding="utf-8"))
        self.assertTrue(any(x["code"] == "DIFF_EXECUTION_IDENTITY" for x in result["differences"]))

    def test_gate_011_missing_execution_id_fails_when_intake_passed(self):
        android = json.loads(self.android_path.read_text(encoding="utf-8"))
        android.pop("execution_id")
        self.write_reports(json.loads(self.host_path.read_text()), android)
        self.assertEqual(1, self.run_merge())
        result = json.loads(self.output_path.read_text(encoding="utf-8"))
        self.assertTrue(any(x["code"] == "DIFF_MISSING_EXECUTION_ID" for x in result["differences"]))

    def test_gate_009_no_fixture_evidence_remains_blocked(self):
        host = json.loads(self.host_path.read_text(encoding="utf-8"))
        android = json.loads(self.android_path.read_text(encoding="utf-8"))
        for report in (host, android):
            report["fixture"]["sha256"] = ""
            report["stages"]["dff_intake"] = {"status": "BLOCKED"}
            report["stages"]["provenance"] = {"status": "NOT_VERIFIED"}
            report.pop("provenance", None)
        self.write_reports(host, android)
        self.assertEqual(0, self.run_merge())
        result = json.loads(self.output_path.read_text(encoding="utf-8"))
        self.assertEqual("BLOCKED", result["release_gate"]["status"])

    def test_unknown_contract_version_is_rejected(self):
        android = json.loads(self.android_path.read_text(encoding="utf-8"))
        android["contract_version"] = "999.0.0"
        self.write_reports(json.loads(self.host_path.read_text()), android)
        with self.assertRaises(SystemExit):
            self.run_merge()

    def test_android_cannot_overwrite_host_owned_stage(self):
        host = json.loads(self.host_path.read_text(encoding="utf-8"))
        android = json.loads(self.android_path.read_text(encoding="utf-8"))
        host["stages"]["col3_generation"] = {"status": "FAIL", "sha256": "b" * 64}
        android["stages"]["col3_generation"] = {"status": "PASS", "sha256": "b" * 64}
        self.write_reports(host, android)
        self.assertEqual(1, self.run_merge())
        result = json.loads(self.output_path.read_text(encoding="utf-8"))
        self.assertEqual("FAIL", result["stages"]["col3_generation"]["status"])
        self.assertTrue(any(x["code"] == "DIFF_HOST_STAGE_PARITY" for x in result["differences"]))

    def test_unknown_android_stage_is_rejected(self):
        android = json.loads(self.android_path.read_text(encoding="utf-8"))
        android["stages"]["invented_stage"] = {"status": "PASS"}
        self.write_reports(json.loads(self.host_path.read_text()), android)
        self.assertEqual(1, self.run_merge())
        result = json.loads(self.output_path.read_text(encoding="utf-8"))
        self.assertTrue(any(x["code"] == "DIFF_UNKNOWN_STAGE" for x in result["differences"]))

    def test_verified_host_provenance_must_match_android(self):
        host = json.loads(self.host_path.read_text(encoding="utf-8"))
        android = json.loads(self.android_path.read_text(encoding="utf-8"))
        host["provenance"] = {
            "processing_config_sha256": "a" * 64,
            "fixture_sha256": "a" * 64,
            "col3_sha256": "b" * 64,
            "cpp_commit": "deadbeef",
            "execution_id": "execution-001",
            "rwfury_version": "0.6.1",
            "rwfury_source_revision": "24d7460bf3ff1f8171d45e086774aba596fd3bed",
        }
        android["provenance"] = dict(host["provenance"])
        host["stages"]["provenance"] = {"status": "PASS"}
        android["provenance"]["processing_config_sha256"] = "d" * 64
        self.write_reports(host, android)
        self.assertEqual(1, self.run_merge())
        result = json.loads(self.output_path.read_text(encoding="utf-8"))
        self.assertTrue(any(x["code"] == "DIFF_PROVENANCE_PARITY" for x in result["differences"]))

    def test_ci_run_identity_mismatch_fails(self):
        android = json.loads(self.android_path.read_text(encoding="utf-8"))
        android["engine"]["run_id"] = "old-run"
        self.write_reports(json.loads(self.host_path.read_text()), android)
        self.assertEqual(1, self.run_merge())
        result = json.loads(self.output_path.read_text(encoding="utf-8"))
        self.assertTrue(any(x["code"] == "DIFF_ANDROID_RUN_IDENTITY" for x in result["differences"]))

    def test_execution_identity_is_checked_even_when_intake_is_blocked(self):
        host = json.loads(self.host_path.read_text(encoding="utf-8"))
        android = json.loads(self.android_path.read_text(encoding="utf-8"))
        host["stages"]["dff_intake"] = {"status": "BLOCKED"}
        android["execution_id"] = "stale-run"
        self.write_reports(host, android)
        self.assertEqual(1, self.run_merge())
        result = json.loads(self.output_path.read_text(encoding="utf-8"))
        self.assertTrue(any(x["code"] == "DIFF_EXECUTION_IDENTITY" for x in result["differences"]))

    def test_unknown_severity_fails_closed(self):
        host = json.loads(self.host_path.read_text(encoding="utf-8"))
        host["differences"] = [{"code": "ODD", "severity": "MAYBE"}]
        self.write_reports(host, json.loads(self.android_path.read_text()))
        self.assertEqual(1, self.run_merge())
        result = json.loads(self.output_path.read_text(encoding="utf-8"))
        self.assertEqual("FAIL", result["release_gate"]["status"])

    def test_merge_refuses_to_overwrite_existing_report(self):
        self.output_path.write_text("keep", encoding="utf-8")
        with self.assertRaises(SystemExit):
            self.run_merge()
        self.assertEqual("keep", self.output_path.read_text(encoding="utf-8"))

    def test_unknown_schema_is_rejected(self):
        android = json.loads(self.android_path.read_text(encoding="utf-8"))
        android["schema"] = "colgen.verification.v999"
        self.write_reports(json.loads(self.host_path.read_text()), android)
        with self.assertRaises(SystemExit):
            self.run_merge()


if __name__ == "__main__":
    unittest.main(verbosity=2)
