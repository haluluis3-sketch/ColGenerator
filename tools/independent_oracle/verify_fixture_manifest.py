#!/usr/bin/env python3
"""Verify the pinned barrio3b_lae DFF fixture and plugin payload inventory."""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
from pathlib import Path


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("dff", type=Path)
    parser.add_argument(
        "--manifest",
        type=Path,
        default=Path(__file__).resolve().parents[2]
        / "native-engine/tests/fixtures/barrio3b_lae.manifest.json",
    )
    args = parser.parse_args()
    manifest = json.loads(args.manifest.read_text(encoding="utf-8"))
    raw = args.dff.read_bytes()
    actual_hash = hashlib.sha256(raw).hexdigest()
    if len(raw) != manifest["byte_size"] or actual_hash != manifest["sha256"]:
        raise SystemExit(
            f"fixture identity mismatch: bytes={len(raw)} sha256={actual_hash}"
        )
    for plugin in manifest["plugins"]:
        offset = plugin["offset"]
        if offset < 0 or offset + 12 > len(raw):
            raise SystemExit(f"plugin header out of bounds at {offset}")
        chunk_type, payload_size, _library_id = struct.unpack_from("<III", raw, offset)
        end = offset + 12 + payload_size
        if end > len(raw):
            raise SystemExit(f"plugin payload out of bounds at {offset}")
        payload_hash = hashlib.sha256(raw[offset + 12 : end]).hexdigest()
        if (
            chunk_type != plugin["id"]
            or payload_size != plugin["payload_size"]
            or payload_hash != plugin["payload_sha256"]
        ):
            raise SystemExit(
                f"plugin mismatch at {offset}: id=0x{chunk_type:X}, "
                f"size={payload_size}, sha256={payload_hash}"
            )
    print(
        json.dumps(
            {
                "fixture": manifest["fixture"],
                "byte_size": len(raw),
                "sha256": actual_hash,
                "plugins_verified": len(manifest["plugins"]),
                "result": "PASS",
            },
            indent=2,
            sort_keys=True,
        )
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
