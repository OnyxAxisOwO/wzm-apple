#!/usr/bin/env python3
"""update.py - updates of the PC port from your own server (a plain web server or NAS share over HTTP/HTTPS).

The server folder holds what tools/make_release.py writes: <name>.zip and update.json
    {"build": 202611261530, "version": "WZM-RC2", "zip": "WZM-RC2.zip", "size": 1234, "sha256": "...", "notes": "..."}
The installed build number is in version.txt next to the launcher. Server address: --url, else update_url.txt next to the
launcher, else [launcher] update_url in output\\WZM\\wzm_settings.ini.

    python update.py --root <install folder> --check    exit 0 newer build available, 1 up to date, 2 error
    python update.py --root <install folder> --apply    exit 0 updated, 10 updated incl. the launcher (restart it), 2 error

The result of either is also written to output\\WZM\\update_state.txt ("available <build> <version>", "current <build>",
"updated <build> <version>", "error <message>") for the launcher. Only the port's own files are replaced: output\\,
_toolchain\\, release\\, settings and update_url.txt stay as they are. Progress lines: "=== update NN% ...".

Beta channel (personal beta key + Discord Beta Tester role): --channel beta (or [launcher] channel = beta) reads update.json and the zip from
https://ls-releases.duckdns.org/beta/files/<platform>/ with the token that "beta_client.py login" saved. version.txt then
reads "<build> <version> beta"; switching channels always offers the other channel's build, even an older one.
"""
import argparse, configparser, hashlib, json, os, platform as _platform, shutil, sys, time, urllib.error, urllib.parse, urllib.request, zipfile

BETA_URL = 'https://ls-releases.duckdns.org/beta'
_beta = {}   # {'base': files url, 'token': ...} while the beta channel is used

KEEP_DIRS = ('output/', '_toolchain/', 'release/', '_update/', '_to_delete/')
KEEP_FILES = ('update_url.txt', 'version.txt')

def say(s): print(s, flush=True)

def state(root, text):
    d = os.path.join(root, 'output', 'WZM'); os.makedirs(d, exist_ok=True)
    with open(os.path.join(d, 'update_state.txt'), 'w') as f: f.write(text + '\n')

def server_url(root, arg):
    if arg: return arg
    p = os.path.join(root, 'update_url.txt')
    if os.path.exists(p):
        u = open(p, encoding='utf-8-sig').read().strip()
        if u: return u
    ini = os.path.join(root, 'output', 'WZM', 'wzm_settings.ini')
    if os.path.exists(ini):
        cp = configparser.ConfigParser(strict=False, interpolation=None)
        try:
            cp.read(ini, encoding='utf-8-sig')
            u = cp.get('launcher', 'update_url', fallback='').strip()
            if u: return u
        except configparser.Error: pass
    return ''

def installed_build(root):
    try: return int(open(os.path.join(root, 'version.txt')).read().split()[0])
    except (OSError, ValueError, IndexError): return 0

def updates_off(root):
    """The dev folder's update_url.txt points at http://127.0.0.1:9/no-updates-in-the-dev-folder/: no channel may update it."""
    try: return 'no-updates' in open(os.path.join(root, 'update_url.txt'), encoding='utf-8-sig').read()
    except OSError: return False

def installed_channel(root):
    try: return 'beta' if open(os.path.join(root, 'version.txt')).read().split()[2:3] == ['beta'] else 'stable'
    except (OSError, IndexError): return 'stable'

def ini_channel(root):
    ini = os.path.join(root, 'output', 'WZM', 'wzm_settings.ini')
    cp = configparser.ConfigParser(strict=False, interpolation=None)
    try:
        cp.read(ini, encoding='utf-8-sig')
        return 'beta' if cp.get('launcher', 'channel', fallback='').strip().lower() == 'beta' else 'stable'
    except configparser.Error: return 'stable'

def default_platform():
    if os.name == 'nt': return 'windows'
    return 'linux-arm' if _platform.machine().lower() in ('aarch64', 'arm64') else 'linux'

def use_beta(platform):
    """Point the update at the beta channel; raises with a player-readable message if not signed in."""
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    try: import beta_client
    except ImportError: raise ValueError('beta_client.py is missing - reinstall the launcher')
    tok = beta_client.load_token()
    if not tok: raise ValueError('not signed in to the beta channel - sign in with Discord first (Beta sign-in)')
    base = os.environ.get('WZM_BETA_URL', BETA_URL).rstrip('/') + '/files/%s/' % platform
    _beta.update(base=base, token=tok, mod=beta_client)
    return base

def is_newer(root, build, channel):
    have = installed_build(root)
    return build > have or (installed_channel(root) != channel and build != have)

def fetch(url, timeout):
    h = {'User-Agent': 'WZM-Launcher-Update', 'Cache-Control': 'no-cache'}
    if _beta and url.startswith(_beta['base']): h['Authorization'] = 'Bearer ' + _beta['token']
    req = urllib.request.Request(url, headers=h)
    try: return urllib.request.urlopen(req, timeout=timeout)
    except urllib.error.HTTPError as e:
        if _beta and url.startswith(_beta['base']):
            if e.code == 401:   # token gone on the server (key revoked, or signed out): forget it here too
                try: j = json.loads(e.read().decode('utf-8') or '{}')
                except Exception: j = {}
                bc = _beta['mod']; bc.clear_token()
                if j.get('error') in bc.KEY_DEAD: bc.clear_key()
                if j.get('error') in bc.KEY_ERRORS: raise ValueError('beta key not accepted: %s' % (j.get('message') or j['error']))
                raise ValueError('beta sign-in expired - sign in with Discord again (Beta sign-in)')
            if e.code == 403: raise ValueError('your Discord account is not a Beta Tester - switch the update channel back to Stable')
            if e.code == 404: raise ValueError('no beta build for this platform yet')
        raise

def manifest(base):
    if not base.endswith('/') and not base.lower().endswith('.json'): base += '/'
    url = base if base.lower().endswith('.json') else urllib.parse.urljoin(base, 'update.json')
    with fetch(url, 6) as r: m = json.loads(r.read().decode('utf-8-sig'))
    if not isinstance(m.get('build'), int) or not m.get('zip'): raise ValueError('update.json has no build number or zip')
    return url, m

def check(root, url, channel='stable'):
    _, m = manifest(url)
    have = installed_build(root)
    if is_newer(root, m['build'], channel):
        say('=== update available %d %s' % (m['build'], m.get('version', '')))
        if m.get('notes'): say(m['notes'])
        state(root, 'available %d %s' % (m['build'], m.get('version', ''))); return 0
    say('=== update none: build %d is current' % have); state(root, 'current %d' % have); return 1

def safe_target(root, rel):
    rel = rel.replace('\\', '/')
    if rel.startswith('/') or ':' in rel.split('/')[0] or '..' in rel.split('/'): return None
    if any(rel.startswith(d) for d in KEEP_DIRS) or rel in KEEP_FILES or rel.lower().endswith('.ini'): return None
    return os.path.join(root, *rel.split('/'))

def apply(root, url, channel='stable'):
    murl, m = manifest(url)
    if not is_newer(root, m['build'], channel):
        say('=== update none: build %d is current' % installed_build(root)); state(root, 'current %d' % installed_build(root)); return 1
    work = os.path.join(root, '_update'); os.makedirs(work, exist_ok=True)
    zpath = os.path.join(work, os.path.basename(m['zip']))
    zurl = urllib.parse.urljoin(murl, m['zip'])
    say('=== update 0%% downloading %s' % m.get('version', m['zip']))
    h = hashlib.sha256(); total = int(m.get('size') or 0); got = 0; last = -1
    with fetch(zurl, 30) as r, open(zpath + '.part', 'wb') as f:
        total = total or int(r.headers.get('Content-Length') or 0)
        while True:
            b = r.read(1 << 16)
            if not b: break
            f.write(b); h.update(b); got += len(b)
            pct = int(got * 80 / total) if total else 0
            if pct != last: say('=== update %d%% downloading (%.1f of %.1f MB)' % (pct, got / 1e6, total / 1e6)); last = pct
    if m.get('size') and got != int(m['size']): raise ValueError('download incomplete: %d of %d bytes' % (got, m['size']))
    if m.get('sha256') and h.hexdigest().lower() != m['sha256'].lower(): raise ValueError('checksum mismatch: the download is damaged')
    if os.path.exists(zpath): os.replace(zpath, zpath + '.prev')
    os.replace(zpath + '.part', zpath)
    say('=== update 85% installing files')
    launcher = False; n = 0
    with zipfile.ZipFile(zpath) as z:
        names = [i for i in z.infolist() if not i.is_dir()]
        top = os.path.commonprefix([i.filename for i in names]).split('/')[0] + '/' if names else ''
        if not all(i.filename.startswith(top) for i in names): top = ''
        for i in names:
            rel = i.filename[len(top):]
            dst = safe_target(root, rel)
            if not dst: continue
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            if rel.lower().endswith('.exe') and os.path.exists(dst):
                old = dst + '.old'
                try:
                    if os.path.exists(old): os.remove(old)
                except OSError: old = dst + '.old%d' % int(time.time())
                os.replace(dst, old)          # a running .exe can be renamed, not overwritten
                if rel == 'WZM Launcher.exe': launcher = True
            with z.open(i) as src, open(dst + '.new', 'wb') as out: shutil.copyfileobj(src, out)
            if os.name != 'nt' and (rel.endswith('.sh') or (i.external_attr >> 16) & 0o111):
                os.chmod(dst + '.new', 0o755)   # Linux: the start / build scripts stay executable
            os.replace(dst + '.new', dst); n += 1
            if rel == 'tools/launcher_linux.py': launcher = True   # [lxsplit] Linux: the launcher restarts with the new code
    with open(os.path.join(root, 'version.txt'), 'w') as f:
        f.write('%d %s%s\n' % (m['build'], m.get('version', '') or '-', ' beta' if channel == 'beta' else ''))
    say('=== update 100%% %d files updated to %s (build %d)' % (n, m.get('version', ''), m['build']))
    state(root, 'updated %d %s' % (m['build'], m.get('version', '')))
    return 10 if launcher else 0

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--root', default=os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    ap.add_argument('--url', default='')
    ap.add_argument('--channel', choices=('stable', 'beta'), help='default: [launcher] channel in wzm_settings.ini, else stable')
    ap.add_argument('--platform', default='', help='beta channel folder (default: windows / linux / linux-arm)')
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument('--check', action='store_true'); g.add_argument('--apply', action='store_true')
    a = ap.parse_args()
    root = os.path.abspath(a.root); channel = a.channel or ini_channel(root)
    if channel == 'beta' and updates_off(root):
        say('=== update error: updates are switched off in this folder (update_url.txt)'); state(root, 'error updates switched off'); return 2
    if channel == 'beta':
        try: url = use_beta(a.platform or default_platform())
        except ValueError as e:
            say('=== update error: %s' % e); state(root, 'error ' + str(e)); return 2
    else:
        url = server_url(root, a.url)
    if not url:
        say('=== update error: no server set (update_url.txt or [launcher] update_url)'); state(root, 'error no server set'); return 2
    try: return check(root, url, channel) if a.check else apply(root, url, channel)
    except Exception as e:
        msg = str(e) or e.__class__.__name__
        say('=== update error: %s (%s)' % (msg, url)); state(root, 'error ' + msg); return 2

if __name__ == '__main__':
    sys.exit(main())
