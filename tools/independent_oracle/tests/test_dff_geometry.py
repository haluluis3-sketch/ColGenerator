#!/usr/bin/env python3
"""Focused DFF differential regression and mutation tests."""
from __future__ import annotations

import importlib.util
import struct
import sys
import types
import unittest
from pathlib import Path
from types import SimpleNamespace

ROOT = Path(__file__).resolve().parents[3]
ORACLE = ROOT / "tools" / "independent_oracle"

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

spec = importlib.util.spec_from_file_location("dff_geometry_compare", ORACLE / "rwfury_compare.py")
compare = importlib.util.module_from_spec(spec)
assert spec and spec.loader
spec.loader.exec_module(compare)


def make_fixture():
    vertices = [(0.0, 0.0, 0.0), (1.0, 0.0, 0.0), (0.0, 1.0, 0.0)]
    sphere = (0.0, 0.0, 0.0, 1.0)
    geometry = SimpleNamespace(
        flags=0,
        vertices=vertices,
        normals=[],
        triangles=[(0, 1, 2, 0)],
        texcoord_sets=[],
        vertex_colors=[],
        materials=[],
        bounding_sphere=sphere,
        morph_targets=[SimpleNamespace(bounding_sphere=sphere, vertices=vertices, normals=[])],
        bin_mesh=None,
        skin=None,
        night_colors=None,
        effects_2dfx=None,
    )
    frame = SimpleNamespace(
        rotation_matrix=(1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0),
        position=(0.0, 0.0, 0.0),
        parent=-1,
        name="root",
        hanim=None,
    )
    atomic = SimpleNamespace(frame_index=0, geometry_index=0, flags=4)
    reference = SimpleNamespace(
        geometries=[geometry],
        frames=[frame],
        atomics=[atomic],
        lights=[],
        uv_animations=[],
        collision=None,
        rw_version=0x1803FFFF,
    )
    identity = [1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0]
    raw_bits = [struct.unpack("<I", struct.pack("<f", value))[0] for value in identity]
    canonical = {
        "rw_version": 0x36003,
        "geometries": [{
            "flags": 0,
            "vertex_count": 3,
            "vertices": [list(v) for v in vertices],
            "struct_triangles": [[0, 1, 2, 0, 0]],
            "bin_mesh_splits": [],
            "bin_mesh_face_type": 0,
            "bin_mesh_triangles": [],
            "uv_sets": [],
            "has_normals": False,
            "normals": [],
            "vertex_colors_rgba": [],
            "materials": [],
            "material_slot_to_definition": [],
            "morph_target_count": 1,
            "morph_target_sphere": list(sphere),
        }],
        "frames": [{
            "parent": -1,
            "name": "root",
            "transform": [
                1.0, 0.0, 0.0, 0.0,
                0.0, 1.0, 0.0, 0.0,
                0.0, 0.0, 1.0, 0.0,
                0.0, 0.0, 0.0, 1.0,
            ],
            "source_transform_bits": raw_bits,
            "flags": 0,
        }],
        "atomics": [{"frame": 0, "geometry": 0, "flags": 4, "reserved": 0}],
    }
    return canonical, reference


class DffGeometryDifferentialTests(unittest.TestCase):
    def test_rw_library_version_normalization_matches_reference_header(self):
        self.assertEqual(0x36003, compare.normalize_rw_version(0x1803FFFF))
        self.assertEqual(0x36000, compare.normalize_rw_version(0x00000360))

    def test_matching_projection_has_no_false_mismatch(self):
        canonical, reference = make_fixture()
        diff = compare.Differential()
        compare.compare_dff(canonical, reference, diff)
        self.assertEqual([], diff.differences)
        unsupported = [item["path"] for item in diff.field_coverage if item["status"] == "UNSUPPORTED"]
        self.assertIn("$.frames[0].flags", unsupported)
        self.assertIn("$.atomics[0].reserved", unsupported)

    def test_vertex_mutation_is_detected(self):
        canonical, reference = make_fixture()
        canonical["geometries"][0]["vertices"][0][0] = 0.125
        diff = compare.Differential()
        compare.compare_dff(canonical, reference, diff)
        self.assertTrue(any(item["code"] == "DIFF_VERTEX_POSITION" for item in diff.differences))

    def test_struct_triangle_mutation_is_detected(self):
        canonical, reference = make_fixture()
        canonical["geometries"][0]["struct_triangles"][0][2] = 1
        diff = compare.Differential()
        compare.compare_dff(canonical, reference, diff)
        self.assertTrue(any(item["code"] == "DIFF_DFF_TOPOLOGY" for item in diff.differences))

    def test_frame_raw_float32_signed_zero_mutation_is_detected(self):
        canonical, reference = make_fixture()
        canonical["frames"][0]["source_transform_bits"][1] = 0x80000000
        diff = compare.Differential()
        compare.compare_dff(canonical, reference, diff)
        self.assertTrue(any(item["code"] == "DIFF_FLOAT32_BITS" for item in diff.differences))

    def test_atomic_flags_mutation_is_detected(self):
        canonical, reference = make_fixture()
        canonical["atomics"][0]["flags"] = 0
        diff = compare.Differential()
        compare.compare_dff(canonical, reference, diff)
        self.assertTrue(any(item["code"] == "DIFF_DFF_ATOMIC" for item in diff.differences))


if __name__ == "__main__":
    unittest.main(verbosity=2)
