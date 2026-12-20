"""Compare literal iOS resource references with file reads, without decoding the manifest."""
import argparse
import json
from pathlib import Path
import re
import zipfile

REFERENCE = Path(__file__).resolve().parents[2] / "recomp_lab" / "defaultLua.lua"
SHARD = re.compile(r'Payload/game\.app/shard/[a-f0-9]{2}/([a-f0-9]{16})\.shard')


def scan(archive, lua):
    keys = sorted(set(re.findall(r'\bmp_mgl_[a-z0-9_]+', lua)))
    matches = {key: [] for key in keys}
    for entry in archive.infolist():
        m = SHARD.fullmatch(entry.filename)
        if not m:
            continue
        if entry.file_size > 32 << 20:
            raise ValueError("Unexpectedly large shard")
        data = archive.read(entry)
        if b'mp_mgl_' in data:
            for name in keys:
                if name.encode("ascii") in data:
                    matches[name].append(m[1])
    return {key: sorted(ids) for key, ids in matches.items()}


def compare(references, reads):
    observed = set(reads["shard_ids"])
    return {name: sorted(observed.intersection(refs)) for name, refs in references.items()}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("ipa", type=Path)
    parser.add_argument("samples", type=Path, nargs="*", help="Results of activity.py --shard-ids")
    args = parser.parse_args()
    with zipfile.ZipFile(args.ipa) as ipa:
        refs = scan(ipa, REFERENCE.read_text())
    report = {
        "scope": "Literal substrings only. Shared, compressed and split resources make this insufficient to establish map availability or loading.",
        "references": refs,
        "read_matches": {p.stem: compare(refs, json.loads(p.read_bytes())) for p in args.samples}
    }
    print(json.dumps(report, indent=2))
