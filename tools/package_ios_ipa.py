#!/usr/bin/env python3
"""package_ios_ipa.py - Package a built iOS WZM binary + game data into an installable .ipa."""
import argparse, os, shutil, subprocess, zipfile, glob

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
    <key>CFBundleShortVersionString</key><string>3.10.0</string>
    <key>CFBundleVersion</key><string>62</string>
    <key>LSRequiresIPhoneOS</key><true/>
    <key>MinimumOSVersion</key><string>16.0</string>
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
    ap.add_argument('--out-ipa', required=True, help='output .ipa path')
    ap.add_argument('--bundle-id', default='com.wzm.recomp.ios')
    ap.add_argument('--sign-identity', default='-', help='codesign identity (default "-" ad-hoc)')
    ap.add_argument('--no-entitlements', action='store_true')
    a = ap.parse_args()

    out_dir = os.path.dirname(os.path.abspath(a.out_ipa))
    stage = os.path.join(out_dir, '_ipa_stage')
    if os.path.exists(stage): shutil.rmtree(stage)
    app = os.path.join(stage, 'Payload', 'WZM.app')
    data = os.path.join(app, 'wzm_data')
    apks_dst = os.path.join(data, 'apks')
    os.makedirs(apks_dst, exist_ok=True)

    print('Staging WZM.app...', flush=True)
    exe_dst = os.path.join(app, 'WZM')
    shutil.copy2(a.exe, exe_dst)
    os.chmod(exe_dst, 0o755)

    with open(os.path.join(app, 'Info.plist'), 'w') as f:
        f.write(INFO_PLIST.format(bundle_id=a.bundle_id))

    for name in ('libgame.so', 'libzgslppm.so', 'libvmpc.so', 'lab_original_split.apk'):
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

    ent_path = os.path.join(stage, 'entitlements.plist')
    with open(ent_path, 'w') as f:
        f.write(ENTITLEMENTS)

    cmd = ['codesign', '-s', a.sign_identity, '--force']
    if not a.no_entitlements:
        cmd += ['--entitlements', ent_path]
    cmd.append(app)
    print('Signing:', ' '.join(cmd), flush=True)
    subprocess.check_call(cmd)

    print('Writing IPA (ZIP_STORED for fast packaging/install)...', flush=True)
    os.makedirs(out_dir, exist_ok=True)
    with zipfile.ZipFile(a.out_ipa, 'w', compression=zipfile.ZIP_STORED, allowZip64=True) as z:
        for root, _, files in os.walk(os.path.join(stage, 'Payload')):
            for fn in sorted(files):
                fp = os.path.join(root, fn)
                z.write(fp, os.path.relpath(fp, stage))
    print('Built IPA: %s (%.1f MB)' % (a.out_ipa, os.path.getsize(a.out_ipa) / 1e6), flush=True)

if __name__ == '__main__':
    main()
