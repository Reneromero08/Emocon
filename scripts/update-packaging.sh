#!/usr/bin/env bash
# Stamp a tagged release version and real SHA-256 checksums into AUR, Winget, and Flatpak manifests.
# Usage: scripts/update-packaging.sh <version> <path-to-SHA256SUMS.txt>
set -euo pipefail

RAW_VER="${1:-}"
SUMS_FILE="${2:-}"

if [ -z "$RAW_VER" ] || [ -z "$SUMS_FILE" ]; then
    echo "Usage: $0 <version> <SHA256SUMS.txt>" >&2
    exit 2
fi

VER="${RAW_VER#v}"
if [[ ! "$VER" =~ ^[0-9]+(\.[0-9]+)*(-[0-9A-Za-z.-]+)?$ ]]; then
    echo "FAIL: Invalid version '$RAW_VER'." >&2
    exit 2
fi
# Arch PKGBUILD forbids hyphens in pkgver (e.g. 2.1.2-rc1 -> 2.1.2_rc1, 2.1.2-1 -> 2.1.2_1,
# avoiding collisions with 2.1.21) while the GitHub tag URL keeps v2.1.2-rc1.
AUR_VER="${VER//-/_}"
[ -f "$SUMS_FILE" ] || { echo "FAIL: Checksums file not found: $SUMS_FILE" >&2; exit 2; }

extract_sha() {
    local asset="$1"
    awk -v tgt="$asset" '
        NF >= 2 {
            name = $2
            sub(/^\*/, "", name)
            sub(/^.*\//, "", name)
            if (name == tgt && $1 ~ /^[0-9a-fA-F]{64}$/) {
                print tolower($1)
                exit 0
            }
        }
    ' "$SUMS_FILE"
}

LINUX_SHA="$(extract_sha "emocon-linux-x86_64.tar.gz")"
WIN_SHA="$(extract_sha "emocon-windows-x86_64.zip")"

[ -n "$LINUX_SHA" ] || { echo "FAIL: Missing emocon-linux-x86_64.tar.gz in $SUMS_FILE" >&2; exit 1; }
[ -n "$WIN_SHA" ] || { echo "FAIL: Missing emocon-windows-x86_64.zip in $SUMS_FILE" >&2; exit 1; }
WIN_SHA_UPPER="$(printf '%s' "$WIN_SHA" | tr '[:lower:]' '[:upper:]')"

# 1. Update AUR PKGBUILD & .SRCINFO (Arch forbids '-' in pkgver; download URL uses full release tag)
sed -i -E \
    -e "s/^pkgver=.*/pkgver=${AUR_VER}/" \
    -e "s|^source=\(.*\)|source=(\"emocon-linux-x86_64-${AUR_VER}.tar.gz::https://github.com/Reneromero08/Emocon/releases/download/v${VER}/emocon-linux-x86_64.tar.gz\")|" \
    -e "s/^sha256sums=\(.*\)/sha256sums=('${LINUX_SHA}')/" \
    packaging/aur/PKGBUILD

sed -i -E \
    -e "s/^(\tpkgver = ).*/\1${AUR_VER}/" \
    -e "s|^(\tsource = )emocon-linux-x86_64-.*|\1emocon-linux-x86_64-${AUR_VER}.tar.gz::https://github.com/Reneromero08/Emocon/releases/download/v${VER}/emocon-linux-x86_64.tar.gz|" \
    -e "s/^(\tsha256sums = ).*/\1${LINUX_SHA}/" \
    packaging/aur/.SRCINFO

# 2. Update Winget manifests
sed -i -E "s/^PackageVersion:.*/PackageVersion: ${VER}/" \
    packaging/winget/Reneromero08.Emocon.yaml \
    packaging/winget/Reneromero08.Emocon.installer.yaml \
    packaging/winget/Reneromero08.Emocon.locale.en-US.yaml

sed -i -E \
    -e "s|InstallerUrl: https://github\.com/Reneromero08/Emocon/releases/download/v[^/]+/emocon-windows-x86_64\.zip|InstallerUrl: https://github.com/Reneromero08/Emocon/releases/download/v${VER}/emocon-windows-x86_64.zip|" \
    -e "s/^([[:space:]]*InstallerSha256: ).*/\1${WIN_SHA_UPPER}/" \
    packaging/winget/Reneromero08.Emocon.installer.yaml

sed -i -E \
    -e "s|ReleaseNotesUrl: https://github\.com/Reneromero08/Emocon/releases/tag/v.*|ReleaseNotesUrl: https://github.com/Reneromero08/Emocon/releases/tag/v${VER}|" \
    packaging/winget/Reneromero08.Emocon.locale.en-US.yaml

# 3. Update Flatpak manifest
sed -i -E \
    -e "s|url: https://github\.com/Reneromero08/Emocon/releases/download/v[^/]+/emocon-linux-x86_64\.tar\.gz|url: https://github.com/Reneromero08/Emocon/releases/download/v${VER}/emocon-linux-x86_64.tar.gz|" \
    -e "s/^([[:space:]]*sha256: ).*/\1${LINUX_SHA}/" \
    packaging/flatpak/io.github.reneromero08.Emocon.yml

# Verify zero placeholder hashes remain
if grep -qE "SKIP|0000000000000000000000000000000000000000000000000000000000000000" \
    packaging/aur/PKGBUILD packaging/aur/.SRCINFO \
    packaging/winget/Reneromero08.Emocon.installer.yaml \
    packaging/flatpak/io.github.reneromero08.Emocon.yml; then
    echo "FAIL: Unstamped placeholder checksum remains after stamping!" >&2
    exit 1
fi

echo "Stamped v${VER} (AUR pkgver=${AUR_VER}) checksums:"
echo "  Linux tar.gz: ${LINUX_SHA}"
echo "  Windows zip:  ${WIN_SHA_UPPER}"
