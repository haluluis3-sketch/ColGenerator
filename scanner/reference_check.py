#!/usr/bin/env python3
"""Independent standard-library COL2/COL3 count/offset cross-check; not engine validation."""
import argparse
import pathlib
import struct
import subprocess
import sys

def reference(data):
    rows = []
    pos = 0
    while pos < len(data):
        if len(data)-pos < 8:
            raise ValueError('truncated record')
        magic, size = struct.unpack_from('<4sI', data, pos)
        if magic not in (b'COL2', b'COL3'):
            raise ValueError('unsupported version')
        end = pos + 8 + size
        hsize = 120 if magic == b'COL3' else 108
        if end > len(data) or end-pos < hsize:
            raise ValueError('invalid record size')
        ns, nb, nf = struct.unpack_from('<HHH', data, pos+72)
        flags = struct.unpack_from('<I', data, pos+80)[0]
        offs = struct.unpack_from('<6I', data, pos+84)
        def region(raw, count, stride):
            if not count:
                return None
            at = pos+4+raw if raw else -1
            if at < pos or at+count*stride > end:
                raise ValueError('section outside record')
            return at
        region(offs[0], ns, 20)
        region(offs[1], nb, 28)
        fp = region(offs[4], nf, 8)
        ng = 0
        if flags & 8:
            if fp is None or fp-4 < pos:
                raise ValueError('missing face groups')
            ng = struct.unpack_from('<I', data, fp-4)[0]
            if fp-4-ng*28 < pos:
                raise ValueError('face groups outside record')
        shadow = 0
        if magic == b'COL3':
            shadow = struct.unpack_from('<I', data, pos+108)[0]
            shadow_face_off = struct.unpack_from('<I', data, pos+116)[0]
            region(shadow_face_off, shadow, 8)
        rows.append((magic.decode(), ns, nb, nf, shadow, ng))
        pos = end
    return rows

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--inspector', required=True)
    ap.add_argument('files', nargs='+')
    args = ap.parse_args()
    checked = skipped = failed = 0
    for name in args.files:
        path = pathlib.Path(name)
        try:
            expected = reference(path.read_bytes())
        except ValueError as exc:
            print(f'SKIP {path}: {exc}')
            skipped += 1
            continue
        result = subprocess.run([args.inspector, str(path)], capture_output=True, text=True)
        if result.returncode:
            print(f'FAIL {path}: inspector exit {result.returncode}')
            failed += 1
            continue
        try:
            actual = [tuple([cells[0]] + [int(x) for x in cells[1:]]) for line in result.stdout.splitlines() if (cells := line.split('\t'))]
        except ValueError:
            actual = []
        if actual != expected:
            print(f'FAIL {path}: expected {expected}, got {actual}')
            failed += 1
        else:
            print(f'PASS {path}: {len(expected)} models')
            checked += 1
    print(f'checked={checked} skipped={skipped} failed={failed}')
    return 1 if failed or not checked else 0
if __name__ == '__main__':
    sys.exit(main())
