"""Verify the original 3.6.1 iOS resource trees without unpacking the IPA.

References are literal bytes at zero-based offsets in individual shards.
They do not establish a map's contents, shard ordering or playability.
"""

import hashlib
import re
import struct


SHARD_COUNT = 10411
SHARD_BYTES = 3758213705
MANIFEST_SHA256 = "adc72e22ac79355c6832fd8c2a5caea881d7b6a514f52ee4b5fda80179857481"
# SHA-256 of sorted "<file sha256>  <relative POSIX path>\n" lines for
# all regular files under discdata/ and shard/ in the supplied 202405300 IPA.
RESOURCE_TREE_SHA256 = "f5556139185cf34244de0814ac1821f32a063707390be76545c112b9306ac40c"
_SHARD = re.compile(r"shard/([0-9a-f]{2})/([0-9a-f]{40})\.shard")
# Restrict matches to observed tokens. Other fragments in this build join
# unrelated labels into long, superficially plausible "mp_mgl_*" strings.
_REFERENCE = re.compile(
    rb"mp_(?:mgl_(?:catedral|crash2|escape4|ftue_downtown|luxury|rust|"
    rb"shipment_iw9|shoothouse|verdansk)|(?:don3|scrapyard|shoothouse2)_mobile)(?=\x00)"
    rb"|mp_mgl_[a-z0-9_]+\.map:entity(?= )"
    rb"|mp_mgl_escape4_low_[-0-9_]+_tr(?=\x00)"
)


def _references(data, shard_id):
    for match in _REFERENCE.finditer(data):
        start = match.start()
        name = match.group().decode("ascii")
        if name.endswith(".map:entity"):
            if not start or data[start - 1] not in (47, 92):  # / or backslash
                continue
            kind = "map_path"
        else:
            if not start or data[start - 1] != 0:
                continue
            kind = "tile" if name.endswith("_tr") else "identifier"
        yield {"name": name, "shard": shard_id, "offset": start, "kind": kind}


def scan(archive, prefix):
    """Read one ZIP entry at a time. Only the supplied resource set is recognized."""
    paths = sorted(f.filename[len(prefix):] for f in archive.infolist()
                   if not f.is_dir() and f.filename.startswith((prefix + "discdata/", prefix + "shard/")))
    if len(paths) != 10474:
        raise ValueError("Unexpected 3.6.1 resource count")
    tree = hashlib.sha256()
    manifest = None
    count = total = resource_bytes = 0
    whole = split = continuation_bytes = kapi = 0
    references = []
    for rel in paths:
        entry = archive.getinfo(prefix + rel)
        if not 0 < entry.file_size <= (32 << 20):
            raise ValueError(f"Unexpected resource size: {rel}")
        data = archive.read(entry)
        resource_bytes += len(data)
        digest = hashlib.sha256(data).hexdigest()
        tree.update(f"{digest}  {rel}\n".encode("utf-8"))
        if rel == "shard/manifest.json":
            manifest = digest  # Opaque bytes. The index is never decoded.
            if manifest != MANIFEST_SHA256:
                raise ValueError("3.6.1 manifest checksum mismatch")
            continue
        if rel.startswith("discdata/") or rel == "shard/DO_NOT_DELETE.txt":
            continue

        match = _SHARD.fullmatch(rel)
        if not match or not match[2].startswith(match[1]):
            raise ValueError(f"Unexpected shard path: {rel}")
        shard_id = match[2]
        if hashlib.sha1(data).hexdigest() != shard_id:
            raise ValueError(f"Shard checksum mismatch: {rel}")
        count += 1
        total += len(data)
        if data.startswith(b"IWffm100"):
            if len(data) < 228 or data[224:228] != b"\x02IWC":
                raise ValueError(f"Invalid fastfile header: {rel}")
            declared = 224 + struct.unpack_from("<I", data, 20)[0]
            if declared < len(data):
                raise ValueError(f"Invalid fastfile length: {rel}")
            if declared == len(data):
                whole += 1
            else:
                split += 1
                continuation_bytes += declared - len(data)
        elif data.startswith(b"KAPI"):
            kapi += 1
        references.extend(_references(data, shard_id))

    if (count, total) != (SHARD_COUNT, SHARD_BYTES):
        raise ValueError(f"Unexpected 3.6.1 inventory: {count} shards, {total} bytes")
    if manifest is None or tree.hexdigest() != RESOURCE_TREE_SHA256:
        raise ValueError("Original 3.6.1 resource tree checksum mismatch")
    return {
        "shard_count": count,
        "shard_bytes": total,
        "manifest_sha256": manifest,
        "resource_tree_sha256": tree.hexdigest(),
        "resource_file_count": len(paths),
        "resource_bytes": resource_bytes,
        "fastfile_single_shard": whole,
        "fastfile_multi_shard_heads": split,
        "fastfile_continuation_bytes": continuation_bytes,
        "kapi_heads": kapi,
        "unclassified_shards": count - whole - split - kapi,
        "map_references": references,
        "map_completeness": "unverified",
    }
