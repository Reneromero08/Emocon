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
[ -f "./data/UNICODE-LICENSE.txt" ] || { echo "FAIL: ./data/UNICODE-LICENSE.txt missing" >&2; exit 1; }

WORK="$(mktemp -d "${TMPDIR:-/tmp}/emocon-deb.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT

DEB_ROOT="$WORK/pkg"
mkdir -p \
    "$DEB_ROOT/DEBIAN" \
    "$DEB_ROOT/usr/bin" \
    "$DEB_ROOT/usr/share/emocon" \
    "$DEB_ROOT/usr/share/applications" \
    "$DEB_ROOT/usr/share/icons/hicolor/scalable/apps" \
    "$DEB_ROOT/usr/share/icons/hicolor/symbolic/apps" \
    "$DEB_ROOT/usr/share/doc/emocon"

cp ./emocon-blood "$DEB_ROOT/usr/bin/emocon-blood"
chmod 0755 "$DEB_ROOT/usr/bin/emocon-blood"
ln -s emocon-blood "$DEB_ROOT/usr/bin/emocon"

cat > "$DEB_ROOT/usr/bin/emocon-toggle" <<'EOF'
#!/usr/bin/env bash
set -e
FAST_IPC=0
ACT_ARG=""
if [ "$#" -eq 0 ]; then
    FAST_IPC=1
elif [ "$#" -eq 1 ] && [ "$1" = "--snips" ]; then
    FAST_IPC=1
    ACT_ARG="snippets"
elif [ "$#" -eq 2 ] && [ "$1" = "--page" ]; then
    FAST_IPC=1
    ACT_ARG="page:$2"
fi
if [ "$FAST_IPC" -eq 1 ] && [ -n "${DBUS_SESSION_BUS_ADDRESS:-}" ] && command -v gdbus >/dev/null 2>&1; then
    OUT=""
    RC=0
    OUT="$(gdbus call --session --timeout 1 \
        --dest io.github.reneromero08.Emocon.Instance \
        --object-path /io/github/reneromero08/Emocon/Instance \
        --method io.github.reneromero08.Emocon.Instance.Activate "$ACT_ARG" 2>&1)" || RC=$?
    if [ "$RC" -eq 0 ] && [ "$OUT" = "(true,)" ]; then
        exit 0
    fi
    if [ "$RC" -ne 0 ] && printf '%s' "$OUT" | grep -q "Timeout was reached"; then
        exit 0
    fi
fi
UID_NOW="$(id -u)"
if [ -z "${DBUS_SESSION_BUS_ADDRESS:-}" ] && { [ "$#" -eq 0 ] || { [ "$#" -eq 1 ] && [ "$1" = "--snips" ]; }; } && command -v pgrep >/dev/null 2>&1; then
    SELF_BIN="$(readlink -f /usr/bin/emocon-blood 2>/dev/null || true)"
    for P in $(pgrep -u "$UID_NOW" -x emocon-blood 2>/dev/null || true); do
        PEXE="$(readlink -f "/proc/$P/exe" 2>/dev/null || true)"
        if [ -n "$SELF_BIN" ] && [ "$PEXE" = "$SELF_BIN" ]; then
            if [ "${1:-}" = "--snips" ]; then
                kill -USR2 "$P" 2>/dev/null || true
            else
                kill -USR1 "$P" 2>/dev/null || true
            fi
            exit 0
        fi
    done
fi
exec /usr/bin/emocon-blood "$@"
EOF
chmod 0755 "$DEB_ROOT/usr/bin/emocon-toggle"

cp -R ./assets ./data ./gnome-extension "$DEB_ROOT/usr/share/emocon/"
cp ./assets/emocon.svg "$DEB_ROOT/usr/share/icons/hicolor/scalable/apps/emocon.svg"
cp ./assets/emocon-symbolic.svg "$DEB_ROOT/usr/share/icons/hicolor/symbolic/apps/emocon-symbolic.svg"
{
    cat ./LICENSE
    printf '\n---\nThird-party data files under /usr/share/emocon/data/ (emoji-test.txt, cldr-emoji-en.tsv, emoji.json):\n\n'
    cat ./data/UNICODE-LICENSE.txt
} > "$DEB_ROOT/usr/share/doc/emocon/copyright"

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
StartupWMClass=io.github.reneromero08.Emocon
EOF

# Normalize permissions explicitly so generated files (e.g. data/emoji.json written 0600)
# and directories are always cleanly 0755/0644 after root-owned dpkg installation.
chmod 0755 "$DEB_ROOT" "$DEB_ROOT/usr" "$DEB_ROOT/usr/bin" "$DEB_ROOT/usr/share"
find "$DEB_ROOT/usr/share" -type d -exec chmod 0755 {} +
find "$DEB_ROOT/usr/share" -type f -exec chmod 0644 {} +

if command -v desktop-file-validate >/dev/null 2>&1; then
    desktop-file-validate "$DEB_ROOT/usr/share/applications/emocon.desktop"
fi

# Require dpkg-shlibdeps to compute exact ELF shared-library dependencies (including libc6 floor)
command -v dpkg-shlibdeps >/dev/null 2>&1 || { echo "FAIL: dpkg-shlibdeps is required (install dpkg-dev)." >&2; exit 1; }
mkdir -p "$WORK/shlib/debian"
cat > "$WORK/shlib/debian/control" <<'EOF'
Source: emocon
Maintainer: Reneromero08 <Reneromero08@users.noreply.github.com>

Package: emocon
Architecture: amd64
Description: Emocon picker
EOF
(cd "$WORK/shlib" && dpkg-shlibdeps -O "$DEB_ROOT/usr/bin/emocon-blood" > "$WORK/shlib.vars")
SHLIB_DEPS="$(sed -n 's/^shlibs:Depends=//p' "$WORK/shlib.vars" | head -n1 || true)"
if [ -z "$SHLIB_DEPS" ] || ! grep -q "libc6" <<< "$SHLIB_DEPS"; then
    echo "FAIL: dpkg-shlibdeps did not produce a valid libc6 dependency: '${SHLIB_DEPS}'" >&2
    exit 1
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
