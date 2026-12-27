#!/usr/bin/env python3
"""THE WARRR 1.26 mod launcher + itch version checker.

Runs a tiny local web UI on 127.0.0.1:8090. No root is required for the mod:
the patch script runs on the PC while building the APK, and libwarrr_layer.so
is loaded as an implicit OpenXR API layer from inside the re-signed APK.
"""
import hashlib, html, json, os, re, subprocess, sys, threading, time, urllib.request, webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from datetime import datetime, timezone

HERE = Path(__file__).resolve().parent
MOD_DIR = HERE.parent
def _find_apk():
    candidates = sorted((MOD_DIR / "war").glob("THE_WARRR_*_stealth.apk"), key=lambda p: p.stat().st_mtime, reverse=True) if (MOD_DIR / "war").exists() else []
    candidates += sorted(MOD_DIR.glob("THE_WARRR_*_stealth.apk"), key=lambda p: p.stat().st_mtime, reverse=True)
    return candidates[0] if candidates else (MOD_DIR / "war" / "THE_WARRR_1.26_stealth.apk")
APK_PATH = _find_apk()
PREVIEW_DIR = MOD_DIR / "docs"
CACHE = HERE / "itch_cache.json"
PORT = 8090
GAME_URL = "https://thugbabysef.itch.io/theneverendingwar"
PACKAGE = "com.sef.THEWARRR"
ACTIVITY = "com.unity3d.player.UnityPlayerGameActivity"
MOD_TARGET = "1.26"
MOD_VERSION_CODE = 26
LAYER_NAME = "XR_APILAYER_WARRR"
# Locate aapt portably (PATH / ANDROID_HOME / .tools bootstrap).
try:
    import sys as _sys
    _sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
    import tools_boot as _tb
    AAPT = _tb.find_sdk_tool("aapt", auto=False) or "aapt"
except Exception:
    import shutil as _sh
    AAPT = _sh.which("aapt") or "aapt"

_state_lock = threading.Lock()
_apk_info_cache = None
_itch_cache = None


def utcnow():
    return datetime.now(timezone.utc).strftime("%Y-%m-%d %H:%M UTC")


def run(cmd, timeout=20):
    try:
        p = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout)
        return p.returncode, (p.stdout or "") + (p.stderr or "")
    except Exception as e:
        return -1, str(e)


def apk_info():
    global _apk_info_cache
    if _apk_info_cache is not None:
        return _apk_info_cache
    info = {
        "path": str(APK_PATH),
        "exists": APK_PATH.exists(),
        "size": APK_PATH.stat().st_size if APK_PATH.exists() else 0,
        "sha256": None,
        "version_name": MOD_TARGET,
        "version_code": MOD_VERSION_CODE,
        "package": PACKAGE,
        "layer": LAYER_NAME,
        "root_required": False,
    }
    if APK_PATH.exists():
        h = hashlib.sha256()
        with open(APK_PATH, "rb") as f:
            for chunk in iter(lambda: f.read(1024 * 1024), b""):
                h.update(chunk)
        info["sha256"] = h.hexdigest()
        if Path(AAPT).exists():
            rc, out = run([AAPT, "dump", "badging", str(APK_PATH)], timeout=30)
            if rc == 0:
                m = re.search(r"package: name='([^']+)' versionCode='([^']+)' versionName='([^']+)'", out)
                if m:
                    info["package"] = m.group(1)
                    info["version_code"] = int(m.group(2)) if m.group(2).isdigit() else m.group(2)
                    info["version_name"] = m.group(3)
    _apk_info_cache = info
    return info


def fetch_itch(force=False):
    global _itch_cache
    with _state_lock:
        if _itch_cache and not force and time.time() - _itch_cache.get("_ts", 0) < 45:
            return dict(_itch_cache)
    data = {
        "url": GAME_URL,
        "ok": False,
        "error": None,
        "title": None,
        "page_version": None,
        "upload_name": None,
        "upload_version": None,
        "file_size": None,
        "updated": None,
        "published": None,
        "upload_id": None,
        "fetched_at": utcnow(),
        "source": "live",
    }
    try:
        req = urllib.request.Request(GAME_URL, headers={"User-Agent": "Mozilla/5.0 (THE-WARRR-Launcher)"})
        with urllib.request.urlopen(req, timeout=15) as r:
            page = r.read().decode("utf-8", "replace")
        m = re.search(r'<h1[^>]*class="game_title"[^>]*>(.*?)</h1>', page, re.S)
        if m:
            data["title"] = html.unescape(re.sub(r"<[^>]+>", "", m.group(1))).strip()
        if data["title"]:
            mv = re.search(r"\(([0-9]+(?:\.[0-9]+)*)", data["title"])
            if mv:
                data["page_version"] = mv.group(1)
        mu = re.search(r'title="([^"]+\.apk)"', page)
        if mu:
            data["upload_name"] = html.unescape(mu.group(1))
            mv = re.search(r"THE WARRR\s+([0-9]+(?:\.[0-9]+)*)", data["upload_name"])
            if mv:
                data["upload_version"] = mv.group(1)
        ms = re.search(r'file_size[^>]*>\s*<span>([^<]+)</span>', page)
        if ms:
            data["file_size"] = html.unescape(ms.group(1)).strip()
        md = re.search(r'>Updated</td>\s*<td>\s*<abbr title="([^"]+)"', page, re.S)
        if md:
            data["updated"] = html.unescape(md.group(1))
        mp = re.search(r'>Published</td>\s*<td>\s*<abbr title="([^"]+)"', page, re.S)
        if mp:
            data["published"] = html.unescape(mp.group(1))
        mid = re.search(r'data-upload_id="([0-9]+)"', page)
        if mid:
            data["upload_id"] = mid.group(1)
        data["ok"] = bool(data["title"] or data["upload_name"])
    except Exception as e:
        data["error"] = str(e)
    # cache fallback
    if data["ok"]:
        cached = dict(data)
        cached["_ts"] = time.time()
        with _state_lock:
            _itch_cache = cached
        try:
            CACHE.write_text(json.dumps(data, indent=2))
        except Exception:
            pass
    else:
        if CACHE.exists():
            try:
                old = json.loads(CACHE.read_text())
                old["source"] = "cache"
                old["error"] = data["error"]
                return old
            except Exception:
                pass
        with _state_lock:
            _itch_cache = data
    return data


def adb_device():
    rc, out = run(["adb", "devices"], timeout=8)
    dev = None
    for line in out.splitlines()[1:]:
        parts = line.split()
        if len(parts) >= 2 and parts[1] == "device":
            dev = parts[0]
            break
    if not dev:
        return {"connected": False, "serial": None, "model": None, "installed": None, "version": None}
    model = None
    rc2, mout = run(["adb", "-s", dev, "shell", "getprop", "ro.product.model"], timeout=8)
    if rc2 == 0:
        model = mout.strip().splitlines()[-1].strip() if mout.strip() else None
    installed = False
    version = None
    rc3, pout = run(["adb", "-s", dev, "shell", "dumpsys", "package", PACKAGE], timeout=10)
    if rc3 == 0 and "Package [" in pout:
        installed = True
        mv = re.search(r"versionName=([^\s]+)", pout)
        if mv:
            version = mv.group(1)
    return {"connected": True, "serial": dev, "model": model, "installed": installed, "version": version}


def status(force=False):
    apk = apk_info()
    itch = fetch_itch(force=force)
    dev = adb_device()
    up_ver = itch.get("upload_version")
    vs_apk = "match" if up_ver and up_ver == apk.get("version_name") else ("mismatch" if up_ver else "unknown")
    page_ver = itch.get("page_version")
    bi = {}
    try:
        bpath = MOD_DIR / "build_info.json"
        if bpath.exists():
            bi = json.loads(bpath.read_text())
    except Exception:
        bi = {}
    return {
        "now": utcnow(),
        "mod": {
            **apk,
            "build": bi,
            "target": MOD_TARGET,
            "game_url": GAME_URL,
            "layer_manifest": "assets/openxr/1/api_layers/implicit.d/warrr_layer.json",
            "patches": 21,
            "preview": str(PREVIEW_DIR / "index.html"),
        },
        "itch": itch,
        "compat": {
            "upload_vs_mod": vs_apk,
            "page_version": page_ver,
            "upload_version": up_ver,
            "note": ("itch page title advertises " + str(page_ver) if page_ver and page_ver != up_ver else "versions aligned")
                    if (page_ver and up_ver) else "version info incomplete",
        },
        "device": dev,
    }


class Handler(BaseHTTPRequestHandler):
    def log_message(self, fmt, *args):
        pass

    def _send(self, code, body, ctype="application/json"):
        if isinstance(body, (dict, list)):
            body = json.dumps(body).encode()
        elif isinstance(body, str):
            body = body.encode()
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        path = self.path.split("?", 1)[0]
        if path == "/" or path == "/index.html":
            page = (HERE / "index.html").read_text()
            try:
                initial = json.dumps(status()).replace("<", "\\u003c")
            except Exception:
                initial = "null"
            page = page.replace("/*__INITIAL_STATUS__*/null", initial, 1)
            return self._send(200, page, "text/html; charset=utf-8")
        if path == "/api/status":
            try:
                force = "force=1" in self.path
                return self._send(200, status(force=force))
            except Exception as e:
                return self._send(500, {"error": str(e)})
        if path == "/api/launch":
            return self._launch()
        if path == "/api/install":
            return self._install()
        if path == "/api/refresh":
            return self._send(200, status(force=True))
        if path == "/build_info.json" or path == "/menu_preview/build_info.json":
            bi = MOD_DIR / "build_info.json"
            if bi.exists():
                return self._send(200, bi.read_text(), "application/json")
            return self._send(200, "{}", "application/json")
        if path.startswith("/menu_preview/"):
            rel = path[len("/menu_preview/"):]
            if rel in ("", "index.html"):
                rel = "index.html"
            allowed = {
                "index.html": "text/html; charset=utf-8",
                "styles.css": "text/css; charset=utf-8",
                "app.js": "application/javascript; charset=utf-8",
            }
            if rel in allowed:
                f = PREVIEW_DIR / rel
                if f.exists():
                    return self._send(200, f.read_text(), allowed[rel])
            return self._send(404, {"error": "not found"})
        return self._send(404, {"error": "not found"})

    def do_POST(self):
        path = self.path.split("?", 1)[0]
        if path == "/api/launch":
            return self._launch()
        if path == "/api/install":
            return self._install()
        if path == "/api/refresh":
            return self._send(200, status(force=True))
        return self._send(404, {"error": "not found"})

    def _launch(self):
        dev = adb_device()
        if not dev.get("connected"):
            return self._send(200, {"ok": False, "error": "No ADB device connected. Plug in / authorize the Quest."})
        serial = dev["serial"]
        # Best-effort wake: harmless when the headset is already awake/in-room.
        run(["adb", "-s", serial, "shell", "input", "keyevent", "KEYCODE_WAKEUP"], timeout=8)
        cmd = ["adb", "-s", serial, "shell", "am", "start", "-a", "android.intent.action.MAIN",
               "-c", "android.intent.category.LAUNCHER", "-c", "com.oculus.intent.category.VR",
               "-n", f"{PACKAGE}/{ACTIVITY}"]
        rc, out = run(cmd, timeout=15)
        time.sleep(2.0)
        rc2, pidout = run(["adb", "-s", serial, "shell", "pidof", PACKAGE], timeout=8)
        pid = pidout.strip().splitlines()[-1].strip() if rc2 == 0 and pidout.strip() else ""
        ok = rc == 0 and bool(pid)
        return self._send(200, {"ok": ok, "pid": pid or None, "output": out.strip(),
                                "hint": "" if ok else "ADB accepted the intent but the app is not running. Unlock the headset and dismiss any system dialogs, then try again."})

    def _install(self):
        dev = adb_device()
        if not dev.get("connected"):
            return self._send(200, {"ok": False, "error": "No ADB device connected."})
        if not APK_PATH.exists():
            return self._send(200, {"ok": False, "error": f"Mod APK missing: {APK_PATH}"})
        rc, out = run(["adb", "-s", dev["serial"], "install", "-r", str(APK_PATH)], timeout=240)
        return self._send(200, {"ok": rc == 0 and "Success" in out, "output": out.strip()[-2000:]})


def main():
    srv = ThreadingHTTPServer(("127.0.0.1", PORT), Handler)
    url = f"http://127.0.0.1:{PORT}/"
    print(f"THE WARRR launcher: {url}  (Ctrl+C to stop)")
    threading.Timer(0.7, lambda: webbrowser.open(url)).start()
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
