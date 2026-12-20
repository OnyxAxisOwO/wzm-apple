#!/usr/bin/env python3
"""Verify a local 3.10.0 iPhoneOS archive without extracting, launching or modifying it.

Run with python3 -B tools/ios310/inventory.py INPUT.ipa [--output inspection.json].
All plain HTML references are observations, not proof that a device can play offline.
"""
import argparse
import hashlib
import json
from pathlib import Path
import plistlib
import re
import sys
import zipfile
import zlib
from xml.parsers.expat import ExpatError


VERSION, BUILD = "3.10.0", "202409120"
BUNDLE_ID = "com.activision.callofduty.warzone"
IPA_SHA256 = "daff0dc8ed385ba8e82a1b305657f2321c5c2d578a8b087933874c9324e9014a"
# SHA-256 of sorted "<file sha256>  <relative POSIX path>\n" lines for discdata/ and shard/.
RESOURCE_SHA256 = "e46fb5307c7f48e6855b2d67ac60e8c15342511da7151f65a055ecb813a9a6a7"
MANIFEST_SHA256 = "7837890a11ee078fb9b0cde3f4c5a9d3531c3711531e751cc8b68f4ebfd76ae1"
SHARD_COUNT, SHARD_BYTES = 11554, 3757378839
SHARD_NAME = re.compile(r"shard/([0-9a-f]{2})/([0-9a-f]{16})\.shard")
BOOT = "discdata/bootstrap/"


def digest(stream):
    h = hashlib.sha256()
    for block in iter(lambda: stream.read(1 << 20), b""):
        h.update(block)
    return h.hexdigest()


def scan(archive, prefix):
    """Read every member to EOF for ZIP CRC verification, hashing only resource trees."""
    tree = hashlib.sha256()
    files = total = shards = shard_bytes = 0
    manifest = None
    for item in sorted(archive.infolist(), key=lambda i: i.filename):
        with archive.open(item) as stream:
            if item.is_dir() or not item.filename.startswith((prefix + "shard/", prefix + "discdata/")):
                while stream.read(1 << 20):
                    pass
                continue
            name = item.filename[len(prefix):]
            if not 0 < item.file_size <= 32 << 20:
                raise ValueError(f"Unexpected resource size: {name}")
            sha = digest(stream)
        files += 1
        total += item.file_size
        tree.update(f"{sha}  {name}\n".encode())
        if name == "shard/manifest.json":
            manifest = sha  # Opaque file, never decoded.
        elif name.endswith(".shard"):
            match = SHARD_NAME.fullmatch(name)
            if not match or not match[2].startswith(match[1]):
                raise ValueError(f"Unexpected shard name: {name}")
            shards += 1
            shard_bytes += item.file_size
    if manifest != MANIFEST_SHA256:
        raise ValueError("Resource manifest missing or changed")
    if (shards, shard_bytes) != (SHARD_COUNT, SHARD_BYTES):
        raise ValueError(f"Incomplete shard inventory: {shards} files, {shard_bytes} bytes")
    if tree.hexdigest() != RESOURCE_SHA256:
        raise ValueError("Resource tree fingerprint mismatch")
    return dict(resource_file_count=files, resource_bytes=total, resource_tree_sha256=tree.hexdigest(),
                manifest_sha256=manifest, shard_count=shards, shard_bytes=shard_bytes,
                map_completeness="unverified")


# Reuse only the arm64 load-command reader from the adjacent preflight tool.
# Its script also imports its own sibling inventory.py, so prefer that directory
# during the import when this file runs as __main__.
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "ios361"))
try:
    from check import inspect_macho
finally:
    sys.path.pop(0)


def bootstrap(archive, prefix):
    """Report the static references in these exact packaged pages. No JavaScript runs."""
    def page(name):
        entry = archive.getinfo(prefix + BOOT + name)
        if not 0 < entry.file_size <= 65536:
            raise ValueError(f"Unexpected bootstrap page length: {name}")
        return archive.read(entry).decode("utf-8")

    index, splash = page("index.html"), page("splash.html")
    base = re.search(r"window\.env\s*=.*?\|\|\s*'([\w-]+)'", index)
    feature = re.search(r"window\.feature\s*=.*?\|\|\s*'([\w-]+)'", index)
    selector = re.search(r"`(https://\$\{window\.env\}[^\s`]+\.js)`", index)
    if not base or not feature or not selector:
        raise ValueError("Unexpected bootstrap entry page")
    url = selector[1].replace("${window.env}", base[1])
    local = sorted(set(re.findall(r'(?:src|href)="([^":]+)"', index + splash)))
    return {
        "entry": BOOT + "index.html", "default_environment": base[1], "default_feature": feature[1],
        "remote_scripts": [url],
        "bundled_selector_paths": sorted(name for name in archive.namelist()
                                         if name.endswith("/" + url.rsplit("/", 1)[-1])),
        "splash_remote_icons": re.findall(r'<link rel="icon" href="(https://[^"]+)"', splash),
        "missing_local_page_refs": [path for path in local if prefix + BOOT + path not in archive.NameToInfo],
    }


def inspect_archive(archive):
    names = archive.namelist()
    if len(names) != len({n.casefold() for n in names}):
        raise ValueError("Duplicate ZIP member")
    if sum(i.file_size for i in archive.infolist()) > 4 << 30:
        raise ValueError("Archive exceeds the expected size of this iOS build")
    roots = [n for n in names if re.fullmatch(r"Payload/[^/]+\.app/Info\.plist", n)]
    if len(roots) != 1:
        raise ValueError("Expected one iOS application")
    prefix = roots[0].removesuffix("Info.plist")
    plists = ["Info.plist"] + sorted(n[len(prefix):] for n in names if n.startswith(prefix) and
                                    re.fullmatch(r"Frameworks/[^/]+\.framework/Info\.plist", n[len(prefix):]))
    binaries = {}
    for rel in plists:
        entry = archive.getinfo(prefix + rel)
        if not 0 < entry.file_size <= 2 << 20:
            raise ValueError(f"Unexpected plist length: {rel}")
        info = plistlib.loads(archive.read(entry))
        exe = info.get("CFBundleExecutable") if isinstance(info, dict) else None
        if not isinstance(exe, str) or not re.fullmatch(r"[\w+-][\w.+-]*", exe):
            raise ValueError(f"Invalid executable metadata: {rel}")
        app = rel == "Info.plist"
        version, build = info.get("CFBundleShortVersionString"), info.get("CFBundleVersion")
        identifier = info.get("CFBundleIdentifier")
        if info.get("CFBundleSupportedPlatforms") != ["iPhoneOS"]:
            raise ValueError(f"Expected iPhoneOS in {rel}")
        if app and (version, build, identifier, exe) != (VERSION, BUILD, BUNDLE_ID, "game"):
            raise ValueError(f"Expected Warzone Mobile {VERSION} build {BUILD} for iPhoneOS")
        path = rel.removesuffix("Info.plist") + exe
        item = archive.getinfo(prefix + path)
        with archive.open(item) as stream:
            binary = inspect_macho(stream, item.file_size, 2 if app else 6)
        binaries[path] = dict(binary, size=item.file_size, architecture="arm64", bundle_id=identifier,
                              version=version, build=build, minimum_os=info.get("MinimumOSVersion"))
    missing = sorted({dep for binary in binaries.values() for dep in binary["required_frameworks"]} - binaries.keys())
    if missing:
        raise ValueError(f"Missing framework dependencies: {missing}")
    resources = scan(archive, prefix)
    return {
        "version": VERSION, "build": BUILD, "bundle_id": BUNDLE_ID, "app_root": prefix,
        "minimum_os": binaries["game"]["minimum_os"], "binaries": binaries, "missing_frameworks": missing,
        "zip_entries": len(names), "zip_crc_verified": True, "resources": resources,
        "bootstrap": bootstrap(archive, prefix), "device_tested": False, "offline_playability": "unverified",
    }


def inspect_file(path):
    with path.open("rb") as src:
        with zipfile.ZipFile(src) as archive:
            report = inspect_archive(archive)
        src.seek(0)
        sha = digest(src)
        if sha != IPA_SHA256:
            raise ValueError("IPA digest differs from the original 202409120 input")
        report.update(filename=path.name, input_bytes=src.tell(), ipa_sha256=sha, status="archive_verified")
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("ipa", type=Path)
    parser.add_argument("--output", type=Path, help="Create a new JSON report, default stdout")
    args = parser.parse_args()
    try:
        report = inspect_file(args.ipa)
        text = json.dumps(report, indent=2, ensure_ascii=False) + "\n"
        if args.output:
            with args.output.open("x", encoding="utf-8") as f:
                f.write(text)
            print(f"Verified {report['zip_entries']} ZIP entries, {SHARD_COUNT} shards. Report: {args.output}")
        else:
            sys.stdout.write(text)
    except (OSError, KeyError, ValueError, RuntimeError, zipfile.BadZipFile, zlib.error, ExpatError,
            plistlib.InvalidFileException) as exc:
        print(f"Cannot validate IPA: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
