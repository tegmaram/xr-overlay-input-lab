#!/usr/bin/env python3
"""THE WARRR mod toolkit: one script to check itch, auto-download the game APK,
auto-resolve IL2CPP patch offsets, rebuild the OpenXR layer, repackage + sign
the APK, update the website/build info, and install on a connected Quest.

Usage:
  python3 warrr.py update [--force-download] [--install-if-connected] [--serve]
  python3 warrr.py build [--install-if-connected]
  python3 warrr.py check
  python3 warrr.py install [--serial SERIAL]
  python3 warrr.py serve [--port 8090]
  python3 warrr.py doctor
"""
import argparse, hashlib, html, json, os, re, shutil, subprocess, sys, time, urllib.parse, urllib.request, zipfile, http.cookiejar
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parent
WORKSPACE = ROOT.parent
WAR = Path(os.environ.get("WARRR_WAR_DIR") or (ROOT / "war"))
META = WAR / "meta"
DUMP = META / "dump" / "dump.cs"
TOOL = ROOT / "tools" / "il2cppdumper"
DOWNLOADS = WAR
LAUNCHER = ROOT / "launcher" / "launcher.py"
BUILD_INFO = ROOT / "build_info.json"
TOOLKIT_REPO_RAW = "https://raw.githubusercontent.com/tegmaram/xr-overlay-input-lab/main"
GAME_URL = "https://thugbabysef.itch.io/theneverendingwar"
PACKAGE = "com.sef.THEWARRR"
LIB_ENTRY = "lib/arm64-v8a/libil2cpp.so"
META_ENTRY = "assets/bin/Data/Managed/Metadata/global-metadata.dat"
OUT_APK = ROOT / "THE_WARRR_2.9_stealth.apk"
SDK_DEFAULT = os.environ.get("ANDROID_HOME") or str(Path.home() / "Documents/gilla/toolchain/android/sdk")
JDK_DEFAULT = os.environ.get("JAVA_HOME") or str(Path.home() / "Documents/gilla/toolchain/jdk/jdk-21.0.13.1+2")
NDK_DEFAULT = os.environ.get("ANDROID_NDK_HOME") or str(Path.home() / "Documents/gilla/toolchain/android/ndk")

sys.path.insert(0, str(ROOT))
import build_patch  # noqa: E402
import tools_boot  # noqa: E402


def utcnow():
    return datetime.now(timezone.utc).strftime("%Y-%m-%d %H:%M UTC")


def run(cmd, cwd=None, env=None, check=False, timeout=None, capture=True):
    p = subprocess.run(cmd, cwd=cwd, env=env, text=True, capture_output=capture, timeout=timeout)
    if check and p.returncode != 0:
        raise RuntimeError(f"Command failed ({p.returncode}): {' '.join(map(str, cmd))}\n{(p.stdout or '')[-2000:]}\n{(p.stderr or '')[-2000:]}")
    return p


# ---------------------------------------------------------------------------
# itch.io version check + download
# ---------------------------------------------------------------------------
def fetch_itch():
    cj = http.cookiejar.CookieJar()
    op = urllib.request.build_opener(urllib.request.HTTPCookieProcessor(cj))
    op.addheaders = [("User-Agent", "Mozilla/5.0 (THE-WARRR-Toolkit)")]
    page = op.open(GAME_URL, timeout=25).read().decode("utf-8", "replace")
    data = {"url": GAME_URL, "ok": False, "title": None, "page_version": None, "upload_name": None,
            "upload_version": None, "upload_id": None, "updated": None, "file_size": None, "fetched_at": utcnow()}
    m = re.search(r'<h1[^>]*class="game_title"[^>]*>(.*?)</h1>', page, re.S)
    if m:
        data["title"] = html.unescape(re.sub(r"<[^>]+>", "", m.group(1))).strip()
        mv = re.search(r"\(([0-9]+(?:\.[0-9]+)*)", data["title"])
        if mv:
            data["page_version"] = mv.group(1)
    mu = re.search(r'title="([^"]+\.apk)"', page)
    if mu:
        data["upload_name"] = html.unescape(mu.group(1))
        mv = re.search(r"(?:THE WARRR\s+|\bv)([0-9]+(?:\.[0-9]+)*)", data["upload_name"], re.I)
        if mv:
            data["upload_version"] = mv.group(1)
        elif data["page_version"]:
            data["upload_version"] = data["page_version"]
    mid = re.search(r'data-upload_id="(\d+)"', page)
    if mid:
        data["upload_id"] = mid.group(1)
    md = re.search(r'>Updated</td>\s*<td>\s*<abbr title="([^"]+)"', page, re.S)
    if md:
        data["updated"] = html.unescape(md.group(1))
    ms = re.search(r'file_size[^>]*>\s*<span>([^<]+)</span>', page)
    if ms:
        data["file_size"] = html.unescape(ms.group(1)).strip()
    data["ok"] = bool(data["upload_id"] and data["upload_name"])
    return data, op


def download_original(itch, force=False):
    """Download the uploaded APK from itch.io into downloads/. Returns path."""
    DOWNLOADS.mkdir(exist_ok=True)
    name = itch["upload_name"]
    dest = DOWNLOADS / name
    # Always grab fresh into ./war/ unless --reuse is explicitly requested.
    if force:
        dest.unlink(missing_ok=True)
    if dest.exists() and dest.stat().st_size > 50_000_000 and not force:
        print(f"[itch] reusing original APK in war/: {dest}")
        return dest
    if not itch.get("upload_id"):
        raise RuntimeError("No upload id on itch page")
    print(f"[itch] downloading {name} ...")
    cj = http.cookiejar.CookieJar()
    op = urllib.request.build_opener(urllib.request.HTTPCookieProcessor(cj))
    op.addheaders = [("User-Agent", "Mozilla/5.0 (THE-WARRR-Toolkit)")]
    page = op.open(GAME_URL, timeout=25).read().decode("utf-8", "replace")
    uid = itch["upload_id"]
    req = urllib.request.Request(GAME_URL + "/download_url",
                                 data=urllib.parse.urlencode({"upload_id": uid}).encode(),
                                 headers={"X-Requested-With": "XMLHttpRequest"})
    dl_url = json.loads(op.open(req, timeout=25).read())["url"]
    dl_page = op.open(dl_url, timeout=25).read().decode("utf-8", "replace")
    csrf_m = re.search(r'name="csrf_token" value="([^"]+)"', dl_page)
    csrf = csrf_m.group(1) if csrf_m else ""
    req = urllib.request.Request(f"{GAME_URL}/file/{uid}",
                                 data=urllib.parse.urlencode({"csrf_token": csrf}).encode(),
                                 headers={"X-Requested-With": "XMLHttpRequest", "Referer": dl_url})
    j = json.loads(op.open(req, timeout=25).read())
    file_url = j["url"]
    tmp = dest.with_suffix(dest.suffix + ".part")
    req = urllib.request.Request(file_url, headers={"User-Agent": "Mozilla/5.0 (THE-WARRR-Toolkit)"})
    with op.open(req, timeout=120) as r, open(tmp, "wb") as f:
        total = int(r.headers.get("Content-Length") or 0)
        done = 0
        last = 0
        while True:
            buf = r.read(1024 * 1024)
            if not buf:
                break
            f.write(buf)
            done += len(buf)
            if done - last > 25 * 1024 * 1024:
                last = done
                print(f"  {done/1048576:.0f}/{total/1048576:.0f} MB")
    if dest.exists():
        dest.unlink()
    tmp.rename(dest)
    print(f"[itch] saved {dest} ({dest.stat().st_size/1048576:.1f} MB)")
    return dest


# ---------------------------------------------------------------------------
# Toolchain discovery
# ---------------------------------------------------------------------------
def find_dotnet(auto=False):
    return tools_boot.find_dotnet(auto=auto)


def find_ndk_bin(auto=True):
    return tools_boot.find_ndk_bin(auto=auto)


def find_sdk_tool(name, auto=True):
    return tools_boot.find_sdk_tool(name, auto=auto)


def find_jdk(auto=False):
    return tools_boot.find_java_home(auto=auto)


def ensure_dotnet():
    return tools_boot.find_dotnet(auto=True)


# ---------------------------------------------------------------------------
# IL2CPP dump + auto patch resolution
# ---------------------------------------------------------------------------
def extract_meta(apk):
    META.mkdir(exist_ok=True)
    with zipfile.ZipFile(apk) as z:
        names = set(z.namelist())
        if LIB_ENTRY not in names or META_ENTRY not in names:
            raise RuntimeError("APK does not contain expected IL2CPP files")
        lib = z.read(LIB_ENTRY)
        meta = z.read(META_ENTRY)
    (META / "libil2cpp.so").write_bytes(lib)
    (META / "global-metadata.dat").write_bytes(meta)
    return hashlib.sha256(lib).hexdigest()


def run_dumper():
    dotnet = ensure_dotnet()
    DUMP.parent.mkdir(parents=True, exist_ok=True)
    env = os.environ.copy()
    env["DOTNET_ROLL_FORWARD"] = "Major"
    env["DOTNET_CLI_TELEMETRY_OPTOUT"] = "1"
    cmd = [dotnet, str(TOOL / "Il2CppDumper.dll"), str(META / "libil2cpp.so"),
           str(META / "global-metadata.dat"), str(DUMP.parent)]
    print("[dump] running Il2CppDumper ...")
    p = run(cmd, cwd=str(TOOL), env=env, timeout=300)
    if p.returncode != 0 or not DUMP.exists():
        raise RuntimeError("Il2CppDumper failed:\n" + (p.stdout or "")[-2000:] + (p.stderr or "")[-2000:])


def resolve_patch_targets():
    resolved = build_patch.resolve_targets(str(DUMP))
    if not resolved:
        raise RuntimeError("No resolved patch targets (missing patch_targets.json or dump.cs)")
    (ROOT / "resolved_patches.json").write_text(json.dumps({"count": len(resolved), "patches": resolved}, indent=2))
    return resolved


# ---------------------------------------------------------------------------
# Build layer + APK
# ---------------------------------------------------------------------------
def build_layer():
    ndk = find_ndk_bin()
    if not ndk:
        if (ROOT / "layer" / "build" / "libwarrr_layer.so").exists():
            print("[layer] NDK not found; using existing layer/build/libwarrr_layer.so")
            return
        raise RuntimeError("Android NDK not found. Set ANDROID_NDK_HOME or WARRR_NDK_BIN.")
    print(f"[layer] building with {ndk}")
    p = run(["make", "-C", str(ROOT / "layer"), f"NDK_BIN={ndk}", "-j4"], check=True)
    if p.stdout:
        print(p.stdout.strip().splitlines()[-1])


def build_apk(src_apk, install_if_connected=False):
    env = build_patch.env_with_java()
    jdk = find_jdk()
    if jdk:
        env["JAVA_HOME"] = jdk
        env["PATH"] = os.path.join(jdk, "bin") + os.pathsep + env.get("PATH", "")
    env["WARRR_SRC_APK"] = str(src_apk)
    env["WARRR_OUT_APK"] = str(OUT_APK)
    env["WARRR_DUMP"] = str(DUMP)
    env["ANDROID_HOME"] = env.get("ANDROID_HOME") or SDK_DEFAULT
    print(f"[apk] packaging + signing {OUT_APK.name} ...")
    p = run([sys.executable, str(ROOT / "build_patch.py")], cwd=str(ROOT), env=env, timeout=600)
    if p.returncode != 0:
        raise RuntimeError("build_patch.py failed:\n" + (p.stdout or "") + (p.stderr or ""))
    for line in (p.stdout or "").splitlines()[:3]:
        print(" ", line)
    if install_if_connected:
        devs = adb_devices()
        if devs:
            install_apk(devs[0]["serial"])


def sha256_file(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for c in iter(lambda: f.read(1024 * 1024), b""):
            h.update(c)
    return h.hexdigest()


def read_version_name(apk):
    aapt = find_sdk_tool("aapt")
    try:
        p = run([aapt, "dump", "badging", str(apk)], timeout=30)
        m = re.search(r"versionName='([^']+)'", p.stdout or "")
        if m:
            return m.group(1)
    except Exception:
        pass
    return None


def repo_rel_path(p):
    """Store repository-relative paths in shared build metadata."""
    try:
        return str(Path(p).resolve().relative_to(ROOT))
    except Exception:
        return Path(p).name

def update_build_info(itch, src_apk, patch_count):
    info = {
        "built_at": utcnow(),
        "mod": "THE WARRR stealth mod",
        "package": PACKAGE,
        "game_version": read_version_name(OUT_APK) or itch.get("upload_version"),
        "upload_file": itch.get("upload_name"),
        "itch_page_title": itch.get("title"),
        "itch_page_version": itch.get("page_version"),
        "itch_updated": itch.get("updated"),
        "patch_count": patch_count,
        "apk": repo_rel_path(OUT_APK),
        "apk_size": OUT_APK.stat().st_size,
        "apk_sha256": sha256_file(OUT_APK),
        "original_apk": repo_rel_path(src_apk),
        "layer": "XR_APILAYER_WARRR",
    }
    BUILD_INFO.write_text(json.dumps(info, indent=2))
    (WAR / "build_info.json").write_text(json.dumps(info, indent=2))
    docs = ROOT / "docs"
    if docs.is_dir():
        (docs / "build_info.json").write_text(json.dumps(info, indent=2))
    print(f"[web] updated {BUILD_INFO.name}: v{info['game_version']} · {patch_count} patches · {info['built_at']}")
    return info


# ---------------------------------------------------------------------------
# ADB
# ---------------------------------------------------------------------------
def adb_devices():
    try:
        p = run(["adb", "devices"], timeout=10)
    except Exception:
        return []
    out = []
    for line in (p.stdout or "").splitlines()[1:]:
        parts = line.split()
        if len(parts) >= 2 and parts[1] == "device":
            out.append({"serial": parts[0]})
    return out


def install_apk(serial=None):
    devs = adb_devices()
    if not devs:
        print("[adb] no Quest connected")
        return False
    serial = serial or devs[0]["serial"]
    global OUT_APK
    # Always prefer the newest build in war/.
    cands = sorted(WAR.glob("THE_WARRR_*_stealth.apk"), key=lambda p: p.stat().st_mtime, reverse=True)
    if cands:
        OUT_APK = cands[0]
    if not OUT_APK.exists():
        print(f"[adb] no built APK found in {WAR}/ (run ./setup.sh first)")
        return False
    # Clean install: stop and remove the old package + its data first, so
    # stale installed builds / cached files never survive an upgrade.
    run(["adb", "-s", serial, "shell", "am", "force-stop", PACKAGE], timeout=15)
    print(f"[adb] uninstalling old {PACKAGE} + app data on {serial} ...")
    up = run(["adb", "-s", serial, "uninstall", PACKAGE], timeout=120)
    uout = ((up.stdout or "") + (up.stderr or "")).strip()
    print("[adb]", uout.splitlines()[-1] if uout else "(not installed)")
    run(["adb", "-s", serial, "shell",
         f"rm -rf /sdcard/Android/data/{PACKAGE} /sdcard/Android/obb/{PACKAGE}"], timeout=30)
    print(f"[adb] installing clean {OUT_APK} on {serial} ...")
    p = run(["adb", "-s", serial, "install", str(OUT_APK)], timeout=300)
    ok = p.returncode == 0 and "Success" in (p.stdout or "")
    print("[adb]", (p.stdout or p.stderr or "").strip().splitlines()[-1] if (p.stdout or p.stderr) else "")
    if ok:
        d = run(["adb", "-s", serial, "shell", "dumpsys", "package", PACKAGE], timeout=15)
        m = re.search(r"versionName=(\S+)", d.stdout or "")
        t = re.search(r"lastUpdateTime=([^\n]+)", d.stdout or "")
        print(f"[adb] installed version={m.group(1) if m else '?'} update={t.group(1).strip() if t else '?'}")
    return ok


def serve(port=8090):
    env = os.environ.copy()
    env.setdefault("BROWSER", "")
    print(f"[web] launcher: http://127.0.0.1:{port}/  (Ctrl+C to stop)")
    os.execvpe(sys.executable, [sys.executable, str(LAUNCHER)], env)


# ---------------------------------------------------------------------------
# Commands
# ---------------------------------------------------------------------------
def self_update():
    """Refresh this toolkit from the public repo (git pull if cloned + patch_targets raw)."""
    if (ROOT / ".git").exists() and shutil.which("git"):
        try:
            p = run(["git", "-C", str(ROOT), "pull", "--ff-only"], timeout=40)
            if p.returncode == 0:
                first = (p.stdout or "").strip().splitlines()[0] if (p.stdout or "").strip() else "up to date"
                print(f"[self-update] git pull: {first}")
            else:
                print("[self-update] git pull skipped (local changes or no upstream)")
        except Exception as e:
            print(f"[self-update] git pull skipped: {e}")
    try:
        url = TOOLKIT_REPO_RAW + "/patch_targets.json"
        req = urllib.request.Request(url, headers={"User-Agent": "XR-Overlay-Lab self-update"})
        data = urllib.request.urlopen(req, timeout=15).read().decode("utf-8")
        parsed = json.loads(data)
        if not parsed.get("targets"):
            raise RuntimeError("empty targets")
        local = ROOT / "patch_targets.json"
        cur = local.read_text() if local.exists() else ""
        if cur != data:
            local.write_text(data)
            print(f"[self-update] refreshed patch_targets.json from repo ({len(parsed['targets'])} targets)")
        else:
            print("[self-update] patch_targets.json already current")
    except Exception as e:
        print(f"[self-update] repo fetch skipped ({e}); using local patch_targets.json")


def cmd_check(_args):
    itch, _ = fetch_itch()
    targets = json.loads((ROOT / "patch_targets.json").read_text())
    supported = targets.get("supported_version")
    up = itch.get("upload_version")
    print(json.dumps({"itch": itch, "mod_supported": supported,
                      "match": bool(up and up == supported)}, indent=2))
    return 0


def cmd_update(args):
    global OUT_APK
    if not args.no_self_update:
        self_update()
    itch, _ = fetch_itch()
    print(f"[itch] title={itch.get('title')!r} upload={itch.get('upload_name')!r} "
          f"upload_version={itch.get('upload_version')} page_version={itch.get('page_version')} updated={itch.get('updated')}")
    if not itch.get("upload_name"):
        raise RuntimeError("Could not parse itch.io upload")
    ver = itch.get("upload_version") or "2.9"
    if not args.reuse and WAR.exists():
        print(f"[war] cleaning working folder {WAR} for a fresh build")
        shutil.rmtree(WAR, ignore_errors=True)
    WAR.mkdir(parents=True, exist_ok=True)
    OUT_APK = WAR / f"THE_WARRR_{ver}_stealth.apk"
    src = download_original(itch, force=not args.reuse)
    extract_meta(src)
    run_dumper()
    resolved = resolve_patch_targets()
    print(f"[patch] {len(resolved)}/{len(resolved)} targets resolved from dump.cs")
    build_layer()
    build_apk(src, install_if_connected=args.install_if_connected)
    info = update_build_info(itch, src, len(resolved))
    if args.serve:
        serve(args.port)
    return 0


def cmd_build(args):
    global OUT_APK
    if not args.no_self_update:
        self_update()
    itch = {"title": None, "upload_name": None, "page_version": None, "upload_version": None, "updated": None}
    try:
        itch, _ = fetch_itch()
    except Exception as e:
        print(f"[warn] itch check failed: {e}")
    targets = json.loads((ROOT / "patch_targets.json").read_text())
    ver = targets.get("supported_version", "2.9")
    WAR.mkdir(parents=True, exist_ok=True)
    OUT_APK = WAR / f"THE_WARRR_{ver}_stealth.apk"
    cands = sorted((p for p in WAR.glob("*.apk") if not p.name.endswith("_stealth.apk")),
                   key=lambda p: p.stat().st_mtime, reverse=True)
    src = cands[0] if cands else None
    if not src:
        raise RuntimeError(f"Original APK not found in {WAR}/. Run: ./latest.sh (or ./setup.sh) to grab it fresh")
    print(f"[apk] using original: {src}")
    if not DUMP.exists() or args.force_dump:
        extract_meta(src)
        run_dumper()
    resolved = resolve_patch_targets()
    print(f"[patch] {len(resolved)} targets resolved from dump.cs")
    build_layer()
    build_apk(src, install_if_connected=args.install_if_connected)
    update_build_info(itch, src, len(resolved))
    if args.serve:
        serve(args.port)
    return 0


def cmd_install(args):
    return 0 if install_apk(args.serial) else 1


def cmd_serve(args):
    # pass port via env to launcher? launcher hardcodes 8090 unless edited
    serve(args.port)
    return 0


def cmd_doctor(_args):
    ok = True
    rows = []
    def chk(name, val, hint, required=True):
        nonlocal ok
        good = bool(val)
        if not good and required:
            ok = False
        state = "ok" if good else ("auto" if not required else "!!")
        rows.append((name, val or ("will auto-download" if not required else "MISSING"), state))
    chk("python3", sys.executable, "")
    chk("Il2CppDumper", TOOL / "Il2CppDumper.dll", "")
    for n, v in [("java", find_jdk(auto=False)), ("dotnet", find_dotnet(auto=False)),
                 ("NDK", find_ndk_bin(auto=False)), ("zipalign", find_sdk_tool("zipalign", auto=False)),
                 ("apksigner", find_sdk_tool("apksigner", auto=False)), ("aapt", find_sdk_tool("aapt", auto=False))]:
        chk(n, v, "", required=False)
    chk("git", shutil.which("git"), "", required=False)
    chk("adb", shutil.which("adb"), "", required=False)
    for n, v, state in rows:
        print(f"  [{state:2s}] {n:14s} {v}")
    print("doctor:", "ok" if ok else "missing required tools",
          "| missing auto tools are downloaded on first ./setup.sh")
    return 0 if ok else 1


def main():
    ap = argparse.ArgumentParser(description="THE WARRR mod toolkit")
    sub = ap.add_subparsers(dest="cmd", required=True)

    p = sub.add_parser("check", help="check itch.io version vs mod support")
    p.set_defaults(fn=cmd_check)

    for name, fn in [("update", cmd_update), ("build", cmd_build)]:
        p = sub.add_parser(name, help="fetch/dump/patch/build/sign/update website" if name == "update" else "rebuild locally from existing APK/dump")
        if name == "update":
            p.add_argument("--force-download", action="store_true")
            p.add_argument("--reuse", action="store_true")
        else:
            p.add_argument("--force-dump", action="store_true")
        p.add_argument("--install-if-connected", action="store_true")
        p.add_argument("--no-self-update", action="store_true")
        p.add_argument("--serve", action="store_true")
        p.add_argument("--port", type=int, default=8090)
        p.set_defaults(fn=fn)

    p = sub.add_parser("install", help="adb install -r the built APK")
    p.add_argument("--serial")
    p.set_defaults(fn=cmd_install)

    p = sub.add_parser("serve", help="run the local launcher/website")
    p.add_argument("--port", type=int, default=8090)
    p.set_defaults(fn=cmd_serve)

    p = sub.add_parser("doctor", help="check toolchain")
    p.set_defaults(fn=cmd_doctor)

    args = ap.parse_args()
    try:
        return args.fn(args)
    except Exception as e:
        print(f"[error] {e}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
