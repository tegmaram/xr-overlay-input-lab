#!/usr/bin/env bash
# Single-file installer for the XR Input Overlay Lab toolkit.
# It fetches the latest repo fresh from GitHub, puts it in a folder, then runs setup.sh.
#
# Usage:
#   ./install.sh                 # install toolkit, grab game fresh, build/sign, install if Quest connected
#   ./install.sh --serve         # same + start local dashboard at http://127.0.0.1:8090/
#   ./install.sh --no-install    # build only
#   ./install.sh --dir /path     # clone/work in a custom folder
#   ./install.sh --check         # only check upstream version
# Any other args are passed to setup.sh (e.g. --reuse, --force-download).
set -euo pipefail

REPO="tegmaram/xr-overlay-input-lab"
BRANCH="main"
TARBALL="https://github.com/${REPO}/archive/refs/heads/${BRANCH}.tar.gz"
DEST="${PWD}/xr-overlay-input-lab"
PASS=()

while [ $# -gt 0 ]; do
  case "$1" in
    --dir)
      shift
      [ $# -gt 0 ] || { echo "--dir needs a path" >&2; exit 64; }
      DEST="$1"
      ;;
    *) PASS+=("$1") ;;
  esac
  shift
done

if ! command -v python3 >/dev/null 2>&1; then
  echo "python3 is required (install Python 3.10+ first)" >&2
  exit 1
fi
if ! command -v tar >/dev/null 2>&1; then
  echo "tar is required" >&2
  exit 1
fi

echo "[install] fetching fresh toolkit from https://github.com/${REPO} ..."
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
python3 - "$TARBALL" "$TMP/repo.tar.gz" <<'PY'
import sys, urllib.request
url, out = sys.argv[1], sys.argv[2]
req = urllib.request.Request(url, headers={"User-Agent": "Mozilla/5.0 (install.sh)"})
with urllib.request.urlopen(req, timeout=60) as r, open(out, "wb") as f:
    while True:
        b = r.read(1024 * 1024)
        if not b:
            break
        f.write(b)
PY
mkdir -p "$TMP/src"
tar -xzf "$TMP/repo.tar.gz" -C "$TMP/src"
SRC="$(find "$TMP/src" -mindepth 1 -maxdepth 1 -type d | head -1)"
if [ -z "$SRC" ]; then
  echo "[install] failed to extract repo" >&2
  exit 1
fi
mkdir -p "$DEST"
# Refresh code/patches/scripts from the repo; keep local .tools/, war/ and build artifacts.
cp -a "$SRC"/. "$DEST"/
chmod +x "$DEST/setup.sh" "$DEST/latest.sh" "$DEST/warrr.py" "$DEST/build_patch.py" 2>/dev/null || true
echo "[install] toolkit updated at: $DEST"
cd "$DEST"
exec ./setup.sh "${PASS[@]}"
