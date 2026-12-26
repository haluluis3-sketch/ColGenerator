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
import struct
import sys
from pathlib import Path
from typing import Any

from rwfury import Col, Dff
from rwfury.dff_parts.mesh_export import expand_bin_mesh_indices

RW_FURY_VERSION = "0.6.1"
MAX_EXACT_DIAGNOSTIC_DETAILS = 200
RW_FURY_SOURCE_REVISION = "24d7460bf3ff1f8171d45e086774aba596fd3bed"
CONTRACT_PATH = Path(__file__).with_name("verification_contract.v1.json")
VERIFICATION_CONTRACT = json.loads(CONTRACT_PATH.read_text(encoding="utf-8"))
if VERIFICATION_CONTRACT.get("schema") != "colgen.verification.v1" or VERIFICATION_CONTRACT.get("contract_version") != "1.0.0":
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
        self.numerical_statistics: dict[str, dict[str, Any]] = {}
        self.exact_statistics: dict[str, dict[str, Any]] = {}

    def unsupported(self, path: str, reason: str, mandatory: bool = True) -> None:
        self.field_coverage.append({
            "path": path, "status": "UNSUPPORTED",
            "mandatory": mandatory, "reason": reason,
        })

    def not_applicable(self, path: str, reason: str) -> None:
        self.field_coverage.append({
            "path": path, "status": "NOT_APPLICABLE",
            "mandatory": False, "reason": reason,
        })

    def unavailable(self, path: str, reason: str, mandatory: bool = True) -> None:
        self.field_coverage.append({
            "path": path, "status": "UNAVAILABLE",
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
        mismatch_count = 0
        first_mismatch: dict[str, Any] | None = None
        details: list[tuple[str, Any, Any]] = []

        def visit(current_path: str, lhs: Any, rhs: Any) -> None:
            nonlocal mismatch_count, first_mismatch
            if isinstance(lhs, dict) and isinstance(rhs, dict):
                for key in sorted(set(lhs) | set(rhs)):
                    child_path = f"{current_path}.{key}"
                    if key not in lhs:
                        visit(child_path, "<missing>", rhs[key])
                    elif key not in rhs:
                        visit(child_path, lhs[key], "<missing>")
                    else:
                        visit(child_path, lhs[key], rhs[key])
                return
            if isinstance(lhs, (list, tuple)) and isinstance(rhs, (list, tuple)):
                if len(lhs) != len(rhs):
                    mismatch_count += 1
                    if first_mismatch is None:
                        first_mismatch = {"path": current_path + ".length", "left": len(lhs), "right": len(rhs)}
                    if len(details) < MAX_EXACT_DIAGNOSTIC_DETAILS:
                        details.append((current_path + ".length", len(lhs), len(rhs)))
                for index, (left_item, right_item) in enumerate(zip(lhs, rhs)):
                    visit(f"{current_path}[{index}]", left_item, right_item)
                return
            equal = type(lhs) is type(rhs) and lhs == rhs
            if not equal:
                mismatch_count += 1
                if first_mismatch is None:
                    first_mismatch = {"path": current_path, "left": lhs, "right": rhs}
                if len(details) < MAX_EXACT_DIAGNOSTIC_DETAILS:
                    details.append((current_path, lhs, rhs))

        visit(path, left, right)
        self.exact_statistics[path] = {
            "mismatch_count": mismatch_count,
            "first_mismatch": first_mismatch,
            "detail_count": len(details),
            "details_truncated": mismatch_count > len(details),
        }
        self.field_coverage.append({
            "path": path, "status": "VERIFIED" if mismatch_count == 0 else "MISMATCH",
            "mandatory": True, "comparison": "exact", "mismatch_count": mismatch_count,
        })
        for mismatch_path, lhs, rhs in details:
            self.mismatch(code, mismatch_path, lhs, rhs, message)

    def numbers(
        self, code: str, path: str, left: list[Any], right: list[Any],
        message: str, tolerance: float,
    ) -> None:
        stats = {"compared_count": min(len(left), len(right)), "mismatch_count": 0,
                 "first_mismatch": None, "max_absolute_error": 0.0,
                 "max_relative_error": 0.0, "rms_error": 0.0,
                 "non_finite_count": 0, "tolerance": tolerance}
        if len(left) != len(right):
            stats["mismatch_count"] = abs(len(left) - len(right))
            stats["first_mismatch"] = {"path": path + ".length", "left": len(left), "right": len(right)}
            self.numerical_statistics[path] = stats
            self.field_coverage.append({"path": path, "status": "MISMATCH", "mandatory": True,
                                        "comparison": "tolerant_numeric"})
            self.mismatch(code, path + ".length", len(left), len(right), message + " (length differs)")
            return
        squared_error = 0.0
        finite_count = 0
        for index, (a, b) in enumerate(zip(left, right)):
            if not float_equal(a, b, tolerance):
                stats["mismatch_count"] += 1
                if stats["first_mismatch"] is None:
                    stats["first_mismatch"] = {"path": f"{path}[{index}]", "left": a, "right": b}
                if isinstance(a, (int, float)) and isinstance(b, (int, float)) and math.isfinite(float(a)) and math.isfinite(float(b)):
                    absolute = abs(float(a) - float(b))
                    stats["max_absolute_error"] = max(stats["max_absolute_error"], absolute)
                    stats["max_relative_error"] = max(stats["max_relative_error"], absolute / max(abs(float(b)), 1.0e-30))
                    squared_error += absolute * absolute
                    finite_count += 1
                else:
                    stats["non_finite_count"] += 1
                self.mismatch(code, f"{path}[{index}]", a, b, message,
                              {"absolute": tolerance, "relative": tolerance})
            elif isinstance(a, (int, float)) and isinstance(b, (int, float)):
                if math.isfinite(float(a)) and math.isfinite(float(b)):
                    finite_count += 1
                else:
                    stats["non_finite_count"] += 1
        stats["rms_error"] = math.sqrt(squared_error / finite_count) if finite_count else 0.0
        self.numerical_statistics[path] = stats
        self.field_coverage.append({"path": path, "status": "VERIFIED" if not stats["mismatch_count"] else "MISMATCH",
                                    "mandatory": True, "comparison": "tolerant_numeric"})

    def raw_float32_bits(self, path: str, source_bits: list[int], reference_values: list[float]) -> None:
        if len(source_bits) != len(reference_values):
            self.unavailable(path, "Raw float32 and reference value counts differ.")
            return
        if any(math.isnan(float(value)) for value in reference_values):
            self.unsupported(path, "rwfury Python float conversion cannot guarantee NaN payload preservation.")
            return
        reference_bits = [struct.unpack("<I", struct.pack("<f", float(value)))[0] for value in reference_values]
        equal = source_bits == reference_bits
        self.field_coverage.append({"path": path, "status": "VERIFIED" if equal else "MISMATCH",
                                    "mandatory": True, "comparison": "raw_float32_bits"})
        if not equal:
            self.mismatch("DIFF_FLOAT32_BITS", path, source_bits, reference_bits,
                          "Raw float32 identity differs, including signed zero and infinities.")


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


def verify_processing_config(value: Any) -> tuple[str, str | None]:
    if not isinstance(value, dict):
        return "NOT_VERIFIED", None
    raw = value.get("canonical_json")
    digest = value.get("sha256")
    if not isinstance(raw, str) or not raw or not isinstance(digest, str):
        return "NOT_VERIFIED", None
    if len(digest) != 64 or any(ch not in "0123456789abcdef" for ch in digest):
        return "FAIL", digest
    try:
        parsed = json.loads(raw)
    except (TypeError, ValueError):
        return "FAIL", digest
    if not isinstance(parsed, dict):
        return "FAIL", digest
    actual = hashlib.sha256(raw.encode("utf-8")).hexdigest()
    return ("PASS", digest) if actual == digest else ("FAIL", digest)


def record_processing_config_diagnostic(
    diff: Differential, status: str, digest: str | None,
) -> None:
    """Keep invalid processing-config evidence in the merged diagnostic stream."""
    if status == "FAIL":
        diff.mismatch(
            "DIFF_PROCESSING_CONFIG_IDENTITY", "$.processing_config.sha256",
            digest, "SHA-256 of canonical processing configuration",
            "Processing configuration JSON and SHA-256 do not match.",
        )


def compute_execution_identity(
    schema: str, fixture_sha256: str, col3_sha256: str, cpp_commit: str,
    processing_config_sha256: str,
) -> str:
    identity = {
        "schema": schema,
        "fixture_sha256": fixture_sha256,
        "col3_sha256": col3_sha256,
        "cpp_commit": cpp_commit,
        "rwfury_version": RW_FURY_VERSION,
        "rwfury_source_revision": RW_FURY_SOURCE_REVISION,
        "processing_config_sha256": processing_config_sha256,
    }
    encoded = json.dumps(identity, sort_keys=True, separators=(",", ":")).encode("utf-8")
    return hashlib.sha256(encoded).hexdigest()


def flatten_pairs(values: list[tuple[float, float]]) -> list[float]:
    return [component for pair in values for component in pair]


def normalize_rw_version(library_id: int) -> int:
    if library_id & 0xFFFF0000:
        return ((library_id >> 14) & 0x3FF00) | ((library_id >> 16) & 0x3F) | 0x30000
    return library_id << 8


def flatten_vec3(values: list[tuple[float, float, float]]) -> list[float]:
    return [component for vertex in values for component in vertex]


def flatten_rgba(values: list[tuple[int, int, int, int]]) -> list[int]:
    return [component for color in values for component in color]


def material_slots_have_aliases(slot_map: list[int], material_count: int) -> bool:
    return len(slot_map) != material_count or slot_map != list(range(len(slot_map)))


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
    diff.exact("DIFF_DFF_VERSION", "$.rw_version", cpp["rw_version"],
               normalize_rw_version(reference.rw_version),
               "Normalized RenderWare library version differs.")

    for geometry_index, cpp_geom in enumerate(cpp_geometries[:len(reference.geometries)]):
        ref_geom = reference.geometries[geometry_index]
        base = f"$.geometries[{geometry_index}]"
        slot_map = cpp_geom["material_slot_to_definition"]
        aliases_unsupported = material_slots_have_aliases(slot_map, len(cpp_geom["materials"]))
        diff.exact("DIFF_DFF_STRUCTURE", base + ".flags",
                   cpp_geom["flags"], ref_geom.flags, "Geometry flags differ.")
        diff.exact("DIFF_DFF_STRUCTURE", base + ".vertex_count",
                   cpp_geom["vertex_count"], len(ref_geom.vertices),
                   "Geometry vertex count differs.")
        diff.exact("DIFF_DFF_MORPH", base + ".morph_target_count",
                   cpp_geom["morph_target_count"], len(ref_geom.morph_targets),
                   "Morph target count differs.")
        diff.numbers("DIFF_DFF_MORPH", base + ".bounding_sphere",
                     cpp_geom["morph_target_sphere"], list(ref_geom.bounding_sphere),
                     "Geometry bounding sphere differs.", DFF_FLOAT_TOLERANCE)
        diff.numbers("DIFF_VERTEX_POSITION", base + ".vertices",
                     flatten_vec3(cpp_geom["vertices"]), flatten_vec3(ref_geom.vertices),
                     "Source-space vertex coordinates differ.", DFF_FLOAT_TOLERANCE)

        cpp_struct = [row[:4] for row in cpp_geom["struct_triangles"]]
        ref_struct = [list(triangle) for triangle in ref_geom.triangles]
        diff.exact("DIFF_DFF_TOPOLOGY", base + ".struct_triangles",
                   cpp_struct, ref_struct, "STRUCT triangle order, winding, or material slot differs.")

        if ref_geom.flags & 0x01000000:
            diff.unsupported(base + ".native_geometry",
                             "Native platform geometry is not decoded by the canonical collision intake.")
        else:
            diff.not_applicable(base + ".native_geometry", "Geometry is non-native RenderWare STRUCT data.")
        if aliases_unsupported:
            diff.unsupported(
                base + ".bin_mesh",
                "rwfury 0.6.1 MaterialList alias handling can prevent reliable parsing of following Geometry Extension plugins.",
            )
        else:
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
        if aliases_unsupported:
            diff.unsupported(
                base + ".material_slot_to_definition",
                "rwfury 0.6.1 does not preserve RenderWare MaterialList slot-to-definition aliases.",
            )
        else:
            diff.exact("DIFF_DFF_MATERIAL", base + ".materials.length",
                       len(cpp_geom["materials"]), len(ref_geom.materials),
                       "Material definition count differs.")
        material_pairs = zip(cpp_geom["materials"], ref_geom.materials) if not aliases_unsupported else []
        for material_index, (cpp_mat, ref_mat) in enumerate(material_pairs):
            material_path = f"{base}.materials[{material_index}]"
            diff.exact("DIFF_DFF_MATERIAL", material_path + ".color_rgba",
                       cpp_mat["color_rgba"], list(ref_mat.color),
                       "Material RGBA differs.")
            diff.numbers("DIFF_DFF_MATERIAL", material_path + ".properties",
                         [cpp_mat["ambient"], cpp_mat["specular"], cpp_mat["diffuse"]],
                         [ref_mat.ambient, ref_mat.specular, ref_mat.diffuse],
                         "Material ambient/specular/diffuse values differ.",
                         DFF_FLOAT_TOLERANCE)
            if ref_mat.texture_name:
                diff.unsupported(material_path + ".texture_name",
                                 "rwfury exposes texture names, but the C++ canonical intake does not decode Texture plugin names.",
                                 mandatory=False)
            else:
                diff.not_applicable(material_path + ".texture_name", "Material has no texture name.")
            if ref_mat.mask_name:
                diff.unsupported(material_path + ".mask_name",
                                 "rwfury exposes mask names, but canonical collision intake does not retain them.",
                                 mandatory=False)
            else:
                diff.not_applicable(material_path + ".mask_name", "Material has no mask texture name.")
            if ref_mat.mat_fx_type or ref_mat.mat_fx_data is not None:
                diff.unsupported(material_path + ".mat_fx",
                                 "Material effects data is not retained by canonical collision intake.",
                                 mandatory=False)
            else:
                diff.not_applicable(material_path + ".mat_fx", "Material effects plugin is absent.")
            if ref_mat.specular_level != 0.0 or ref_mat.specular_texture:
                diff.unsupported(material_path + ".specular",
                                 "Specular extension fields are not retained by canonical collision intake.",
                                 mandatory=False)
            else:
                diff.not_applicable(material_path + ".specular", "Specular extension is absent.")
            if ref_mat.reflection is not None:
                diff.unsupported(material_path + ".reflection",
                                 "Reflection material extension is not retained by canonical collision intake.",
                                 mandatory=False)
            else:
                diff.not_applicable(material_path + ".reflection", "Reflection extension is absent.")
            if ref_mat.uv_animations:
                diff.unsupported(material_path + ".uv_animations",
                                 "Material UV animation references are not retained by canonical collision intake.",
                                 mandatory=False)
            else:
                diff.not_applicable(material_path + ".uv_animations", "Material has no UV animation references.")
            diff.unsupported(material_path + ".flags",
                             "rwfury 0.6.1 does not expose the raw material flags.",
                             mandatory=False)
            diff.unsupported(material_path + ".reserved",
                             "rwfury 0.6.1 discards the material unused/reserved word.",
                             mandatory=False)
            diff.unsupported(material_path + ".textured_marker",
                             "rwfury 0.6.1 does not expose the raw textured marker.",
                             mandatory=False)

        if len(ref_geom.morph_targets) > 1:
            diff.unsupported(base + ".morph_targets[1:]",
                             "Canonical projection currently stores only the first morph target arrays.")
        else:
            diff.not_applicable(base + ".morph_targets[1:]", "No additional morph targets are present.")
        if ref_geom.skin is not None:
            diff.unsupported(base + ".skin",
                             "Skin weights and inverse bone matrices are not projected to canonical collision data.")
        else:
            diff.not_applicable(base + ".skin", "Skin plugin is absent.")
        if ref_geom.night_colors is not None:
            diff.unsupported(base + ".night_colors",
                             "NightColors plugin is not projected to canonical collision data.", mandatory=False)
        else:
            diff.not_applicable(base + ".night_colors", "NightColors plugin is absent.")
        if ref_geom.effects_2dfx is not None:
            diff.unsupported(base + ".effects_2dfx",
                             "2DFX plugin is not projected to canonical collision data.", mandatory=False)
        else:
            diff.not_applicable(base + ".effects_2dfx", "2DFX plugin is absent.")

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
        if ref_frame.name:
            diff.unsupported(base + ".name",
                             "rwfury exposes FrameName plugins, but the C++ canonical intake does not decode frame extension names.",
                             mandatory=False)
        else:
            diff.not_applicable(base + ".name", "Frame has no FrameName extension.")
        diff.raw_float32_bits(base + ".source_transform_bits",
                              cpp_frame["source_transform_bits"],
                              [*ref_frame.rotation_matrix, *ref_frame.position])
        diff.unsupported(base + ".flags",
                         "rwfury 0.6.1 discards Frame matrix_creation_flags.",
                         mandatory=False)
        if ref_frame.hanim is not None:
            diff.unsupported(base + ".hanim",
                             "HAnim hierarchy metadata is not projected by canonical collision intake.")
        else:
            diff.not_applicable(base + ".hanim", "HAnim hierarchy plugin is absent.")

    if reference.lights:
        diff.unsupported("$.lights", "rwfury exposes lights, but canonical collision intake does not project them.", mandatory=False)
    else:
        diff.not_applicable("$.lights", "DFF contains no light records.")
    if reference.uv_animations:
        diff.unsupported("$.uv_animations", "rwfury exposes UV animations, but canonical collision intake does not project them.", mandatory=False)
    else:
        diff.not_applicable("$.uv_animations", "DFF contains no UV animation records.")
    if reference.collision is not None:
        diff.unsupported("$.embedded_collision",
                         "Embedded collision bytes are not consumed by canonical DFF collision intake.",
                         mandatory=False)
    else:
        diff.not_applicable("$.embedded_collision", "DFF contains no embedded collision extension.")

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
        diff.unsupported(base + ".reserved",
                         "rwfury 0.6.1 consumes but does not expose the Atomic unused word.",
                         mandatory=False)


def compare_col3_header(cpp: dict[str, Any], data: bytes, diff: Differential) -> None:
    if len(data) < 120:
        diff.mismatch("DIFF_COL3_HEADER", "$.header.size", 120, len(data),
                      "COL3 header is truncated.")
        return
    diff.exact("DIFF_COL3_HEADER", "$.header.magic", "COL3",
               data[:4].decode("ascii", errors="replace"),
               "Generated collision file is not COL3.")
    declared_size = struct.unpack_from("<I", data, 4)[0]
    diff.exact("DIFF_COL3_HEADER", "$.header.file_size", len(data) - 8, declared_size,
               "COL3 declared file size does not match the actual byte stream.")
    sphere_count, box_count, face_count, line_count, pad, flags = struct.unpack_from("<HHHBBI", data, 72)
    diff.exact("DIFF_COL3_HEADER", "$.header.sphere_count", cpp["sphere_count"], sphere_count,
               "COL3 header sphere count differs from canonical readback.")
    diff.exact("DIFF_COL3_HEADER", "$.header.box_count", cpp["box_count"], box_count,
               "COL3 header box count differs from canonical readback.")
    diff.exact("DIFF_COL3_HEADER", "$.header.face_count", len(cpp["faces"]), face_count,
               "COL3 header face count differs from canonical readback.")
    diff.exact("DIFF_COL3_HEADER", "$.header.line_count", cpp["line_count"], line_count,
               "COL3 line count differs from the supported no-line output contract.")
    diff.exact("DIFF_COL3_HEADER", "$.header.alignment_pad", 0, pad,
               "COL3 header alignment byte must be zero.")
    diff.exact("DIFF_COL3_HEADER", "$.header.flags", cpp["expected_header_flags"], flags,
               "COL3 flags differ from the canonical output contract.")
    offsets = struct.unpack_from("<6I", data, 84)
    shadow_face_count, shadow_vertex_offset, shadow_face_offset = struct.unpack_from("<III", data, 108)
    names = ("spheres", "boxes", "lines", "vertices", "faces", "triangle_planes")
    expected_presence = (
        cpp["sphere_count"] > 0, cpp["box_count"] > 0, False,
        bool(cpp["vertices"]), bool(cpp["faces"]), False,
    )
    for name, offset, present in zip(names, offsets, expected_presence):
        if offset and (4 + offset < 120 or 4 + offset >= len(data)):
            diff.mismatch("DIFF_COL3_HEADER_OFFSET", f"$.header.offsets.{name}",
                          f"absolute offset in [120,{len(data)})", 4 + offset,
                          "COL3 section offset is outside the model payload.")
        diff.exact("DIFF_COL3_HEADER_OFFSET", f"$.header.offsets.{name}.presence",
                   bool(present), bool(offset),
                   "COL3 section offset presence differs from canonical section inventory.")
    diff.exact("DIFF_COL3_HEADER", "$.header.shadow_face_count",
               len(cpp["shadow_faces"]), shadow_face_count,
               "COL3 shadow face count differs from canonical readback.")
    for name, offset, present in (
        ("shadow_vertices", shadow_vertex_offset, bool(cpp["shadow_vertices"])),
        ("shadow_faces", shadow_face_offset, bool(cpp["shadow_faces"])),
    ):
        if offset and (4 + offset < 120 or 4 + offset >= len(data)):
            diff.mismatch("DIFF_COL3_HEADER_OFFSET", f"$.header.offsets.{name}",
                          f"absolute offset in [120,{len(data)})", 4 + offset,
                          "COL3 shadow section offset is outside the model payload.")
        diff.exact("DIFF_COL3_HEADER_OFFSET", f"$.header.offsets.{name}.presence",
                   present, bool(offset),
                   "COL3 shadow section offset presence differs from canonical inventory.")
    diff.exact("DIFF_COL3_HEADER", "$.header.face_group_flag",
               False, bool(flags & 0x08),
               "COL3 face groups are outside the current codec contract.")
    diff.exact("DIFF_COL3_HEADER", "$.header.shadow_flag",
               bool(cpp["shadow_faces"]), bool(flags & 0x10),
               "COL3 shadow flag does not match the shadow face section.")


def compare_col3(cpp: dict[str, Any], reference_bytes: bytes, diff: Differential) -> None:
    compare_col3_header(cpp, reference_bytes, diff)
    reference = Col.from_bytes(reference_bytes)
    diff.exact("DIFF_COL3_STRUCTURE", "$.models.length",
               1, len(reference.models), "rwfury did not decode exactly one COL model.")
    if not reference.models:
        return
    model = reference.models[0]
    diff.exact("DIFF_COL3_STRUCTURE", "$.version", cpp["format"], model.version,
               "COL version differs.")
    diff.exact("DIFF_COL3_STRUCTURE", "$.flags", cpp["expected_header_flags"], model.flags,
               "COL model flags differ.")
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
    cpp_sphere_values = [v for item in cpp["spheres"] for v in (*item["center"], item["radius"])]
    ref_sphere_values = [v for sphere in model.spheres for v in (*sphere.center, sphere.radius)]
    diff.numbers("DIFF_COL3_SPHERE", "$.spheres.geometry", cpp_sphere_values, ref_sphere_values,
                 "COL sphere center or radius differs.", COL_FLOAT_TOLERANCE)
    diff.exact("DIFF_COL3_SPHERE", "$.spheres.surface",
               [item["surface"] for item in cpp["spheres"]],
               [[s.surface.material, s.surface.flag, s.surface.brightness, s.surface.light]
                for s in model.spheres],
               "COL sphere surface properties differ.")
    diff.exact("DIFF_COL3_STRUCTURE", "$.boxes.length",
               cpp["box_count"], len(model.boxes), "COL box count differs.")
    cpp_box_values = [v for item in cpp["boxes"] for v in (*item["min"], *item["max"])]
    ref_box_values = [v for box in model.boxes for v in (*box.min, *box.max)]
    diff.numbers("DIFF_COL3_BOX", "$.boxes.bounds", cpp_box_values, ref_box_values,
                 "COL box bounds differ.", COL_FLOAT_TOLERANCE)
    diff.exact("DIFF_COL3_BOX", "$.boxes.surface",
               [item["surface"] for item in cpp["boxes"]],
               [[b.surface.material, b.surface.flag, b.surface.brightness, b.surface.light]
                for b in model.boxes],
               "COL box surface properties differ.")
    diff.exact("DIFF_COL3_STRUCTURE", "$.face_groups.length",
               cpp["face_group_count"], len(model.face_groups),
               "COL face-group count differs.")
    cpp_faces = cpp["faces"]
    # COL3 triangle records encode three uint16 indices, material and light.
    # flag/brightness are not fields in this face record.
    ref_faces = [[face.a, face.b, face.c, face.material, face.light] for face in model.faces]
    cpp_face_projection = [[row[0], row[1], row[2], row[3], row[6]] for row in cpp_faces]
    diff.exact("DIFF_COL3_FACE", "$.faces", cpp_face_projection, ref_faces,
               "COL face indices, material, or light differ.")
    diff.not_applicable(
        "$.faces.canonical_slots[4:6]",
        "COL3 triangle records contain only material and light after the three vertex indices; flag and brightness are not face fields.",
    )
    if model.flags & 0x10:
        diff.numbers("DIFF_COL3_VERTEX", "$.shadow_vertices",
                     flatten_vec3(cpp["shadow_vertices"]), flatten_vec3(model.shadow_vertices),
                     "COL3 shadow vertex coordinates differ.", COL_FLOAT_TOLERANCE)
        cpp_shadow_faces = cpp["shadow_faces"]
        ref_shadow_faces = [[face.a, face.b, face.c, face.material, face.light]
                            for face in model.shadow_faces]
        cpp_shadow_projection = [[row[0], row[1], row[2], row[3], row[6]] for row in cpp_shadow_faces]
        diff.exact("DIFF_COL3_FACE", "$.shadow_faces", cpp_shadow_projection, ref_shadow_faces,
                   "COL3 shadow face indices, material, or light differ.")
        diff.not_applicable(
            "$.shadow_faces.canonical_slots[4:6]",
            "COL3 shadow triangle records contain only material and light after the three vertex indices.",
        )
    else:
        diff.not_applicable(
            "$.shadow_mesh",
            "COL3 shadow mesh is absent because COL_FLAG_SHADOW_MESH is not set.",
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
    if report.get("contract_version") != VERIFICATION_CONTRACT["contract_version"]:
        raise SystemExit("unsupported or missing C++ verification contract version")
    try:
        from importlib.metadata import distribution
        installed_distribution = distribution("rwfury")
        installed_version = installed_distribution.version
        direct_url_text = installed_distribution.read_text("direct_url.json")
        direct_url = json.loads(direct_url_text) if direct_url_text else {}
        installed_revision = direct_url.get("vcs_info", {}).get("commit_id")
    except Exception as error:
        raise SystemExit(f"unable to identify installed rwfury package and source revision: {error}") from error
    if installed_version != RW_FURY_VERSION:
        raise SystemExit(
            f"rwfury version mismatch: expected {RW_FURY_VERSION}, found {installed_version}"
        )
    if installed_revision != RW_FURY_SOURCE_REVISION:
        raise SystemExit(
            "rwfury source revision mismatch: "
            f"expected {RW_FURY_SOURCE_REVISION}, found {installed_revision or 'unverified'}"
        )
    canonical_dff = json.loads(args.canonical_dff.read_text(encoding="utf-8"))
    canonical_col3 = json.loads(args.canonical_col3.read_text(encoding="utf-8"))
    dff_bytes = args.dff.read_bytes()
    col3_bytes = args.col3.read_bytes()
    source_sha = hashlib.sha256(dff_bytes).hexdigest()
    col3_sha = hashlib.sha256(col3_bytes).hexdigest()
    cpp_commit = str(report.get("engine", {}).get("commit", ""))
    processing_config = report.get("processing_config", {})
    provenance_status, processing_config_sha256 = verify_processing_config(processing_config)
    execution_id = compute_execution_identity(
        VERIFICATION_CONTRACT["schema"], source_sha, col3_sha, cpp_commit,
        processing_config_sha256 if provenance_status == "PASS" else "",
    )
    report["contract_version"] = VERIFICATION_CONTRACT["contract_version"]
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
        "processing_config_sha256": processing_config_sha256,
        "processing_config_status": provenance_status,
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
        unsupported_mandatory = any(
            item.get("mandatory") and item.get("status") in {"UNSUPPORTED", "UNAVAILABLE"}
            for item in dff_diff.field_coverage
        )
        identity_dff_failed = any(
            item.get("code") == "DIFF_FIXTURE_IDENTITY"
            for item in identity_diff.differences
        )
        report["stages"]["independent_dff"] = {
            "status": "FAIL" if dff_diff.differences or identity_dff_failed else "NOT_VERIFIED" if unsupported_mandatory else "PASS",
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
        unsupported_mandatory = any(
            item.get("mandatory") and item.get("status") in {"UNSUPPORTED", "UNAVAILABLE"}
            for item in col_diff.field_coverage
        )
        identity_col_failed = any(
            item.get("code") == "DIFF_COL3_IDENTITY"
            for item in identity_diff.differences
        )
        report["stages"]["independent_col3"] = {
            "status": "FAIL" if col_diff.differences or identity_col_failed else "NOT_VERIFIED" if unsupported_mandatory else "PASS",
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

    # Record provenance errors before the diagnostic streams are combined.
    # Otherwise this finding would be appended to a temporary accumulator after
    # serialization and silently disappear from the report.
    record_processing_config_diagnostic(identity_diff, provenance_status, processing_config_sha256)

    # Preserve upstream C++ diagnostics; append oracle findings with provenance.
    upstream_differences = list(report.get("differences", []))
    oracle_differences = identity_diff.differences + dff_diff.differences + col_diff.differences
    report["differences"] = combine_diagnostics(upstream_differences, oracle_differences)
    report["field_coverage"] = {
        "independent_dff": dff_diff.field_coverage,
        "independent_col3": col_diff.field_coverage,
    }
    report["numerical_statistics"] = {
        "independent_dff": dff_diff.numerical_statistics,
        "independent_col3": col_diff.numerical_statistics,
    }
    report["exact_statistics"] = {
        "independent_dff": dff_diff.exact_statistics,
        "independent_col3": col_diff.exact_statistics,
    }
    report["stages"]["provenance"] = {
        "status": provenance_status,
        "execution_id": execution_id,
        "processing_config_sha256": processing_config_sha256,
        "message": (
            "Processing configuration JSON and SHA-256 were verified."
            if provenance_status == "PASS"
            else "Processing configuration evidence is missing or invalid."
        ),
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
    if args.report.exists():
        raise SystemExit(f"refusing to overwrite existing oracle report: {args.report}")
    args.report.parent.mkdir(parents=True, exist_ok=True)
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
