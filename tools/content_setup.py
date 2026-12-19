#!/usr/bin/env python3
"""content_setup.py - download the game's content from its own CDN once, so the game then runs offline with everything.

Step 3 of the launcher's Install (after the toolchain and the build); the launcher also offers it again as "Download
content". Run with the toolchain's Python:

    python tools/content_setup.py --game output/WZM [--langs eng] [--jobs 32] [--no-aggregates]

1. Content installer files (environment.config, the content manifest, hwc_override.ff) -> cdn_cache/ (served to the
   game by the local CDN responder, runtime/shims_io.c). The manifest is also the game's encrypted content index
   (shard_cache/abb52c86...).
2. The index is decoded with the game's own decoder: wzm.exe runs once with WZM_DUMP_INDEX=exit and writes
   abb52c86.decoded (JSON: scenarios -> files -> shards).
3. Shards of every file of every scenario (all maps), language-neutral files plus the chosen languages -> shard_cache/
   xxh64/<xhash> (the game reads its zones straight from these).
3b. Check: every shard on disk is compared with its checksum from the index (shard_id = SHA-1 of the shard) and broken
   ones are downloaded again. A crash or a cut-off download can leave a shard with the right size and wrong content;
   the game then stops with "DEV ERROR 6036 [/<zone>.ff]". --no-verify skips the check.
4. Streamed texture and model detail: every <scenario>[_device_*]_cdn.xpak (assembled in memory from its shards) lists
   its chunks as 20-byte entries from offset 0x8000 (u64 key, u32 size<<1|flag, u32 0, u32 unpacked size; filler
   0xa7..). Each chunk is http(s)://cod-assets.cdn.callofduty.com/android/wzm_2/23/<key low byte>/<key>_<size>_<flag>
   -> cdn_cache/android/wzm_2/... (what the stream fill would fetch on first use).

Step 4 is skipped with --no-streams or when the launcher's Texture download is off ([network] texture_dl=0 in
wzm_settings.ini, also read during the download: turning it off stops step 4 within a few seconds). The game then
shows those textures and models at lower detail (or fetches them while you play when the setting is on again).

Speed (2026-12-07): kept-alive HTTPS connections per download thread, the shards mostly as the CDN's ~130 MB aggregates
(their shards joined in order), 48 parallel downloads by default ([network] download_jobs, launcher > Game > Download
connections), and content_verified.txt so a later run only checks new or changed shards.

Everything already present (right size) is skipped, so an interrupted run continues where it stopped. Files are written
to a temporary name and renamed when complete. Progress lines for the launcher: "=== content <percent>% <text>".
Exit code 0 = complete, 3 = some files could not be downloaded (run again later), 2 = no content index.
"""
import argparse, hashlib, http.client, json, os, shutil, ssl, struct, subprocess, sys, threading, time, urllib.error, urllib.parse, urllib.request
import concurrent.futures as cf

PKG_FILES = 'fs/storage/emulated/0/Android/data/com.activision.callofduty.wzm310x/files'
CDNI = 'prod.cdni.callofduty.com'
ASSETS = 'cod-assets.cdn.callofduty.com'
MANIFEST = '/wzm/shard_cdn/android/_manifest/cdni_manifest_23701125.manifest.bb867be4'   # WZM 3.10 (frozen)
SEED = ['/wzm/shard_cdn/android/_manifest/environment.config', MANIFEST, '/wzm/ff/19854920/android/hwc_override.ff']
FIRST_START = ('35a1c64974b430b7', '95828fa3b71c53ed')   # 3.5 MB, see _main step 3
SEED_MD5 = {MANIFEST: '93f0bb331b4d6daef5f188683920e67c', SEED[2]: 'f3a4cfa8085ba071b8c6db37bfc3d369'}
AGG_SUFFIX = MANIFEST.rsplit('.', 1)[1]   # aggregates: /wzm/shard_cdn/android/_aggregate/<name>.<this>
INDEX = 'shard_cache/abb52c86314bfe23h09d1370ab70f589d1682ec5'
STREAM_DIR = 'android/wzm_2/23'     # every streamed chunk of this build lives under .../wzm_2/23/<xx>/
PAD = 0xa7a7a7a7a7a7a7a7
UA = {'User-Agent': 'Dalvik/2.1.0'}

def say(s): print(s, flush=True)
def progress(pct, text): say('=== content %d%% %s' % (max(0, min(100, int(pct))), text))

# Damaged certificates (#0097): Python lists the Windows certificate store before its first HTTPS connection, and one
# certificate with an unreadable key usage field makes the whole listing fail (WinError -2146881269 = 0x8009310B, "ASN1
# bad tag value met"), so nothing could be downloaded. Then the same store is read one by one and only the unreadable
# certificates are left out (= not trusted); every connection is checked as before.
def _readable_certs(store):
    """[(certificate, encoding, usages or True)] like ssl.enum_certificates(store), without the unreadable ones"""
    import ctypes
    from ctypes import wintypes as w
    class CERT_CONTEXT(ctypes.Structure):
        _fields_ = [('enc', w.DWORD), ('data', ctypes.POINTER(ctypes.c_ubyte)), ('size', w.DWORD), ('info', ctypes.c_void_p), ('store', ctypes.c_void_p)]
    class USAGE(ctypes.Structure):
        _fields_ = [('n', w.DWORD), ('oid', ctypes.POINTER(ctypes.c_char_p))]
    PCERT = ctypes.POINTER(CERT_CONTEXT); c = ctypes.WinDLL('crypt32', use_last_error=True)
    c.CertOpenStore.restype = ctypes.c_void_p
    c.CertOpenStore.argtypes = [ctypes.c_void_p, w.DWORD, ctypes.c_void_p, w.DWORD, w.LPCWSTR]
    c.CertEnumCertificatesInStore.restype = PCERT; c.CertEnumCertificatesInStore.argtypes = [ctypes.c_void_p, PCERT]
    c.CertGetEnhancedKeyUsage.argtypes = [PCERT, w.DWORD, ctypes.c_void_p, ctypes.POINTER(w.DWORD)]
    c.CertCloseStore.argtypes = [ctypes.c_void_p, w.DWORD]
    NOT_FOUND = 0x80092004   # CRYPT_E_NOT_FOUND: no key usage field = good for everything
    def usages(p, flags):
        """frozenset of OIDs, True (no restriction) or None (unreadable)"""
        n = w.DWORD(0)
        if c.CertGetEnhancedKeyUsage(p, flags, None, ctypes.byref(n)):
            buf = ctypes.create_string_buffer(n.value)
            if c.CertGetEnhancedKeyUsage(p, flags, buf, ctypes.byref(n)):
                u = USAGE.from_buffer(buf); return frozenset(u.oid[i].decode('ascii') for i in range(u.n))
        return True if ctypes.get_last_error() & 0xffffffff == NOT_FOUND else None
    # CERT_STORE_PROV_SYSTEM_W; the current user's view (it includes the computer's certificates), existing, read only
    h = c.CertOpenStore(10, 0, None, 0x10000 | 0x4000 | 0x8000, store)
    if not h: raise ctypes.WinError(ctypes.get_last_error())
    out, bad, p = [], 0, None
    try:
        while True:
            p = c.CertEnumCertificatesInStore(h, p)   # frees the previous one
            if not p: break
            use = usages(p, 4)                     # like Python: first the store's own setting for it (property only),
            if use is True: use = usages(p, 2)     # then the field in the certificate (extension only)
            if use is None: bad += 1; continue
            enc = {1: 'x509_asn', 0x10000: 'pkcs_7_asn'}.get(p.contents.enc, p.contents.enc)
            out.append((ctypes.string_at(p.contents.data, p.contents.size), enc, use))
    finally: c.CertCloseStore(h, 0)
    say('[content] Windows certificate store %s: %d damaged certificate(s) left out, %d used' % (store, bad, len(out)))
    return out

def tolerate_damaged_certs():
    """ssl.enum_certificates that falls back to _readable_certs when Windows cannot read one of the certificates"""
    listing_, cache = ssl.enum_certificates, {}
    def enum(store):
        if store in cache: return cache[store]
        try: return listing_(store)
        except PermissionError: raise   # ssl handles this one itself
        except OSError: cache[store] = _readable_certs(store); return cache[store]
    ssl.enum_certificates = enum

if sys.platform == 'win32': tolerate_damaged_certs()

# Connections (2026-12-07, faster download): every download thread keeps one open HTTPS connection per host and
# reuses it (keep-alive), instead of a new connection + TLS handshake per file. Most files are small (the streamed
# textures and models average ~45 KB, 400,000+ of them), so the handshakes were most of the time. With a proxy set in
# Windows / the environment, or after a redirect, the plain urllib path is used as before.
_tls = threading.local()
_PROXY = bool(urllib.request.getproxies().get('https'))

def _conn(host, fresh=False):
    cs = getattr(_tls, 'conns', None)
    if cs is None: cs = _tls.conns = {}
    c = cs.get(host)
    if fresh and c is not None:
        try: c.close()
        except Exception: pass
        c = None
    if c is None: c = cs[host] = http.client.HTTPSConnection(host, timeout=60)
    return c

def _open(url):
    """(status, response) on this thread's kept-alive connection; the caller reads the whole body"""
    u = urllib.parse.urlsplit(url); path = u.path + ('?' + u.query if u.query else '')
    for again in (False, True):
        c = _conn(u.netloc, fresh=again)
        try:
            c.request('GET', path, headers=dict(UA, Connection='keep-alive'))
            return c.getresponse()
        except (http.client.HTTPException, OSError):
            if again: raise   # a kept connection the server had closed: one retry on a new one

def fetch(url, want_size=None, tries=4):
    """bytes of url, or raises; retries network errors (not 404)"""
    err = None
    for a in range(tries):
        try:
            if _PROXY or not url.startswith('https://'):
                with urllib.request.urlopen(urllib.request.Request(url, headers=UA), timeout=60) as r:
                    data = r.read()
            else:
                r = _open(url)
                data = r.read()
                if r.status in (301, 302, 303, 307, 308):   # not expected from these CDNs: let urllib follow it
                    with urllib.request.urlopen(urllib.request.Request(url, headers=UA), timeout=60) as r2:
                        data = r2.read()
                elif r.status != 200:
                    raise urllib.error.HTTPError(url, r.status, r.reason, r.headers, None)
            if want_size is not None and len(data) != want_size:
                raise IOError('size %d, expected %d' % (len(data), want_size))
            return data
        except urllib.error.HTTPError as e:
            if e.code in (403, 404, 410): raise
            err = e
        except Exception as e:
            err = e
            try: _conn(urllib.parse.urlsplit(url).netloc, fresh=True)   # drop a broken kept-alive connection
            except Exception: pass
        time.sleep(2 * (a + 1))
    raise err

def fetch_stream(url, sink, tries=3):
    """stream a large file (an aggregate) into sink(response) on its own connection; retries network errors (not 404).
    sink reads the response itself and returns True when it got everything it wanted."""
    err = None
    for a in range(tries):
        try:
            if _PROXY:
                with urllib.request.urlopen(urllib.request.Request(url, headers=UA), timeout=120) as r:
                    if sink(r): return True
            else:
                u = urllib.parse.urlsplit(url); c = http.client.HTTPSConnection(u.netloc, timeout=120)
                try:
                    c.request('GET', u.path, headers=UA); r = c.getresponse()
                    if r.status != 200: raise urllib.error.HTTPError(url, r.status, r.reason, r.headers, None)
                    if sink(r): return True
                finally: c.close()
            err = IOError('incomplete')
        except urllib.error.HTTPError as e:
            if e.code in (403, 404, 410): raise
            err = e
        except Exception as e:
            err = e
        time.sleep(3 * (a + 1))
    raise err

def save(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    tmp = path + '.part'
    with open(tmp, 'wb') as f: f.write(data)
    os.replace(tmp, path)

def ini_value(game, sec, key, default):
    """one value of output/WZM/wzm_settings.ini (the launcher and the game write it)"""
    try:
        cur = ''
        for line in open(os.path.join(game, 'wzm_settings.ini'), encoding='utf-8', errors='replace'):
            line = line.split('#')[0].split(';')[0].strip()
            if line.startswith('[') and ']' in line: cur = line[1:line.index(']')].strip()
            elif '=' in line and cur == sec and line.split('=', 1)[0].strip() == key: return line.split('=', 1)[1].strip()
    except OSError: pass
    return default

_tex = {'t': 0.0, 'on': True}
def textures_wanted(game):
    """Texture download (launcher > Game, in game PC SETTINGS > DETAIL): read again every 2 s"""
    if time.time() - _tex['t'] > 2:
        _tex['t'] = time.time(); _tex['on'] = ini_value(game, 'network', 'texture_dl', '1') != '0'
    return _tex['on']

def run_pool(items, work, jobs, lo, hi, label):
    """items: [(key, size)]; work(item) -> True/False; progress from lo to hi % by bytes"""
    total = sum(s for _, s in items) or 1; done = [0, 0, 0]; lock = threading.Lock(); last = [0.0]
    def one(it):
        ok = False
        try: ok = work(it)
        except Exception as e: say('[content] %s: %s' % (it[0], e))
        with lock:
            done[0] += it[1]; done[1 if ok else 2] += 1
            if time.time() - last[0] > 2 or done[1] + done[2] == len(items):
                last[0] = time.time()
                progress(lo + (hi - lo) * done[0] / total, '%s: %d of %d (%.0f of %.0f MB)%s' % (label, done[1] + done[2], len(items),
                         done[0] / 1e6, total / 1e6, ', %d failed' % done[2] if done[2] else ''))
    with cf.ThreadPoolExecutor(jobs) as ex: list(ex.map(one, items))
    return done[2]

def sha1_file(path):
    h = hashlib.sha1()
    with open(path, 'rb') as f:
        while True:
            b = f.read(1 << 20)
            if not b: break
            h.update(b)
    return h.hexdigest()

# Checked shards (2026-12-07): content_verified.txt in the game folder remembers every shard that matched its checksum
# (name, size, modification time). The next run (Update game content, a second Install) checks only new or changed
# files instead of reading all ~10 GB again. Shards downloaded in this run are checked in memory before they are saved.
VCACHE = 'content_verified.txt'
_vlock = threading.Lock()

def vcache_load(game):
    out = {}
    try:
        for line in open(os.path.join(game, VCACHE), encoding='ascii', errors='replace'):
            p = line.split()
            if len(p) == 3: out[p[0]] = (int(p[1]), int(p[2]))
    except (OSError, ValueError): pass
    return out

def vcache_save(game, vc):
    try:
        tmp = os.path.join(game, VCACHE + '.part')
        with open(tmp, 'w', encoding='ascii') as f:
            for x, (n, m) in vc.items(): f.write('%s %d %d\n' % (x, n, m))
        os.replace(tmp, os.path.join(game, VCACHE))
    except OSError as e: say('[content] %s not saved: %s' % (VCACHE, e))

def vcache_mark(vc, shard_dir, x):
    try:
        st = os.stat(os.path.join(shard_dir, x))
        with _vlock: vc[x] = (st.st_size, st.st_mtime_ns)
    except OSError: pass

def vcache_ok(vc, shard_dir, x):
    e = vc.get(x)
    if not e: return False
    try: st = os.stat(os.path.join(shard_dir, x))
    except OSError: return False
    return e == (st.st_size, st.st_mtime_ns)

def verify_shards(shard_dir, need, ids, get_shard, jobs, lo, hi, vc=None):
    """Compare every shard on disk with its checksum, download the broken ones again. Returns the number still broken."""
    present = sorted(x for x in need if os.path.exists(os.path.join(shard_dir, x)))
    if not present: return 0
    if vc is not None:
        known = [x for x in present if vcache_ok(vc, shard_dir, x)]
        if known:
            ks = set(known); present = [x for x in present if x not in ks]
            say('[content] check: %d shards were checked before and are unchanged, %d to check' % (len(known), len(present)))
        if not present: return 0
    # the index does not say what shard_id is: test the SHA-1 reading on a sample before trusting it
    sample = present[::max(1, len(present) // 24)][:24]
    hits = sum(1 for x in sample if sha1_file(os.path.join(shard_dir, x)) == ids[x])
    if hits * 10 < len(sample) * 8:
        say('[content] check skipped: the shard checksums are not SHA-1 (%d of %d samples match)' % (hits, len(sample))); return 0
    bad = []; lock = threading.Lock()
    def check(it):
        x, n = it
        if sha1_file(os.path.join(shard_dir, x)) != ids[x]:
            with lock: bad.append(x)
        elif vc is not None: vcache_mark(vc, shard_dir, x)
        return True
    run_pool([(x, need[x]) for x in present], check, min(jobs, 8), lo, lo + (hi - lo) * 0.8, 'checking content')
    if not bad: say('[content] check: all %d shards are intact' % len(present)); return 0
    if len(bad) * 20 > len(present):   # more than 5 %: not damage, something else is going on -> do not download everything again
        say('[content] check: %d of %d shards do not match their checksum; too many for a repair, nothing changed' % (len(bad), len(present))); return 0
    say('[content] check: %d broken shard(s), downloading again: %s%s' % (len(bad), ', '.join(sorted(bad)[:8]), ' ...' if len(bad) > 8 else ''))
    left = []
    def fix(it):
        x, n = it
        get_shard(it)
        if sha1_file(os.path.join(shard_dir, x)) != ids[x]:
            with lock: left.append(x)
            return False
        if vc is not None: vcache_mark(vc, shard_dir, x)
        return True
    run_pool([(x, need[x]) for x in bad], fix, jobs, lo + (hi - lo) * 0.8, hi, 'repairing content')
    say('[content] check: %d shard(s) repaired%s' % (len(bad) - len(left), ', %d still broken' % len(left) if left else ''))
    return len(left)

def seed_ok(path, f):   # the manifest and hwc_override.ff never change for this version: size + MD5 (the CDN's ETag)
    try: b = open(f, 'rb').read()
    except OSError: return False
    if path.endswith('.config'): return b[:1] == b'{' and b.rstrip()[-1:] == b'}'
    return hashlib.md5(b).hexdigest() == SEED_MD5[path]
def decode_index(game, files_dir):
    out = os.path.join(game, 'abb52c86.decoded'); idx = os.path.join(files_dir, INDEX)
    if os.path.exists(out) and os.path.getmtime(out) >= os.path.getmtime(idx): return out
    exe = os.path.join(game, 'wzm.exe' if os.name == 'nt' else 'wzm')   # Linux build: wzm
    if not os.path.exists(exe): say('[content] %s not found: build the game first' % os.path.basename(exe)); return None
    env = dict(os.environ, WZM_DUMP_INDEX='exit', WZM_OFFLINE='1', WZM_RUN_SECONDS='300', WZM_ZONE_SURVIVE='1', WZM_NET_BLOCK='codefusion',
               WZM_APP_TASKS='1', WZM_NO_EXIT='1', WZM_UNKNOWN_CALL='skip', WZM_CONSOLE='0')
    progress(3, 'reading the content index (the game starts briefly)')
    with open(os.path.join(game, 'content_index_log.txt'), 'wb') as log:
        p = subprocess.Popen([exe, 'libgame.so'], cwd=game, env=env, stdout=log, stderr=log,
                             creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
        t0 = time.time()
        while p.poll() is None and time.time() - t0 < 300:
            if os.path.exists(out) and os.path.getmtime(out) >= t0 - 1 and time.time() - os.path.getmtime(out) > 5: break
            time.sleep(1)
        if p.poll() is None: p.kill()
    return out if os.path.exists(out) and os.path.getmtime(out) >= os.path.getmtime(idx) else None

def listing(top):
    """{relative path with '/': size} of every file below top (one directory walk; on Windows scandir has the sizes)"""
    out = {}
    for r, ds, fs in os.walk(top):
        rel = os.path.relpath(r, top).replace(os.sep, '/')
        with os.scandir(r) as it:
            for e in it:
                if e.is_file(): out[(e.name if rel == '.' else rel + '/' + e.name)] = e.stat().st_size
    return out

def xpak_entries(data):
    out, i = [], 0x8000
    while i + 20 <= len(data):
        k, s1, z, s2 = struct.unpack_from('<QIII', data, i)
        if k in (0, PAD) or z: break
        out.append((k, s1)); i += 20
    return out

def plan_aggregates(d, todo):
    """Aggregates (2026-12-07): the index lists 332 aggregates, each its shards joined in order (checked byte for byte
    against single shards), ~130 MB each - the same files the game itself downloads. Pick, greedily, the aggregates of
    which at least 60 % (and 8 MB) is still missing; the rest of the missing shards are fetched one by one as before.
    Returns ([(name, [(xhash, size), ...], wanted bytes)], {xhash: size} left for single downloads)."""
    SH = d['shards']; left = dict(todo); plan = []; aggs = []
    for a in d.get('aggregates') or []:
        items = [(SH[i]['shard_xhash'], SH[i]['shard_size']) for i in a.get('shards', [])]
        total = sum(n for _, n in items)
        if total: aggs.append((a['aggregate_name'], items, total))
    while aggs:
        best = None
        for k, (name, items, total) in enumerate(aggs):
            want = sum(n for x, n in dict(items).items() if x in left)
            if want >= 8e6 and want >= 0.6 * total and (best is None or want > best[0]): best = (want, k)
        if best is None: break
        name, items, total = aggs.pop(best[1])
        plan.append((name, items, best[0]))
        for x, _ in items: left.pop(x, None)
    return plan, left

# [repair] (2026-12-11, ticket #0049) the game's own content tables: which files it has and where their shards are. After
# crashes during the first starts they can lose entries: a zone that is on disk is then "not found" (DEV ERROR 6036
# [/code_reloadable.ff], game closes before the menu) and the game does not repair it, since it thinks it is complete.
# Moved aside (never deleted) into files/old_tables_<time>/, the game's installer runs again at the next start and
# rebuilds them (the shards already on disk are kept; it fetches what it misses from its CDN).
CONTENT_TABLES = ['307159b538a300e6dhf24aa86d390d8gf1d81075', 'shard_cache/d73d6e22ebd735e1fe674740ff4ce01211b26h85',
                  'shard_cache/015c5b1b7378a16dc36cg3ed51afe938ee8f7507']

def repair_tables(files_dir):
    dst = os.path.join(files_dir, 'old_tables_' + time.strftime('%Y%m%d-%H%M%S')); moved = 0
    for rel in CONTENT_TABLES:
        for suf in ('', '.bak'):
            src = os.path.join(files_dir, *(rel + suf).split('/'))
            if not os.path.isfile(src): continue
            os.makedirs(dst, exist_ok=True)
            try: shutil.move(src, os.path.join(dst, os.path.basename(src))); moved += 1
            except OSError as e: say('[content] repair: could not move %s: %s' % (rel + suf, e))
    if moved: say('[content] repair: %d content table file(s) moved to %s; the game rebuilds them at its next start (online, can take a while and download a few GB)' % (moved, dst))
    else: say('[content] repair: no content tables found (nothing to move)')
    return moved

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--game', required=True, help='the game folder (output/WZM)')
    ap.add_argument('--langs', default='eng', help='languages besides the language-neutral files, comma separated (eng, deu, fra, ...)')
    ap.add_argument('--jobs', type=int, default=None, help='parallel downloads (default: launcher > Game > Download connections, [network] download_jobs, else 48)')
    ap.add_argument('--no-aggregates', action='store_true', help='fetch every shard on its own (no aggregates)')
    ap.add_argument('--no-verify', action='store_true', help='do not check the shards on disk against their checksums')
    ap.add_argument('--no-streams', action='store_true', help='skip step 4 (streamed texture and model detail)')
    ap.add_argument('--repair', action='store_true', help='also move the game\'s own content tables aside, so its installer rebuilds them on the next start (DEV ERROR 6036)')
    a = ap.parse_args()
    if a.repair:   # [repair] after the download and check, whatever their outcome
        try: return _main(a)
        finally: repair_tables(os.path.join(os.path.abspath(a.game), PKG_FILES))
    return _main(a)

def _main(a):
    game = os.path.abspath(a.game); files_dir = os.path.join(game, PKG_FILES); cdn = os.path.join(game, 'cdn_cache')
    shard_dir = os.path.join(files_dir, 'shard_cache', 'xxh64'); os.makedirs(shard_dir, exist_ok=True)
    langs = set(l.strip() for l in a.langs.split(',') if l.strip())
    if a.jobs is None:
        try: a.jobs = int(ini_value(game, 'network', 'download_jobs', '48'))
        except ValueError: a.jobs = 48
    a.jobs = max(4, min(96, a.jobs))
    say('[content] game folder %s, languages: neutral + %s' % (game, ', '.join(sorted(langs)) or 'none'))

    # 1. content installer files
    progress(0, 'content installer files')
    for path in SEED:
        dst = os.path.join(cdn, CDNI, *path.lstrip('/').split('/'))
        if not seed_ok(path, dst):   # missing, or damaged (a damaged manifest = "Connecting to the update server" for ever)
            try: save(dst, fetch('https://' + CDNI + path)); say('[content] saved %s' % path)
            except Exception as e: say('[content] %s: %s' % (path, e))
    man = os.path.join(cdn, CDNI, *MANIFEST.lstrip('/').split('/')); idx = os.path.join(files_dir, INDEX)
    if seed_ok(MANIFEST, man) and not seed_ok(MANIFEST, idx): os.makedirs(os.path.dirname(idx), exist_ok=True); shutil.copyfile(man, idx)
    if not os.path.exists(idx):
        say('[content] the content index could not be downloaded (no internet, or the CDN is gone)'); return 2

    # 2. decode it with the game
    dec = decode_index(game, files_dir)
    if not dec: say('[content] the content index could not be decoded (see content_index_log.txt)'); return 2
    d = json.load(open(dec, encoding='utf-8')); SH = d['shards']
    files = {}
    for s in d['scenarios']:
        for f in s['files']:
            lang = f.get('file_lang')
            if lang is None or lang in langs: files[f['file_name']] = f
    need = {}; ids = {}
    for f in files.values():
        for i in f['shards']: need[SH[i]['shard_xhash']] = SH[i]['shard_size']; ids[SH[i]['shard_xhash']] = SH[i].get('shard_id', '')
    # [cdnagg] the game's first start asks for these too (they lie between two parts of a package that it needs). Not in
    # shard_cache: the game's installer clears files it does not know out of there before it asks for them.
    for s in SH:
        x, n = s['shard_xhash'], s['shard_size']; dst = os.path.join(cdn, 'parts', x)
        if x not in FIRST_START or (os.path.exists(dst) and os.path.getsize(dst) == n): continue
        try: save(dst, fetch('https://%s/wzm/shard_cdn/android/%s/%s.shard' % (CDNI, x[:2], x), n)); say('[content] saved parts/%s' % x)
        except Exception as e: say('[content] parts/%s: %s' % (x, e))
    have = listing(shard_dir)
    def have_shard(x, n): return have.get(x) == n
    todo = [(x, n) for x, n in need.items() if not have_shard(x, n)]
    say('[content] %d files in %d scenarios: %d shards (%.2f GB), %d to download (%.2f GB)' % (len(files), len(d['scenarios']), len(need),
        sum(need.values()) / 1e9, len(todo), sum(n for _, n in todo) / 1e9))
    free = shutil.disk_usage(game).free
    if sum(n for _, n in todo) + 3e9 > free:   # + room for the streamed files (~3 GB at most so far)
        say('[content] not enough disk space: %.1f GB needed, %.1f GB free' % ((sum(n for _, n in todo) + 3e9) / 1e9, free / 1e9)); return 3

    if os.name == 'nt' and todo:
        say('[content] Tip: Windows Defender checks every new file. The launcher\'s \u2026 menu > "Faster loading (Defender '
            'exclusion)" excludes the game folder, which makes this download of many small files (and the game\'s loading) faster.')
    say('[content] %d parallel downloads' % a.jobs)
    vc = vcache_load(game)

    # 3. shards: big aggregates first where most of one is missing, then the rest one by one (kept-alive connections)
    def keep_shard(x, n, data):
        save(os.path.join(shard_dir, x), data); have[x] = n
        if hashlib.sha1(data).hexdigest() == ids.get(x): vcache_mark(vc, shard_dir, x)   # checked already
    def get_shard(it):
        x, n = it
        keep_shard(x, n, fetch('https://%s/wzm/shard_cdn/android/%s/%s.shard' % (CDNI, x[:2], x), n)); return True
    plan, single = ([], dict(todo)) if a.no_aggregates or not todo else plan_aggregates(d, todo)
    bad = 0; lo3 = 5
    if plan:
        agg_items = {name: items for name, items, _ in plan}; todo_set = dict(todo); retry = []; rlock = threading.Lock()
        pk = {'got': 0, 't': 0.0, 'all': sum(sum(n for _, n in it) for _, it, _ in plan)}   # live progress inside the ~130 MB packs
        def pack_progress(n):
            with rlock:
                pk['got'] += n
                if time.time() - pk['t'] > 2:
                    pk['t'] = time.time()
                    progress(5 + 50 * pk['got'] / pk['all'], 'content packs: %.0f of %.0f MB' % (pk['got'] / 1e6, pk['all'] / 1e6))
        say('[content] %d aggregates (%.2f GB) instead of %d single shards, %d shards one by one' % (len(plan),
            sum(sum(n for _, n in it) for _, it, _ in plan) / 1e9, len(todo) - len(single), len(single)))
        def get_aggregate(it):
            name = it[0]; items = agg_items[name]
            def sink(r):
                for x, n in items:
                    buf = bytearray()
                    while len(buf) < n:
                        b = r.read(min(n - len(buf), 1 << 20))
                        if not b: return False
                        buf += b
                    pack_progress(n)
                    if x in todo_set and not have_shard(x, n): keep_shard(x, n, bytes(buf))
                return True
            try: fetch_stream('https://%s/wzm/shard_cdn/android/_aggregate/%s.%s' % (CDNI, name, AGG_SUFFIX), sink)
            except Exception as e: say('[content] aggregate %s: %s (its shards one by one)' % (name, e))
            miss = [(x, n) for x, n in items if x in todo_set and not have_shard(x, n)]
            with rlock: retry.extend(miss)
            return not miss
        run_pool([(name, want) for name, _, want in plan], get_aggregate, max(2, min(8, a.jobs // 4)), 5, 55, 'content packs')
        for x, n in retry: single[x] = n
        lo3 = 55
    single = [(x, n) for x, n in single.items() if not have_shard(x, n)]
    bad = run_pool(single, get_shard, a.jobs, lo3, 68, 'shards') if single else 0
    if not a.no_verify:
        try: bad += verify_shards(shard_dir, need, ids, get_shard, a.jobs, 68, 75, vc)
        except Exception as e: say('[content] check failed: %s' % e)
    vcache_save(game, vc)

    # 4. streamed texture / model detail listed by the *_cdn.xpak files
    if a.no_streams or not textures_wanted(game):
        say('[content] streamed textures and models skipped (Texture download is off): the game shows them at lower detail')
        complete = not bad
        with open(os.path.join(game, 'content_state.txt'), 'w') as fh:
            fh.write('%s %s shards=%d streams=skipped failed_shards=%d\n' % ('complete' if complete else 'incomplete', time.strftime('%Y-%m-%d %H:%M'), len(need), bad))
        progress(100, 'content complete (textures and models skipped)' if complete else 'content incomplete: %d shards failed (run it again later)' % bad)
        return 0 if complete else 3
    progress(75, 'listing streamed textures and models')
    chunks = {}; unread = 0
    for name, f in sorted(files.items()):
        if not name.endswith('_cdn.xpak'): continue
        parts = [SH[i] for i in f['shards']]
        if not all(have_shard(p['shard_xhash'], p['shard_size']) for p in parts): unread += 1; continue
        data = b''.join(open(os.path.join(shard_dir, p['shard_xhash']), 'rb').read() for p in parts)
        for k, s1 in xpak_entries(data): chunks[(k, s1)] = 1
    def chunk_path(k, s1): return '%s/%02x/%016x_%08x_%d' % (STREAM_DIR, k & 0xff, k, s1 >> 1, s1 & 1)
    cached = listing(os.path.join(cdn, *STREAM_DIR.split('/')))
    ctodo = [((k, s1), s1 >> 1) for k, s1 in chunks if cached.get(chunk_path(k, s1)[len(STREAM_DIR) + 1:]) != s1 >> 1]
    say('[content] streamed files: %d listed (%.2f GB), %d to download (%.2f GB)%s' % (len(chunks), sum(s >> 1 for _, s in chunks) / 1e9,
        len(ctodo), sum(n for _, n in ctodo) / 1e9, '; %d lists not readable yet' % unread if unread else ''))
    skipped = [0]
    def get_chunk(it):
        (k, s1), n = it; rel = chunk_path(k, s1)
        if not textures_wanted(game): skipped[0] += 1; return True   # turned off in the launcher during the download
        save(os.path.join(cdn, *rel.split('/')), fetch('https://%s/%s' % (ASSETS, rel), n)); return True
    cbad = run_pool(ctodo, get_chunk, a.jobs, 76, 100, 'textures and models') if ctodo else 0

    if skipped[0]:
        say('[content] Texture download was turned off: %d streamed files left out' % skipped[0])
        complete = not bad
        with open(os.path.join(game, 'content_state.txt'), 'w') as fh:
            fh.write('%s %s shards=%d streams=skipped failed_shards=%d\n' % ('complete' if complete else 'incomplete', time.strftime('%Y-%m-%d %H:%M'), len(need), bad))
        progress(100, 'content complete (textures and models skipped)' if complete else 'content incomplete: %d shards failed (run it again later)' % bad)
        return 0 if complete else 3
    complete = not bad and not cbad and not unread
    with open(os.path.join(game, 'content_state.txt'), 'w') as fh:
        fh.write('%s %s shards=%d streams=%d failed_shards=%d failed_streams=%d\n' % ('complete' if complete else 'incomplete',
                 time.strftime('%Y-%m-%d %H:%M'), len(need), len(chunks), bad, cbad))
    progress(100, 'content complete' if complete else 'content incomplete: %d shards and %d streamed files failed (run it again later)' % (bad, cbad))
    return 0 if complete else 3

if __name__ == '__main__':
    sys.exit(main())
