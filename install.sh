#!/usr/bin/env bash
# Emocon Linux Installer — zero sudo, SHA-256 verified, atomic versioned swap, manifest-guarded uninstall.
# Usage:
#   curl -fsSL https://raw.githubusercontent.com/Reneromero08/Emocon/main/install.sh | bash
#   ./install.sh [--local] [--version vX.Y.Z] [--no-shortcuts] [--uninstall [--purge]]
set -euo pipefail

# Script-level globals for EXIT cleanup (must outlive main() local scope under set -u).
_EMOCON_TMP_DIR=""
_EMOCON_CAND_DIR=""
_EMOCON_LOCK_DIR=""
_EMOCON_APP_DIR=""
_EMOCON_CREATED_APP_DIR=0

_emocon_cleanup() {
    if [ -n "${_EMOCON_TMP_DIR:-}" ] && [ -d "${_EMOCON_TMP_DIR}" ]; then
        rm -rf "${_EMOCON_TMP_DIR}"
    fi
    if [ -n "${_EMOCON_CAND_DIR:-}" ] && [ -d "${_EMOCON_CAND_DIR}" ]; then
        rm -rf "${_EMOCON_CAND_DIR}"
    fi
    if [ -n "${_EMOCON_LOCK_DIR:-}" ] && [ -d "${_EMOCON_LOCK_DIR}" ]; then
        rmdir "${_EMOCON_LOCK_DIR}" 2>/dev/null || true
    fi
    # If activation did not complete on a fresh/empty APP_DIR, remove the empty staging
    # folders so a subsequent retry is not blocked by the unrecognized-directory guard.
    if [ -n "${_EMOCON_APP_DIR:-}" ] && [ ! -e "${_EMOCON_APP_DIR}/install.json" ] && [ ! -L "${_EMOCON_APP_DIR}/current" ]; then
        rmdir "${_EMOCON_APP_DIR}/versions" 2>/dev/null || true
        if [ "${_EMOCON_CREATED_APP_DIR:-0}" -eq 1 ]; then
            rmdir "${_EMOCON_APP_DIR}" 2>/dev/null || true
        fi
    fi
}

# Wrap entire execution in main() so a truncated curl|bash download never executes partially.
main() {
    local REPO="Reneromero08/Emocon"
    local ASSET="emocon-linux-x86_64.tar.gz"
    local EXPLICIT_APP_DIR="${EMOCON_APP_DIR:-}"

    local XDG_CFG_ROOT="$HOME/.config"
    if [ -n "${XDG_CONFIG_HOME:-}" ] && [[ "${XDG_CONFIG_HOME}" = /* ]]; then
        XDG_CFG_ROOT="${XDG_CONFIG_HOME}"
    fi
    local XDG_CACHE_ROOT="$HOME/.cache"
    if [ -n "${XDG_CACHE_HOME:-}" ] && [[ "${XDG_CACHE_HOME}" = /* ]]; then
        XDG_CACHE_ROOT="${XDG_CACHE_HOME}"
    fi
    local XDG_DATA_ROOT="$HOME/.local/share"
    if [ -n "${XDG_DATA_HOME:-}" ] && [[ "${XDG_DATA_HOME}" = /* ]]; then
        XDG_DATA_ROOT="${XDG_DATA_HOME}"
    fi

    local SCRIPT_DIR=""
    if [ -n "${BASH_SOURCE[0]:-}" ] && [ -f "${BASH_SOURCE[0]}" ]; then
        SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
    fi

    local APP_DIR="${EXPLICIT_APP_DIR:-${XDG_DATA_ROOT}/emocon-app}"
    local BIN_DIR="$HOME/.local/bin"

    local VERSION=""
    local FORCE_LOCAL=0
    local NO_SHORTCUTS=0
    local DO_UNINSTALL=0
    local DO_PURGE=0

    local BOLD="" RED="" GREEN="" YELLOW="" DIM="" RESET=""
    if [ -t 1 ] && [ -z "${NO_COLOR:-}" ]; then
        BOLD=$'\033[1m'
        RED=$'\033[38;2;200;30;50m'
        GREEN=$'\033[32m'
        YELLOW=$'\033[33m'
        DIM=$'\033[2m'
        RESET=$'\033[0m'
    fi

    info() { printf '%s[emocon]%s %s\n' "${RED}${BOLD}" "${RESET}" "$*"; }
    ok()   { printf '%s[  ok  ]%s %s\n' "${GREEN}${BOLD}" "${RESET}" "$*"; }
    warn() { printf '%s[ warn ]%s %s\n' "${YELLOW}${BOLD}" "${RESET}" "$*" >&2; }
    die()  { printf '%s[ fail ]%s %s\n' "${RED}${BOLD}" "${RESET}" "$*" >&2; exit 1; }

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
  --uninstall       Stop Emocon and remove app, launcher, shortcuts & GNOME bridge (keeps Snips/GIFs)
  --purge           With --uninstall, also delete Emocon config, cache, and GIF/snippet data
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

    is_gnome_desktop() {
        local cur_lc sess_lc tok
        local -a toks=()
        cur_lc="$(printf '%s' "${XDG_CURRENT_DESKTOP:-}" | tr '[:upper:]' '[:lower:]')"
        if [ -n "$cur_lc" ]; then
            IFS=':' read -r -a toks <<< "$cur_lc"
            for tok in "${toks[@]}"; do
                if [ "$tok" = "gnome" ]; then
                    return 0
                fi
            done
        fi
        sess_lc="$(printf '%s' "${DESKTOP_SESSION:-}" | tr '[:upper:]' '[:lower:]')"
        case "$sess_lc" in
            gnome|gnome-wayland|gnome-xorg|ubuntu|ubuntu-wayland|ubuntu-xorg) return 0 ;;
        esac
        return 1
    }

    validate_app_dir() {
        local raw="$1"
        [ -n "$raw" ] || die "APP_DIR must not be empty."
        [[ "$raw" = /* ]] || die "EMOCON_APP_DIR must be an absolute path (got: '$raw')."
        # Reject trailing slashes (except root) and parent-traversal segments
        case "$raw" in
            */..|*/../*|*/.|*/./*) die "EMOCON_APP_DIR must not contain relative path segments: '$raw'" ;;
        esac
        local trimmed="${raw%/}"
        [ -n "$trimmed" ] || die "Refusing unsafe APP_DIR: '/'"
        if [ -L "$trimmed" ]; then
            die "Refusing symlink destination for EMOCON_APP_DIR: '$trimmed'"
        fi
        local home_norm="${HOME%/}"
        local xdg_data_norm="${XDG_DATA_ROOT%/}"
        case "$trimmed" in
            /|"$home_norm"|"$home_norm/.local"|"$home_norm/.local/share"|"$xdg_data_norm"|/usr|/usr/local|/bin|/sbin|/etc|/tmp|/var|/opt|/home)
                die "Refusing unsafe shared/system directory as EMOCON_APP_DIR: '$trimmed'"
                ;;
        esac
        APP_DIR="$trimmed"
    }

    is_owned_emocon_dir() {
        local d="$1"
        if [ -f "$d/install.json" ] && grep -q '"app":"emocon"' "$d/install.json" 2>/dev/null; then
            return 0
        fi
        # Legacy v2.1.x portable layout without install.json
        if [ -f "$d/emocon-blood" ] && [ -f "$d/assets/emocon.svg" ] && [ -f "$d/data/emoji.json" ]; then
            return 0
        fi
        return 1
    }

    detect_pkg_hint() {
        if [ -f /etc/NIXOS ]; then
            printf '%s' "On NixOS, enable programs.nix-ld (with gtk4, libadwaita, ibus, libsoup_3, libX11) or build from source"
        elif [ -f /run/ostree-booted ]; then
            printf '%s' "On immutable Fedora/Silverblue, install missing runtime libs in a toolbox or via: rpm-ostree install gtk4 libadwaita ibus-libs libsoup3 google-noto-emoji-color-fonts"
        elif command -v apt-get >/dev/null 2>&1; then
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

    find_installed_bin() {
        local d="$1"
        if [ -x "$d/current/emocon-blood" ]; then
            printf '%s' "$d/current/emocon-blood"
        elif [ -x "$d/emocon-blood" ]; then
            printf '%s' "$d/emocon-blood"
        fi
    }

    stop_installed_emocon() {
        local d="$1"
        if [ -n "${EMOCON_NO_KILL:-}" ]; then
            return 0
        fi
        local bin_p
        bin_p="$(find_installed_bin "$d")"
        if [ -n "$bin_p" ]; then
            "$bin_p" --quit >/dev/null 2>&1 || true
        fi
        if ! command -v pgrep >/dev/null 2>&1; then
            return 0
        fi
        local uid pid exe_t d_canon
        uid="$(id -u)"
        d_canon="$(readlink -f "$d" 2>/dev/null || printf '%s' "$d")"
        local -a pids=()
        while IFS= read -r pid; do
            [ -n "$pid" ] || continue
            exe_t="$(readlink -f "/proc/$pid/exe" 2>/dev/null || true)"
            if [ -n "$exe_t" ] && [[ "$exe_t" == "$d_canon/"* ]]; then
                pids+=("$pid")
            fi
        done < <(pgrep -u "$uid" -x emocon-blood 2>/dev/null || true)

        if [ "${#pids[@]}" -eq 0 ]; then
            return 0
        fi
        info "Stopping running Emocon process..."
        kill -TERM "${pids[@]}" 2>/dev/null || true
        local tries=0 still=1
        while [ "$tries" -lt 25 ]; do
            still=0
            for pid in "${pids[@]}"; do
                if kill -0 "$pid" 2>/dev/null; then
                    still=1
                    break
                fi
            done
            [ "$still" -eq 0 ] && return 0
            sleep 0.1
            tries=$((tries + 1))
        done
        kill -KILL "${pids[@]}" 2>/dev/null || true
        sleep 0.15
        for pid in "${pids[@]}"; do
            if kill -0 "$pid" 2>/dev/null; then
                return 1
            fi
        done
        return 0
    }

    do_uninstall() {
        # If invoked from an installed copy without explicit EMOCON_APP_DIR, target that installation!
        if [ -z "$EXPLICIT_APP_DIR" ] && [ -n "$SCRIPT_DIR" ] && [ -f "$SCRIPT_DIR/install.json" ] && grep -q '"app":"emocon"' "$SCRIPT_DIR/install.json" 2>/dev/null; then
            APP_DIR="$SCRIPT_DIR"
        fi
        validate_app_dir "$APP_DIR"
        info "Uninstalling Emocon (${APP_DIR})..."

        if [ -d "$APP_DIR" ] && ! is_owned_emocon_dir "$APP_DIR"; then
            die "Refusing to remove '$APP_DIR': directory does not appear to be an Emocon installation (missing install.json)."
        fi

        if ! stop_installed_emocon "$APP_DIR"; then
            if [ "$DO_PURGE" -eq 1 ]; then
                die "Could not stop running Emocon process; refusing to --purge active user data. Quit Emocon with Ctrl+Q and retry."
            fi
            warn "Running Emocon process did not exit cleanly; press Ctrl+Q in Emocon."
        fi

        local bin_p
        bin_p="$(find_installed_bin "$APP_DIR")"
        if [ -n "$bin_p" ]; then
            "$bin_p" --uninstall-user || warn "Could not remove some desktop integration entries."
        fi

        if [ -L "$BIN_DIR/emocon" ]; then
            local link_t
            link_t="$(readlink "$BIN_DIR/emocon" 2>/dev/null || true)"
            if [[ "$link_t" == "$APP_DIR/"* ]]; then
                rm -f "$BIN_DIR/emocon"
            fi
        fi

        if [ -d "$APP_DIR" ]; then
            rm -rf "$APP_DIR"
        fi

        local cfg_dir="${XDG_CFG_ROOT}/emocon"
        local cache_dir="${XDG_CACHE_ROOT}/emocon"
        local data_dir="${XDG_DATA_ROOT}/emocon"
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

    validate_app_dir "$APP_DIR"

    local OS ARCH
    OS="$(uname -s)"
    ARCH="$(uname -m)"
    if [ "$OS" != "Linux" ]; then
        die "This installer is for Linux. Download prebuilt Windows/macOS archives at: https://github.com/${REPO}/releases/latest"
    fi
    if [ "$ARCH" != "x86_64" ]; then
        die "Prebuilt Linux binaries currently target x86_64 (detected: ${ARCH}). Build from source: https://github.com/${REPO}#build-from-source-development"
    fi

    # Refuse to overwrite an unrelated non-empty directory
    if [ -d "$APP_DIR" ]; then
        if [ -n "$(ls -A "$APP_DIR" 2>/dev/null || true)" ] && ! is_owned_emocon_dir "$APP_DIR"; then
            die "Refusing to install into non-empty unrecognized directory '$APP_DIR'. Choose a dedicated EMOCON_APP_DIR."
        fi
    fi

    local LOCAL_SRC=""
    if [ "$FORCE_LOCAL" -eq 1 ]; then
        if [ -f "./emocon-blood" ] && [ -f "./data/emoji.json" ] && [ -f "./data/windows_panels.json" ] && [ -f "./assets/style.css" ]; then
            LOCAL_SRC="$(pwd -P)"
        elif [ -n "$SCRIPT_DIR" ] && [ -f "$SCRIPT_DIR/emocon-blood" ] && [ -f "$SCRIPT_DIR/data/emoji.json" ] && [ -f "$SCRIPT_DIR/data/windows_panels.json" ] && [ -f "$SCRIPT_DIR/assets/style.css" ]; then
            LOCAL_SRC="$SCRIPT_DIR"
        else
            die "--local requested, but emocon-blood, data/emoji.json, data/windows_panels.json, and assets/style.css were not found (run 'make build-data' first in a fresh checkout)."
        fi
    elif [ -z "$VERSION" ] && [ -n "$SCRIPT_DIR" ] && [ -f "$SCRIPT_DIR/emocon-blood" ] && [ -f "$SCRIPT_DIR/data/emoji.json" ] && [ -f "$SCRIPT_DIR/data/windows_panels.json" ] && [ -f "$SCRIPT_DIR/assets/style.css" ]; then
        LOCAL_SRC="$SCRIPT_DIR"
    fi

    _EMOCON_TMP_DIR="$(mktemp -d "${TMPDIR:-/tmp}/emocon-install.XXXXXX")"
    _EMOCON_CAND_DIR=""
    _EMOCON_LOCK_DIR=""
    local TMP_DIR="$_EMOCON_TMP_DIR"
    trap _emocon_cleanup EXIT

    local SRC_ROOT="" RESOLVED_TAG="local"
    if [ -n "$LOCAL_SRC" ]; then
        info "Installing Emocon from local directory: ${LOCAL_SRC}"
        SRC_ROOT="$LOCAL_SRC"
    else
        command -v curl >/dev/null 2>&1 || die "'curl' is required to download Emocon."
        command -v tar >/dev/null 2>&1 || die "'tar' is required to extract Emocon."
        command -v sha256sum >/dev/null 2>&1 || die "'sha256sum' is required to verify the download."

        if [ -n "$VERSION" ]; then
            RESOLVED_TAG="$VERSION"
        else
            # Resolve latest tag ONCE so archive & SHA256SUMS.txt can never straddle two releases
            local eff_url
            eff_url="$(curl -fsSL -o /dev/null -w '%{url_effective}' "https://github.com/${REPO}/releases/latest")" \
                || die "Failed to resolve latest release tag from GitHub."
            RESOLVED_TAG="${eff_url##*/}"
            [ -n "$RESOLVED_TAG" ] && [ "$RESOLVED_TAG" != "latest" ] \
                || die "Could not determine latest release tag from URL: ${eff_url}"
        fi

        local BASE_URL="https://github.com/${REPO}/releases/download/${RESOLVED_TAG}"
        info "Downloading Emocon ${RESOLVED_TAG} (${ASSET})..."

        curl -fsSL "${BASE_URL}/${ASSET}" -o "$TMP_DIR/${ASSET}" \
            || die "Failed to download ${BASE_URL}/${ASSET}. Check the version tag or your network connection."
        curl -fsSL "${BASE_URL}/SHA256SUMS.txt" -o "$TMP_DIR/SHA256SUMS.txt" \
            || die "Failed to download SHA256SUMS.txt for verification."

        # Strict basename & 64-hex digest match (no regex dot wildcard, no duplicate ambiguity)
        local EXPECTED_HASH="" MATCH_COUNT=0 h f base_f
        while read -r h f; do
            [ -n "${h:-}" ] && [ -n "${f:-}" ] || continue
            f="${f#\*}"
            base_f="$(basename "$f")"
            if [ "$base_f" = "$ASSET" ]; then
                MATCH_COUNT=$((MATCH_COUNT + 1))
                EXPECTED_HASH="$h"
            fi
        done < "$TMP_DIR/SHA256SUMS.txt"

        [ "$MATCH_COUNT" -eq 1 ] || die "SHA256SUMS.txt had ${MATCH_COUNT} entries for ${ASSET} (expected exactly 1)."
        [[ "$EXPECTED_HASH" =~ ^[0-9a-fA-F]{64}$ ]] || die "Invalid SHA-256 format in SHA256SUMS.txt: ${EXPECTED_HASH}"

        local ACTUAL_HASH
        ACTUAL_HASH="$(sha256sum "$TMP_DIR/${ASSET}" | awk '{print $1}')"
        if [ "${ACTUAL_HASH,,}" != "${EXPECTED_HASH,,}" ]; then
            die "SHA-256 verification failed for ${ASSET}! Expected ${EXPECTED_HASH}, got ${ACTUAL_HASH}."
        fi
        ok "SHA-256 checksum verified (${RESOLVED_TAG})."

        tar -xzf "$TMP_DIR/${ASSET}" -C "$TMP_DIR"
        if [ -f "$TMP_DIR/emocon/emocon-blood" ]; then
            SRC_ROOT="$TMP_DIR/emocon"
        elif [ -f "$TMP_DIR/emocon-blood" ]; then
            SRC_ROOT="$TMP_DIR"
        else
            die "Unexpected archive layout: emocon-blood not found."
        fi
    fi

    # Preflight shared library & GLIBC diagnostics (LC_ALL=C for non-English locales)
    local STAGE_BIN="$SRC_ROOT/emocon-blood"
    [ -f "$STAGE_BIN" ] || die "Missing binary: $STAGE_BIN"
    chmod 0755 "$STAGE_BIN" 2>/dev/null || true

    if command -v ldd >/dev/null 2>&1; then
        local LDD_OUT MISSING_LIBS
        LDD_OUT="$(LC_ALL=C ldd "$STAGE_BIN" 2>&1 || true)"
        if printf '%s\n' "$LDD_OUT" | grep -qE "GLIBC_.*not found"; then
            warn "Your system's GLIBC is older than this prebuilt Emocon binary:"
            printf '%s\n' "$LDD_OUT" | grep -E "GLIBC_.*not found" >&2 || true
            die "Build from source on older LTS distros: https://github.com/${REPO}#build-from-source-development"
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
        local FC_FAMILIES
        FC_FAMILIES="$(fc-list : family 2>/dev/null || true)"
        if ! grep -qi "Noto Color Emoji" <<< "$FC_FAMILIES"; then
            warn "Noto Color Emoji font was not detected — install it for full Emoji 17.0 rendering:"
            printf '  %s%s%s\n' "${DIM}" "$(detect_pkg_hint)" "${RESET}" >&2
        fi
    fi

    # Serialize concurrent installs on the same destination
    _EMOCON_APP_DIR="$APP_DIR"
    if [ ! -e "$APP_DIR" ]; then
        _EMOCON_CREATED_APP_DIR=1
    fi
    mkdir -p "$APP_DIR/versions" "$BIN_DIR"
    local LOCK_DIR="$APP_DIR/.install.lock"
    if ! mkdir "$LOCK_DIR" 2>/dev/null; then
        die "Another Emocon install is already in progress for '$APP_DIR' (if stale, remove '$LOCK_DIR')."
    fi
    _EMOCON_LOCK_DIR="$LOCK_DIR"

    # Stage immutable version directory on the SAME filesystem as APP_DIR
    local VER_SLUG CAND_DIR
    VER_SLUG="$(printf '%s-%s-%s' "$RESOLVED_TAG" "$(date -u +%Y%m%d%H%M%S)" "$$" | tr -cd '0-9A-Za-z._-')"
    CAND_DIR="$APP_DIR/versions/$VER_SLUG"
    _EMOCON_CAND_DIR="$CAND_DIR"
    mkdir -p "$CAND_DIR"
    cp "$SRC_ROOT/emocon-blood" "$CAND_DIR/emocon-blood"
    chmod 0755 "$CAND_DIR/emocon-blood"
    cp -R "$SRC_ROOT/assets" "$CAND_DIR/assets"
    cp -R "$SRC_ROOT/data" "$CAND_DIR/data"
    if [ -d "$SRC_ROOT/gnome-extension" ]; then
        cp -R "$SRC_ROOT/gnome-extension" "$CAND_DIR/gnome-extension"
    fi
    local doc
    for doc in README.md DESIGN.md PRIVACY.md LICENSE; do
        if [ -f "$SRC_ROOT/$doc" ]; then
            cp "$SRC_ROOT/$doc" "$CAND_DIR/$doc"
        fi
    done

    # Mandatory pre-activation candidate verification (catches broken loaders, bad GLIBC, corrupt catalogs, old releases)
    local INSTALLED_VER
    if ! INSTALLED_VER="$(LD_BIND_NOW=1 "$CAND_DIR/emocon-blood" --version 2>&1)"; then
        warn "$INSTALLED_VER"
        printf '\nRuntime dependency hint:\n  %s%s%s\n\n' "${BOLD}" "$(detect_pkg_hint)" "${RESET}" >&2
        die "The staged Emocon binary failed to start on this system. Existing installation (if any) was not modified."
    fi

    if [ "$NO_SHORTCUTS" -eq 0 ]; then
        local HELP_OUT
        HELP_OUT="$("$CAND_DIR/emocon-blood" --help 2>&1 || true)"
        if ! grep -q -- "--setup" <<< "$HELP_OUT"; then
            die "Release '${RESOLVED_TAG}' predates the '--setup' installer protocol. Re-run with '--no-shortcuts' or install a newer release."
        fi
    fi

    local TEST_HOME="$TMP_DIR/verify_home"
    mkdir -p "$TEST_HOME/cwd/data" "$TEST_HOME/cfg" "$TEST_HOME/cache"
    local SELFTEST_OUT
    if ! SELFTEST_OUT="$(cd "$TEST_HOME/cwd" && HOME="$TEST_HOME" XDG_CONFIG_HOME="$TEST_HOME/cfg" XDG_CACHE_HOME="$TEST_HOME/cache" EMOCON_SELFTEST=1 "$CAND_DIR/emocon-blood" --selftest --query laugh 2>&1)"; then
        warn "$SELFTEST_OUT"
        die "The staged Emocon catalog failed its startup self-test. Existing installation (if any) was not modified."
    fi
    if ! grep -q '"result_count":[1-9]' <<< "$SELFTEST_OUT"; then
        die "Unexpected self-test output from staged binary: $SELFTEST_OUT"
    fi

    # Atomic single-syscall symlink swap (zero gap where current/ does not exist)
    local NEXT_LINK="$APP_DIR/.current.next.$$"
    ln -sfn "versions/$VER_SLUG" "$NEXT_LINK"
    mv -Tf "$NEXT_LINK" "$APP_DIR/current"
    # Candidate is now live — do not delete it in EXIT cleanup
    _EMOCON_CAND_DIR=""

    # Copy install.sh into APP_DIR and write ownership manifest
    if [ -f "$SRC_ROOT/install.sh" ]; then
        cp "$SRC_ROOT/install.sh" "$APP_DIR/install.sh"
        chmod 0755 "$APP_DIR/install.sh"
    elif [ -n "$SCRIPT_DIR" ] && [ -f "$SCRIPT_DIR/install.sh" ]; then
        cp "$SCRIPT_DIR/install.sh" "$APP_DIR/install.sh"
        chmod 0755 "$APP_DIR/install.sh"
    fi

    printf '{"schema":1,"app":"emocon","install_mode":"portable","version":"%s","active":"%s"}\n' \
        "$(printf '%s' "$INSTALLED_VER" | tr -d '"\\')" "$VER_SLUG" > "$APP_DIR/install.json"
    _EMOCON_CREATED_APP_DIR=0

    # Remove legacy top-level files from older pre-versioned installs if present
    rm -rf "$APP_DIR/emocon-blood" "$APP_DIR/assets" "$APP_DIR/data" "$APP_DIR/gnome-extension" 2>/dev/null || true

    # Prune old versions after successful activation
    local old_v
    for old_v in "$APP_DIR/versions"/*; do
        [ -d "$old_v" ] || continue
        if [ "$(basename "$old_v")" != "$VER_SLUG" ]; then
            rm -rf "$old_v" 2>/dev/null || true
        fi
    done

    ln -sf "$APP_DIR/current/emocon-blood" "$BIN_DIR/emocon"
    ok "Installed ${INSTALLED_VER} to ${APP_DIR}"

    if [ "$NO_SHORTCUTS" -eq 0 ]; then
        if ! (cd "$APP_DIR/current" && "$APP_DIR/current/emocon-blood" --setup | sed 's/^/  /'); then
            die "Desktop integration setup failed. Run '$BIN_DIR/emocon --doctor' for details or re-run with '--no-shortcuts'."
        fi
        command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database "${XDG_DATA_ROOT}/applications" >/dev/null 2>&1 || true
        command -v gtk-update-icon-cache >/dev/null 2>&1 && gtk-update-icon-cache -q -t "${XDG_DATA_ROOT}/icons/hicolor" >/dev/null 2>&1 || true
    fi

    printf '\n%sReady to use!%s\n' "${BOLD}" "${RESET}"
    if [ "$NO_SHORTCUTS" -eq 1 ]; then
        printf '  • Run %s%s/emocon%s to launch Emocon\n' "${BOLD}" "$BIN_DIR" "${RESET}"
        printf '  • Enable desktop launcher, shortcuts & GNOME bridge anytime with: %s%s/emocon --setup%s\n' "${BOLD}" "$BIN_DIR" "${RESET}"
    elif is_gnome_desktop; then
        printf '  1. Click inside any text field\n'
        printf '  2. Press %sSuper+.%s (or %sSuper+;%s) — or %sSuper+V%s for Snips & Clipboard\n' "${BOLD}" "${RESET}" "${BOLD}" "${RESET}" "${BOLD}" "${RESET}"
        printf '  3. Type %slaugh%s and press %sEnter%s\n' "${BOLD}" "${RESET}" "${BOLD}" "${RESET}"
        if [ "${XDG_SESSION_TYPE:-}" = "wayland" ] && [ -z "${EMOCON_NO_GSETTINGS:-}" ]; then
            local DOC_JSON
            DOC_JSON="$("$APP_DIR/current/emocon-blood" --doctor --json 2>/dev/null || true)"
            if ! grep -q '"bridge_ready":true' <<< "$DOC_JSON"; then
                printf '  • %sGNOME Wayland one-time tip:%s log out and back in once so GNOME Shell activates the <3ms bridge extension (direct IBus or clipboard fallback works immediately in the meantime).\n' "${YELLOW}${BOLD}" "${RESET}"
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

    if command -v pgrep >/dev/null 2>&1 && pgrep -u "$(id -u)" -x emocon-blood >/dev/null 2>&1; then
        printf '  • %sTip:%s Emocon is currently running — run %s%s/emocon --quit%s (or press %sCtrl+Q%s in Emocon) to load the new version.\n' \
            "${YELLOW}${BOLD}" "${RESET}" "${BOLD}" "$BIN_DIR" "${RESET}" "${BOLD}" "${RESET}"
    fi
    printf '  • Check setup health anytime: %s%s/emocon --doctor%s\n' "${DIM}" "$BIN_DIR" "${RESET}"
    if [ -x "$APP_DIR/install.sh" ]; then
        printf '  • Uninstall anytime: %s%s/install.sh --uninstall%s\n' "${DIM}" "$APP_DIR" "${RESET}"
    else
        printf '  • Uninstall anytime: %scurl -fsSL https://raw.githubusercontent.com/%s/main/install.sh | bash -s -- --uninstall%s\n' "${DIM}" "$REPO" "${RESET}"
    fi
}

main "$@"
