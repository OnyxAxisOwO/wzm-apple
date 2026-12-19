#!/usr/bin/env python3
"""
beta_client.py - sign in to the WZM Recomp beta channel and download beta builds.
Standard library only (runs with the launcher's toolchain Python).

  beta_client.py login   [--platform windows] [--label NAME] [--json] [--no-browser]
               [--key WZMK-XXXX-XXXX-XXXX]     (key: --key, else env WZM_BETA_KEY, else the saved key)
  beta_client.py set-key KEY                          -> checks the format, saves it for the next login
  beta_client.py status  [--json]
  beta_client.py logout
  beta_client.py update-json PLATFORM                 -> prints the beta update.json
  beta_client.py fetch PLATFORM NAME -o FILE [--sha256 HEX]

--json prints one JSON object per line, for the launcher to read:
  {"event":"code","user_code":"KQ7M-4XPD","url":"https://.../beta/link?code=KQ7M-4XPD","expires_in":600}
  {"event":"waiting"}
  {"event":"ok","user":"Luka"}
  {"event":"error","code":"not_beta","message":"..."}
  {"event":"progress","done":123,"total":456}

Exit codes: 0 ok · 2 network/server error · 3 not a Beta Tester · 4 not signed in / token revoked · 5 timed out
          · 6 beta key needed / not accepted (wrong, revoked, another Discord account's, used on 2 devices)

Beta access needs a personal key from staff (/beta key in Discord) AND the Beta Tester role on the Discord account the
key was given to. The key is saved next to the token (beta_key.txt / beta_key) after a good login; a key the server
refuses for good (wrong, revoked, another account's) is deleted, so the launcher asks for it again.

Env: WZM_BETA_URL (default https://ls-releases.duckdns.org/beta), WZM_BETA_TOKEN_FILE.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import platform as _pf
import socket
import sys
import time
import urllib.error
import urllib.request
import webbrowser

DEFAULT_URL = "https://ls-releases.duckdns.org/beta"
UA = "WZM-Recomp-Beta/1"

EXIT_OK, EXIT_NET, EXIT_NOT_BETA, EXIT_AUTH, EXIT_TIMEOUT = 0, 2, 3, 4, 5
EXIT_KEY = 6
KEY_ERRORS = ("key_required", "bad_key", "key_revoked", "key_user_mismatch", "key_device_limit", "no_key")
KEY_DEAD = ("bad_key", "key_revoked", "key_user_mismatch")   # the saved key is useless: forget it


class BetaError(Exception):
    def __init__(self, code: str, message: str, exit_code: int):
        super().__init__(message)
        self.code, self.message, self.exit_code = code, message, exit_code


def base_url() -> str:
    return os.environ.get("WZM_BETA_URL", DEFAULT_URL).rstrip("/")


def token_path() -> str:
    p = os.environ.get("WZM_BETA_TOKEN_FILE")
    if p:
        return p
    if os.name == "nt":
        root = os.environ.get("APPDATA") or os.path.expanduser("~")
        return os.path.join(root, "WZM Recomp", "beta_token.txt")
    root = os.environ.get("XDG_CONFIG_HOME") or os.path.join(os.path.expanduser("~"), ".config")
    return os.path.join(root, "wzm-recomp", "beta_token")


def key_path() -> str:
    return os.path.join(os.path.dirname(token_path()), "beta_key.txt" if os.name == "nt" else "beta_key")


def normalize_key(key: str) -> str:
    """Same rule as the server: case, spaces and dashes don't matter, the WZMK prefix may be left out."""
    c = "".join(ch for ch in (key or "") if ch.isascii() and ch.isalnum()).upper()
    if len(c) == 16 and c.startswith("WZMK"):
        c = c[4:]
    return "WZMK-" + "-".join(c[i:i + 4] for i in (0, 4, 8)) if len(c) == 12 else ""


def load_key() -> str | None:
    try:
        with open(key_path(), encoding="utf-8") as f:
            return normalize_key(f.read()) or None
    except OSError:
        return None


def save_key(key: str) -> None:
    p = key_path()
    os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p + ".tmp", "w", encoding="utf-8") as f:
        f.write(key + "\n")
    try:
        os.chmod(p + ".tmp", 0o600)
    except OSError:
        pass
    os.replace(p + ".tmp", p)


def clear_key() -> None:
    try:
        os.remove(key_path())
    except OSError:
        pass


def _key_error(code: str, message: str) -> BetaError:
    if code in KEY_DEAD:
        clear_key()
    return BetaError(code, message, EXIT_KEY)


def load_token() -> str | None:
    try:
        with open(token_path(), encoding="utf-8") as f:
            t = f.read().strip()
            return t or None
    except OSError:
        return None


def save_token(tok: str) -> None:
    p = token_path()
    os.makedirs(os.path.dirname(p), exist_ok=True)
    tmp = p + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        f.write(tok + "\n")
    try:
        os.chmod(tmp, 0o600)
    except OSError:
        pass
    os.replace(tmp, p)


def clear_token() -> None:
    try:
        os.remove(token_path())
    except OSError:
        pass


def _req(method: str, path: str, body: dict | None = None, token: str | None = None, timeout: float = 20):
    """Returns (status, parsed json or None, raw response object for downloads)."""
    data = json.dumps(body).encode() if body is not None else None
    req = urllib.request.Request(base_url() + path, data=data, method=method)
    req.add_header("User-Agent", UA)
    if data is not None:
        req.add_header("Content-Type", "application/json")
    if token:
        req.add_header("Authorization", "Bearer " + token)
    try:
        r = urllib.request.urlopen(req, timeout=timeout)
        return r.status, r
    except urllib.error.HTTPError as e:
        return e.code, e
    except (urllib.error.URLError, socket.timeout, OSError) as e:
        raise BetaError("network", f"Can't reach the beta server: {getattr(e, 'reason', e)}", EXIT_NET)


def _json_of(resp) -> dict:
    try:
        return json.loads(resp.read().decode("utf-8") or "{}")
    except Exception:
        return {}


def _check_auth_error(status: int, j: dict) -> None:
    if status == 401:
        clear_token()
        if j.get("error") in KEY_ERRORS:
            raise _key_error(j["error"], j.get("message") or "Your beta key is no longer accepted.")
        raise BetaError("invalid_token", j.get("message") or "Not signed in to the beta.", EXIT_AUTH)
    if status == 403:
        raise BetaError("not_beta", j.get("message") or "This Discord account is not a Beta Tester.", EXIT_NOT_BETA)
    if status >= 400:
        raise BetaError(j.get("error") or "http", j.get("message") or f"Beta server answered HTTP {status}.", EXIT_NET)


# ------------------------------------------------------------------ commands

def login(platform: str, label: str, emit, open_browser: bool = True, max_wait: float | None = None,
          key: str | None = None) -> dict:
    raw = key or os.environ.get("WZM_BETA_KEY") or load_key() or ""
    key = normalize_key(raw)
    if not key:
        raise BetaError("key_required" if not raw else "bad_key",
                        "Enter your personal beta key first (staff hand them out in the WZM Recomp Discord)." if not raw
                        else "That is not a beta key (it looks like WZMK-XXXX-XXXX-XXXX).", EXIT_KEY)
    st, r = _req("POST", "/api/device", {"platform": platform, "label": label, "key": key})
    j = _json_of(r)
    if st != 200:
        if j.get("error") in KEY_ERRORS:
            raise _key_error(j["error"], j.get("message") or "The beta server did not accept the key.")
        raise BetaError(j.get("error") or "http", j.get("message") or
                        f"The beta server answered HTTP {st} - the beta channel may be down. Try again later.", EXIT_NET)
    url = j["verification_uri_complete"]
    emit({"event": "code", "user_code": j["user_code"], "url": url,
          "link": j["verification_uri"], "expires_in": j["expires_in"]})
    if open_browser:
        try:
            webbrowser.open(url)
        except Exception:
            pass
    interval = max(2, int(j.get("interval", 5)))
    deadline = time.time() + min(j.get("expires_in", 600), max_wait or 1e9)
    last_wait = 0.0
    while time.time() < deadline:
        time.sleep(interval)
        try:
            st, r = _req("POST", "/api/token", {"device_code": j["device_code"]})
        except BetaError:
            continue  # brief network hiccup while waiting
        t = _json_of(r)
        if st == 200:
            save_token(t["token"])
            save_key(key)
            emit({"event": "ok", "user": t["user"]["name"], "id": t["user"]["id"]})
            return t["user"]
        err = t.get("error")
        if err == "slow_down":
            interval += 2
        elif err == "authorization_pending":
            if time.time() - last_wait > 15:
                emit({"event": "waiting"})
                last_wait = time.time()
        elif err == "access_denied" and t.get("reason") in KEY_ERRORS:
            raise _key_error(t["reason"], t.get("message") or "The beta server did not accept the key.")
        elif err == "access_denied":
            raise BetaError("not_beta", t.get("message") or "This Discord account is not a Beta Tester.", EXIT_NOT_BETA)
        elif err == "expired_token":
            break
        else:
            raise BetaError(err or "http", t.get("message") or f"HTTP {st}", EXIT_NET)
    raise BetaError("expired", "The login code expired. Start the login again.", EXIT_TIMEOUT)


def status() -> dict:
    tok = load_token()
    if not tok:
        raise BetaError("invalid_token", "Not signed in to the beta.", EXIT_AUTH)
    st, r = _req("GET", "/api/whoami", token=tok)
    j = _json_of(r)
    _check_auth_error(st, j)
    return j


def logout() -> None:
    tok = load_token()
    if tok:
        try:
            _req("POST", "/api/logout", token=tok, timeout=8)
        except BetaError:
            pass
    clear_token()   # the key stays: signing in again does not need it typed again


def update_json(platform: str) -> dict:
    tok = load_token()
    if not tok:
        raise BetaError("invalid_token", "Not signed in to the beta.", EXIT_AUTH)
    st, r = _req("GET", f"/files/{platform}/update.json", token=tok)
    j = _json_of(r)
    if st == 404:
        raise BetaError("no_build", f"No beta build for {platform} yet.", EXIT_NET)
    _check_auth_error(st, j)
    return j


def fetch(platform: str, name: str, out: str, sha256: str | None, emit) -> None:
    tok = load_token()
    if not tok:
        raise BetaError("invalid_token", "Not signed in to the beta.", EXIT_AUTH)
    st, r = _req("GET", f"/files/{platform}/{urllib.request.quote(name)}", token=tok, timeout=60)
    if st != 200:
        j = _json_of(r)
        if st == 404:
            raise BetaError("not_found", f"{name} is not on the beta server.", EXIT_NET)
        _check_auth_error(st, j)
    total = int(r.headers.get("Content-Length") or 0)
    part = out + ".part"
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    h = hashlib.sha256()
    done, last = 0, 0.0
    try:
        with open(part, "wb") as f:
            while True:
                chunk = r.read(1 << 20)
                if not chunk:
                    break
                f.write(chunk)
                h.update(chunk)
                done += len(chunk)
                if time.time() - last > 0.5:
                    emit({"event": "progress", "done": done, "total": total})
                    last = time.time()
    except (OSError, socket.timeout) as e:
        raise BetaError("network", f"Download interrupted: {e}", EXIT_NET)
    if total and done != total:
        raise BetaError("network", f"Download incomplete ({done} of {total} bytes).", EXIT_NET)
    if sha256 and h.hexdigest().lower() != sha256.lower():
        os.remove(part)
        raise BetaError("checksum", "Downloaded file is damaged (checksum mismatch).", EXIT_NET)
    os.replace(part, out)
    emit({"event": "progress", "done": done, "total": total or done})


# ------------------------------------------------------------------ cli

def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description="WZM Recomp beta channel")
    ap.add_argument("--json", action="store_true", help="machine-readable output for the launcher")
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("login")
    p.add_argument("--platform", default="windows" if os.name == "nt" else "linux")
    p.add_argument("--label", default=_pf.node()[:64])
    p.add_argument("--no-browser", action="store_true")
    p.add_argument("--key", help="personal beta key (else env WZM_BETA_KEY, else the saved key)")
    p = sub.add_parser("set-key")
    p.add_argument("key")
    sub.add_parser("status")
    sub.add_parser("logout")
    p = sub.add_parser("update-json")
    p.add_argument("platform")
    p = sub.add_parser("fetch")
    p.add_argument("platform")
    p.add_argument("name")
    p.add_argument("-o", "--out", required=True)
    p.add_argument("--sha256")
    a = ap.parse_args(argv)

    def emit(ev: dict) -> None:
        if a.json:
            print(json.dumps(ev), flush=True)
        elif ev["event"] == "code":
            print(f"\nBeta sign-in code:  {ev['user_code']}\n"
                  f"Open {ev['url']}\n"
                  f"or type  /beta link code:{ev['user_code']}  in the WZM Recomp Discord.\n", flush=True)
        elif ev["event"] == "waiting":
            print("Waiting for you to confirm in the browser or Discord...", flush=True)
        elif ev["event"] == "ok":
            print(f"Signed in to the beta as {ev['user']}.", flush=True)
        elif ev["event"] == "progress" and ev.get("total"):
            print(f"\r{ev['done'] * 100 // ev['total']:3d}%  {ev['done'] / 1048576:.1f} MB", end="", flush=True)

    try:
        if a.cmd == "login":
            login(a.platform, a.label, emit, open_browser=not a.no_browser, key=a.key)
        elif a.cmd == "set-key":
            k = normalize_key(a.key)
            if not k:
                raise BetaError("bad_key", "That is not a beta key (it looks like WZMK-XXXX-XXXX-XXXX).", EXIT_KEY)
            save_key(k)
            print(json.dumps({"event": "ok"}) if a.json else "Beta key saved.")
        elif a.cmd == "status":
            j = status()
            print(json.dumps(j) if a.json else f"Signed in to the beta as {j['user']['name']}.")
        elif a.cmd == "logout":
            logout()
            print(json.dumps({"event": "ok"}) if a.json else "Signed out of the beta.")
        elif a.cmd == "update-json":
            print(json.dumps(update_json(a.platform), indent=None if a.json else 2))
        elif a.cmd == "fetch":
            fetch(a.platform, a.name, a.out, a.sha256, emit)
            if not a.json:
                print()
        return EXIT_OK
    except BetaError as e:
        if a.json:
            print(json.dumps({"event": "error", "code": e.code, "message": e.message}), flush=True)
        else:
            print(f"error: {e.message}", file=sys.stderr)
        return e.exit_code
    except KeyboardInterrupt:
        return 130


if __name__ == "__main__":
    sys.exit(main())
