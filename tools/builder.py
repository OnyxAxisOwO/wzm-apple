#!/usr/bin/env python3
"""builder.py - one-step build: .apks in, wzm.exe out.

  builder.py <file.apks | split_config.arm64_v8a.apk | libgame.so | unpacked folder> --toolchain DIR --out DIR

1. finds lib/arm64-v8a/libgame.so inside the .apks (nested split APK)
2. checks it is an AArch64 ELF and reports its BuildID
3. runs build.py (disassemble -> translate -> compile -> link)
4. puts wzm.exe + libgame.so + "Start WZM.bat" into <out>/WZM
"""
import argparse, hashlib, io, os, re, shutil, subprocess, sys, zipfile, struct

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
KNOWN_BUILDID = '2a7d27d1726bc8c23cc3090e34d3a253'   # WZM 3.10 (this project was developed against it)

class Tee:
    def __init__(self, *s): self.s = s
    def write(self, x):
        for f in self.s: f.write(x); f.flush()
    def flush(self):
        for f in self.s: f.flush()

def step(msg): print('\n=== %s' % msg, flush=True)

def find_libgame(src, work, lib='libgame.so', required=True):
    """extract lib/arm64-v8a/<lib> from the user's .apks / .apk / folder into work; None if absent and not required"""
    out = os.path.join(work, lib)
    def from_apk_bytes(data):
        with zipfile.ZipFile(io.BytesIO(data)) as z:
            for n in z.namelist():
                if n.endswith('lib/arm64-v8a/' + lib): return z.read(n)
        return None
    def fail(msg):
        if required: sys.exit(msg)
        return None
    if os.path.isdir(src):
        for r, _, fs in os.walk(src):
            for f in fs:
                p = os.path.join(r, f)
                if f == lib: shutil.copyfile(p, out); return out
                if f.endswith('.apk') and 'arm64' in f:
                    d = from_apk_bytes(open(p, 'rb').read())
                    if d: open(out, 'wb').write(d); return out
        return fail('no %s / arm64 split APK found in folder %s' % (lib, src))
    if src.lower().endswith('.so'):
        if lib == 'libgame.so': shutil.copyfile(src, out); return out
        p = os.path.join(os.path.dirname(os.path.abspath(src)), lib)
        if os.path.exists(p): shutil.copyfile(p, out); return out
        return fail('%s not found next to %s' % (lib, src))
    with zipfile.ZipFile(src) as z:
        names = z.namelist()
        direct = [n for n in names if n.endswith('lib/arm64-v8a/' + lib)]
        if direct:                                           # a plain .apk
            open(out, 'wb').write(z.read(direct[0])); return out
        splits = [n for n in names if n.endswith('.apk') and 'arm64' in n]
        if not splits: return fail('this file contains no arm64 split APK (found: %s)' % ', '.join(names[:10]))
        print('reading', splits[0], 'for', lib, flush=True)
        d = from_apk_bytes(z.read(splits[0]))
        if not d: return fail('%s contains no lib/arm64-v8a/%s' % (splits[0], lib))
        open(out, 'wb').write(d); return out

# The game's other AArch64 libraries that the recompiled game needs: libzgslppm.so holds the 120 "protected" functions
# (libgame.so's resolver at 0xee48000 dlopen()s it and calls its exports), libvmpc.so is loaded by the Java side and
# keeps the JavaVM for it. Both are translated as extra modules.
EXTRA_LIBS = [('libzgslppm.so', 1), ('libvmpc.so', 2)]

def find_apks(src, work):
    """APK files whose assets/ the game reads at run time: base.apk first, then the rest (asset packs).
    Loose .apk files are used where they are; a .apks bundle is unpacked once into work/apks."""
    def order(paths): return sorted(paths, key=lambda p: (os.path.basename(p) != 'base.apk', os.path.basename(p)))
    if os.path.isdir(src) or src.lower().endswith('.apk'):
        d = src if os.path.isdir(src) else os.path.dirname(os.path.abspath(src))
        return order([os.path.join(d, f) for f in os.listdir(d) if f.lower().endswith('.apk')])
    if src.lower().endswith('.so'):
        d = os.path.dirname(os.path.abspath(src))
        return order([os.path.join(d, f) for f in os.listdir(d) if f.lower().endswith('.apk')])
    out = os.path.join(work, 'apks'); os.makedirs(out, exist_ok=True); res = []
    with zipfile.ZipFile(src) as z:
        for info in z.infolist():
            if not info.filename.endswith('.apk'): continue
            dst = os.path.join(out, os.path.basename(info.filename)); res.append(dst)
            if os.path.exists(dst) and os.path.getsize(dst) == info.file_size: continue
            print('unpacking', info.filename, flush=True)
            with z.open(info) as a, open(dst, 'wb') as b: shutil.copyfileobj(a, b, 1 << 20)
    return order(res)

def build_id(path):
    d = open(path, 'rb').read()
    if d[:4] != b'\x7fELF' or struct.unpack_from('<H', d, 0x12)[0] != 183: sys.exit('libgame.so is not an AArch64 ELF')
    i = d.find(b'GNU\x00', 0, 0x2000)
    return d[i + 4:i + 20].hex() if i > 0 else '?'

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('input'); ap.add_argument('--toolchain', required=(os.name == 'nt'), help='llvm-mingw (Windows); Linux/macOS use clang from PATH')
    ap.add_argument('--out', required=True)
    ap.add_argument('--jobs', type=int, default=os.cpu_count() or 4)
    ap.add_argument('--release', action='store_true', help='release build (no development tools); the launcher uses it')
    ap.add_argument('--target', choices=('auto', 'windows', 'linux', 'macos'), default='auto', help='target OS (default: auto-detect)')
    a = ap.parse_args()
    work = os.path.join(a.out, 'work'); os.makedirs(work, exist_ok=True)
    log = open(os.path.join(a.out, 'build_log.txt'), 'w', encoding='utf-8')
    sys.stdout = Tee(sys.__stdout__, log); sys.stderr = Tee(sys.__stderr__, log)

    step('1/4  extracting libgame.so')
    tmpdir = os.path.join(work, 'extract'); os.makedirs(tmpdir, exist_ok=True)
    fresh = find_libgame(a.input, tmpdir)
    so = os.path.join(work, 'libgame.so')
    if os.path.exists(so) and open(so, 'rb').read() == open(fresh, 'rb').read():
        os.remove(fresh); print('same libgame.so as last time: earlier work is reused')
    else:
        shutil.move(fresh, so)
    bid = build_id(so)
    print('libgame.so: %d MB, BuildID %s' % (os.path.getsize(so) // (1 << 20), bid))
    if bid != KNOWN_BUILDID:
        print('WARNING: this is not the 3.10 build the project was developed with. It may still work, but expect new issues.')

    free = shutil.disk_usage(a.out).free // (1 << 30)
    print('free disk space on output drive: %d GB (needs about 8 GB)' % free)
    if free < 8: sys.exit('not enough free space: choose another output folder')

    # entry points a test run hit but the translator had not found (rt.c writes them): keep them for good
    missed = os.path.join(a.out, 'WZM', 'missing_entries.txt'); known = os.path.join(ROOT, 'known_entries.txt')
    if os.path.exists(missed):
        have = set(l.strip() for l in open(known)) if os.path.exists(known) else set()
        new = [l.strip() for l in open(missed) if l.strip() and l.strip() not in have]
        if new:
            with open(known, 'a') as f:
                for l in new: f.write(l + '\n')
            print('%d entry point(s) found in the last run were added to known_entries.txt' % len(new))
        os.remove(missed)

    extras = []
    for lib, n in EXTRA_LIBS:
        got = find_libgame(a.input, tmpdir, lib, required=False)
        dst = os.path.join(work, lib)
        if got:
            if os.path.exists(dst) and open(dst, 'rb').read() == open(got, 'rb').read(): os.remove(got)
            else: shutil.move(got, dst)
            extras.append((dst, n)); print('%s: %d KB (translated as module %d)' % (lib, os.path.getsize(dst) // 1024, n))
        else:
            print('%s not found: the functions it provides will not be available' % lib)

    step('2-3/4  translating and compiling (about 5 min + 20-60 min depending on CPU)')
    p = subprocess.Popen([sys.executable, '-u', os.path.join(ROOT, 'build.py'), '--game', so] + (['--toolchain', a.toolchain] if a.toolchain else []) + [
                          '--out', os.path.join(work, 'build'), '--jobs', str(a.jobs), '--target', a.target] + (['--release'] if a.release else [])
                         + sum((['--extra', '%s:%d' % (pth, n)] for pth, n in extras), []),
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding='utf-8', errors='replace')
    for line in p.stdout: sys.stdout.write(line)
    if p.wait() != 0: sys.exit('build.py failed (exit code %d)' % p.returncode)

    step('4/4  packaging')
    dest = os.path.join(a.out, 'WZM'); os.makedirs(dest, exist_ok=True)
    exe = os.path.join(work, 'build', 'wzm.exe' if os.name == 'nt' else 'wzm')
    for attempt in range(30):   # a test run that is still shutting down keeps wzm.exe locked for a moment
        try:
            shutil.copyfile(exe, os.path.join(dest, os.path.basename(exe))); break
        except PermissionError:
            if attempt == 29: raise
            import time; time.sleep(1)
    shutil.copyfile(so, os.path.join(dest, 'libgame.so'))
    for dn in ('amd_fidelityfx_loader_vk.dll', 'amd_fidelityfx_upscaler_vk.dll', 'amd_fidelityfx_framegeneration_vk.dll'):   # [fsr4] AMD's FSR SDK, loaded by runtime/fsr4.c from wzm.exe's folder
        src_dll = os.path.join(work, 'build', dn)
        if os.path.exists(src_dll):
            try: shutil.copyfile(src_dll, os.path.join(dest, dn))
            except OSError as e: print('could not copy %s (%s): no FSR 4 / 3.1' % (dn, e))
    for pth, n in extras: shutil.copyfile(pth, os.path.join(dest, os.path.basename(pth)))   # loaded at run time
    # CA certificates where the game's OpenSSL looks for them on Android (needed for the HTTPS content download)
    ca_src = os.path.join(HERE, 'cacerts.txt')
    if os.path.exists(ca_src):
        ca_dir = os.path.join(dest, 'fs', 'system', 'etc', 'security', 'cacerts'); os.makedirs(ca_dir, exist_ok=True)
        for f in os.listdir(ca_dir):    # earlier builds named the files by the new-style hash: start clean
            if re.match(r'^[0-9a-f]{8}\.[0-9]+$', f): os.remove(os.path.join(ca_dir, f))
        name, lines, count = None, [], 0
        for line in open(ca_src, encoding='ascii').read().split('\n') + ['### end']:
            if line.startswith('### '):
                if name: open(os.path.join(ca_dir, name), 'w', newline='\n').write('\n'.join(lines) + '\n'); count += 1
                name, lines = line[4:].strip(), []
            elif name: lines.append(line)
        print('CA certificates installed: %d' % (count - 0))
        # The protector's own OpenSSL loads a CA bundle from the app data dir (files/_p_certs.pem) to verify its
        # telemetry host; without it that TLS fails. Write the same Mozilla roots there as one PEM bundle.
        pem = '\n'.join(l for l in open(ca_src, encoding='ascii').read().split('\n') if not l.startswith('### '))
        pcerts_dir = os.path.join(dest, 'fs', 'data', 'user', '0', 'com.activision.callofduty.wzm310x', 'files')
        os.makedirs(pcerts_dir, exist_ok=True)
        open(os.path.join(pcerts_dir, '_p_certs.pem'), 'w', newline='\n').write(pem + '\n')
    apks = find_apks(a.input, work)
    # The Lab mod ships the ORIGINAL Activision-signed native split inside its own split as
    # lib/arm64-v8a/liblab.original.so and, on a device, hands it to the protector's self-image check
    # (libzgslppm opens the APK that backs its own mapping and verifies it). Extract it next to wzm.exe so
    # the runtime can serve it for that open (runtime/shims_io.c, rt_host_path).
    # For an official (unmodified) Activision package, split_config.arm64_v8a.apk itself IS the original split.
    for pth in apks:
        if os.path.basename(pth) != 'split_config.arm64_v8a.apk': continue
        try:
            out = os.path.join(dest, 'lab_original_split.apk')
            with zipfile.ZipFile(pth) as zf:
                ent = 'lib/arm64-v8a/liblab.original.so'
                if ent in zf.namelist():
                    want = zf.getinfo(ent).file_size
                    if not (os.path.exists(out) and os.path.getsize(out) == want):
                        with zf.open(ent) as src, open(out, 'wb') as dst: shutil.copyfileobj(src, dst, 1 << 22)
                    print('original native split for the protector self-image check: %s (%d bytes)' % (os.path.basename(out), want))
                else:
                    want = os.path.getsize(pth)
                    if not (os.path.exists(out) and os.path.getsize(out) == want):
                        shutil.copyfile(pth, out)
                    print('official native split used for the protector self-image check: %s (%d bytes)' % (os.path.basename(out), want))
        except Exception as e:
            print('could not extract the original native split: %s' % e)
    with open(os.path.join(dest, 'apk_paths.txt'), 'w', encoding='utf-8') as f:
        for p in apks: f.write(os.path.abspath(p) + '\n')
    print('assets will be read from: %s' % (', '.join(os.path.basename(p) for p in apks) or 'NONE FOUND'))
    if os.name == 'nt':
        with open(os.path.join(dest, 'Start WZM.bat'), 'w') as f:
            f.write('@echo off\r\ncd /d "%~dp0"\r\nwzm.exe libgame.so > wzm_log.txt 2>&1\r\ntype wzm_log.txt\r\npause\r\n')
        start = 'Start WZM.bat'
    else:   # Linux/macOS: a start script with the same environment the launcher sets
        sh = os.path.join(dest, 'start-wzm.sh')
        icd_line = ''
        if a.target == 'macos' or (a.target == 'auto' and sys.platform == 'darwin'):
            icd_line = (
                '# Optional macOS windowed display / FPS / in-engine overlay overrides (windowed + FIFO V-Sync by default):\n'
                '#   WZM_WIDTH=1600 WZM_HEIGHT=900        logical window size in points (fitted to display usable bounds)\n'
                '#   WZM_HIDPI=0|1                        Retina 2x backing resolution (default 0; e.g. 1280x720 -> 2560x1440)\n'
                '#   WZM_RENDER_SCALE=100                 internal render scale 25..100% (default 100 on macOS; 0 = game preset)\n'
                '#   WZM_FPS_LIMIT=auto                   frame-rate limit: auto (display Hz, 60..240), 0 (game 30/60), or 20..1000\n'
                '#   WZM_OVERLAY=1|0                      in-engine LUI FPS overlay (default 1 on macOS; toggle with Shift+F12)\n'
                '#   WZM_OVERLAY_MODE=1|2|fps|full        1/fps = compact top-right FPS, 2/full = full stats + frame-time graph\n'
                '#   WZM_OVERLAY_POS=0|1|2|3|tl|tr|bl|br  corner placement (default 1 / tr = top-right on macOS)\n'
                '#   WZM_LANG=auto|zh|en                  UI/game language (default auto on macOS; zh = Simplified Chinese, en = English)\n'
                'if [ -z "${VK_ICD_FILENAMES:-}" ] && [ -f /opt/homebrew/etc/vulkan/icd.d/MoltenVK_icd.json ]; then\n'
                '  export VK_ICD_FILENAMES=/opt/homebrew/etc/vulkan/icd.d/MoltenVK_icd.json\nfi\n')
        with open(sh, 'w', newline='\n') as f:
            f.write('#!/bin/sh\n# start-wzm.sh - starts the recompiled game; its log goes to wzm_log.txt\ncd "$(dirname "$0")" || exit 1\n'
                    + icd_line +
                    'export WZM_RUN_SECONDS=100000000 WZM_ZONE_SURVIVE=1 WZM_NET_BLOCK=codefusion WZM_APP_TASKS=1 WZM_NO_EXIT=1\n'
                    'export WZM_UNKNOWN_CALL=skip WZM_DUMP_INDEX=0 WZM_OFFLINE="${WZM_OFFLINE:-0}" WZM_CONSOLE=0\n'
                    'exec ./wzm libgame.so > wzm_stdout.txt 2> wzm_log.txt\n')
        os.chmod(sh, 0o755); os.chmod(os.path.join(dest, 'wzm'), 0o755)
        start = 'start-wzm.sh'
    print('\nDone: %s' % dest)
    print('Run "%s". The game starts its engine and fetches missing content from the game\'s CDN (set WZM_OFFLINE=1 to stay offline).' % start)

if __name__ == '__main__':
    main()
