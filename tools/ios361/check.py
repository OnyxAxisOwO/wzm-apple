#!/usr/bin/env python3
"""Read-only preflight for 3.6.1 iPhoneOS builds and their bundled frameworks."""

import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import plistlib
import re
import struct
import sys
import zipfile
from xml.parsers.expat import ExpatError

from inventory import scan


def inspect_macho(stream, file_size, expected_kind):
    """Check the arm64 Mach-O load commands without reading protected sections."""
    header = stream.read(32)
    if len(header) != 32:
        raise ValueError("Truncated Mach-O header")
    magic, cpu, _, kind, count, size, _, _ = struct.unpack("<8I", header)
    if (magic, cpu, kind) != (0xfeedfacf, 0x100000c, expected_kind):
        raise ValueError("Wrong file type or architecture. Only thin arm64 binaries are supported")
    if not 0 < count <= size // 8 or size > 1 << 20:
        raise ValueError("Invalid Mach-O command table")
    table = stream.read(size)
    if len(table) != size:
        raise ValueError("Truncated Mach-O command table")
    pos = 0
    protected = None
    has_text = False
    dependencies = []
    for _ in range(count):
        if pos + 8 > size:
            raise ValueError("Truncated load command")
        cmd, length = struct.unpack_from("<II", table, pos)
        if length < 8 or length % 8 or pos + length > size:
            raise ValueError("Invalid load command size")
        if cmd == 0x19:  # LC_SEGMENT_64
            if length < 72:
                raise ValueError("Short segment command")
            segment, _, _, offset, extent, _, _, sections = struct.unpack_from("<16s4Q3I", table, pos + 8)
            if length != 72 + sections * 80 or offset + extent > file_size:
                raise ValueError("Invalid segment bounds")
            if segment.rstrip(b"\0") == b"__TEXT" and extent:
                has_text = True
        elif cmd == 0x2c:  # LC_ENCRYPTION_INFO_64
            if length < 24 or protected is not None:
                raise ValueError("Invalid encryption status metadata")
            protected = struct.unpack_from("<I", table, pos + 16)[0]
        elif cmd in (0xc, 0x8000001f):  # LC_LOAD_DYLIB or LC_REEXPORT_DYLIB
            if length < 24:
                raise ValueError("Invalid dependency command")
            start, = struct.unpack_from("<I", table, pos + 8)
            if not 24 <= start < length:
                raise ValueError("Invalid dependency name")
            name = table[pos + start:pos + length].split(b"\0", 1)[0].decode("utf-8")
            if name.startswith("@rpath/") and ".framework/" in name:
                dependencies.append("Frameworks/" + name[len("@rpath/"):])
        pos += length
    if pos != size or not has_text:
        raise ValueError("Incomplete Mach-O segment table")
    return {"cryptid": protected, "required_frameworks": sorted(set(dependencies))}


def inspect_archive(z, verify_resources=False):
    names = Counter(z.namelist())
    if any(count > 1 for count in names.values()):
        raise ValueError("Duplicate ZIP member")
    roots = [name for name in names if re.fullmatch(r"Payload/[^/]+\.app/Info\.plist", name)]
    if len(roots) != 1:
        raise ValueError("Expected one iOS application")
    root = roots[0].removesuffix("Info.plist")

    def plist(rel):
        entry = z.getinfo(root + rel)
        if not 0 < entry.file_size <= 2 << 20:
            raise ValueError("Invalid Info.plist size")
        obj = plistlib.loads(z.read(entry))
        name = obj.get("CFBundleExecutable") if isinstance(obj, dict) else None
        if not isinstance(name, str) or not re.fullmatch(r"[\w+-][\w.+-]*", name):
            raise ValueError(f"Missing executable metadata in {rel}")
        return obj

    info = plist("Info.plist")
    version = info.get("CFBundleShortVersionString")
    platforms = info.get("CFBundleSupportedPlatforms")
    if version != "3.6.1" or not isinstance(platforms, list) or "iPhoneOS" not in platforms:
        raise ValueError("Expected Warzone Mobile 3.6.1 for iPhoneOS")
    targets = [info["CFBundleExecutable"]]
    manifest = root + "shard/manifest.json"
    if targets[0] != "game" or manifest not in names or not z.getinfo(manifest).file_size:
        raise ValueError("Missing native game or resource index")
    for name in sorted(names):
        if not name.startswith(root + "Frameworks/"):
            continue
        rel = name[len(root):]
        if re.fullmatch(r"Frameworks/[^/]+\.framework/Info\.plist", rel):
            targets.append(rel.removesuffix("Info.plist") + plist(rel)["CFBundleExecutable"])
        elif re.fullmatch(r"Frameworks/[^/]+\.dylib", rel):
            targets.append(rel)
    binaries = {}
    for index, target in enumerate(targets):
        entry = z.getinfo(root + target)
        with z.open(entry) as binary:
            binaries[target] = inspect_macho(binary, entry.file_size, 2 if index == 0 else 6)
    protected = [name for name, meta in binaries.items() if meta["cryptid"]]
    missing = sorted({dep for meta in binaries.values() for dep in meta["required_frameworks"]} - set(targets))
    report = {
        "version": version, "build": info.get("CFBundleVersion"), "bundle_id": info.get("CFBundleIdentifier"),
        "binaries": binaries, "protected_binaries": protected, "missing_frameworks": missing,
        "status": "blocked" if protected or missing else "requires_device_test",
    }
    if verify_resources:
        if info.get("CFBundleVersion") != "202405300":
            raise ValueError("Only build 202405300 has a known resource fingerprint")
        report["resources"] = scan(z, root)
    return report


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("ipa", type=Path)
    p.add_argument("--verify-resources", action="store_true", help="Check the 202405300 resource set and IPA digest")
    p.add_argument("--output", type=Path, help="Write a new JSON report")
    args = p.parse_args()
    try:
        with args.ipa.open("rb") as src, zipfile.ZipFile(src) as z:
            report = inspect_archive(z, args.verify_resources)
            if args.verify_resources:
                src.seek(0)
                h = hashlib.sha256()
                for block in iter(lambda: src.read(1 << 20), b""):
                    h.update(block)
                report["ipa_sha256"] = h.hexdigest()
        if args.output:
            with args.output.open("x", encoding="utf-8") as f:
                json.dump(report, f, indent=2, ensure_ascii=False)
                f.write("\n")
        print(f"iOS {report['version']} ({report['build']})  {report['status']}")
        for name in report["protected_binaries"]:
            print("Protected:", name)
        for name in report["missing_frameworks"]:
            print("Missing:", name)
        if "resources" in report:
            print("Verified shards:", report["resources"]["shard_count"])
        return 2 if report["status"] == "blocked" else 0
    except (OSError, KeyError, ValueError, RuntimeError, ExpatError, zipfile.BadZipFile, plistlib.InvalidFileException) as e:
        print(f"Cannot validate IPA: {e}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
