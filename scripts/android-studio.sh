#!/usr/bin/env bash
#
# Generate an Android Studio project for the Velo APK.
#
# The generated project is for code browsing/editing and layout preview only.
# Compile/install with GN + ninja; building through Gradle is not supported.
#
# Usage:
#   velo/scripts/android-studio.sh
#
# Overridable via environment:
#   OUT_DIR       GN output dir            (default: out/velo-release)
#   PROJECT_DIR   generated Studio project (default: $OUT_DIR/gradle)
#   ANDROID_STUDIO_JBR  bundled JDK 17     (default: ~/android-studio/jbr)
set -euo pipefail

OUT_DIR="${OUT_DIR:-out/velo-release}"
PROJECT_DIR="${PROJECT_DIR:-$OUT_DIR/gradle}"
STUDIO_JBR="${ANDROID_STUDIO_JBR:-$HOME/android-studio/jbr}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SRC_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
cd "$SRC_ROOT"

# Some agent shells inject an unsupported autoninja flag via AI_AGENT.
unset AI_AGENT || true

echo "[1/3] building $OUT_DIR/apks/Velo.apk ..."
autoninja -C "$OUT_DIR" velo_apk

echo "[2/3] generating Android Studio project at $PROJECT_DIR ..."
rm -rf "$PROJECT_DIR"
python3 build/android/gradle/generate_gradle.py \
  --output-directory "$OUT_DIR" \
  --project-dir "$PROJECT_DIR" \
  --target //velo:velo_apk

echo "[3/3] tuning generated Gradle project ..."
PROPS="$PROJECT_DIR/gradle.properties"
# Replace the generated memory setting, then append Velo-specific tuning.
sed -i '/^org.gradle.jvmargs=/d' "$PROPS"
{
  echo ""
  echo "# Velo IDE project tuning."
  echo "org.gradle.jvmargs=-Xmx4096m -Dfile.encoding=UTF-8"
  echo "android.suppressUnsupportedCompileSdk=36"
  if [[ -x "$STUDIO_JBR/bin/java" ]]; then
    echo "org.gradle.java.home=$STUDIO_JBR"
  fi
} >> "$PROPS"

echo
echo "Done. Open this directory in Android Studio:"
echo "  $SRC_ROOT/$PROJECT_DIR"
echo
echo "Build/install from a terminal, not from Gradle:"
echo "  autoninja -C $OUT_DIR velo_apk"
echo "  adb install -r $OUT_DIR/apks/Velo.apk"
echo "  adb shell am start -n org.chromium.velo/.ui.NewPageActivity"
