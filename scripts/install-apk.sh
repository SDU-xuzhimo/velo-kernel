#!/usr/bin/env bash
#
# Copy the WSL-built Velo.apk to a Windows-visible folder and install it on a
# running emulator/device via Windows adb.
#
# Usage:
#   velo/scripts/install-apk.sh
#
# Overridable via environment:
#   OUT_DIR        out dir that contains apks/Velo.apk   (default: out/velo-release)
#   APK_PATH       explicit apk path                     (default: $OUT_DIR/apks/Velo.apk)
#   WIN_DEST_DIR   WSL path of a Windows-visible folder  (default: /mnt/c/Users/92715/Downloads)
#   ADB            Windows adb.exe path
#   SERIAL         target device/emulator serial        (default: auto-pick)
#
# Build first (in WSL):
#   autoninja -C out/velo-release velo_apk
set -euo pipefail

OUT_DIR="${OUT_DIR:-out/velo-release}"
APK_PATH="${APK_PATH:-$OUT_DIR/apks/Velo.apk}"
WIN_DEST_DIR="${WIN_DEST_DIR:-/mnt/c/Users/92715/Downloads}"
ADB="${ADB:-/mnt/c/Users/92715/AppData/Local/Android/Sdk/platform-tools/adb.exe}"
SERIAL="${SERIAL:-}"
ACTIVITY="org.chromium.velo/.ui.NewPageActivity"

# Resolve repo root (this script lives at <src>/velo/scripts/).
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SRC_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
cd "$SRC_ROOT"

if [[ ! -f "$APK_PATH" ]]; then
  echo "APK not found: $APK_PATH" >&2
  echo "Build it first:  autoninja -C $OUT_DIR velo_apk" >&2
  exit 1
fi
if [[ ! -x "$ADB" ]]; then
  echo "adb not found or not executable: $ADB" >&2
  echo "Set ADB=/path/to/adb.exe" >&2
  exit 1
fi

mkdir -p "$WIN_DEST_DIR"

# Pick a device when SERIAL is not provided.
if [[ -z "$SERIAL" ]]; then
  mapfile -t DEVICES < <("$ADB" devices | tr -d '\r' | awk 'NR>1 && $2=="device" {print $1}')
  if [[ "${#DEVICES[@]}" -eq 0 ]]; then
    echo "No online device/emulator. Start one first (adb devices)." >&2
    exit 1
  fi
  SERIAL="${DEVICES[0]}"
  if [[ "${#DEVICES[@]}" -gt 1 ]]; then
    echo "Multiple devices online; using '$SERIAL'. Override with SERIAL=... if needed."
  fi
fi

# 1) Copy to a Windows-visible folder.
DEST="$WIN_DEST_DIR/$(basename "$APK_PATH")"
cp -f "$APK_PATH" "$DEST"
# /mnt/c/Users/... -> C:/Users/... (Windows accepts forward slashes).
WIN_PATH="$(printf '%s' "$DEST" | sed -E 's#^/mnt/([a-zA-Z])/#\U\1:/#')"
echo "[1/2] copied  $APK_PATH"
echo "            -> $DEST"
echo "            Windows path: $WIN_PATH"

# 2) Install on the device.
echo "[2/2] installing on $SERIAL ..."
"$ADB" -s "$SERIAL" install -r "$WIN_PATH"

echo
echo "Installed. Launch with:"
echo "  \"$ADB\" -s $SERIAL shell am start -n $ACTIVITY"
echo "Logs:"
echo "  \"$ADB\" -s $SERIAL logcat -s Velo"
