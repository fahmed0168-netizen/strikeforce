#!/usr/bin/env bash
# Builds the release zip from the Windows build output.
#
# Assets/Shaders is deliberately left out: the shipped executable carries its
# shaders compiled in (SF_ALLOW_DISK_SHADERS=OFF) and never reads the files, so
# shipping them only makes the package look like it depends on them. The v1.2.0
# defect was a build that silently did depend on files next to the exe.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# The version comes from CMakeLists.txt unless one is passed, so the zip name
# cannot disagree with the version the executable reports.
VERSION="${1:-$(sed -n 's/^project(Strikeforce VERSION \([0-9.]*\) .*/\1/p' "${ROOT}/CMakeLists.txt")}"
if [ -z "${VERSION}" ]; then
    echo "could not read the project version from CMakeLists.txt" >&2
    exit 1
fi
OUT_DIR="${2:-/downloads}"
STAGE="$(mktemp -d)"
PKG="${STAGE}/STRIKEFORCE"
mkdir -p "${PKG}/LICENSES"

# Refuse to package a binary that does not report the version in its name.
if ! LC_ALL=C grep -aqF -- "STRIKEFORCE v${VERSION}" "${ROOT}/build/windows/STRIKEFORCE.exe"; then
    echo "the executable does not report version ${VERSION}; rebuild before packaging" >&2
    exit 1
fi
cp "${ROOT}/build/windows/STRIKEFORCE.exe" "${PKG}/"
cp -r "${ROOT}/build/windows/Assets" "${PKG}/Assets"
rm -rf "${PKG}/Assets/Shaders"
cp "${ROOT}/README.md" "${ROOT}/CREDITS.md" "${ROOT}/DEVELOPMENT_STATUS.md" "${PKG}/"
cp "${ROOT}/LICENSES/THIRD_PARTY.md" "${PKG}/LICENSES/"
cp "${ROOT}/Docs/map-yard.png" "${PKG}/"
cp "${ROOT}/Scripts/BENCHMARK.bat" "${PKG}/"
cp "${ROOT}/Docs/MEASURE-ON-YOUR-MACHINE.md" "${PKG}/"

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
