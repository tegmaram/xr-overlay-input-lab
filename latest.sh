#!/usr/bin/env bash
# latest.sh — one script:
#   1. creates ./war
#   2. grabs the latest game APK FRESH from the upstream release page into ./war
#   3. checks whether that version is supported by this toolkit (patch_targets.json)
# Usage: ./latest.sh [--reuse] [--no-download]
set -euo pipefail
cd "$(dirname "$0")"
FORCE=1
NO_DOWNLOAD=0
REUSE=0
for a in "$@"; do
  case "$a" in
    --force) FORCE=1 ;;
    --reuse) REUSE=1 ;;
    --no-download) NO_DOWNLOAD=1 ;;
    *) echo "unknown arg: $a" >&2; exit 64 ;;
  esac
done
export WARRR_LATEST_FORCE="$FORCE" WARRR_LATEST_NO_DOWNLOAD="$NO_DOWNLOAD" WARRR_LATEST_REUSE="$REUSE"
python3 - <<'PY'
import hashlib, html, http.cookiejar, json, os, re, sys, urllib.parse, urllib.request
from pathlib import Path

ROOT = Path.cwd()
WAR = Path(os.environ.get("WARRR_WAR_DIR") or (ROOT / "war"))
WAR.mkdir(exist_ok=True)
GAME_URL = "https://thugbabysef.itch.io/theneverendingwar"
FORCE = os.environ.get("WARRR_LATEST_FORCE") == "1"
REUSE = os.environ.get("WARRR_LATEST_REUSE") == "1"
NO_DOWNLOAD = os.environ.get("WARRR_LATEST_NO_DOWNLOAD") == "1"

# Keep patch_targets fresh from the public repo (falls back to local copy offline).
tp = ROOT / "patch_targets.json"
try:
    req = urllib.request.Request("https://raw.githubusercontent.com/tegmaram/xr-overlay-input-lab/main/patch_targets.json",
                                 headers={"User-Agent": "Mozilla/5.0 (XR-Overlay-Lab latest.sh)"})
    fresh = urllib.request.urlopen(req, timeout=15).read().decode("utf-8")
    json.loads(fresh)
    if not tp.exists() or tp.read_text() != fresh:
        tp.write_text(fresh)
        print("[latest] refreshed patch_targets.json from repo")
except Exception:
    pass
supported = None
if tp.exists():
    try:
        supported = json.loads(tp.read_text()).get("supported_version")
    except Exception:
        pass
if not supported:
    supported = "2.9"

def opener():
    cj = http.cookiejar.CookieJar()
    op = urllib.request.build_opener(urllib.request.HTTPCookieProcessor(cj))
    op.addheaders = [("User-Agent", "Mozilla/5.0 (XR-Overlay-Lab latest.sh)")]
    return op, cj

op, cj = opener()
page = op.open(GAME_URL, timeout=30).read().decode("utf-8", "replace")
title_m = re.search(r'<h1[^>]*class="game_title"[^>]*>(.*?)</h1>', page, re.S)
title = html.unescape(re.sub(r"<[^>]+>", "", title_m.group(1))).strip() if title_m else ""
page_version_m = re.search(r"\(([0-9]+(?:\.[0-9]+)*)", title)
upload_name_m = re.search(r'title="([^"]+\.apk)"', page)
upload_name = html.unescape(upload_name_m.group(1)) if upload_name_m else ""
upload_version_m = re.search(r"(?:THE WARRR\s+|\bv)([0-9]+(?:\.[0-9]+)*)", upload_name, re.I)
upload_version = upload_version_m.group(1) if upload_version_m else (page_version_m.group(1) if page_version_m else "")
upload_id_m = re.search(r'data-upload_id="(\d+)"', page)
upload_id = upload_id_m.group(1) if upload_id_m else ""
updated_m = re.search(r'>Updated</td>\s*<td>\s*<abbr title="([^"]+)"', page, re.S)
updated = html.unescape(updated_m.group(1)) if updated_m else ""

print(f"[latest] page title : {title}")
print(f"[latest] upload file: {upload_name or '?'} (upload_id={upload_id or '?'}, updated={updated or '?'})")
print(f"[latest] version    : {upload_version or '?'}  |  supported by toolkit: {supported}")

if not upload_id or not upload_name:
    print("[latest] ERROR: could not parse upstream upload", file=sys.stderr)
    sys.exit(1)

dest = WAR / upload_name
if NO_DOWNLOAD:
    if dest.exists():
        print(f"[latest] --no-download: existing {dest} ({dest.stat().st_size/1048576:.1f} MB)")
        sha = hashlib.sha256(dest.read_bytes()).hexdigest()
        print(f"[latest] sha256: {sha}")
    else:
        print(f"[latest] --no-download: {dest} not present")
else:
    valid = dest.exists() and dest.stat().st_size > 50_000_000 and REUSE and not FORCE
    if valid:
        print(f"[latest] --reuse: using existing {dest} ({dest.stat().st_size/1048576:.1f} MB)")
    else:
        print(f"[latest] grabbing fresh {upload_name} -> {dest} ...")
        # itch download flow: POST /download_url -> download page -> csrf -> POST /file/<id> -> signed URL
        req = urllib.request.Request(GAME_URL + "/download_url",
                                     data=urllib.parse.urlencode({"upload_id": upload_id}).encode(),
                                     headers={"X-Requested-With": "XMLHttpRequest"})
        dl_url = json.loads(op.open(req, timeout=30).read())["url"]
        dl_page = op.open(dl_url, timeout=30).read().decode("utf-8", "replace")
        csrf_m = re.search(r'name="csrf_token" value="([^"]+)"', dl_page)
        csrf = csrf_m.group(1) if csrf_m else ""
        req = urllib.request.Request(f"{GAME_URL}/file/{upload_id}",
                                     data=urllib.parse.urlencode({"csrf_token": csrf}).encode(),
                                     headers={"X-Requested-With": "XMLHttpRequest", "Referer": dl_url})
        file_url = json.loads(op.open(req, timeout=30).read())["url"]
        tmp = dest.with_suffix(dest.suffix + ".part")
        req = urllib.request.Request(file_url, headers={"User-Agent": "Mozilla/5.0 (XR-Overlay-Lab latest.sh)"})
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
                if done - last >= 25 * 1024 * 1024:
                    last = done
                    print(f"[latest]   {done/1048576:.0f}/{total/1048576:.0f} MB")
        tmp.replace(dest)
        print(f"[latest] saved {dest} ({dest.stat().st_size/1048576:.1f} MB)")
    h = hashlib.sha256()
    with open(dest, "rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    sha = h.hexdigest()
    print(f"[latest] sha256: {sha}")

is_supported = bool(upload_version and upload_version == supported)
meta = {
    "title": title,
    "page_version": page_version_m.group(1) if page_version_m else None,
    "upload_name": upload_name,
    "upload_version": upload_version,
    "upload_id": upload_id,
    "updated": updated,
    "supported_version": supported,
    "supported": is_supported,
    "file": str(dest) if dest.exists() else None,
    "sha256": sha if dest.exists() else None,
    "checked_from": GAME_URL,
}
(WAR / "latest.json").write_text(json.dumps(meta, indent=2))
print(f"[latest] metadata written: {WAR / 'latest.json'}")
if is_supported:
    print(f"[latest] RESULT: SUPPORTED — latest upload {upload_version} matches toolkit support.")
    sys.exit(0)
else:
    print(f"[latest] RESULT: NOT SUPPORTED — latest upload is {upload_version or '?'}, toolkit supports {supported}.")
    print("[latest] The APK was still saved in war/ so you can inspect/re-dump it and update patch_targets.json.")
    sys.exit(2)
PY
