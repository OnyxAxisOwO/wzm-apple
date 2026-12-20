"""Write a privacy-filtered summary for one native launch using its own Apple .ips report."""
import argparse
import datetime
import hashlib
import json
from pathlib import Path
import re


def summarize(crash, log, bundle_id):
    if (crash.get("bundleInfo", {}).get("CFBundleIdentifier") != bundle_id
            or crash["bundleInfo"].get("CFBundleShortVersionString") != "3.10.0"
            or str(crash["bundleInfo"].get("CFBundleVersion")) != "202409120"
            or crash.get("procName") != "game"):
        raise ValueError("Crash report is not from this 3.10.0 test app")
    pids = set(re.findall(r"\bgame\[(\d+):", log))
    if log and pids != {str(crash["pid"])}:
        raise ValueError("Launch log and crash report do not have the same game process")
    start, end = (datetime.datetime.strptime(crash[k], "%Y-%m-%d %H:%M:%S.%f %z")
                  for k in ("procLaunch", "captureTime"))
    if end < start:
        raise ValueError("Invalid launch timestamps")
    images = crash["usedImages"]
    game = next(im for im in images if im.get("name") == "game")
    thread = crash["threads"][crash["faultingThread"]]
    stack = [(images[a["imageIndex"]].get("name"), a.get("imageOffset"))
             for a in thread["frames"][:8]]
    # Compare only the same executable. No addresses, register values or raw reports are exported.
    signature = hashlib.sha256(json.dumps([game["uuid"], stack]).encode()).hexdigest()[:16]
    components = {"game", "isndmpq", "BrazeKit", "BrazeLocation", "HelpshiftX", "WebKit", "Metal"}
    meta = "unobserved"
    if "Meta Fetch Success" in log:
        meta = "success"
    elif "Meta Fetch Failed" in log and "Code=-1009" in log:
        meta = "no_network"
    return {
        "version": "3.10.0", "build": "202409120", "binary_uuid": game["uuid"],
        "device_model": crash["modelCode"], "os": crash["osVersion"]["train"],
        "started": start.isoformat(timespec="seconds"), "seconds_to_crash": round((end-start).total_seconds(), 3),
        "meta_fetch": meta, "meta_attempts_failed": log.count("Meta Fetch Failed"),
        "loaded_components": sorted(components.intersection(im.get("name") for im in images)),
        "exception": crash["exception"].get("type"), "signal": crash["exception"].get("signal"),
        "thread": "Main" if thread.get("name") == "Main" else "other",
        "game_frames": sum(image == "game" for image, _ in stack), "stack_fingerprint": signature,
    }


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("ips", type=Path)
    parser.add_argument("--log", type=Path, help="matching devicectl console log")
    parser.add_argument("--bundle-id", required=True)
    args = parser.parse_args()
    with args.ips.open() as f:
        f.readline()  # Apple's one-line JSON incident header
        crash = json.load(f)
    log = args.log.read_text(errors="replace") if args.log else ""
    print(json.dumps(summarize(crash, log, args.bundle_id), ensure_ascii=False, indent=2))
