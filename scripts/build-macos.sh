#!/usr/bin/env bash
set -euo pipefail

# Money Manager Ex (资金管理器扩展版) macOS Build & DMG Packaging Script
# Usage on macOS (Apple Silicon arm64 or Intel x86_64):
#   bash scripts/build-macos.sh [arm64|x86_64]
#
# Prerequisites on macOS:
#   xcode-select --install
#   brew install cmake gettext curl pkg-config wxwidgets@3.3
#   (or build wxWidgets 3.3.4 from source per BUILD.md)

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
ARCH="${1:-$(uname -m)}"
BUILD_DIR="${MMEX_MACOS_BUILD_DIR:-/tmp/mmex-haoke-build-${ARCH}}"
OUT_DIR="${MMEX_MACOS_OUT_DIR:-${REPO_ROOT}/dist-macos}"
VERSION_LABEL="1.9.5-haoke.2"

echo "==> Building Money Manager Ex (资金管理器扩展版) for macOS (${ARCH})"
echo "    Source: ${REPO_ROOT}"
echo "    Build : ${BUILD_DIR}"

export PATH="$(brew --prefix gettext 2>/dev/null || echo /opt/homebrew/opt/gettext)/bin:${PATH}"

# Regenerate DB headers only if missing (avoid polluting repo root)
if [ ! -f "${REPO_ROOT}/src/table/AccountTable.h" ]; then
  (cd "${REPO_ROOT}/src/table" && python3 "${REPO_ROOT}/util/sqlite2cpp.py" "${REPO_ROOT}/database/tables.sql") >/dev/null 2>&1 || true
fi

rm -rf "${BUILD_DIR}"
mkdir -p "${BUILD_DIR}" "${OUT_DIR}"

cmake -S "${REPO_ROOT}" -B "${BUILD_DIR}" \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES="${ARCH}" \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=12.0

JOBS="${MMEX_MACOS_JOBS:-4}"
cmake --build "${BUILD_DIR}" --parallel "${JOBS}"

APP_BUNDLE="${BUILD_DIR}/src/mmex.app"
if [ ! -d "${APP_BUNDLE}" ]; then
  APP_BUNDLE="$(find "${BUILD_DIR}" -maxdepth 3 -name 'mmex.app' -type d | head -n 1)"
fi

if [ -z "${APP_BUNDLE}" ] || [ ! -d "${APP_BUNDLE}" ]; then
  echo "ERROR: mmex.app not found in ${BUILD_DIR}" >&2
  exit 1
fi

# Install stage so InfoPlist.strings, .mo translations, themes and reports are placed into mmex.app
STAGE_DIR="${BUILD_DIR}/stage"
cmake --install "${BUILD_DIR}" --prefix "${STAGE_DIR}"
STAGED_APP="${STAGE_DIR}/mmex.app"

# Ad-hoc deep codesign for direct local/QA distribution
codesign --force --deep --sign - "${STAGED_APP}"
codesign --verify --deep --strict --verbose=2 "${STAGED_APP}"

# Verify localized display names inside bundle
test -f "${STAGED_APP}/Contents/Resources/zh-Hans.lproj/InfoPlist.strings"
test -f "${STAGED_APP}/Contents/Resources/en.lproj/InfoPlist.strings"

DMG_NAME="资金管理器扩展版_${VERSION_LABEL}_macOS_${ARCH}.dmg"
DMG_PATH="${OUT_DIR}/${DMG_NAME}"
DMG_ROOT="${BUILD_DIR}/dmg-root"
rm -rf "${DMG_ROOT}" "${DMG_PATH}"
mkdir -p "${DMG_ROOT}"
cp -R "${STAGED_APP}" "${DMG_ROOT}/Money Manager Ex.app"
ln -s /Applications "${DMG_ROOT}/Applications"

hdiutil create -volname "Money Manager Ex" \
  -srcfolder "${DMG_ROOT}" \
  -ov -format UDZO \
  "${DMG_PATH}"

echo "==> Done: ${DMG_PATH}"
shasum -a 256 "${DMG_PATH}"
