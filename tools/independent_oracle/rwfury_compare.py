#!/usr/bin/env python3
"""Differential DFF/COL3 verification against the pinned rwfury reference parser.

This tool never treats rwfury as an infallible specification. Every mismatch is
reported with a stable DIFF_* code and must be reconciled against format rules
and the pinned fixture observations.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import platform
import sys
from pathlib import Path
from typing import Any

from rwfury import Col, Dff
from rwfury.dff_parts.mesh_export import expand_bin_mesh_indices

RW_FURY_VERSION = "0.6.1"
RW_FURY_SOURCE_REVISION = "24d7460bf3ff1f8171d45e086774aba596fd3bed"
CONTRACT_PATH = Path(__file__).with_name("verification_contract.v1.json")
VERIFICATION_CONTRACT = json.loads(CONTRACT_PATH.read_text(encoding="utf-8"))
if VERIFICATION_CONTRACT.get("schema") != "colgen.verification.v1":
    raise RuntimeError("unsupported independent-oracle verification contract")
REQUIRED_STAGES = tuple(VERIFICATION_CONTRACT["required_stages"])
VALID_STATUSES = frozenset(VERIFICATION_CONTRACT["allowed_statuses"])
DFF_FLOAT_TOLERANCE = 1.0e-6
COL_FLOAT_TOLERANCE = 1.0e-7


def float_equal(left: Any, right: Any, tolerance: float) -> bool:
    # Missing values are structural states, never aliases for NaN or infinity.
    if left is None or right is None:
        return left is None and right is None
    try:
        a, b = float(left), float(right)
    except (TypeError, ValueError):
        return False
    if math.isnan(a) or math.isnan(b):
        return math.isnan(a) and math.isnan(b)
    if math.isinf(a) or math.isinf(b):
        return a == b
    return math.isclose(a, b, rel_tol=tolerance, abs_tol=tolerance)


class Differential:
    def __init__(self) -> None:
        self.differences: list[dict[str, Any]] = []
        self.field_coverage: list[dict[str, Any]] = []

    def unsupported(self, path: str, reason: str, mandatory: bool = True) -> None:
        self.field_coverage.append({
            "path": path, "status": "UNSUPPORTED",
            "mandatory": mandatory, "reason": reason,
        })

    def mismatch(
        self,
        code: str,
        path: str,
        cpp_value: Any,
        reference_value: Any,
        message: str,
        tolerance: Any = None,
        severity: str = "CRITICAL",
    ) -> None:
        item: dict[str, Any] = {
            "code": code,
            "severity": severity,
            "path": path,
            "message": message,
            "cpp_value": cpp_value,
            "reference_value": reference_value,
        }
        if tolerance is not None:
            item["tolerance"] = tolerance
        self.differences.append(item)

    def exact(self, code: str, path: str, left: Any, right: Any, message: str) -> None:
        if left != right:
            self.mismatch(code, path, left, right, message)

    def numbers(
        self, code: str, path: str, left: list[Any], right: list[Any],
        message: str, tolerance: float,
    ) -> None:
        if len(left) != len(right):
            self.mismatch(code, path + ".length", len(left), len(right), message + " (length differs)")
            return
        for index, (a, b) in enumerate(zip(left, right)):
            if not float_equal(a, b, tolerance):
                self.mismatch(
                    code, f"{path}[{index}]", a, b, message,
                    {"absolute": tolerance, "relative": tolerance},
                )


def combine_diagnostics(
    upstream: list[dict[str, Any]], oracle: list[dict[str, Any]],
) -> list[dict[str, Any]]:
    """Retain both diagnostic streams in deterministic source order."""
    combined = [
        {**item, "provenance": item.get("provenance", "cpp_host")}
        for item in upstream
    ]
    combined.extend(
        {**item, "provenance": "rwfury_compare", "reference": f"rwfury=={RW_FURY_VERSION}"}
        for item in oracle
    )
    return combined


def compute_execution_identity(
    schema: str, fixture_sha256: str, col3_sha256: str, cpp_commit: str,
) -> str:
    identity = {
        "schema": schema,
        "fixture_sha256": fixture_sha256,
        "col3_sha256": col3_sha256,
        "cpp_commit": cpp_commit,
        "rwfury_version": RW_FURY_VERSION,
        "rwfury_source_revision": RW_FURY_SOURCE_REVISION,
    }
    encoded = json.dumps(identity, sort_keys=True, separators=(",", ":")).encode("utf-8")
    return hashlib.sha256(encoded).hexdigest()


def flatten_pairs(values: list[tuple[float, float]]) -> list[float]:
    return [component for pair in values for component in pair]


def flatten_vec3(values: list[tuple[float, float, float]]) -> list[float]:
    return [component for vertex in values for component in vertex]


def flatten_rgba(values: list[tuple[int, int, int, int]]) -> list[int]:
    return [component for color in values for component in color]


def compare_dff(cpp: dict[str, Any], reference: Dff, diff: Differential) -> None:
    cpp_geometries = cpp.get("geometries", [])
    diff.exact("DIFF_DFF_STRUCTURE", "$.geometries.length",
               len(cpp_geometries), len(reference.geometries),
               "Geometry record count differs.")
    diff.exact("DIFF_DFF_STRUCTURE", "$.frames.length",
               len(cpp.get("frames", [])), len(reference.frames),
               "Frame record count differs.")
    diff.exact("DIFF_DFF_STRUCTURE", "$.atomics.length",
               len(cpp.get("atomics", [])), len(reference.atomics),
               "Atomic record count differs.")

    for geometry_index, cpp_geom in enumerate(cpp_geometries[:len(reference.geometries)]):
        ref_geom = reference.geometries[geometry_index]
        base = f"$.geometries[{geometry_index}]"
        diff.exact("DIFF_DFF_STRUCTURE", base + ".flags",
                   cpp_geom["flags"], ref_geom.flags, "Geometry flags differ.")
        diff.exact("DIFF_DFF_STRUCTURE", base + ".vertex_count",
                   cpp_geom["vertex_count"], len(ref_geom.vertices),
                   "Geometry vertex count differs.")
        diff.numbers("DIFF_VERTEX_POSITION", base + ".vertices",
                     flatten_vec3(cpp_geom["vertices"]), flatten_vec3(ref_geom.vertices),
                     "Source-space vertex coordinates differ.", DFF_FLOAT_TOLERANCE)

        cpp_struct = [row[:4] for row in cpp_geom["struct_triangles"]]
        ref_struct = [list(triangle) for triangle in ref_geom.triangles]
        diff.exact("DIFF_DFF_TOPOLOGY", base + ".struct_triangles",
                   cpp_struct, ref_struct, "STRUCT triangle order, winding, or material slot differs.")

        cpp_splits = cpp_geom["bin_mesh_splits"]
        ref_bin_mesh = ref_geom.bin_mesh
        if (ref_bin_mesh is None) != (len(cpp_splits) == 0):
            diff.mismatch("DIFF_DFF_BINMESH", base + ".bin_mesh",
                          len(cpp_splits), None if ref_bin_mesh is None else len(ref_bin_mesh.splits),
                          "BinMesh presence differs.")
        elif ref_bin_mesh is not None:
            diff.exact("DIFF_DFF_BINMESH", base + ".bin_mesh.face_type",
                       cpp_geom["bin_mesh_face_type"], ref_bin_mesh.flags,
                       "BinMesh face type differs.")
            diff.exact("DIFF_DFF_BINMESH", base + ".bin_mesh.splits.length",
                       len(cpp_splits), len(ref_bin_mesh.splits),
                       "BinMesh split count differs.")
            expanded_triangles: list[list[int]] = []
            for split_index, (cpp_split, ref_split) in enumerate(
                zip(cpp_splits, ref_bin_mesh.splits)
            ):
                split_path = f"{base}.bin_mesh_splits[{split_index}]"
                diff.exact("DIFF_DFF_BINMESH", split_path + ".material_slot",
                           cpp_split["material_slot"], ref_split.material_index,
                           "BinMesh split material slot differs.")
                diff.exact("DIFF_DFF_BINMESH", split_path + ".indices",
                           cpp_split["indices"], ref_split.indices,
                           "BinMesh source index stream differs.")
                expanded = expand_bin_mesh_indices(ref_split.indices, ref_bin_mesh.flags)
                for i in range(0, len(expanded) - 2, 3):
                    expanded_triangles.append([
                        expanded[i], expanded[i + 1], expanded[i + 2],
                        ref_split.material_index,
                    ])
            cpp_bin = [row[:4] for row in cpp_geom["bin_mesh_triangles"]]
            diff.exact("DIFF_DFF_BINMESH", base + ".bin_mesh_triangles",
                       cpp_bin, expanded_triangles,
                       "Expanded BinMesh topology or split material binding differs.")

        cpp_uv = cpp_geom["uv_sets"]
        diff.exact("DIFF_DFF_ATTRIBUTES", base + ".uv_set_count",
                   len(cpp_uv), len(ref_geom.texcoord_sets), "UV set count differs.")
        for uv_index, (cpp_set, ref_set) in enumerate(zip(cpp_uv, ref_geom.texcoord_sets)):
            diff.numbers("DIFF_DFF_UV", f"{base}.uv_sets[{uv_index}]",
                         cpp_set, flatten_pairs(ref_set), "UV coordinates differ.",
                         DFF_FLOAT_TOLERANCE)

        diff.exact("DIFF_DFF_ATTRIBUTES", base + ".has_normals",
                   cpp_geom["has_normals"], bool(ref_geom.normals),
                   "Normal-presence marker differs.")
        if ref_geom.normals:
            diff.numbers("DIFF_DFF_NORMAL", base + ".normals",
                         [v for xyz in cpp_geom["normals"] for v in xyz],
                         flatten_vec3(ref_geom.normals), "Vertex normals differ.",
                         DFF_FLOAT_TOLERANCE)

        diff.exact("DIFF_DFF_ATTRIBUTES", base + ".vertex_colors_rgba",
                   cpp_geom["vertex_colors_rgba"], flatten_rgba(ref_geom.vertex_colors),
                   "Prelight RGBA bytes differ.")
        diff.exact("DIFF_DFF_MATERIAL", base + ".materials.length",
                   len(cpp_geom["materials"]), len(ref_geom.materials),
                   "Material definition count differs.")
        for material_index, (cpp_mat, ref_mat) in enumerate(
            zip(cpp_geom["materials"], ref_geom.materials)
        ):
            material_path = f"{base}.materials[{material_index}]"
            diff.exact("DIFF_DFF_MATERIAL", material_path + ".color_rgba",
                       cpp_mat["color_rgba"], list(ref_mat.color),
                       "Material RGBA differs.")
            diff.numbers("DIFF_DFF_MATERIAL", material_path + ".properties",
                         [cpp_mat["ambient"], cpp_mat["specular"], cpp_mat["diffuse"]],
                         [ref_mat.ambient, ref_mat.specular, ref_mat.diffuse],
                         "Material ambient/specular/diffuse values differ.",
                         DFF_FLOAT_TOLERANCE)

        if ref_geom.morph_targets:
            diff.numbers("DIFF_DFF_MORPH", base + ".morph_target_sphere",
                         cpp_geom["morph_target_sphere"],
                         list(ref_geom.morph_targets[0].bounding_sphere),
                         "Morph target bounding sphere differs.", DFF_FLOAT_TOLERANCE)

    cpp_frames = cpp.get("frames", [])
    for index, (cpp_frame, ref_frame) in enumerate(zip(cpp_frames, reference.frames)):
        base = f"$.frames[{index}]"
        diff.exact("DIFF_DFF_TRANSFORM", base + ".parent",
                   cpp_frame["parent"], ref_frame.parent, "Frame parent index differs.")
        transform = cpp_frame["transform"]
        ref_transform = [
            *ref_frame.rotation_matrix,
            *ref_frame.position,
        ]
        cpp_transform = [
            transform[0], transform[4], transform[8],
            transform[1], transform[5], transform[9],
            transform[2], transform[6], transform[10],
            transform[12], transform[13], transform[14],
        ]
        diff.numbers("DIFF_DFF_TRANSFORM", base + ".local_transform",
                     cpp_transform, ref_transform,
                     "Frame local transform differs.", DFF_FLOAT_TOLERANCE)

    for index, (cpp_atomic, ref_atomic) in enumerate(
        zip(cpp.get("atomics", []), reference.atomics)
    ):
        base = f"$.atomics[{index}]"
        diff.exact("DIFF_DFF_ATOMIC", base + ".frame",
                   cpp_atomic["frame"], ref_atomic.frame_index,
                   "Atomic frame reference differs.")
        diff.exact("DIFF_DFF_ATOMIC", base + ".geometry",
                   cpp_atomic["geometry"], ref_atomic.geometry_index,
                   "Atomic Geometry reference differs.")
        diff.exact("DIFF_DFF_ATOMIC", base + ".flags",
                   cpp_atomic["flags"], ref_atomic.flags,
                   "Atomic flags differ.")


def compare_col3(cpp: dict[str, Any], reference_bytes: bytes, diff: Differential) -> None:
    reference = Col.from_bytes(reference_bytes)
    diff.exact("DIFF_COL3_STRUCTURE", "$.models.length",
               1, len(reference.models), "rwfury did not decode exactly one COL model.")
    if not reference.models:
        return
    model = reference.models[0]
    diff.exact("DIFF_COL3_STRUCTURE", "$.version", cpp["format"], model.version,
               "COL version differs.")
    diff.exact("DIFF_COL3_STRUCTURE", "$.model_name", cpp["model_name"], model.name,
               "COL model name differs.")
    diff.exact("DIFF_COL3_STRUCTURE", "$.model_id", cpp["model_id"], model.model_id,
               "COL model ID differs.")
    diff.numbers("DIFF_COL3_BOUNDS", "$.bounds_min", cpp["bounds_min"], list(model.bounds.min),
                 "COL minimum bounds differ.", COL_FLOAT_TOLERANCE)
    diff.numbers("DIFF_COL3_BOUNDS", "$.bounds_max", cpp["bounds_max"], list(model.bounds.max),
                 "COL maximum bounds differ.", COL_FLOAT_TOLERANCE)
    diff.numbers("DIFF_COL3_BOUNDS", "$.bounds_center", cpp["bounds_center"], list(model.bounds.center),
                 "COL bounds center differs.", COL_FLOAT_TOLERANCE)
    diff.numbers("DIFF_COL3_BOUNDS", "$.bounds_radius", [cpp["bounds_radius"]], [model.bounds.radius],
                 "COL bounds radius differs.", COL_FLOAT_TOLERANCE)
    diff.numbers("DIFF_COL3_VERTEX", "$.vertices",
                 flatten_vec3(cpp["vertices"]), flatten_vec3(model.vertices),
                 "Decoded COL vertex coordinates differ.", COL_FLOAT_TOLERANCE)
    diff.exact("DIFF_COL3_STRUCTURE", "$.spheres.length",
               cpp["sphere_count"], len(model.spheres), "COL sphere count differs.")
    diff.exact("DIFF_COL3_STRUCTURE", "$.boxes.length",
               cpp["box_count"], len(model.boxes), "COL box count differs.")
    cpp_faces = cpp["faces"]
    # rwfury 0.6.1 ColFace exposes exactly a, b, c, material and light.
    # Compare only sourced fields; never fabricate reference padding.
    ref_faces = [[face.a, face.b, face.c, face.material, face.light]
                 for face in model.faces]
    cpp_face_projection = [[row[0], row[1], row[2], row[3], row[6]]
                           for row in cpp_faces]
    diff.exact("DIFF_COL3_FACE", "$.faces", cpp_face_projection, ref_faces,
               "COL face indices, material, or light differ.")
    diff.unsupported(
        "$.faces.canonical_slots[4:6]",
        "rwfury 0.6.1 ColFace does not expose these canonical face slots; independent semantic verification is unavailable.",
        mandatory=True,
    )
    diff.numbers("DIFF_COL3_VERTEX", "$.shadow_vertices",
                 flatten_vec3(cpp["shadow_vertices"]), flatten_vec3(model.shadow_vertices),
                 "COL3 shadow vertex coordinates differ.", COL_FLOAT_TOLERANCE)
    cpp_shadow_faces = cpp["shadow_faces"]
    ref_shadow_faces = [[face.a, face.b, face.c, face.material, face.light]
                        for face in model.shadow_faces]
    cpp_shadow_projection = [[row[0], row[1], row[2], row[3], row[6]]
                             for row in cpp_shadow_faces]
    diff.exact("DIFF_COL3_FACE", "$.shadow_faces", cpp_shadow_projection, ref_shadow_faces,
               "COL3 shadow face indices, material, or light differ.")
    diff.unsupported(
        "$.shadow_faces.canonical_slots[4:6]",
        "rwfury 0.6.1 ColFace does not expose these canonical shadow-face slots; independent semantic verification is unavailable.",
        mandatory=True,
    )


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--dff", required=True, type=Path)
    parser.add_argument("--col3", required=True, type=Path)
    parser.add_argument("--cpp-report", required=True, type=Path)
    parser.add_argument("--canonical-dff", required=True, type=Path)
    parser.add_argument("--canonical-col3", required=True, type=Path)
    parser.add_argument("--report", required=True, type=Path)
    args = parser.parse_args()

    report = json.loads(args.cpp_report.read_text(encoding="utf-8"))
    if report.get("schema") != VERIFICATION_CONTRACT["schema"]:
        raise SystemExit("unsupported C++ verification report schema")
    try:
        from importlib.metadata import version as package_version
        installed_version = package_version("rwfury")
    except Exception as error:
        raise SystemExit(f"unable to identify installed rwfury package: {error}") from error
    if installed_version != RW_FURY_VERSION:
        raise SystemExit(
            f"rwfury version mismatch: expected {RW_FURY_VERSION}, found {installed_version}"
        )
    canonical_dff = json.loads(args.canonical_dff.read_text(encoding="utf-8"))
    canonical_col3 = json.loads(args.canonical_col3.read_text(encoding="utf-8"))
    dff_bytes = args.dff.read_bytes()
    col3_bytes = args.col3.read_bytes()
    source_sha = hashlib.sha256(dff_bytes).hexdigest()
    col3_sha = hashlib.sha256(col3_bytes).hexdigest()
    cpp_commit = str(report.get("engine", {}).get("commit", ""))
    execution_id = compute_execution_identity(
        VERIFICATION_CONTRACT["schema"], source_sha, col3_sha, cpp_commit
    )
    report["execution_id"] = execution_id
    report["provenance"] = {
        "schema": VERIFICATION_CONTRACT["schema"],
        "contract_file": CONTRACT_PATH.name,
        "execution_id": execution_id,
        "fixture_id": report.get("fixture", {}).get("id"),
        "fixture_sha256": source_sha,
        "fixture_byte_size": len(dff_bytes),
        "col3_sha256": col3_sha,
        "col3_byte_size": len(col3_bytes),
        "cpp_commit": cpp_commit,
        "rwfury_version": RW_FURY_VERSION,
        "rwfury_source_revision": RW_FURY_SOURCE_REVISION,
        "host_platform": platform.system(),
        "host_architecture": platform.machine(),
        "processing_config_sha256": None,
        "processing_config_status": "UNAVAILABLE",
    }

    identity_diff = Differential()
    dff_diff = Differential()
    col_diff = Differential()
    if source_sha != report["fixture"]["sha256"]:
        identity_diff.mismatch("DIFF_FIXTURE_IDENTITY", "$.fixture.sha256",
                               report["fixture"]["sha256"], source_sha,
                               "C++ and rwfury did not receive identical DFF bytes.")
    if canonical_dff["fixture"]["sha256"] != source_sha:
        identity_diff.mismatch("DIFF_FIXTURE_IDENTITY", "$.canonical_dff.fixture.sha256",
                               canonical_dff["fixture"]["sha256"], source_sha,
                               "Canonical DFF projection is not bound to the supplied fixture.")
    expected_col_sha = report["stages"]["col3_generation"].get("sha256")
    if expected_col_sha != col3_sha:
        identity_diff.mismatch("DIFF_COL3_IDENTITY", "$.col3.sha256",
                               expected_col_sha, col3_sha,
                               "COL3 file hash differs from the C++ generation report.")

    try:
        reference_dff = Dff.from_bytes(dff_bytes)
        compare_dff(canonical_dff, reference_dff, dff_diff)
        report["stages"]["independent_dff"] = {
            "status": "FAIL" if dff_diff.differences else "PASS",
            "reference": f"rwfury=={RW_FURY_VERSION}",
            "geometry_count": len(reference_dff.geometries),
            "atomic_count": len(reference_dff.atomics),
            "frame_count": len(reference_dff.frames),
        }
    except Exception as error:  # Reference parse failures are evidence, not silent skips.
        dff_diff.mismatch("DIFF_REFERENCE_PARSE", "$.independent_dff",
                      "C++ parser succeeded", f"{type(error).__name__}: {error}",
                      "rwfury failed to parse the same DFF bytes.")
        report["stages"]["independent_dff"] = {
            "status": "FAIL", "reference": f"rwfury=={RW_FURY_VERSION}",
            "error": f"{type(error).__name__}: {error}",
        }

    try:
        compare_col3(canonical_col3, col3_bytes, col_diff)
        unsupported_mandatory = any(item.get("mandatory") for item in col_diff.field_coverage)
        report["stages"]["independent_col3"] = {
            "status": "FAIL" if col_diff.differences else "NOT_VERIFIED" if unsupported_mandatory else "PASS",
            "reference": f"rwfury=={RW_FURY_VERSION}",
            "byte_size": len(col3_bytes),
            "sha256": col3_sha,
        }
    except Exception as error:
        col_diff.mismatch("DIFF_REFERENCE_PARSE", "$.independent_col3",
                      "C++ COL3 readback succeeded", f"{type(error).__name__}: {error}",
                      "rwfury failed to parse the generated COL3 bytes.")
        report["stages"]["independent_col3"] = {
            "status": "FAIL", "reference": f"rwfury=={RW_FURY_VERSION}",
            "error": f"{type(error).__name__}: {error}",
        }

    # Preserve upstream C++ diagnostics; append oracle findings with provenance.
    upstream_differences = list(report.get("differences", []))
    oracle_differences = identity_diff.differences + dff_diff.differences + col_diff.differences
    report["differences"] = combine_diagnostics(upstream_differences, oracle_differences)
    report["field_coverage"] = {
        "independent_dff": dff_diff.field_coverage,
        "independent_col3": col_diff.field_coverage,
    }
    report["stages"]["provenance"] = {
        "status": "NOT_VERIFIED",
        "execution_id": execution_id,
        "message": "Processing configuration SHA-256 is not emitted by the C++ pipeline yet.",
    }
    statuses = [report.get("stages", {}).get(name, {}).get("status", "NOT_RUN")
                for name in REQUIRED_STAGES]
    valid_statuses = VALID_STATUSES
    invalid_statuses = [status for status in statuses
                        if not isinstance(status, str) or status not in valid_statuses]
    if invalid_statuses:
        report["differences"].append({
            "code": "DIFF_INVALID_STAGE_STATUS", "severity": "CRITICAL",
            "path": "$.stages",
            "message": "A required stage has an unknown or non-string status.",
            "cpp_value": statuses, "reference_value": sorted(valid_statuses),
            "provenance": "rwfury_compare",
        })
    critical_differences = [
        item for item in report["differences"]
        if not isinstance(item, dict) or item.get("severity", "CRITICAL") == "CRITICAL"
    ]
    if any(status == "FAIL" for status in statuses) or critical_differences:
        gate_status = "FAIL"
    elif all(status == "PASS" for status in statuses):
        gate_status = "PASS"
    else:
        gate_status = "BLOCKED"
    report["release_gate"] = {
        "status": gate_status,
        "message": (
            "All required verification lanes passed."
            if gate_status == "PASS"
            else "Differential verification completed; Android runtime remains a required release gate."
            if gate_status == "BLOCKED"
            else "One or more critical differential mismatches or parser failures remain unresolved."
        ),
    }
    args.report.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    print(json.dumps({
        "rwfury_version": RW_FURY_VERSION,
        "dff_status": report["stages"]["independent_dff"]["status"],
        "col3_status": report["stages"]["independent_col3"]["status"],
        "difference_count": len(report["differences"]),
        "release_gate": gate_status,
    }, indent=2))
    return 1 if gate_status == "FAIL" else 0


if __name__ == "__main__":
    raise SystemExit(main())
