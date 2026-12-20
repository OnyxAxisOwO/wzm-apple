"""Stage the supplied native iPhoneOS 3.10.0 app for registered development devices."""
import argparse
import datetime
import hashlib
import json
from pathlib import Path
import plistlib
import re
import os
import shutil
import subprocess
import tempfile
import zipfile

IPA_SHA256 = "daff0dc8ed385ba8e82a1b305657f2321c5c2d578a8b087933874c9324e9014a"
PRODUCT = "com.activision.callofduty.warzone"
VM_CAP = "com.apple.developer.kernel.extended-virtual-addressing"
RAM_CAP = "com.apple.developer.kernel.increased-memory-limit"


def digest(stream):
    h = hashlib.sha256()
    for chunk in iter(lambda: stream.read(1 << 20), b""):
        h.update(chunk)
    return h.hexdigest()


def text_digest(binary):
    layout = subprocess.check_output(["xcrun", "otool", "-l", binary], text=True)
    section = re.search(r"sectname __text\s+segname __TEXT\s+addr \S+\s+size (\S+)\s+offset (\d+)", layout)
    if not section:
        raise ValueError(f"No __TEXT,__text in {binary.name}")
    size = int(section[1], 0)
    with binary.open("rb") as f:
        f.seek(int(section[2]))
        code = f.read(size)
    if not size or len(code) != size:
        raise ValueError(f"Invalid section length for {binary.name}")
    return hashlib.sha256(code).hexdigest()


def signing_info(profile, bundle):
    obj = plistlib.loads(subprocess.check_output(["security", "cms", "-D", "-i", profile]))
    ent = obj["Entitlements"]
    if (not re.fullmatch(r"[a-zA-Z0-9-]+(?:\.[a-zA-Z0-9-]+)+", bundle)
            or bundle in (PRODUCT, "com.wzm.recomp.ios", "com.onyxaxis.wzmrecomp")
            or ent["application-identifier"].split(".", 1)[1] != bundle
            or not ent.get("get-task-allow") or not obj.get("ProvisionedDevices")):
        raise ValueError("A separate development identifier and matching device profile are required")
    if obj["ExpirationDate"] <= datetime.datetime.utcnow():
        raise ValueError("Expired development profile")
    available = subprocess.check_output(["security", "find-identity", "-v", "-p", "codesigning"], text=True)
    for cert in obj["DeveloperCertificates"]:
        fingerprint = hashlib.sha1(cert).hexdigest().upper()
        if fingerprint in available:
            return fingerprint, ent, obj["ExpirationDate"].isoformat() + "Z"
    raise ValueError("No local signing identity matches the supplied development profile")


def sign(app, profile, signing):
    identity, ent, _ = signing
    if (app/"Frameworks/LocalPlay.framework").exists() and ent.get(RAM_CAP) is not True:
        raise ValueError("LocalPlay requires a profile with Increased Memory Limit")
    shutil.copyfile(profile, app / "embedded.mobileprovision")
    cmd = ["codesign", "--force", "--sign", identity, "--timestamp=none"]
    for framework in sorted((app / "Frameworks").glob("*.framework")):
        subprocess.run(cmd + [framework], check=True)
    with tempfile.TemporaryDirectory(dir=app.parent) as tmp:
        path = Path(tmp) / "entitlements.plist"
        path.write_bytes(plistlib.dumps(ent))
        subprocess.run(cmd + ["--entitlements", path, app], check=True)
    subprocess.run(["codesign", "--verify", "--deep", "--strict", app], check=True)


def extract(ipa, dest):
    with ipa.open("rb") as f:
        if digest(f) != IPA_SHA256:
            raise ValueError("Expected the original 3.10.0 (202409120) IPA from this workspace")
        f.seek(0)
        with zipfile.ZipFile(f) as archive:
            for item in archive.infolist():
                if item.filename.startswith("Payload/game.app/"):
                    archive.extract(item, dest)
    app = dest / "Payload/game.app"
    info = plistlib.loads((app / "Info.plist").read_bytes())
    if (info["CFBundleIdentifier"], info["CFBundleVersion"], info["CFBundleShortVersionString"],
            info["CFBundleExecutable"]) != (PRODUCT, "202409120", "3.10.0", "game"):
        raise ValueError("Unexpected app metadata")
    return app, info


def package(app, output):
    """Keep the development IPA local. It contains a device-specific profile."""
    output.parent.mkdir(parents=True, exist_ok=True)
    if output.exists() or app.resolve() in output.resolve().parents:
        raise ValueError("Choose a new IPA path outside the app")
    with tempfile.TemporaryDirectory(dir=output.parent) as staging:
        temp = Path(staging) / "test.ipa"
        with zipfile.ZipFile(temp, "x", compression=zipfile.ZIP_DEFLATED, compresslevel=1) as z:
            for path in sorted(app.rglob("*")):
                if path.is_symlink():
                    raise ValueError("Unexpected symlink in native iOS bundle")
                if path.is_file() or (path.is_dir() and not any(path.iterdir())):
                    z.write(path, "Payload/game.app/" + path.relative_to(app).as_posix())
        with zipfile.ZipFile(temp) as z:
            if z.testzip() is not None:
                raise ValueError("IPA CRC check failed")
        temp.chmod(0o600)
        os.link(temp, output)  # atomic, never overwrite an existing package
    print(f"Development IPA: {output}", flush=True)


def local_boot(app):
    """Keep both WebView entry points local. Native networking is independent."""
    root = app / "discdata/bootstrap"
    shutil.copyfile(Path(__file__).with_name("local.html"), root / "index.html")
    splash = root / "splash.html"
    html = splash.read_text()
    html = re.sub(r'<link rel="icon" href="https://[^"]+" />', "", html)
    # The original splash listens for device compatibility events. Do not
    # change the engine's supported-device logic or report a login result.
    html = html.replace('<head>', """<head>
  <meta http-equiv="Content-Security-Policy" content="default-src 'self' file:; connect-src 'none'; base-uri 'none'">""", 1)
    splash.write_text(html)


def build(args):
    signing = signing_info(args.profile, args.bundle_id)
    args.dest.mkdir(mode=0o700, parents=True, exist_ok=False)
    print("Checking and extracting original game bundle", flush=True)
    app, info = extract(args.ipa, args.dest)
    binaries = [app / "game"] + [p / p.stem for p in sorted((app / "Frameworks").glob("*.framework"))]
    if len(binaries) != 5:
        raise ValueError("Expected game and four embedded frameworks")
    for path in binaries:
        path.chmod(0o755)
    before = {str(p.relative_to(app)): text_digest(p) for p in binaries}
    info.update(CFBundleIdentifier=args.bundle_id, CFBundleDisplayName="WZM 3.10 Lab")
    info.pop("NSAdvertisingAttributionReportEndpoint", None)
    if args.baseline:
        info.pop("CFBundleURLTypes", None)
        info.pop("UIBackgroundModes", None)
    else:
        # Match the development team and keep existing URL registrations isolated.
        info["AppIdentifierPrefix"] = signing[1]["application-identifier"].split(".", 1)[0] + "."
        for i, group in enumerate(info.get("CFBundleURLTypes", [])):
            group["CFBundleURLSchemes"] = [
                f"{args.bundle_id}.test{i}.{j}" for j, _ in enumerate(group["CFBundleURLSchemes"])
            ]
    if args.local or args.local_play:
        local_boot(app)
    (app / "Info.plist").write_bytes(plistlib.dumps(info, fmt=plistlib.FMT_BINARY))
    local_module = None
    if args.local_play:
        from engine.build_local import component
        local_module=component(app, catalog=args.catalog_dir)
    sign(app, args.profile, signing)
    after = {str(p.relative_to(app)): text_digest(p) for p in binaries}
    if after != before:
        raise ValueError("Executable code changed during staging")
    report = dict(local_page=args.local or args.local_play, native_module=local_module, baseline=args.baseline, original_sha256=IPA_SHA256, build=info["CFBundleVersion"], bundle_id=args.bundle_id,
                  profile_expires=signing[2], text_sha256=after, code_unchanged=True, signature_verified=True,
                  increased_memory_limit=bool(signing[1].get(RAM_CAP)),
                  extended_virtual_addressing=bool(signing[1].get(VM_CAP)))
    (args.dest / "staging.json").write_text(json.dumps(report, indent=2) + "\n")
    print(app, flush=True)
    if args.out_ipa:
        package(app, args.out_ipa)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("ipa", type=Path)
    parser.add_argument("dest", type=Path, help="new, private staging directory")
    parser.add_argument("--profile", required=True, type=Path)
    parser.add_argument("--bundle-id", required=True)
    parser.add_argument("--out-ipa", type=Path, help="optional local development IPA")
    parser.add_argument("--local-play", action="store_true", help="link this build's native game menu extension and local content catalog")
    parser.add_argument("--catalog-dir", type=Path, help="folder with verified public iOS startup resources")
    parser.add_argument("--local", action="store_true", help="use the local resource-status page")
    parser.add_argument("--baseline", action="store_true", help="reproduce first metadata-only build")
    build(parser.parse_args())
