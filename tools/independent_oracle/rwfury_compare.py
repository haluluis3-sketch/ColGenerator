#!/usr/bin/env python3
"""Independent DFF/COL3 inspection using rwfury.

Install: python -m pip install rwfury==0.6.1
Usage:
  python rwfury_compare.py input.dff output.col --colgenerator-report report.json

The report JSON must contain the app's recorded input_vertices, input_triangles,
geometries, atomics, and generated_faces fields. This tool reports and compares
independent parser counts; it does not infer GTA physical surface IDs.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
from typing import Any

from rwfury import Col, Dff


def count(value: Any) -> int:
    try:
        return len(value)
    except TypeError:
        return 0


def xyz_bounds(vertices: Any) -> dict[str, list[float]] | None:
    points: list[tuple[float, float, float]] = []
    for vertex in vertices or []:
        if hasattr(vertex, "x"):
            point = (float(vertex.x), float(vertex.y), float(vertex.z))
        else:
            point = tuple(float(v) for v in vertex[:3])
        if len(point) == 3:
            points.append(point)
    if not points:
        return None
    return {
        "min": [min(p[i] for p in points) for i in range(3)],
        "max": [max(p[i] for p in points) for i in range(3)],
    }


def inspect_dff(path: Path) -> dict[str, Any]:
    raw = path.read_bytes()
    dff = Dff.from_bytes(raw)
    geometries = list(getattr(dff, "geometries", []) or [])
    atomics = list(getattr(dff, "atomics", []) or [])
    geometry_rows = []
    for index, geometry in enumerate(geometries):
        vertices = getattr(geometry, "vertices", []) or []
        triangles = getattr(geometry, "triangles", []) or []
        bin_mesh = getattr(geometry, "bin_mesh", None)
        splits = getattr(bin_mesh, "splits", []) if bin_mesh is not None else []
        geometry_rows.append({
            "index": index,
            "vertices": count(vertices),
            "triangles": count(triangles),
            "bin_mesh_splits": count(splits),
            "bounds": xyz_bounds(vertices),
        })
    return {
        "file": path.name,
        "byte_size": len(raw),
        "sha256": hashlib.sha256(raw).hexdigest(),
        "geometry_count": len(geometries),
        "atomic_count": len(atomics),
        "vertex_count": sum(row["vertices"] for row in geometry_rows),
        "triangle_count": sum(row["triangles"] for row in geometry_rows),
        "geometries": geometry_rows,
    }


def inspect_col(path: Path) -> dict[str, Any]:
    raw = path.read_bytes()
    col = Col.from_bytes(raw)
    models = list(getattr(col, "models", []) or [])
    rows = []
    for index, model in enumerate(models):
        vertices = getattr(model, "vertices", []) or []
        faces = getattr(model, "faces", []) or []
        rows.append({
            "index": index,
            "name": str(getattr(model, "name", "")),
            "version": str(getattr(model, "version", "")),
            "vertex_count": count(vertices),
            "face_count": count(faces),
            "sphere_count": count(getattr(model, "spheres", []) or []),
            "box_count": count(getattr(model, "boxes", []) or []),
            "bounds": xyz_bounds(vertices),
        })
    return {
        "file": path.name,
        "byte_size": len(raw),
        "sha256": hashlib.sha256(raw).hexdigest(),
        "model_count": len(models),
        "models": rows,
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("dff", type=Path)
    parser.add_argument("col3", type=Path)
    parser.add_argument("--colgenerator-report", type=Path)
    args = parser.parse_args()

    result: dict[str, Any] = {
        "oracle": "rwfury",
        "dff": inspect_dff(args.dff),
        "col3": inspect_col(args.col3),
    }
    if args.colgenerator_report:
        report = json.loads(args.colgenerator_report.read_text(encoding="utf-8"))
        expected = {
            "geometry_count": report.get("geometries"),
            "atomic_count": report.get("atomics"),
            "vertex_count": report.get("input_vertices"),
            "triangle_count": report.get("input_triangles"),
        }
        observed = result["dff"]
        comparisons = {
            key: {"colgenerator": value, "rwfury": observed[key], "match": value == observed[key]}
            for key, value in expected.items()
        }
        expected_faces = report.get("generated_faces")
        col_faces = sum(model["face_count"] for model in result["col3"]["models"])
        if expected_faces is not None:
            comparisons["generated_faces_vs_col3_faces"] = {
                "colgenerator": expected_faces,
                "rwfury": col_faces,
                "match": expected_faces == col_faces,
            }
        result["comparisons"] = comparisons
        result["all_comparisons_match"] = all(row["match"] for row in comparisons.values())
    print(json.dumps(result, indent=2, sort_keys=True))
    return 0 if result.get("all_comparisons_match", True) else 2


if __name__ == "__main__":
    raise SystemExit(main())
