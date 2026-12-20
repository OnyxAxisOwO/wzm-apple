#!/usr/bin/env python3
"""package_ios_ipa.py - Package a built iOS WZM binary + game data into an installable .ipa."""
import argparse, filecmp, os, plistlib, re, shutil, subprocess, zipfile, glob, zlib
from pathlib import Path

IOS_VERSION = Path(__file__).resolve().parent.parent / 'ios-version.txt'

# Exact files for the local 19854920 installation only. Never package
# Documents, a player's settings, keys, entire caches or partial downloads.
BOOT_FILES = {
    'abb52c86.decoded': (4554653, 0x772e479c),
    'wzm/ff/19854920/android/hwc_override.ff': (5600, 0xfaf8af5e),
    'wzm/shard_cdn/android/_manifest/environment.config': (421, 0x97ae51e2),
    'wzm/shard_cdn/android/_manifest/cdni_manifest_23701125.manifest.bb867be4': (1264784, 0x84c7b240),
}

def stage_boot_files(root, data):
    sources = []
    for rel, (size, checksum) in BOOT_FILES.items():
        base = Path(root)
        if rel.startswith('wzm/'):
            base = base / 'cdn_cache' / 'prod.cdni.callofduty.com'
        src = base / rel
        if not src.is_file() or src.stat().st_size != size or zlib.crc32(src.read_bytes()) != checksum:
            print(f'  stock content path (missing or incompatible {src.name})', flush=True)
            return False
        sources.append((src, Path(data) / 'bootstrap' / rel))
    for src, dst in sources:
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(src, dst)
    print('  bundled verified content indexes for 19854920', flush=True)
    return True

def release_id(path=IOS_VERSION):
    fields = path.read_text(encoding='utf-8').split()
    if (len(fields) != 2 or not re.fullmatch(r'[0-9]+\.[0-9]+(?:\.[0-9]+)?', fields[0])
            or not re.fullmatch(r'[1-9][0-9]*', fields[1])):
        raise ValueError('ios-version.txt must contain an iOS release and build number, e.g. 0.1.1 63')
    return fields

def ipa_name(version, xr=False, signed=False, startup_test=False):
    edition = '16 Pro 启动测试版' if startup_test else 'XR 测试版' if xr else '通用版'
    suffix = '（专签）' if signed else ''
    return f'WZM 离线 v{version} {edition}{suffix}.ipa'

INFO_PLIST = """<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleDevelopmentRegion</key><string>en</string>
    <key>CFBundleDisplayName</key><string>WZM Recomp</string>
    <key>CFBundleExecutable</key><string>WZM</string>
    <key>CFBundleIdentifier</key><string>{bundle_id}</string>
    <key>CFBundleInfoDictionaryVersion</key><string>6.0</string>
    <key>CFBundleName</key><string>WZM</string>
    <key>CFBundlePackageType</key><string>APPL</string>
    <key>WZMGameVersion</key><string>3.10.0</string>
    <key>WZMPortVersion</key><string>{version}</string>
    <key>CFBundleShortVersionString</key><string>{version}</string>
    <key>CFBundleVersion</key><string>{build}</string>
    <key>LSRequiresIPhoneOS</key><true/>
    <key>MinimumOSVersion</key><string>16.0</string>
    <key>CADisableMinimumFrameDurationOnPhone</key><true/>
    <key>UIDeviceFamily</key>
    <array>
        <integer>1</integer>
        <integer>2</integer>
    </array>
    <key>UILaunchScreen</key><dict/>
    <key>UIFileSharingEnabled</key><true/>
    <key>LSSupportsOpeningDocumentsInPlace</key><true/>
    <key>UIStatusBarHidden</key><true/>
    <key>UIViewControllerBasedStatusBarAppearance</key><true/>
    <key>UIRequiresFullScreen</key><true/>
    <key>UISupportedInterfaceOrientations</key>
    <array>
        <string>UIInterfaceOrientationLandscapeLeft</string>
        <string>UIInterfaceOrientationLandscapeRight</string>
    </array>
    <key>UISupportedInterfaceOrientations~ipad</key>
    <array>
        <string>UIInterfaceOrientationLandscapeLeft</string>
        <string>UIInterfaceOrientationLandscapeRight</string>
    </array>
    <key>UIRequiredDeviceCapabilities</key>
    <array>
        <string>arm64</string>
        <string>metal</string>
    </array>
    <key>NSAppTransportSecurity</key>
    <dict>
        <key>NSAllowsArbitraryLoads</key><true/>
    </dict>
</dict>
</plist>
"""

ENTITLEMENTS = """<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>com.apple.developer.kernel.increased-memory-limit</key><true/>
    <key>com.apple.developer.kernel.extended-virtual-addressing</key><true/>
</dict>
</plist>
"""

def copy_or_link(src, dst):
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    if os.path.exists(dst): os.remove(dst)
    try:
        os.link(src, dst)
    except OSError:
        shutil.copy2(src, dst)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--exe', required=True, help='path to built iOS arm64 wzm binary')
    ap.add_argument('--wzm-dir', required=True, help='path to out/WZM directory containing .so, lab_original_split.apk, fs/cacerts')
    ap.add_argument('--apks-dir', required=True, help='path to extracted split APKs directory (base.apk, split_asset_pack.apk, ...)')
    output = ap.add_mutually_exclusive_group()
    output.add_argument('--ipa-dir', help='output directory for a versioned IPA')
    output.add_argument('--out-ipa', default='', help='explicit .ipa path, overriding the versioned name')
    ap.add_argument('--out-app', default='', help='output .app bundle path (for direct devicectl install)')
    ap.add_argument('--streams', help='optional indexed wzm_streams.pack made by pack_ios_streams.py')
    ap.add_argument('--bundle-id', default='com.wzm.recomp.ios')
    tests = ap.add_mutually_exclusive_group()
    tests.add_argument('--xr-test', action='store_true', help='separate low-memory iPhone XR test build')
    tests.add_argument('--startup-test', action='store_true', help='iPhone 16 Pro startup test, keeps the standard bundle ID')
    ap.add_argument('--sign-identity', default='-', help='codesign identity (default "-" ad-hoc)')
    ap.add_argument('--profile', default='', help='path to embedded.mobileprovision for real device signing')
    ap.add_argument('--no-entitlements', action='store_true')
    a = ap.parse_args()
    version, build = release_id()
    if a.ipa_dir:
        a.out_ipa = os.path.join(a.ipa_dir, ipa_name(version, a.xr_test, bool(a.profile), a.startup_test))
    print(f'WZM iOS v{version} (build {build})', flush=True)
    if a.xr_test and a.bundle_id == 'com.wzm.recomp.ios':
        a.bundle_id += '.xrtest'
    if not a.out_ipa and not a.out_app:
        ap.error('must pass --ipa-dir, --out-ipa or --out-app')

    out_dir = os.path.dirname(os.path.abspath(a.out_ipa or a.out_app))
    stage = os.path.join(out_dir, '_ipa_stage')
    if os.path.exists(stage): shutil.rmtree(stage)
    app = os.path.abspath(a.out_app) if a.out_app else os.path.join(stage, 'Payload', 'WZM.app')
    if a.out_app and os.path.exists(app): shutil.rmtree(app)
    data = os.path.join(app, 'wzm_data')
    apks_dst = os.path.join(data, 'apks')
    os.makedirs(apks_dst, exist_ok=True)
    os.makedirs(stage, exist_ok=True)

    print('Staging WZM.app...', flush=True)
    exe_dst = os.path.join(app, 'WZM')
    shutil.copy2(a.exe, exe_dst)
    os.chmod(exe_dst, 0o755)

    with open(os.path.join(app, 'Info.plist'), 'wb') as f:
        info = plistlib.loads(INFO_PLIST.format(bundle_id=a.bundle_id, version=version, build=build).encode())
        if a.xr_test:
            info.update(WZMXRTest=True, CFBundleDisplayName='WZM XR Test')
        if a.startup_test:
            info['WZMStartupTest'] = True
        plistlib.dump(info, f)

    for name in ('libgame.so', 'libzgslppm.so', 'libvmpc.so'):
        p = os.path.join(a.wzm_dir, name)
        if os.path.isfile(p):
            copy_or_link(p, os.path.join(data, name))
            print('  bundled %s (%.1f MB)' % (name, os.path.getsize(p) / 1e6), flush=True)

    cacerts = os.path.join(a.wzm_dir, 'fs', 'system', 'etc', 'security', 'cacerts')
    if os.path.isdir(cacerts):
        shutil.copytree(cacerts, os.path.join(data, 'cacerts'))
        print('  bundled cacerts (%d files)' % len(os.listdir(cacerts)), flush=True)

    repo_bg = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'runtime', 'menu_bg', 'menu_bg.rgba')
    if os.path.isfile(repo_bg):
        copy_or_link(repo_bg, os.path.join(data, 'ui', 'menu_bg.rgba'))

    if a.streams:
        copy_or_link(a.streams, os.path.join(data, 'wzm_streams.pack'))
    stage_boot_files(a.wzm_dir, data)

    # Bundle essential split APKs (base + asset_pack + arm64 + en/zh + high-dpi)
    want_apks = {
        'base.apk', 'split_asset_pack.apk', 'split_config.arm64_v8a.apk',
        'split_config.en.apk', 'split_config.zh.apk',
        'split_config.xxhdpi.apk', 'split_config.xxxhdpi.apk', 'split_config.xhdpi.apk',
    }
    n_apks = 0
    for apk in sorted(glob.glob(os.path.join(a.apks_dir, '*.apk'))):
        bn = os.path.basename(apk)
        if bn in want_apks:
            copy_or_link(apk, os.path.join(apks_dst, bn))
            n_apks += 1
            print('  bundled apk %s (%.1f MB)' % (bn, os.path.getsize(apk) / 1e6), flush=True)
    print('  total APKs bundled: %d' % n_apks, flush=True)

    # The game uses both names. ios_shell.m creates its Documents alias
    # from the bundled ARM64 split only when no separate original exists.
    original = os.path.join(a.wzm_dir, 'lab_original_split.apk')
    arm64 = os.path.join(apks_dst, 'split_config.arm64_v8a.apk')
    if os.path.isfile(original):
        if os.path.isfile(arm64) and filecmp.cmp(original, arm64, shallow=False):
            print('  original and ARM64 split identical, including once', flush=True)
        else:
            copy_or_link(original, os.path.join(data, 'lab_original_split.apk'))

    ent_path = os.path.join(stage, 'entitlements.plist')
    use_ent = False
    if a.profile:
        shutil.copy2(a.profile, os.path.join(app, 'embedded.mobileprovision'))
        cms = subprocess.check_output(['security', 'cms', '-D', '-i', a.profile])
        prof = plistlib.loads(cms)
        ents = dict(prof.get('Entitlements', {}))
        # Replace wildcard application-identifier with exact teamPrefix.bundle_id if needed
        app_id = ents.get('application-identifier', '')
        if app_id.endswith('.*'):
            ents['application-identifier'] = app_id[:-1] + a.bundle_id
        with open(ent_path, 'wb') as f:
            plistlib.dump(ents, f)
        use_ent = True
        print('  embedded profile: %s (app-id=%s)' % (prof.get('Name', '?'), ents.get('application-identifier', '?')), flush=True)
    elif not a.no_entitlements:
        with open(ent_path, 'w') as f:
            f.write(ENTITLEMENTS)
        use_ent = True

    cmd = ['codesign', '-s', a.sign_identity, '--force', '--timestamp=none']
    if use_ent:
        cmd += ['--entitlements', ent_path]
    cmd.append(app)
    print('Signing:', ' '.join(cmd), flush=True)
    subprocess.check_call(cmd)

    if a.out_ipa:
        print('Writing IPA (lossless DEFLATE)...', flush=True)
        os.makedirs(os.path.dirname(os.path.abspath(a.out_ipa)), exist_ok=True)
        with zipfile.ZipFile(a.out_ipa, 'w', compression=zipfile.ZIP_DEFLATED, compresslevel=9, allowZip64=True) as z:
            for root, _, files in os.walk(app):
                for fn in sorted(files):
                    fp = os.path.join(root, fn)
                    arc = os.path.join('Payload', 'WZM.app', os.path.relpath(fp, app))
                    z.write(fp, arc)
        print('Built IPA: %s (%.1f MB)' % (a.out_ipa, os.path.getsize(a.out_ipa) / 1e6), flush=True)
    else:
        print('Built App: %s' % app, flush=True)

if __name__ == '__main__':
    main()
