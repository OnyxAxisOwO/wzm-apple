#!/usr/bin/env python3
"""Pack completed files from cdn_cache/android/wzm_2/23 for iOS playback.

Usage: python3 tools/pack_ios_streams.py ../out/WZM/cdn_cache/android/wzm_2/23 ../out-ios/wzm_streams.pack
The little-endian file format is shared with runtime/ios_streams.h.
"""
import argparse
import os
from pathlib import Path
import re
import struct
import tempfile
import zlib

MAGIC = b"WZM2S23\x01"
HEADER = struct.Struct("<8sII")  # magic, count, CRC32 of all entries
ENTRY = struct.Struct("<QQII")   # hash, absolute offset, size*2 + variant, CRC32 of content
MAX_COUNT = 262144
MAX_SIZE = 16 << 20
NAME = re.compile(r"([0-9a-f]{16})_([0-9a-f]{8})_([01])")


def pack(source, output):
    rows = []
    skipped = 0
    for folder in source.iterdir():
        if not re.fullmatch(r"[0-9a-f]{2}", folder.name) or folder.is_symlink() or not folder.is_dir():
            continue
        for path in folder.iterdir():
            match = NAME.fullmatch(path.name)
            if not match or path.is_symlink() or not path.is_file():
                skipped += 1
                continue
            key, size, variant = (int(x, 16) for x in match.groups())
            if key & 255 != int(folder.name, 16) or not 0 < size <= MAX_SIZE or path.stat().st_size != size:
                skipped += 1
                continue
            rows.append((key, size * 2 + variant, path))
            if len(rows) > MAX_COUNT:
                raise ValueError("too many entries")
    if not rows:
        raise ValueError("no complete streams found in " + str(source))
    rows.sort()
    index = bytearray(len(rows) * ENTRY.size)
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=output.parent, prefix=output.name + ".", delete=False) as out:
        tmp = Path(out.name)
        try:
            out.seek(HEADER.size + len(index))
            for i, (key, tag, path) in enumerate(rows):
                size = tag >> 1
                with path.open("rb") as src:
                    data = src.read(size + 1)
                if len(data) != size:
                    raise OSError("cache entry changed while packing: " + str(path))
                ENTRY.pack_into(index, i * ENTRY.size, key, out.tell(), tag, zlib.crc32(data))
                out.write(data)
            total = out.tell()
            out.seek(0)
            out.write(HEADER.pack(MAGIC, len(rows), zlib.crc32(index)))
            out.write(index)
            out.flush()
            os.fchmod(out.fileno(), 0o644)  # readable when copied into the app bundle
            os.fsync(out.fileno())
            out.close()
            os.replace(tmp, output)
        finally:
            if tmp.exists():
                tmp.unlink()
    print(f"{output}: {len(rows):,} streams, {total:,} bytes ({len(index):,} index bytes), {skipped} skipped")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="path to the .../android/wzm_2/23 directory")
    parser.add_argument("output", type=Path, help="destination wzm_streams.pack")
    args = parser.parse_args()
    pack(args.source, args.output)
