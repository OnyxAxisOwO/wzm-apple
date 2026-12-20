"""Summarize one Instruments File Activity XML export limited to the test app."""
import argparse
from collections import Counter
import json
from pathlib import Path
import re
from xml.etree import ElementTree


def summarize(xml, *, include_shards=False):
    node = ElementTree.parse(xml).find("./node")
    schema = node.find("schema") if node is not None else None
    if schema is None or schema.get("name") != "FsSyscall":
        raise ValueError("Expected an Instruments FsSyscall XML export")
    indices = {item.findtext("mnemonic"): i for i, item in enumerate(schema.findall("col"))}
    refs = {x.get("id"): x for x in node.iter() if "id" in x.attrib}

    def field(row, name):
        element = row[indices[name]]
        if "ref" in element.attrib:
            element = refs[element.get("ref")]
        return element.get("fmt") or element.text or ""

    files = Counter()
    bytes_read = Counter()
    for row in node.iterfind("row"):
        if field(row, "syscall") not in ("read", "pread", "read_nocancel", "pread_nocancel"):
            continue
        path = field(row, "path").partition("/game.app/")[2]
        if not path:
            continue
        if re.fullmatch(r"shard/[0-9a-f]{2}/[0-9a-f]{16}\.shard", path):
            key = path
        elif path in ("shard/manifest.json", "shard/cdni_build_info",
                      "discdata/bootstrap/index.html", "discdata/bootstrap/splash.html"):
            key = path
        else:
            continue
        if field(row, "errno") not in ("0x0", "0"):
            continue
        count = int(field(row, "return"), 0)
        if count > 0:
            files[key] += 1
            bytes_read[key] += count
    shards = [k for k in files if k.endswith(".shard")]
    summary = {
        "scope": "game process only, positive read counts, including repeated reads",
        "shards_with_reads": len(shards),
        "shard_read_calls": sum(files[k] for k in shards),
        "shard_bytes_read": sum(bytes_read[k] for k in shards),
        "other_resource_reads": {k: files[k] for k in sorted(files) if not k.endswith(".shard")},
    }
    if include_shards:
        summary["shard_ids"] = sorted(Path(k).stem for k in shards)
    return summary


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("xml", type=Path)
    parser.add_argument("--shard-ids", action="store_true", help="include resource IDs for cross-run comparisons")
    args = parser.parse_args()
    print(json.dumps(summarize(args.xml, include_shards=args.shard_ids), indent=2))
