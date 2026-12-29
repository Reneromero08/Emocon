#!/usr/bin/env bash
# Emocon Linux Installer — zero sudo, SHA-256 verified, clean uninstall.
# Usage:
#   curl -fsSL https://raw.githubusercontent.com/Reneromero08/Emocon/main/install.sh | bash
#   ./install.sh [--local] [--version vX.Y.Z] [--no-shortcuts] [--uninstall [--purge]]
set -euo pipefail

REPO="Reneromero08/Emocon"
ASSET="emocon-linux-x86_64.tar.gz"
APP_DIR="${EMOCON_APP_DIR:-$HOME/.local/share/emocon-app}"
BIN_DIR="$HOME/.local/bin"
DESK_FILE="$HOME/.local/share/applications/emocon.desktop"
ICON_FILE="$HOME/.local/share/icons/hicolor/scalable/apps/emocon.svg"
EXT_DIR="$HOME/.local/share/gnome-shell/extensions/emocon-bridge@emocon"

VERSION=""
FORCE_LOCAL=0
NO_SHORTCUTS=0
DO_UNINSTALL=0
DO_PURGE=0

if [ -t 1 ] && [ -z "${NO_COLOR:-}" ]; then
    BOLD=$'\033[1m'
    RED=$'\033[38;2;200;30;50m'
    GREEN=$'\033[32m'
    YELLOW=$'\033[33m'
    DIM=$'\033[2m'
    RESET=$'\033[0m'
else
    BOLD="" RED="" GREEN="" YELLOW="" DIM="" RESET=""
fi

info()  { printf '%s[emocon]%s %s\n' "${RED}${BOLD}" "${RESET}" "$*"; }
ok()    { printf '%s[  ok  ]%s %s\n' "${GREEN}${BOLD}" "${RESET}" "$*"; }
warn()  { printf '%s[ warn ]%s %s\n' "${YELLOW}${BOLD}" "${RESET}" "$*" >&2; }
die()   { printf '%s[ fail ]%s %s\n' "${RED}${BOLD}" "${RESET}" "$*" >&2; exit 1; }

usage() {
    cat <<'EOF'
Emocon Linux Installer

Usage:
  curl -fsSL https://raw.githubusercontent.com/Reneromero08/Emocon/main/install.sh | bash
  ./install.sh [OPTIONS]

Options:
  --version <tag>   Install a specific release tag (e.g. v2.1.2; default: latest)
  --local           Install from the local directory (auto-detected inside a tarball/repo)
  --no-shortcuts    Skip desktop launcher, GNOME Super+./Super+V, and Shell bridge setup
  --uninstall       Remove Emocon binaries, launcher, shortcuts, and GNOME bridge (keeps Snips/GIFs)
  --purge           With --uninstall, also delete ~/.config/emocon, ~/.cache/emocon, and saved GIFs
  -h, --help        Show this help
EOF
}

while [ "$#" -gt 0 ]; do
    case "$1" in
        --version)
            [ "$#" -ge 2 ] || die "--version requires a tag (e.g. v2.1.2)"
            VERSION="$2"
            shift 2
            ;;
        --local)        FORCE_LOCAL=1; shift ;;
        --no-shortcuts) NO_SHORTCUTS=1; shift ;;
        --uninstall)    DO_UNINSTALL=1; shift ;;
        --purge)        DO_PURGE=1; shift ;;
        -h|--help)      usage; exit 0 ;;
        *)              die "Unknown option: $1 (try --help)" ;;
    esac
done

detect_pkg_hint() {
    if command -v apt-get >/dev/null 2>&1; then
        printf '%s' "sudo apt update && sudo apt install -y libgtk-4-1 libadwaita-1-0 libibus-1.0-5 libsoup-3.0-0 libx11-6 fonts-noto-color-emoji"
    elif command -v dnf >/dev/null 2>&1; then
        printf '%s' "sudo dnf install -y gtk4 libadwaita ibus-libs libsoup3 libX11 google-noto-emoji-color-fonts"
    elif command -v pacman >/dev/null 2>&1; then
        printf '%s' "sudo pacman -S --needed gtk4 libadwaita libibus libsoup3 libx11 noto-fonts-emoji"
    elif command -v zypper >/dev/null 2>&1; then
        printf '%s' "sudo zypper install -y libgtk-4-1 libadwaita-1-0 libibus-1_0-5 libsoup-3_0-0 libX11-6 google-noto-coloremoji-fonts"
    else
        printf '%s' "Install GTK4 (>= 4.10), libadwaita, libibus, libsoup-3.0, libX11, and Noto Color Emoji via your package manager"
    fi
}

stop_running_emocon() {
    if [ -n "${EMOCON_NO_KILL:-}" ]; then
        return 0
    fi
    if ! command -v pgrep >/dev/null 2>&1 || ! command -v pkill >/dev/null 2>&1; then
        return 0
    fi
    local uid
    uid="$(id -u)"
    if pgrep -u "$uid" -x emocon-blood >/dev/null 2>&1; then
        info "Stopping running Emocon process..."
        pkill -TERM -u "$uid" -x emocon-blood >/dev/null 2>&1 || true
        local tries=0
        while [ "$tries" -lt 25 ]; do
            pgrep -u "$uid" -x emocon-blood >/dev/null 2>&1 || break
            sleep 0.1
            tries=$((tries + 1))
        done
        if pgrep -u "$uid" -x emocon-blood >/dev/null 2>&1; then
            pkill -KILL -u "$uid" -x emocon-blood >/dev/null 2>&1 || true
            local ktries=0
            while [ "$ktries" -lt 10 ]; do
                pgrep -u "$uid" -x emocon-blood >/dev/null 2>&1 || break
                sleep 0.05
                ktries=$((ktries + 1))
            done
        fi
    fi
}

do_uninstall() {
    info "Uninstalling Emocon..."
    stop_running_emocon
    if [ -x "$APP_DIR/emocon-blood" ] && [ -z "${EMOCON_NO_GSETTINGS:-}" ]; then
        "$APP_DIR/emocon-blood" --uninstall-user || "$APP_DIR/emocon-blood" --uninstall-shortcuts || true
    fi
    if command -v gnome-extensions >/dev/null 2>&1 && [ -z "${EMOCON_NO_GSETTINGS:-}" ]; then
        gnome-extensions disable emocon-bridge@emocon >/dev/null 2>&1 || true
    fi
    rm -rf "$APP_DIR" "$EXT_DIR"
    rm -f "$BIN_DIR/emocon" "$BIN_DIR/emocon-toggle" "$DESK_FILE" "$ICON_FILE"

    local cfg_dir="${XDG_CONFIG_HOME:-$HOME/.config}/emocon"
    local cache_dir="${XDG_CACHE_HOME:-$HOME/.cache}/emocon"
    local data_dir="${XDG_DATA_HOME:-$HOME/.local/share}/emocon"
    if [ "$DO_PURGE" -eq 1 ]; then
        rm -rf "$cfg_dir" "$cache_dir" "$data_dir"
        ok "Emocon uninstalled and user data purged (${cfg_dir}, ${cache_dir}, ${data_dir})."
    else
        ok "Emocon uninstalled (your Snips & GIF Vault in ${cfg_dir} and ${data_dir}/gifs were kept; pass --purge to remove them)."
    fi
    exit 0
}

if [ "$DO_UNINSTALL" -eq 1 ]; then
    do_uninstall
fi

OS="$(uname -s)"
ARCH="$(uname -m)"
if [ "$OS" != "Linux" ]; then
    die "This installer is for Linux. Download prebuilt Windows/macOS archives at: https://github.com/${REPO}/releases/latest"
fi
if [ "$ARCH" != "x86_64" ]; then
    die "Prebuilt Linux binaries currently target x86_64 (detected: ${ARCH}). Build from source: https://github.com/${REPO}#build-from-source"
fi

SCRIPT_DIR=""
if [ -n "${BASH_SOURCE[0]:-}" ] && [ -f "${BASH_SOURCE[0]}" ]; then
    SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
fi

LOCAL_SRC=""
if [ "$FORCE_LOCAL" -eq 1 ]; then
    if [ -f "./emocon-blood" ] && [ -f "./data/emoji.json" ] && [ -f "./assets/style.css" ]; then
        LOCAL_SRC="$(pwd)"
    elif [ -n "$SCRIPT_DIR" ] && [ -f "$SCRIPT_DIR/emocon-blood" ] && [ -f "$SCRIPT_DIR/data/emoji.json" ] && [ -f "$SCRIPT_DIR/assets/style.css" ]; then
        LOCAL_SRC="$SCRIPT_DIR"
    else
        die "--local requested, but emocon-blood, data/emoji.json, and assets/style.css were not found in the current directory."
    fi
elif [ -z "$VERSION" ] && [ -n "$SCRIPT_DIR" ] && [ -f "$SCRIPT_DIR/emocon-blood" ] && [ -f "$SCRIPT_DIR/data/emoji.json" ] && [ -f "$SCRIPT_DIR/assets/style.css" ]; then
    LOCAL_SRC="$SCRIPT_DIR"
fi

TMP_DIR="$(mktemp -d "${TMPDIR:-/tmp}/emocon-install.XXXXXX")"
STAGE_DIR=""
cleanup() {
    rm -rf "$TMP_DIR"
    if [ -n "$STAGE_DIR" ] && [ -d "$STAGE_DIR" ]; then
        rm -rf "$STAGE_DIR"
    fi
}
trap cleanup EXIT

SRC_ROOT=""
if [ -n "$LOCAL_SRC" ]; then
    info "Installing Emocon from local directory: ${LOCAL_SRC}"
    SRC_ROOT="$LOCAL_SRC"
else
    command -v curl >/dev/null 2>&1 || die "'curl' is required to download Emocon."
    command -v tar >/dev/null 2>&1 || die "'tar' is required to extract Emocon."
    command -v sha256sum >/dev/null 2>&1 || die "'sha256sum' is required to verify the download."

    if [ -n "$VERSION" ]; then
        BASE_URL="https://github.com/${REPO}/releases/download/${VERSION}"
        info "Downloading Emocon ${VERSION} (${ASSET})..."
    else
        BASE_URL="https://github.com/${REPO}/releases/latest/download"
        info "Downloading latest Emocon release (${ASSET})..."
    fi

    curl -fsSL "${BASE_URL}/${ASSET}" -o "$TMP_DIR/${ASSET}" \
        || die "Failed to download ${BASE_URL}/${ASSET}. Check the version tag or your network connection."
    curl -fsSL "${BASE_URL}/SHA256SUMS.txt" -o "$TMP_DIR/SHA256SUMS.txt" \
        || die "Failed to download SHA256SUMS.txt for verification."

    EXPECTED_LINE="$(grep -E "[[:space:]]${ASSET}$" "$TMP_DIR/SHA256SUMS.txt" | head -n1 || true)"
    [ -n "$EXPECTED_LINE" ] || die "SHA256SUMS.txt did not contain an entry for ${ASSET}."
    (cd "$TMP_DIR" && printf '%s\n' "$EXPECTED_LINE" | sha256sum -c - >/dev/null) \
        || die "SHA-256 verification failed for ${ASSET}!"
    ok "SHA-256 checksum verified."

    tar -xzf "$TMP_DIR/${ASSET}" -C "$TMP_DIR"
    if [ -f "$TMP_DIR/emocon/emocon-blood" ]; then
        SRC_ROOT="$TMP_DIR/emocon"
    elif [ -f "$TMP_DIR/emocon-blood" ]; then
        SRC_ROOT="$TMP_DIR"
    else
        die "Unexpected archive layout: emocon-blood not found."
    fi
fi

# Preflight shared library & GLIBC check before touching user files
STAGE_BIN="$SRC_ROOT/emocon-blood"
[ -f "$STAGE_BIN" ] || die "Missing binary: $STAGE_BIN"
chmod 0755 "$STAGE_BIN" 2>/dev/null || true

if command -v ldd >/dev/null 2>&1; then
    LDD_OUT="$(ldd "$STAGE_BIN" 2>&1 || true)"
    if printf '%s\n' "$LDD_OUT" | grep -qE "GLIBC_.*not found"; then
        warn "Your system's GLIBC is older than the prebuilt Emocon release binary (built for Ubuntu 24.04+ / Fedora 39+ / Arch / Mint 22+ / Debian 13+):"
        printf '%s\n' "$LDD_OUT" | grep -E "GLIBC_.*not found" >&2 || true
        die "Build from source on older LTS distros: https://github.com/${REPO}#build-from-source"
    fi
    MISSING_LIBS="$(printf '%s\n' "$LDD_OUT" | grep "not found" || true)"
    if [ -n "$MISSING_LIBS" ]; then
        warn "Missing runtime shared libraries:"
        printf '%s\n' "$MISSING_LIBS" >&2
        printf '\nInstall runtime dependencies with:\n  %s%s%s\n\n' "${BOLD}" "$(detect_pkg_hint)" "${RESET}" >&2
        die "Install the missing runtime libraries above, then re-run this installer."
    fi
fi

if command -v fc-list >/dev/null 2>&1; then
    FC_FAMILIES="$(fc-list : family 2>/dev/null || true)"
    if ! printf '%s\n' "$FC_FAMILIES" | grep -qi "Noto Color Emoji"; then
        warn "Noto Color Emoji font was not detected — install it for full Emoji 17.0 rendering:"
        printf '  %s%s%s\n' "${DIM}" "$(detect_pkg_hint)" "${RESET}" >&2
    fi
fi

# Atomic same-filesystem install into ~/.local/share/emocon-app
mkdir -p "$(dirname "$APP_DIR")" "$BIN_DIR"
STAGE_DIR="$(mktemp -d "$(dirname "$APP_DIR")/.emocon-stage.XXXXXX")"
cp "$SRC_ROOT/emocon-blood" "$STAGE_DIR/emocon-blood"
chmod 0755 "$STAGE_DIR/emocon-blood"
cp -R "$SRC_ROOT/assets" "$STAGE_DIR/assets"
cp -R "$SRC_ROOT/data" "$STAGE_DIR/data"
if [ -d "$SRC_ROOT/gnome-extension" ]; then
    cp -R "$SRC_ROOT/gnome-extension" "$STAGE_DIR/gnome-extension"
fi
for doc in README.md DESIGN.md LICENSE; do
    if [ -f "$SRC_ROOT/$doc" ]; then
        cp "$SRC_ROOT/$doc" "$STAGE_DIR/$doc"
    fi
done
if [ -f "$SRC_ROOT/install.sh" ]; then
    cp "$SRC_ROOT/install.sh" "$STAGE_DIR/install.sh"
    chmod 0755 "$STAGE_DIR/install.sh"
elif [ -n "$SCRIPT_DIR" ] && [ -f "$SCRIPT_DIR/install.sh" ]; then
    cp "$SCRIPT_DIR/install.sh" "$STAGE_DIR/install.sh"
    chmod 0755 "$STAGE_DIR/install.sh"
fi

OLD_DIR="${APP_DIR}.old.$$"
if [ -d "$APP_DIR" ]; then
    mv "$APP_DIR" "$OLD_DIR"
fi
if mv "$STAGE_DIR" "$APP_DIR"; then
    rm -rf "$OLD_DIR"
else
    if [ -d "$OLD_DIR" ]; then
        mv "$OLD_DIR" "$APP_DIR" || true
    fi
    die "Failed to move staged install into $APP_DIR"
fi

ln -sf "$APP_DIR/emocon-blood" "$BIN_DIR/emocon"
INSTALLED_VER="$("$APP_DIR/emocon-blood" --version 2>/dev/null || printf 'Emocon')"
ok "Installed ${INSTALLED_VER} to ${APP_DIR}"

if [ "$NO_SHORTCUTS" -eq 0 ]; then
    if [ -n "${EMOCON_NO_GSETTINGS:-}" ]; then
        # Still create emocon-toggle & .desktop entry in hermetic test runs without touching gsettings
        "$APP_DIR/emocon-blood" --setup | sed 's/^/  /' || true
    else
        "$APP_DIR/emocon-blood" --setup | sed 's/^/  /' || warn "Could not finish automatic desktop shortcut setup; configure it inside Emocon -> Settings -> System."
    fi
    command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database "$HOME/.local/share/applications" >/dev/null 2>&1 || true
    command -v gtk-update-icon-cache >/dev/null 2>&1 && gtk-update-icon-cache -q -t "$HOME/.local/share/icons/hicolor" >/dev/null 2>&1 || true
fi

# Tailored desktop environment tips
DE_LC="$(printf '%s %s' "${XDG_CURRENT_DESKTOP:-}" "${DESKTOP_SESSION:-}" | tr '[:upper:]' '[:lower:]')"
printf '\n%sReady to use!%s\n' "${BOLD}" "${RESET}"
if [ "$NO_SHORTCUTS" -eq 1 ]; then
    printf '  • Run %s%s/emocon%s to launch Emocon\n' "${BOLD}" "$BIN_DIR" "${RESET}"
    printf '  • Enable desktop launcher, shortcuts & GNOME bridge anytime with: %s%s/emocon --setup%s\n' "${BOLD}" "$BIN_DIR" "${RESET}"
elif printf '%s' "$DE_LC" | grep -Eq 'gnome|ubuntu'; then
    printf '  • Press %sSuper+.%s (or %sSuper+;%s) for Emoji / Kaomoji / Symbols / GIFs\n' "${BOLD}" "${RESET}" "${BOLD}" "${RESET}"
    printf '  • Press %sSuper+V%s to jump straight to Snips & Clipboard\n' "${BOLD}" "${RESET}"
    if [ "${XDG_SESSION_TYPE:-}" = "wayland" ] && [ "$NO_SHORTCUTS" -eq 0 ] && [ -z "${EMOCON_NO_GSETTINGS:-}" ]; then
        BRIDGE_ACTIVE=0
        if command -v gdbus >/dev/null 2>&1; then
            if gdbus introspect --session --dest io.github.reneromero08.Emocon.Bridge --object-path /io/github/reneromero08/Emocon/Bridge >/dev/null 2>&1; then
                BRIDGE_ACTIVE=1
            fi
        fi
        if [ "$BRIDGE_ACTIVE" -eq 0 ]; then
            printf '  • %sGNOME Wayland one-time tip:%s log out and back in once so GNOME Shell loads the <3ms bridge extension (Emocon works immediately via IBus in the meantime).\n' "${YELLOW}${BOLD}" "${RESET}"
        fi
    fi
else
    printf '  • Run %semocon%s from your app menu or terminal\n' "${BOLD}" "${RESET}"
    printf '  • Bind these two commands in your desktop shortcut settings (KDE / Hyprland / Sway / XFCE):\n'
    printf '      %s%s/emocon-toggle%s           (toggle Emocon, e.g. Super+.)\n' "${BOLD}" "$BIN_DIR" "${RESET}"
    printf '      %s%s/emocon-toggle --snips%s   (open Snips & Clipboard, e.g. Super+V)\n' "${BOLD}" "$BIN_DIR" "${RESET}"
fi

case ":${PATH}:" in
    *":${BIN_DIR}:"*) ;;
    *)
        printf '  • %sNote:%s %s is not in your shell PATH (shortcuts & app launcher still work; add %sexport PATH="$HOME/.local/bin:$PATH"%s to run %semocon%s from a terminal).\n' \
            "${DIM}" "${RESET}" "$BIN_DIR" "${BOLD}" "${RESET}" "${BOLD}" "${RESET}"
        ;;
esac

if pgrep -u "$(id -u)" -x emocon-blood >/dev/null 2>&1; then
    printf '  • %sTip:%s Emocon is currently running — press %sCtrl+Q%s in Emocon once to load the new version.\n' "${YELLOW}${BOLD}" "${RESET}" "${BOLD}" "${RESET}"
fi
if [ -x "$APP_DIR/install.sh" ]; then
    printf '  • Uninstall anytime: %s%s/install.sh --uninstall%s\n' "${DIM}" "$APP_DIR" "${RESET}"
else
    printf '  • Uninstall anytime: %scurl -fsSL https://raw.githubusercontent.com/%s/main/install.sh | bash -s -- --uninstall%s\n' "${DIM}" "$REPO" "${RESET}"
fi
