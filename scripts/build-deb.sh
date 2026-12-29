#!/usr/bin/env bash
# Shared Debian (.deb) package builder used by both CI and Release workflows.
# Usage: scripts/build-deb.sh <version> <output.deb>
set -euo pipefail

RAW_VER="${1:-}"
OUT_DEB="${2:-emocon-linux-x86_64.deb}"

if [ -z "$RAW_VER" ]; then
    echo "Usage: $0 <version> [output.deb]" >&2
    exit 2
fi

# Strip optional leading 'v' and validate semver; map prereleases (-rc1) to Debian (~rc1)
VER="${RAW_VER#v}"
if [[ ! "$VER" =~ ^[0-9]+(\.[0-9]+)*(-[0-9A-Za-z.-]+)?$ ]]; then
    echo "FAIL: Invalid release version '$RAW_VER' for Debian package." >&2
    exit 2
fi
if [[ "$VER" == *-* ]]; then
    DEB_VER="${VER%%-*}~${VER#*-}"
else
    DEB_VER="$VER"
fi

[ -x "./emocon-blood" ] || { echo "FAIL: ./emocon-blood not found or not executable" >&2; exit 1; }
[ -f "./data/emoji.json" ] || { echo "FAIL: ./data/emoji.json missing (run --build-data first)" >&2; exit 1; }
[ -f "./data/windows_panels.json" ] || { echo "FAIL: ./data/windows_panels.json missing" >&2; exit 1; }
[ -f "./LICENSE" ] || { echo "FAIL: ./LICENSE missing" >&2; exit 1; }

WORK="$(mktemp -d "${TMPDIR:-/tmp}/emocon-deb.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT

DEB_ROOT="$WORK/pkg"
mkdir -p \
    "$DEB_ROOT/DEBIAN" \
    "$DEB_ROOT/usr/bin" \
    "$DEB_ROOT/usr/share/emocon" \
    "$DEB_ROOT/usr/share/applications" \
    "$DEB_ROOT/usr/share/icons/hicolor/scalable/apps" \
    "$DEB_ROOT/usr/share/doc/emocon"

cp ./emocon-blood "$DEB_ROOT/usr/bin/emocon-blood"
chmod 0755 "$DEB_ROOT/usr/bin/emocon-blood"
ln -s emocon-blood "$DEB_ROOT/usr/bin/emocon"

cat > "$DEB_ROOT/usr/bin/emocon-toggle" <<'EOF'
#!/usr/bin/env bash
set -e
ACT_ARG=""
if [ "${1:-}" = "--snips" ]; then
    ACT_ARG="snippets"
elif [ "${1:-}" = "--page" ] && [ -n "${2:-}" ]; then
    ACT_ARG="$2"
fi
if [ -n "${DBUS_SESSION_BUS_ADDRESS:-}" ] && command -v gdbus >/dev/null 2>&1; then
    if gdbus call --session --timeout 1 \
        --dest io.github.reneromero08.Emocon.Instance \
        --object-path /io/github/reneromero08/Emocon/Instance \
        --method io.github.reneromero08.Emocon.Instance.Activate "$ACT_ARG" >/dev/null 2>&1; then
        exit 0
    fi
fi
UID_NOW="$(id -u)"
if [ -z "${DBUS_SESSION_BUS_ADDRESS:-}" ] && pgrep -u "$UID_NOW" -x emocon-blood >/dev/null 2>&1; then
    if [ "${1:-}" = "--snips" ]; then
        pkill -u "$UID_NOW" -USR2 -x emocon-blood
    else
        pkill -u "$UID_NOW" -USR1 -x emocon-blood
    fi
    exit 0
fi
exec /usr/bin/emocon-blood "$@"
EOF
chmod 0755 "$DEB_ROOT/usr/bin/emocon-toggle"

cp -R ./assets ./data ./gnome-extension "$DEB_ROOT/usr/share/emocon/"
cp ./assets/emocon.svg "$DEB_ROOT/usr/share/icons/hicolor/scalable/apps/emocon.svg"
cp ./LICENSE "$DEB_ROOT/usr/share/doc/emocon/copyright"

cat > "$DEB_ROOT/usr/share/applications/emocon.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Name=Emocon
GenericName=Emoji, GIF & Snippet Picker
Comment=Fast emoji, kaomoji, symbol, GIF, snippet & clipboard picker
Exec=/usr/bin/emocon-toggle
Icon=emocon
Terminal=false
Categories=Utility;
Keywords=emoji;kaomoji;symbol;gif;snippet;clipboard;emoticon;picker;
StartupNotify=false
StartupWMClass=Emocon
EOF

if command -v desktop-file-validate >/dev/null 2>&1; then
    desktop-file-validate "$DEB_ROOT/usr/share/applications/emocon.desktop"
fi

# Auto-compute exact ELF shared-library dependencies (including libc6 version floor) via dpkg-shlibdeps
SHLIB_DEPS="libgtk-4-1 (>= 4.10), libadwaita-1-0, libibus-1.0-5, libsoup-3.0-0, libx11-6"
if command -v dpkg-shlibdeps >/dev/null 2>&1; then
    mkdir -p "$WORK/shlib/debian"
    cat > "$WORK/shlib/debian/control" <<'EOF'
Source: emocon
Maintainer: Reneromero08 <Reneromero08@users.noreply.github.com>

Package: emocon
Architecture: amd64
Description: Emocon picker
EOF
    (cd "$WORK/shlib" && dpkg-shlibdeps -O "$DEB_ROOT/usr/bin/emocon-blood" > "$WORK/shlib.vars")
    COMPUTED="$(sed -n 's/^shlibs:Depends=//p' "$WORK/shlib.vars" | head -n1 || true)"
    if [ -n "$COMPUTED" ]; then
        SHLIB_DEPS="$COMPUTED"
    fi
fi

INSTALLED_KB="$(du -sk "$DEB_ROOT" | awk '{print $1}')"

cat > "$DEB_ROOT/DEBIAN/control" <<EOF
Package: emocon
Version: ${DEB_VER}
Section: utils
Priority: optional
Architecture: amd64
Installed-Size: ${INSTALLED_KB}
Maintainer: Reneromero08 <Reneromero08@users.noreply.github.com>
Homepage: https://github.com/Reneromero08/Emocon
Depends: ${SHLIB_DEPS}, procps, fonts-noto-color-emoji
Description: Fast emoji, kaomoji, symbol, GIF, snippet, and clipboard picker
 Types directly into your active app on supported desktops without clobbering
 your clipboard. Built with a majority-Blood core and GTK4/libadwaita host.
EOF

dpkg-deb --root-owner-group --build "$DEB_ROOT" "$OUT_DEB"
dpkg-deb --info "$OUT_DEB"
