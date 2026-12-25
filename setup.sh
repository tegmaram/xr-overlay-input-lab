#!/usr/bin/env bash
# One-command setup + auto-update for THE WARRR stealth mod.
#   ./setup.sh                 # check itch.io, download game APK if needed, dump, auto-resolve patches,
#                              # build layer, patch/sign APK, update website; install if Quest connected
#   ./setup.sh --serve         # same + start launcher at http://127.0.0.1:8090/
#   ./setup.sh --check         # only check itch version vs mod support
#   ./setup.sh --no-install    # build only (do not touch adb)
set -euo pipefail
cd "$(dirname "$0")"
MODE="update"
EXTRA=()
INSTALL="--install-if-connected"
for arg in "$@"; do
  case "$arg" in
    --serve) EXTRA+=("--serve") ;;
    --check) MODE="check" ;;
    --no-install) INSTALL="" ;;
    --force-download) EXTRA+=("--force-download") ;;
    *) EXTRA+=("$arg") ;;
  esac
done
chmod +x warrr.py build_patch.py 2>/dev/null || true
if [ "$MODE" = "check" ]; then
  exec python3 warrr.py check "${EXTRA[@]}"
fi
# shellcheck disable=SC2086
exec python3 warrr.py update $INSTALL "${EXTRA[@]}"
