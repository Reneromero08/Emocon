#!/usr/bin/env bash
# Emocon Linux Installer — zero sudo, SHA-256 verified, atomic versioned swap,
# transactional rollback, kernel flock serialization, and manifest-scoped uninstall.
# Usage:
#   curl -fsSL https://raw.githubusercontent.com/Reneromero08/Emocon/main/install.sh -o /tmp/emocon-install.sh && bash /tmp/emocon-install.sh
#   ./install.sh [--local] [--version vX.Y.Z] [--no-shortcuts] [--uninstall [--purge]]
set -euo pipefail

# Script-level globals for EXIT cleanup (must outlive main() local scope under set -u).
_EMOCON_TMP_DIR=""
_EMOCON_CAND_DIR=""
_EMOCON_LOCK_DIR=""
_EMOCON_APP_DIR=""
_EMOCON_CREATED_APP_DIR=0
_EMOCON_PREV_TARGET=""
_EMOCON_PREV_MANIFEST=""
_EMOCON_PREV_INSTALLER=""
_EMOCON_BIN_LINK=""
_EMOCON_PREV_BIN_TARGET=""
_EMOCON_CREATED_BIN_LINK=0
_EMOCON_ROLLBACK_SETUP=0
_EMOCON_HAD_PRE_DESKTOP=0
_EMOCON_PREV_DESKTOP_DIR=""
_EMOCON_DESKTOP_TOGGLE=""
_EMOCON_DESKTOP_ENTRY=""
_EMOCON_DESKTOP_ICON=""
_EMOCON_DESKTOP_STATE=""
_EMOCON_ROLLBACK_NEEDED=0

_emocon_restore_or_remove_file() {
    local snap="$1" dst="$2" mode="${3:-}"
    [ -n "$dst" ] || return 0
    if [ -n "$snap" ] && [ -f "$snap" ]; then
        mkdir -p "$(dirname "$dst")" 2>/dev/null || true
        cp "$snap" "$dst" 2>/dev/null || true
        if [ -n "$mode" ]; then
            chmod "$mode" "$dst" 2>/dev/null || true
        fi
    else
        rm -f "$dst" 2>/dev/null || true
    fi
}

_emocon_cleanup() {
    if [ "${_EMOCON_ROLLBACK_NEEDED:-0}" -eq 1 ] && [ -n "${_EMOCON_APP_DIR:-}" ]; then
        if [ "${_EMOCON_ROLLBACK_SETUP:-0}" -eq 1 ]; then
            if [ "${_EMOCON_HAD_PRE_DESKTOP:-0}" -eq 0 ] && [ -n "${_EMOCON_CAND_DIR:-}" ] && [ -x "${_EMOCON_CAND_DIR}/emocon-blood" ]; then
                # Revert partial desktop launcher/shortcuts written before fresh --setup failed
                "${_EMOCON_CAND_DIR}/emocon-blood" --uninstall-user >/dev/null 2>&1 || true
            elif [ -n "${_EMOCON_PREV_DESKTOP_DIR:-}" ] && [ -d "${_EMOCON_PREV_DESKTOP_DIR}" ]; then
                # If no prior GNOME integration was active before this upgrade, undo any GNOME
                # settings the failed --setup just modified BEFORE restoring pre-existing files!
                local prev_had_gnome=0
                if [ -f "${_EMOCON_PREV_DESKTOP_DIR}/integration.json" ] && grep -qE '"(bound_main_shortcuts|bound_snips_shortcut|installed_gnome_bridge)":true' "${_EMOCON_PREV_DESKTOP_DIR}/integration.json" 2>/dev/null; then
                    prev_had_gnome=1
                fi
                if [ "$prev_had_gnome" -eq 0 ] && [ -n "${_EMOCON_CAND_DIR:-}" ] && [ -x "${_EMOCON_CAND_DIR}/emocon-blood" ]; then
                    "${_EMOCON_CAND_DIR}/emocon-blood" --uninstall-user >/dev/null 2>&1 || true
                fi
                # Restore pre-existing launcher/desktop/icon/integration state snapshots on upgrade failure
                _emocon_restore_or_remove_file "${_EMOCON_PREV_DESKTOP_DIR}/emocon-toggle" "${_EMOCON_DESKTOP_TOGGLE:-}" 0755
                _emocon_restore_or_remove_file "${_EMOCON_PREV_DESKTOP_DIR}/emocon.desktop" "${_EMOCON_DESKTOP_ENTRY:-}"
                _emocon_restore_or_remove_file "${_EMOCON_PREV_DESKTOP_DIR}/emocon.svg" "${_EMOCON_DESKTOP_ICON:-}"
                _emocon_restore_or_remove_file "${_EMOCON_PREV_DESKTOP_DIR}/integration.json" "${_EMOCON_DESKTOP_STATE:-}"
            fi
        fi
        # Restore each artifact independently (so pre-versioned upgrades without `current` still restore `install.sh`!)
        if [ -n "${_EMOCON_PREV_TARGET:-}" ]; then
            local rb_link="${_EMOCON_APP_DIR}/.current.rb.$$"
            ln -sfn "${_EMOCON_PREV_TARGET}" "$rb_link" 2>/dev/null || true
            mv -Tf "$rb_link" "${_EMOCON_APP_DIR}/current" 2>/dev/null || true
        else
            rm -f "${_EMOCON_APP_DIR}/current" 2>/dev/null || true
        fi
        if [ -n "${_EMOCON_PREV_MANIFEST:-}" ] && [ -f "${_EMOCON_PREV_MANIFEST}" ]; then
            cp "${_EMOCON_PREV_MANIFEST}" "${_EMOCON_APP_DIR}/install.json" 2>/dev/null || true
        else
            rm -f "${_EMOCON_APP_DIR}/install.json" 2>/dev/null || true
        fi
        if [ -n "${_EMOCON_PREV_INSTALLER:-}" ] && [ -f "${_EMOCON_PREV_INSTALLER}" ]; then
            cp "${_EMOCON_PREV_INSTALLER}" "${_EMOCON_APP_DIR}/install.sh" 2>/dev/null || true
            chmod 0755 "${_EMOCON_APP_DIR}/install.sh" 2>/dev/null || true
        else
            rm -f "${_EMOCON_APP_DIR}/install.sh" 2>/dev/null || true
        fi
        if [ "${_EMOCON_CREATED_BIN_LINK:-0}" -eq 1 ] && [ -n "${_EMOCON_BIN_LINK:-}" ]; then
            rm -f "${_EMOCON_BIN_LINK}" 2>/dev/null || true
        elif [ -n "${_EMOCON_PREV_BIN_TARGET:-}" ] && [ -n "${_EMOCON_BIN_LINK:-}" ]; then
            ln -sfn "${_EMOCON_PREV_BIN_TARGET}" "${_EMOCON_BIN_LINK}" 2>/dev/null || true
        fi
    fi
    if [ -n "${_EMOCON_CAND_DIR:-}" ] && [ -d "${_EMOCON_CAND_DIR}" ]; then
        rm -rf "${_EMOCON_CAND_DIR}"
    fi
    if [ -n "${_EMOCON_TMP_DIR:-}" ] && [ -d "${_EMOCON_TMP_DIR}" ]; then
        rm -rf "${_EMOCON_TMP_DIR}"
    fi
    if [ -n "${_EMOCON_LOCK_DIR:-}" ] && [ -d "${_EMOCON_LOCK_DIR}" ]; then
        rmdir "${_EMOCON_LOCK_DIR}" 2>/dev/null || true
    fi
    # If activation did not complete on a fresh/empty APP_DIR, remove only empty staging dirs.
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

    local DEFAULT_APP_DIR="${XDG_DATA_ROOT%/}/emocon-app"
    local APP_DIR="${EXPLICIT_APP_DIR:-${DEFAULT_APP_DIR}}"
    local BIN_DIR="${HOME%/}/.local/bin"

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
  curl -fsSL https://raw.githubusercontent.com/Reneromero08/Emocon/main/install.sh -o /tmp/emocon-install.sh && bash /tmp/emocon-install.sh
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

    if [ "$DO_PURGE" -eq 1 ] && [ "$DO_UNINSTALL" -eq 0 ]; then
        die "--purge can only be used together with --uninstall."
    fi
    if [ "$DO_UNINSTALL" -eq 1 ] && { [ -n "$VERSION" ] || [ "$FORCE_LOCAL" -eq 1 ] || [ "$NO_SHORTCUTS" -eq 1 ]; }; then
        die "--uninstall cannot be combined with --version, --local, or --no-shortcuts."
    fi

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

    paths_overlap() {
        local a="${1%/}" b="${2%/}"
        [ "$a" = "$b" ] || [[ "$a" == "$b/"* ]] || [[ "$b" == "$a/"* ]]
    }

    canon_dir_path() {
        local p="$1"
        while [[ "$p" == *"//"* ]]; do p="${p//\/\//\/}"; done
        while [ "${#p}" -gt 1 ] && [[ "$p" == */ ]]; do p="${p%/}"; done
        if [ -d "$p" ]; then
            (cd "$p" && pwd -P)
            return 0
        fi
        local cur="$p" tail="" base cur_real
        while [ "$cur" != "/" ] && [ ! -d "$cur" ]; do
            base="$(basename "$cur")"
            tail="${base}${tail:+/$tail}"
            cur="$(dirname "$cur")"
        done
        if [ -d "$cur" ]; then
            cur_real="$(cd "$cur" && pwd -P)"
            printf '%s/%s' "${cur_real%/}" "$tail"
        else
            printf '%s' "$p"
        fi
    }

    trap _emocon_cleanup EXIT

    json_escape() {
        local s="$1"
        s="${s//\\/\\\\}"
        s="${s//\"/\\\"}"
        s="${s//$'\r'/}"
        s="${s//$'\n'/}"
        s="${s//$'\t'/}"
        printf '%s' "$s"
    }

    json_unescape() {
        local s="$1"
        s="${s//\\\"/\"}"
        s="${s//\\\\/\\}"
        printf '%s' "$s"
    }

    is_valid_slug() {
        local s="$1"
        [ -n "$s" ] && [ "$s" != "." ] && [ "$s" != ".." ] && [[ "$s" =~ ^[0-9A-Za-z._-]+$ ]]
    }

    manifest_get_field() {
        local mf="$1" key="$2" raw
        [ -f "$mf" ] && [ ! -L "$mf" ] || return 1
        raw="$(sed -n "s/.*\"${key}\":\"\\(\\([^\"\\\\]\\|\\\\.\\)*\\)\".*/\\1/p" "$mf" | head -n1)"
        [ -n "$raw" ] || return 1
        json_unescape "$raw"
    }

    manifest_get_owned_versions() {
        local mf="$1"
        [ -f "$mf" ] && [ ! -L "$mf" ] || return 0
        local act list_raw tok
        act="$(manifest_get_field "$mf" "active" || true)"
        if is_valid_slug "$act"; then
            printf '%s\n' "$act"
        fi
        list_raw="$(sed -n 's/.*"owned_versions":\[\([^]]*\)\].*/\1/p' "$mf" | head -n1 || true)"
        if [ -n "$list_raw" ]; then
            while IFS= read -r tok || [ -n "${tok:-}" ]; do
                tok="${tok#\"}"
                tok="${tok%\"}"
                if is_valid_slug "$tok"; then
                    printf '%s\n' "$tok"
                fi
            done < <(printf '%s\n' "$list_raw" | tr ',' '\n')
        fi
    }

    is_valid_manifest_for_dir() {
        local d="$1"
        local mf="$d/install.json"
        [ -f "$mf" ] && [ ! -L "$mf" ] || return 1
        # Require a complete, single-object JSON document (rejects truncated/corrupt files!)
        local flat
        flat="$(tr -d '\r\n' < "$mf" | sed 's/^[[:space:]]*//;s/[[:space:]]*$//')"
        [[ "$flat" == \{*\} ]] || return 1
        # Exact schema 1 or 2 only (rejects 20, 12, 0, etc.)
        printf '%s' "$flat" | grep -qE '"schema":[[:space:]]*(1|2)[[:space:]]*[,}]' || return 1
        local app mode mdir act d_canon
        app="$(manifest_get_field "$mf" "app" || true)"
        mode="$(manifest_get_field "$mf" "install_mode" || true)"
        act="$(manifest_get_field "$mf" "active" || true)"
        mdir="$(manifest_get_field "$mf" "app_dir" || true)"
        [ "$app" = "emocon" ] && [ "$mode" = "portable" ] || return 1
        is_valid_slug "$act" || return 1
        # Require explicit app_dir matching this canonical directory
        [ -n "$mdir" ] || return 1
        d_canon="$(canon_dir_path "$d")"
        [ "$mdir" = "$d_canon" ] || return 1
        return 0
    }

    is_owned_emocon_dir() {
        local d="$1"
        # NEVER treat a Git checkout as an installed portable directory!
        if [ -e "$d/.git" ]; then
            return 1
        fi
        if is_valid_manifest_for_dir "$d"; then
            return 0
        fi
        # Pre-versioned legacy portable layout: ONLY recognized at the exact default APP_DIR
        local d_canon def_canon
        d_canon="$(canon_dir_path "$d")"
        def_canon="$(canon_dir_path "$DEFAULT_APP_DIR")"
        if [ "$d_canon" = "$def_canon" ] && [ -f "$d/emocon-blood" ] && [ -f "$d/assets/emocon.svg" ] && [ -f "$d/data/emoji.json" ]; then
            return 0
        fi
        return 1
    }

    validate_app_dir() {
        local raw="$1"
        [ -n "$raw" ] || die "APP_DIR must not be empty."
        if [[ "$raw" == *$'\n'* ]] || [[ "$raw" == *$'\r'* ]] || [[ "$raw" == *$'\t'* ]]; then
            die "EMOCON_APP_DIR must not contain control characters."
        fi
        [[ "$raw" = /* ]] || die "EMOCON_APP_DIR must be an absolute path (got: '$raw')."
        case "$raw" in
            */..|*/../*|*/.|*/./*) die "EMOCON_APP_DIR must not contain relative path segments: '$raw'" ;;
        esac
        local trimmed="${raw%/}"
        [ -n "$trimmed" ] || die "Refusing unsafe APP_DIR: '/'"
        if [ -L "$trimmed" ]; then
            die "Refusing symlink destination for EMOCON_APP_DIR: '$trimmed'"
        fi
        if [ -e "$trimmed/.git" ]; then
            die "Refusing to target a Git repository directory as EMOCON_APP_DIR: '$trimmed'"
        fi
        if [ -L "$trimmed/versions" ] || [ -L "$trimmed/install.json" ] || [ -L "$trimmed/install.sh" ]; then
            die "Refusing managed symlink inside EMOCON_APP_DIR: '$trimmed'"
        fi
        local home_norm="${HOME%/}"
        local xdg_data_norm="${XDG_DATA_ROOT%/}"
        case "$trimmed" in
            /|"$home_norm"|"$home_norm/.local"|"$home_norm/.local/share"|"$xdg_data_norm"|/usr|/usr/local|/bin|/sbin|/etc|/tmp|/var|/opt|/home)
                die "Refusing unsafe shared/system directory as EMOCON_APP_DIR: '$trimmed'"
                ;;
        esac
        local d_canon
        d_canon="$(canon_dir_path "$trimmed")"
        local protected
        for protected in \
            "$(canon_dir_path "${XDG_CFG_ROOT%/}/emocon")" \
            "$(canon_dir_path "${XDG_CACHE_ROOT%/}/emocon")" \
            "$(canon_dir_path "${XDG_DATA_ROOT%/}/emocon")" \
            "$(canon_dir_path "$BIN_DIR")"; do
            if paths_overlap "$d_canon" "$protected"; then
                die "Refusing EMOCON_APP_DIR '$trimmed' because it overlaps Emocon user data or bin path '$protected'."
            fi
        done
        APP_DIR="$trimmed"
    }

    acquire_app_lock() {
        local d_canon key lock_file uid_now old_umask
        d_canon="$(canon_dir_path "$1")"
        uid_now="$(id -u)"
        # Single deterministic fail-closed locking mechanism independent of caller TMPDIR/XDG_*
        [ -d /tmp ] && [ -w /tmp ] || die "Writable /tmp is required for exclusive installer locking."
        command -v sha256sum >/dev/null 2>&1 || die "'sha256sum' is required for deterministic installer locking."
        command -v flock >/dev/null 2>&1 || die "'flock' is required for exclusive installer locking."
        key="$(printf '%s' "$d_canon" | sha256sum | awk '{print substr($1,1,16)}')"
        lock_file="/tmp/emocon-install-uid${uid_now}-${key}.lock"
        if [ -L "$lock_file" ]; then
            die "Refusing symlink lock file: '$lock_file'"
        fi
        if [ -e "$lock_file" ] && { [ ! -f "$lock_file" ] || [ ! -O "$lock_file" ]; }; then
            die "Refusing unsafe lock file: '$lock_file'"
        fi
        old_umask="$(umask)"
        umask 077
        exec 9>>"$lock_file"
        umask "$old_umask"
        if [ -L "$lock_file" ] || [ ! -f "$lock_file" ] || [ ! -O "$lock_file" ]; then
            die "Refusing unsafe lock file: '$lock_file'"
        fi
        if ! flock -n 9; then
            die "Another Emocon install or uninstall is already in progress for '$1'."
        fi
    }

    remove_legacy_emocon_files() {
        local d="$1" f
        if [ -d "$d/assets" ] && [ ! -L "$d/assets" ] && [ -f "$d/assets/emocon.svg" ] && [ ! -e "$d/assets/.git" ]; then
            for f in style.css emocon.svg; do
                rm -f "$d/assets/$f" 2>/dev/null || true
            done
            rmdir "$d/assets" 2>/dev/null || true
        fi
        if [ -d "$d/data" ] && [ ! -L "$d/data" ] && [ -f "$d/data/emoji.json" ] && [ ! -e "$d/data/.git" ]; then
            for f in emoji.json emoji-test.txt windows_panels.json cldr-emoji-en.tsv README.md UNICODE-LICENSE.txt; do
                rm -f "$d/data/$f" 2>/dev/null || true
            done
            rmdir "$d/data" 2>/dev/null || true
        fi
        if [ -d "$d/gnome-extension/emocon-bridge@emocon" ] && [ ! -L "$d/gnome-extension" ] && [ ! -L "$d/gnome-extension/emocon-bridge@emocon" ] && [ ! -e "$d/gnome-extension/emocon-bridge@emocon/.git" ]; then
            if [ -f "$d/gnome-extension/emocon-bridge@emocon/metadata.json" ] && grep -q '"emocon-bridge@emocon"' "$d/gnome-extension/emocon-bridge@emocon/metadata.json" 2>/dev/null; then
                for f in metadata.json extension.js bridge_impl.js; do
                    rm -f "$d/gnome-extension/emocon-bridge@emocon/$f" 2>/dev/null || true
                done
                rmdir "$d/gnome-extension/emocon-bridge@emocon" 2>/dev/null || true
                rmdir "$d/gnome-extension" 2>/dev/null || true
            fi
        fi
    }

    # Verified per-payload purge: NEVER runs rm -rf on an XDG root; removes ONLY known Emocon payloads
    # and removes directories ONLY with rmdir once empty so unrelated user files always survive!
    purge_known_glob_files() {
        local dir="$1"
        shift
        [ -d "$dir" ] && [ ! -L "$dir" ] && [ ! -e "$dir/.git" ] || return 0
        local pat f
        for pat in "$@"; do
            for f in "$dir"/$pat; do
                if [ -f "$f" ] && [ ! -L "$f" ]; then
                    rm -f "$f" 2>/dev/null || true
                fi
            done
        done
    }

    purge_emocon_cfg_dir() {
        local d="$1"
        [ -d "$d" ] && [ ! -L "$d" ] || return 0
        if [ -e "$d/.git" ]; then
            warn "Skipped purging repository directory: '$d'"
            return 1
        fi
        local f
        for f in config.json integration.json next_pos.json; do
            if [ -f "$d/$f" ] && [ ! -L "$d/$f" ]; then
                rm -f "$d/$f" 2>/dev/null || true
            fi
        done
        # Remove instance.lock ONLY when empty except for instance.lock (caller verified no active owner)
        if [ -f "$d/instance.lock" ] && [ ! -L "$d/instance.lock" ]; then
            rm -f "$d/instance.lock" 2>/dev/null || true
        fi
        if ! rmdir "$d" 2>/dev/null; then
            warn "Preserved unrecognized files left inside '$d' during --purge."
            return 1
        fi
        return 0
    }

    purge_emocon_cache_dir() {
        local d="$1"
        [ -d "$d" ] && [ ! -L "$d" ] || return 0
        if [ -e "$d/.git" ]; then
            warn "Skipped purging repository directory: '$d'"
            return 1
        fi
        local f
        for f in catalog-v2.bin instance.lock; do
            if [ -f "$d/$f" ] && [ ! -L "$d/$f" ]; then
                rm -f "$d/$f" 2>/dev/null || true
            fi
        done
        if [ -d "$d/clip" ] && [ ! -L "$d/clip" ] && [ ! -e "$d/clip/.git" ]; then
            purge_known_glob_files "$d/clip" "index.json" "*.txt" "*.png"
            if [ -d "$d/clip/edit" ] && [ ! -L "$d/clip/edit" ] && [ ! -e "$d/clip/edit/.git" ]; then
                purge_known_glob_files "$d/clip/edit" "*.txt"
                rmdir "$d/clip/edit" 2>/dev/null || true
            fi
            if [ -d "$d/clip/snippets" ] && [ ! -L "$d/clip/snippets" ] && [ ! -e "$d/clip/snippets/.git" ]; then
                purge_known_glob_files "$d/clip/snippets" "*.png"
                rmdir "$d/clip/snippets" 2>/dev/null || true
            fi
            rmdir "$d/clip" 2>/dev/null || true
        fi
        if [ -d "$d/gif-cache" ] && [ ! -L "$d/gif-cache" ] && [ ! -e "$d/gif-cache/.git" ]; then
            purge_known_glob_files "$d/gif-cache" "index.json" ".search-*.json" "*.gif" "*.png" "*.webp" "*.tmp"
            if [ -d "$d/gif-cache/thumbs" ] && [ ! -L "$d/gif-cache/thumbs" ] && [ ! -e "$d/gif-cache/thumbs/.git" ]; then
                purge_known_glob_files "$d/gif-cache/thumbs" "*.gif" "*.png" "*.webp" "*.tmp" "*.part"
                rmdir "$d/gif-cache/thumbs" 2>/dev/null || true
            fi
            rmdir "$d/gif-cache" 2>/dev/null || true
        fi
        if ! rmdir "$d" 2>/dev/null; then
            warn "Preserved unrecognized files left inside '$d' during --purge."
            return 1
        fi
        return 0
    }

    purge_emocon_data_dir() {
        local d="$1"
        [ -d "$d" ] && [ ! -L "$d" ] || return 0
        if [ -e "$d/.git" ]; then
            warn "Skipped purging repository directory: '$d'"
            return 1
        fi
        if [ -d "$d/gifs" ] && [ ! -L "$d/gifs" ] && [ ! -e "$d/gifs/.git" ]; then
            purge_known_glob_files "$d/gifs" "index.json" "*.gif" "*.png" "*.webp"
            rmdir "$d/gifs" 2>/dev/null || true
        fi
        if [ -d "$d/snippets" ] && [ ! -L "$d/snippets" ] && [ ! -e "$d/snippets/.git" ]; then
            purge_known_glob_files "$d/snippets" "*.png"
            rmdir "$d/snippets" 2>/dev/null || true
        fi
        if ! rmdir "$d" 2>/dev/null; then
            warn "Preserved unrecognized files left inside '$d' during --purge."
            return 1
        fi
        return 0
    }

    bin_supports_v212_cli() {
        local bin_p="$1" ver_s maj min pat
        [ -x "$bin_p" ] || return 1
        ver_s="$("$bin_p" --version 2>/dev/null || true)"
        if [[ "$ver_s" =~ Emocon[[:space:]]+([0-9]+)\.([0-9]+)\.([0-9]+) ]]; then
            maj="${BASH_REMATCH[1]}"
            min="${BASH_REMATCH[2]}"
            pat="${BASH_REMATCH[3]}"
            if [ "$maj" -gt 2 ] || { [ "$maj" -eq 2 ] && [ "$min" -gt 1 ]; } || { [ "$maj" -eq 2 ] && [ "$min" -eq 1 ] && [ "$pat" -ge 2 ]; }; then
                return 0
            fi
        fi
        return 1
    }

    list_emocon_pids_for_profile() {
        local target_cfg_canon="$1"
        local uid_now
        uid_now="$(id -u)"
        local p_dir pid comm p_uid xdg_v home_v other_cfg other_canon skip_self
        for p_dir in /proc/[0-9]*; do
            [ -d "$p_dir" ] || continue
            pid="${p_dir#/proc/}"
            [ -r "$p_dir/comm" ] && [ -r "$p_dir/environ" ] || continue
            IFS= read -r comm < "$p_dir/comm" 2>/dev/null || continue
            [ "$comm" = "emocon-blood" ] || continue
            p_uid="$(awk '/^Uid:/{print $2; exit}' "$p_dir/status" 2>/dev/null || true)"
            [ "$p_uid" = "$uid_now" ] || continue
            xdg_v=""
            home_v=""
            skip_self=0
            local entry
            while IFS= read -r -d '' entry; do
                case "$entry" in
                    XDG_CONFIG_HOME=*) xdg_v="${entry#XDG_CONFIG_HOME=}" ;;
                    HOME=*) home_v="${entry#HOME=}" ;;
                    EMOCON_SELFTEST=?*|EMOCON_NO_SINGLE_INSTANCE=?*) skip_self=1 ;;
                esac
            done < "$p_dir/environ" 2>/dev/null || continue
            [ "$skip_self" -eq 0 ] || continue
            if [ -n "$xdg_v" ] && [[ "$xdg_v" = /* ]]; then
                other_cfg="${xdg_v%/}/emocon"
            elif [ -n "$home_v" ] && [[ "$home_v" = /* ]]; then
                other_cfg="${home_v%/}/.config/emocon"
            else
                continue
            fi
            other_canon="$(canon_dir_path "$other_cfg")"
            if [ "$other_canon" = "$target_cfg_canon" ]; then
                printf '%s\n' "$pid"
            fi
        done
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

    proc_start_time() {
        local pid="$1"
        [ -r "/proc/$pid/stat" ] || return 1
        awk '{ idx=index($0, ") "); if (idx > 0) { rest=substr($0, idx+2); split(rest, a, " "); print a[20] } }' "/proc/$pid/stat" 2>/dev/null
    }

    proc_exe_clean() {
        local pid="$1" raw
        # Use raw readlink (not readlink -f) so deleted version dirs still resolve cleanly!
        raw="$(readlink "/proc/$pid/exe" 2>/dev/null || true)"
        raw="${raw% (deleted)}"
        printf '%s' "$raw"
    }

    list_emocon_pids_in_dir() {
        local d_canon="$1"
        local uid_now
        uid_now="$(id -u)"
        local p_dir pid comm exe_t p_uid
        for p_dir in /proc/[0-9]*; do
            [ -d "$p_dir" ] || continue
            pid="${p_dir#/proc/}"
            [ -r "$p_dir/comm" ] || continue
            IFS= read -r comm < "$p_dir/comm" 2>/dev/null || continue
            [ "$comm" = "emocon-blood" ] || continue
            p_uid="$(awk '/^Uid:/{print $2; exit}' "$p_dir/status" 2>/dev/null || true)"
            [ "$p_uid" = "$uid_now" ] || continue
            exe_t="$(proc_exe_clean "$pid")"
            if [ -n "$exe_t" ] && [[ "$exe_t" == "$d_canon/"* ]]; then
                printf '%s\n' "$pid"
            fi
        done
    }

    wait_pids_exit() {
        local max_ticks="$1"
        shift
        local -a watch=("$@")
        local tries=0 still=1 pid
        while [ "$tries" -lt "$max_ticks" ]; do
            still=0
            for pid in "${watch[@]}"; do
                if kill -0 "$pid" 2>/dev/null; then
                    still=1
                    break
                fi
            done
            [ "$still" -eq 0 ] && return 0
            sleep 0.1
            tries=$((tries + 1))
        done
        return 1
    }

    signal_verified_pids() {
        local sig="$1" d_canon="$2"
        shift 2
        local entry pid st_orig st_now exe_t
        for entry in "$@"; do
            pid="${entry%%:*}"
            st_orig="${entry#*:}"
            st_now="$(proc_start_time "$pid" || true)"
            exe_t="$(proc_exe_clean "$pid")"
            if [ -n "$st_now" ] && [ "$st_now" = "$st_orig" ] && [[ "$exe_t" == "$d_canon/"* ]]; then
                kill "-${sig}" "$pid" 2>/dev/null || true
            fi
        done
    }

    stop_installed_emocon() {
        local d="$1"
        if [ -n "${EMOCON_NO_KILL:-}" ]; then
            return 0
        fi
        local d_canon
        d_canon="$(canon_dir_path "$d")"
        local -a pids=()
        local -a pid_tokens=()
        local pid st
        while IFS= read -r pid; do
            if [ -n "$pid" ]; then
                st="$(proc_start_time "$pid" || true)"
                if [ -n "$st" ]; then
                    pids+=("$pid")
                    pid_tokens+=("${pid}:${st}")
                fi
            fi
        done < <(list_emocon_pids_in_dir "$d_canon")

        if [ "${#pids[@]}" -eq 0 ]; then
            return 0
        fi

        # Request graceful installation-scoped shutdown first (only on v2.1.2+ CLI — never invoke --help on <=v2.1.1!)
        local bin_p
        bin_p="$(find_installed_bin "$d")"
        if [ -n "$bin_p" ] && bin_supports_v212_cli "$bin_p"; then
            local help_s
            help_s="$("$bin_p" --help 2>&1 || true)"
            if grep -q -- "--quit-dir" <<< "$help_s"; then
                "$bin_p" --quit-dir "$d_canon" >/dev/null 2>&1 || true
                if wait_pids_exit 25 "${pids[@]}"; then
                    return 0
                fi
            fi
        fi

        info "Stopping running Emocon process..."
        signal_verified_pids TERM "$d_canon" "${pid_tokens[@]}"
        if wait_pids_exit 25 "${pids[@]}"; then
            return 0
        fi
        signal_verified_pids KILL "$d_canon" "${pid_tokens[@]}"
        wait_pids_exit 5 "${pids[@]}"
    }

    # Self-identify custom APP_DIR when invoked via "$CUSTOM_APP/install.sh" (both upgrade and uninstall).
    if [ -z "$EXPLICIT_APP_DIR" ] && [ -n "$SCRIPT_DIR" ] && is_valid_manifest_for_dir "$SCRIPT_DIR"; then
        APP_DIR="$SCRIPT_DIR"
    fi

    do_uninstall() {
        validate_app_dir "$APP_DIR"
        acquire_app_lock "$APP_DIR"
        info "Uninstalling Emocon (${APP_DIR})..."

        if [ -d "$APP_DIR" ] && ! is_owned_emocon_dir "$APP_DIR"; then
            die "Refusing to remove '$APP_DIR': directory is not a verified Emocon portable installation."
        fi

        if ! stop_installed_emocon "$APP_DIR"; then
            if [ "$DO_PURGE" -eq 1 ]; then
                die "Could not stop running Emocon process; refusing to --purge active user data. Quit Emocon with Ctrl+Q and retry."
            fi
            warn "Running Emocon process did not exit cleanly; press Ctrl+Q in Emocon."
        fi

        local bin_p
        bin_p="$(find_installed_bin "$APP_DIR")"
        if [ -n "$bin_p" ] && bin_supports_v212_cli "$bin_p"; then
            local help_u
            help_u="$("$bin_p" --help 2>&1 || true)"
            if grep -q -- "--uninstall-user" <<< "$help_u"; then
                if ! "$bin_p" --uninstall-user; then
                    die "Desktop integration cleanup failed; preserved '${APP_DIR}' and integration state so you can retry cleanly."
                fi
            fi
        fi

        if [ -L "$BIN_DIR/emocon" ]; then
            local link_t d_canon
            link_t="$(readlink "$BIN_DIR/emocon" 2>/dev/null || true)"
            d_canon="$(canon_dir_path "$APP_DIR")"
            if [[ "$link_t" == "$APP_DIR/"* ]] || [[ "$link_t" == "$d_canon/"* ]]; then
                rm -f "$BIN_DIR/emocon"
            fi
        fi

        # Delete ONLY recorded Emocon-owned entries inside APP_DIR — never unrecorded dirs or blanket rm -rf!
        if [ -d "$APP_DIR" ]; then
            local mf="$APP_DIR/install.json"
            local had_manifest=0
            if [ -f "$mf" ] && [ ! -L "$mf" ]; then
                had_manifest=1
                local slug
                while IFS= read -r slug; do
                    [ -n "$slug" ] || continue
                    is_valid_slug "$slug" || continue
                    if [ -d "$APP_DIR/versions/$slug" ] && [ ! -L "$APP_DIR/versions/$slug" ]; then
                        rm -rf "$APP_DIR/versions/$slug"
                    fi
                done < <(manifest_get_owned_versions "$mf" | sort -u)
            fi
            # Remove only the symlink pointer itself — never delete an unrecorded target behind current!
            if [ -L "$APP_DIR/current" ]; then
                rm -f "$APP_DIR/current"
            fi
            rm -f "$APP_DIR/install.json" "$APP_DIR/install.sh" "$APP_DIR/emocon-blood"
            # Legacy pre-versioned top-level Emocon files ONLY when positively identified as legacy layout
            if [ "$had_manifest" -eq 0 ] || { [ -f "$APP_DIR/data/emoji.json" ] && [ -f "$APP_DIR/assets/emocon.svg" ]; }; then
                remove_legacy_emocon_files "$APP_DIR"
            fi
            rmdir "$APP_DIR/.install.lock" 2>/dev/null || true
            rmdir "$APP_DIR/versions" 2>/dev/null || true
            if ! rmdir "$APP_DIR" 2>/dev/null; then
                warn "Preserved unrecognized files left inside '$APP_DIR' (remove them manually if no longer needed)."
            fi
        fi

        local cfg_dir="${XDG_CFG_ROOT%/}/emocon"
        local cache_dir="${XDG_CACHE_ROOT%/}/emocon"
        local data_dir="${XDG_DATA_ROOT%/}/emocon"
        if [ "$DO_PURGE" -eq 1 ]; then
            local cfg_canon held_cfg_lock=0 held_cache_lock=0 same_lock_inode=0
            cfg_canon="$(canon_dir_path "$cfg_dir")"
            # Hold BOTH primary and legacy profile locks in this shell for the entire purge!
            if [ -f "$cfg_dir/instance.lock" ] && [ ! -L "$cfg_dir/instance.lock" ]; then
                exec 8<"$cfg_dir/instance.lock" || die "Could not open profile lock '${cfg_dir}/instance.lock'."
                if ! flock -n 8; then
                    exec 8<&-
                    die "Profile lock '${cfg_dir}/instance.lock' is held by a running Emocon instance; quit it (Ctrl+Q) before --purge."
                fi
                held_cfg_lock=1
            fi
            if [ -f "$cache_dir/instance.lock" ] && [ ! -L "$cache_dir/instance.lock" ]; then
                if [ "$held_cfg_lock" -eq 1 ] && [ "$cfg_dir/instance.lock" -ef "$cache_dir/instance.lock" ]; then
                    same_lock_inode=1
                fi
                if [ "$same_lock_inode" -eq 0 ]; then
                    exec 7<"$cache_dir/instance.lock" || {
                        [ "$held_cfg_lock" -eq 1 ] && exec 8<&-
                        die "Could not open legacy profile lock '${cache_dir}/instance.lock'."
                    }
                    if ! flock -n 7; then
                        exec 7<&-
                        [ "$held_cfg_lock" -eq 1 ] && exec 8<&-
                        die "Legacy profile lock '${cache_dir}/instance.lock' is held by a running Emocon instance; quit it (Ctrl+Q) before --purge."
                    fi
                    held_cache_lock=1
                fi
            fi
            # Refuse to purge shared profile data if ANY Emocon process (e.g. /usr/bin/emocon-blood) still uses it!
            if [ -z "${EMOCON_NO_KILL:-}" ] && [ -n "$(list_emocon_pids_for_profile "$cfg_canon")" ]; then
                [ "$held_cache_lock" -eq 1 ] && exec 7<&-
                [ "$held_cfg_lock" -eq 1 ] && exec 8<&-
                die "Another Emocon process (for example, a system package install) is still using '${cfg_dir}'; quit it (Ctrl+Q) before --purge."
            fi
            local partial_purge=0
            purge_emocon_cfg_dir "$cfg_dir" || partial_purge=1
            purge_emocon_cache_dir "$cache_dir" || partial_purge=1
            purge_emocon_data_dir "$data_dir" || partial_purge=1
            [ "$held_cache_lock" -eq 1 ] && exec 7<&-
            [ "$held_cfg_lock" -eq 1 ] && exec 8<&-
            if [ "$partial_purge" -eq 1 ]; then
                ok "Emocon uninstalled; verified Emocon payloads purged (unrecognized files preserved)."
            else
                ok "Emocon uninstalled and verified user data purged (${cfg_dir}, ${cache_dir}, ${data_dir})."
            fi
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

    # Serialize concurrent installs/uninstalls on this destination BEFORE inspecting or mutating it
    acquire_app_lock "$APP_DIR"

    # Refuse to overwrite an unrelated non-empty directory
    if [ -d "$APP_DIR" ]; then
        if [ -n "$(ls -A "$APP_DIR" 2>/dev/null || true)" ] && ! is_owned_emocon_dir "$APP_DIR"; then
            die "Refusing to install into non-empty unrecognized directory '$APP_DIR'. Choose a dedicated EMOCON_APP_DIR."
        fi
    fi

    # Refuse to clobber an unrelated non-Emocon binary/symlink at ~/.local/bin/emocon
    if [ -e "$BIN_DIR/emocon" ] || [ -L "$BIN_DIR/emocon" ]; then
        local existing_ok=0
        if [ -L "$BIN_DIR/emocon" ]; then
            local cur_link d_canon_chk
            cur_link="$(readlink "$BIN_DIR/emocon" 2>/dev/null || true)"
            d_canon_chk="$(canon_dir_path "$APP_DIR")"
            if [[ "$cur_link" == "$APP_DIR/"* ]] || [[ "$cur_link" == "$d_canon_chk/"* ]]; then
                existing_ok=1
            fi
        fi
        if [ "$existing_ok" -eq 0 ]; then
            die "Refusing to overwrite existing unrelated '$BIN_DIR/emocon'. Remove or rename it first."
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
    local TMP_DIR="$_EMOCON_TMP_DIR"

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

        # Strict exact-filename & 64-hex digest match, including unterminated final line
        # (keep default IFS whitespace splitting so 'h' and 'f' split properly!)
        local EXPECTED_HASH="" MATCH_COUNT=0 h f
        while read -r h f || [ -n "${h:-}" ]; do
            [ -n "${h:-}" ] && [ -n "${f:-}" ] || continue
            f="${f#\*}"
            f="${f#./}"
            if [ "$f" = "$ASSET" ]; then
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

    # Require complete candidate payload before executing anything
    local STAGE_BIN="$SRC_ROOT/emocon-blood"
    [ -f "$STAGE_BIN" ] || die "Missing binary: $STAGE_BIN"
    [ -f "$SRC_ROOT/data/emoji.json" ] && [ -f "$SRC_ROOT/data/windows_panels.json" ] \
        || die "Incomplete Emocon archive: missing data/emoji.json or data/windows_panels.json."
    [ -f "$SRC_ROOT/assets/style.css" ] \
        || die "Incomplete Emocon archive: missing assets/style.css."
    chmod 0755 "$STAGE_BIN" 2>/dev/null || true

    # Preflight shared library & GLIBC diagnostics (LC_ALL=C for non-English locales)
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
            warn "Noto Color Emoji font was not detected — install it for full emoji rendering:"
            printf '  %s%s%s\n' "${DIM}" "$(detect_pkg_hint)" "${RESET}" >&2
        fi
    fi

    _EMOCON_APP_DIR="$APP_DIR"
    if [ ! -e "$APP_DIR" ]; then
        _EMOCON_CREATED_APP_DIR=1
    fi
    local HAD_LEGACY_TOP_BIN=0
    local HAD_LEGACY_LAYOUT=0
    if [ -f "$APP_DIR/emocon-blood" ] && [ ! -L "$APP_DIR/emocon-blood" ]; then
        HAD_LEGACY_TOP_BIN=1
        if [ -f "$APP_DIR/assets/emocon.svg" ] && [ -f "$APP_DIR/data/emoji.json" ]; then
            HAD_LEGACY_LAYOUT=1
        fi
    fi

    # Record prior state for complete transactional rollback (including legacy desktop/installer files!)
    local -a OLD_OWNED_SLUGS=()
    if [ -f "$APP_DIR/install.json" ] && [ ! -L "$APP_DIR/install.json" ]; then
        cp "$APP_DIR/install.json" "$TMP_DIR/prev_install.json"
        _EMOCON_PREV_MANIFEST="$TMP_DIR/prev_install.json"
        local old_s
        while IFS= read -r old_s; do
            [ -n "$old_s" ] && OLD_OWNED_SLUGS+=("$old_s")
        done < <(manifest_get_owned_versions "$APP_DIR/install.json" | sort -u)
    fi
    if [ -f "$APP_DIR/install.sh" ] && [ ! -L "$APP_DIR/install.sh" ]; then
        cp "$APP_DIR/install.sh" "$TMP_DIR/prev_install.sh"
        _EMOCON_PREV_INSTALLER="$TMP_DIR/prev_install.sh"
    fi
    if [ -L "$APP_DIR/current" ]; then
        _EMOCON_PREV_TARGET="$(readlink "$APP_DIR/current" 2>/dev/null || true)"
    fi
    if [ -L "$BIN_DIR/emocon" ]; then
        _EMOCON_BIN_LINK="$BIN_DIR/emocon"
        _EMOCON_PREV_BIN_TARGET="$(readlink "$BIN_DIR/emocon" 2>/dev/null || true)"
    fi

    # Snapshot pre-existing user desktop integration files before --setup so upgrade rollbacks restore them exactly
    _EMOCON_PREV_DESKTOP_DIR="$TMP_DIR/prev_desktop"
    mkdir -p "$_EMOCON_PREV_DESKTOP_DIR"
    _EMOCON_DESKTOP_TOGGLE="${BIN_DIR%/}/emocon-toggle"
    _EMOCON_DESKTOP_ENTRY="${XDG_DATA_ROOT%/}/applications/emocon.desktop"
    _EMOCON_DESKTOP_ICON="${XDG_DATA_ROOT%/}/icons/hicolor/scalable/apps/emocon.svg"
    _EMOCON_DESKTOP_STATE="${XDG_CFG_ROOT%/}/emocon/integration.json"
    if [ -n "${_EMOCON_PREV_TARGET:-}" ] || [ "$HAD_LEGACY_LAYOUT" -eq 1 ]; then
        _EMOCON_HAD_PRE_DESKTOP=1
    fi
    if [ -f "$_EMOCON_DESKTOP_TOGGLE" ] && [ ! -L "$_EMOCON_DESKTOP_TOGGLE" ]; then
        cp "$_EMOCON_DESKTOP_TOGGLE" "$_EMOCON_PREV_DESKTOP_DIR/emocon-toggle"
        _EMOCON_HAD_PRE_DESKTOP=1
    fi
    if [ -f "$_EMOCON_DESKTOP_ENTRY" ] && [ ! -L "$_EMOCON_DESKTOP_ENTRY" ]; then
        cp "$_EMOCON_DESKTOP_ENTRY" "$_EMOCON_PREV_DESKTOP_DIR/emocon.desktop"
        _EMOCON_HAD_PRE_DESKTOP=1
    fi
    if [ -f "$_EMOCON_DESKTOP_ICON" ] && [ ! -L "$_EMOCON_DESKTOP_ICON" ]; then
        cp "$_EMOCON_DESKTOP_ICON" "$_EMOCON_PREV_DESKTOP_DIR/emocon.svg"
        _EMOCON_HAD_PRE_DESKTOP=1
    fi
    if [ -f "$_EMOCON_DESKTOP_STATE" ] && [ ! -L "$_EMOCON_DESKTOP_STATE" ]; then
        cp "$_EMOCON_DESKTOP_STATE" "$_EMOCON_PREV_DESKTOP_DIR/integration.json"
        _EMOCON_HAD_PRE_DESKTOP=1
    fi

    mkdir -p "$APP_DIR/versions" "$BIN_DIR"
    local APP_DIR_CANON
    APP_DIR_CANON="$(canon_dir_path "$APP_DIR")"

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

    # Mandatory pre-activation verification (strict exe-only root: cannot pass via /usr/share/emocon!)
    local INSTALLED_VER
    if ! INSTALLED_VER="$(LD_BIND_NOW=1 "$CAND_DIR/emocon-blood" --version 2>&1)"; then
        warn "$INSTALLED_VER"
        printf '\nRuntime dependency hint:\n  %s%s%s\n\n' "${BOLD}" "$(detect_pkg_hint)" "${RESET}" >&2
        die "The staged Emocon binary failed to start on this system. Existing installation (if any) was not modified."
    fi

    if [ "$NO_SHORTCUTS" -eq 0 ]; then
        if ! bin_supports_v212_cli "$CAND_DIR/emocon-blood"; then
            die "Release '${RESOLVED_TAG}' (${INSTALLED_VER}) predates the '--setup' installer protocol. Re-run with '--no-shortcuts' or install a newer release."
        fi
        local HELP_OUT
        HELP_OUT="$("$CAND_DIR/emocon-blood" --help 2>&1 || true)"
        if ! grep -q -- "--setup" <<< "$HELP_OUT"; then
            die "Release '${RESOLVED_TAG}' predates the '--setup' installer protocol. Re-run with '--no-shortcuts' or install a newer release."
        fi
    fi

    local TEST_HOME="$TMP_DIR/verify_home"
    mkdir -p "$TEST_HOME/cwd/data" "$TEST_HOME/cfg" "$TEST_HOME/cache"
    local SELFTEST_OUT
    if ! SELFTEST_OUT="$(cd "$TEST_HOME/cwd" && HOME="$TEST_HOME" XDG_CONFIG_HOME="$TEST_HOME/cfg" XDG_CACHE_HOME="$TEST_HOME/cache" EMOCON_SELFTEST=1 EMOCON_STRICT_ROOT=1 "$CAND_DIR/emocon-blood" --selftest --query laugh 2>&1)"; then
        warn "$SELFTEST_OUT"
        die "The staged Emocon catalog failed its startup self-test. Existing installation (if any) was not modified."
    fi
    if ! grep -q '"result_count":[1-9]' <<< "$SELFTEST_OUT"; then
        die "Unexpected self-test output from staged binary: $SELFTEST_OUT"
    fi

    # Transactional activation: arm rollback until manifest, symlink, and --setup all succeed
    _EMOCON_ROLLBACK_NEEDED=1
    local NEXT_LINK="$APP_DIR/.current.next.$$"
    ln -sfn "versions/$VER_SLUG" "$NEXT_LINK"
    mv -Tf "$NEXT_LINK" "$APP_DIR/current"

    # Copy install.sh into APP_DIR and write ownership manifest atomically
    if [ -f "$SRC_ROOT/install.sh" ]; then
        cp "$SRC_ROOT/install.sh" "$APP_DIR/install.sh.tmp.$$"
        chmod 0755 "$APP_DIR/install.sh.tmp.$$"
        mv -f "$APP_DIR/install.sh.tmp.$$" "$APP_DIR/install.sh"
    elif [ -n "$SCRIPT_DIR" ] && [ -f "$SCRIPT_DIR/install.sh" ]; then
        cp "$SCRIPT_DIR/install.sh" "$APP_DIR/install.sh.tmp.$$"
        chmod 0755 "$APP_DIR/install.sh.tmp.$$"
        mv -f "$APP_DIR/install.sh.tmp.$$" "$APP_DIR/install.sh"
    fi

    local CLEAN_VER CLEAN_DIR
    CLEAN_VER="$(json_escape "$INSTALLED_VER")"
    CLEAN_DIR="$(json_escape "$APP_DIR_CANON")"
    write_install_manifest() {
        local json_vers="\"${VER_SLUG}\"" s
        for s in "$@"; do
            [ -n "$s" ] && [ "$s" != "$VER_SLUG" ] || continue
            json_vers="${json_vers},\"$(json_escape "$s")\""
        done
        printf '{"schema":2,"app":"emocon","install_mode":"portable","app_dir":"%s","version":"%s","active":"%s","owned_versions":[%s]}\n' \
            "$CLEAN_DIR" "$CLEAN_VER" "$VER_SLUG" "$json_vers" > "$APP_DIR/install.json.tmp.$$"
        mv -f "$APP_DIR/install.json.tmp.$$" "$APP_DIR/install.json"
    }
    write_install_manifest "${OLD_OWNED_SLUGS[@]+"${OLD_OWNED_SLUGS[@]}"}"

    if [ ! -e "$BIN_DIR/emocon" ] && [ ! -L "$BIN_DIR/emocon" ]; then
        _EMOCON_BIN_LINK="$BIN_DIR/emocon"
        _EMOCON_CREATED_BIN_LINK=1
    fi
    ln -sfn "$APP_DIR/current/emocon-blood" "$BIN_DIR/emocon"

    if [ "$NO_SHORTCUTS" -eq 0 ]; then
        _EMOCON_ROLLBACK_SETUP=1
        if ! (cd "$APP_DIR/current" && "$APP_DIR/current/emocon-blood" --setup | sed 's/^/  /'); then
            die "Desktop integration setup failed (rolled back to previous version). Run '$BIN_DIR/emocon --doctor' or re-run with '--no-shortcuts'."
        fi
        _EMOCON_ROLLBACK_SETUP=0
        command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database "${XDG_DATA_ROOT%/}/applications" >/dev/null 2>&1 || true
        command -v gtk-update-icon-cache >/dev/null 2>&1 && gtk-update-icon-cache -q -t "${XDG_DATA_ROOT%/}/icons/hicolor" >/dev/null 2>&1 || true
    elif [ "$HAD_LEGACY_TOP_BIN" -eq 1 ]; then
        # Keep legacy top-level executable path working for pre-versioned launchers under --no-shortcuts
        ln -sfn "current/emocon-blood" "$APP_DIR/emocon-blood"
    fi

    # Transaction committed! Disarm rollback and candidate deletion
    _EMOCON_ROLLBACK_NEEDED=0
    _EMOCON_CAND_DIR=""
    _EMOCON_CREATED_APP_DIR=0
    _EMOCON_CREATED_BIN_LINK=0

    # Clean up legacy top-level Emocon files ONLY when upgrading a positively identified legacy install!
    if [ "$HAD_LEGACY_LAYOUT" -eq 1 ]; then
        if [ ! -L "$APP_DIR/emocon-blood" ]; then
            rm -f "$APP_DIR/emocon-blood"
        fi
        remove_legacy_emocon_files "$APP_DIR"
    fi

    # Prune ONLY previously recorded Emocon-owned versions that are NOT running a live process
    local -a KEPT_LIVE_SLUGS=()
    local old_slug
    for old_slug in "${OLD_OWNED_SLUGS[@]+"${OLD_OWNED_SLUGS[@]}"}"; do
        [ -n "$old_slug" ] && [ "$old_slug" != "$VER_SLUG" ] || continue
        case "$old_slug" in
            */*|.|..) continue ;;
        esac
        if [ -n "$(list_emocon_pids_in_dir "$APP_DIR_CANON/versions/$old_slug")" ]; then
            KEPT_LIVE_SLUGS+=("$old_slug")
            continue
        fi
        if [ -d "$APP_DIR/versions/$old_slug" ] && [ ! -L "$APP_DIR/versions/$old_slug" ]; then
            rm -rf "$APP_DIR/versions/$old_slug" 2>/dev/null || true
        fi
    done
    # Rewrite final manifest keeping any live old version tracked so future cleanup removes it
    write_install_manifest "${KEPT_LIVE_SLUGS[@]+"${KEPT_LIVE_SLUGS[@]}"}"

    ok "Installed ${INSTALLED_VER} to ${APP_DIR}"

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

    if [ -n "$(list_emocon_pids_in_dir "$APP_DIR_CANON")" ]; then
        printf '  • %sTip:%s Emocon is currently running — run %s%s/emocon --quit%s (or press %sCtrl+Q%s in Emocon) to load the new version.\n' \
            "${YELLOW}${BOLD}" "${RESET}" "${BOLD}" "$BIN_DIR" "${RESET}" "${BOLD}" "${RESET}"
    fi
    printf '  • Check setup health anytime: %s%s/emocon --doctor%s\n' "${DIM}" "$BIN_DIR" "${RESET}"
    if [ -x "$APP_DIR/install.sh" ]; then
        printf '  • Uninstall anytime: %s%s/install.sh --uninstall%s\n' "${DIM}" "$APP_DIR" "${RESET}"
    else
        printf '  • Uninstall anytime: %scurl -fsSL https://raw.githubusercontent.com/%s/main/install.sh -o /tmp/emocon-install.sh && bash /tmp/emocon-install.sh --uninstall%s\n' "${DIM}" "$REPO" "${RESET}"
    fi
}

main "$@"
