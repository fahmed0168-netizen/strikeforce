#!/usr/bin/env bash
# Builds the release zip from the Windows build output.
#
# Assets/Shaders is deliberately left out: the shipped executable carries its
# shaders compiled in (SF_ALLOW_DISK_SHADERS=OFF) and never reads the files, so
# shipping them only makes the package look like it depends on them. The v1.2.0
# defect was a build that silently did depend on files next to the exe.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
VERSION="${1:?usage: package_windows.sh <version> [output-dir]}"
OUT_DIR="${2:-/downloads}"
STAGE="$(mktemp -d)"
PKG="${STAGE}/STRIKEFORCE"
mkdir -p "${PKG}/LICENSES"

cp "${ROOT}/build/windows/STRIKEFORCE.exe" "${PKG}/"
cp -r "${ROOT}/build/windows/Assets" "${PKG}/Assets"
rm -rf "${PKG}/Assets/Shaders"
cp "${ROOT}/README.md" "${ROOT}/CREDITS.md" "${ROOT}/DEVELOPMENT_STATUS.md" "${PKG}/"
cp "${ROOT}/LICENSES/THIRD_PARTY.md" "${PKG}/LICENSES/"
cp "${ROOT}/Docs/map-yard.png" "${PKG}/"

ZIP="${OUT_DIR}/STRIKEFORCE-v${VERSION}-win64.zip"
rm -f "${ZIP}"
(cd "${STAGE}" && zip -qr "${ZIP}" STRIKEFORCE)
rm -rf "${STAGE}"

echo "${ZIP}"
stat -c '%s bytes' "${ZIP}"
sha256sum "${ZIP}"
if unzip -l "${ZIP}" | grep -qi shader; then
    echo "package still contains shader files" >&2
    exit 1
fi
