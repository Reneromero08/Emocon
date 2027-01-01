#!/usr/bin/env bash
# Emocon Linux Installer — zero sudo, SHA-256 verified, atomic versioned swap,
# transactional rollback, kernel flock serialization, and manifest-scoped uninstall.
# Usage:
#   (tmp="$(mktemp)" && trap 'rm -f "$tmp"' EXIT && curl -fsSL https://github.com/Reneromero08/Emocon/releases/latest/download/install.sh -o "$tmp" && bash "$tmp")
#   ./install.sh [--local] [--version vX.Y.Z] [--no-shortcuts] [--no-snips-shortcut] [--uninstall [--purge]]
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
_EMOCON_DESKTOP_SYM_ICON=""
_EMOCON_GEN_ICON=""
_EMOCON_GEN_SYM_ICON=""
_EMOCON_ROLLBACK_NEEDED=0

_emocon_snapshot_desktop_item() {
    local src="$1" base="$2"
    if [ -L "$src" ]; then
        printf 'symlink\n' > "${base}.kind"
        readlink "$src" > "${base}.link" 2>/dev/null || printf '' > "${base}.link"
        _EMOCON_HAD_PRE_DESKTOP=1
    elif [ -f "$src" ]; then
        printf 'file\n' > "${base}.kind"
        cp -p "$src" "${base}.data"
        stat -c '%a' "$src" > "${base}.mode" 2>/dev/null || true
        _EMOCON_HAD_PRE_DESKTOP=1
    elif [ -e "$src" ]; then
        printf 'other\n' > "${base}.kind"
        _EMOCON_HAD_PRE_DESKTOP=1
    else
        printf 'absent\n' > "${base}.kind"
    fi
}

_emocon_matches_generated_artifact() {
    local dst="$1" gen_file="${2:-}" gen_mode="${3:-}" cur_mode=""
    [ -n "$gen_file" ] && [ -f "$gen_file" ] || return 0
    [ -f "$dst" ] && [ ! -L "$dst" ] && cmp -s "$gen_file" "$dst" || return 1
    if [ -n "$gen_mode" ]; then
        cur_mode="$(stat -c '%a' "$dst" 2>/dev/null || true)"
        [ "$cur_mode" = "$gen_mode" ] || return 1
    fi
    return 0
}

_emocon_restore_desktop_item() {
    local base="$1" dst="$2" default_mode="${3:-}" gen_file="${4:-}" gen_mode="${5:-}" kind="" want_link="" cur_link="" mode="" cur_mode="" rb_ok=1
    [ -n "$dst" ] && [ -f "${base}.kind" ] || return 0
    IFS= read -r kind < "${base}.kind" || return 0
    case "$kind" in
        symlink)
            IFS= read -r want_link < "${base}.link" 2>/dev/null || true
            if [ -n "$want_link" ]; then
                if [ -d "$dst" ] && [ ! -L "$dst" ]; then
                    rb_ok=0
                elif [ -L "$dst" ] && [ "$(readlink "$dst" 2>/dev/null || true)" = "$want_link" ]; then
                    return 0
                elif [ -n "$gen_file" ] && ! _emocon_matches_generated_artifact "$dst" "$gen_file" "$gen_mode"; then
                    return 0
                else
                    local sdir rb_stage=""
                    sdir="$(dirname "$dst")"
                    if mkdir -p "$sdir" 2>/dev/null && [ -d "$sdir" ] && [ ! -L "$sdir" ]; then
                        rb_stage="$(mktemp -d "${sdir}/.emocon-rblink.XXXXXX" 2>/dev/null || true)"
                        if [ -n "$rb_stage" ] && ln -sT -- "$want_link" "${rb_stage}/link" 2>/dev/null && mv -Tf -- "${rb_stage}/link" "$dst" 2>/dev/null; then
                            rmdir "$rb_stage" 2>/dev/null || true
                        else
                            [ -n "$rb_stage" ] && rm -rf "$rb_stage" 2>/dev/null || true
                            rb_ok=0
                        fi
                    else
                        rb_ok=0
                    fi
                fi
            fi
            ;;
        file)
            if [ -f "${base}.data" ]; then
                if [ -f "${base}.mode" ]; then
                    IFS= read -r mode < "${base}.mode" 2>/dev/null || true
                fi
                [ -n "$mode" ] || mode="$default_mode"
                if [ -d "$dst" ] && [ ! -L "$dst" ]; then
                    rb_ok=0
                elif ! { [ -f "$dst" ] && [ ! -L "$dst" ] && cmp -s "${base}.data" "$dst"; }; then
                    if [ -n "$gen_file" ] && ! _emocon_matches_generated_artifact "$dst" "$gen_file" "$gen_mode"; then
                        return 0
                    fi
                    local dst_dir rb_tmp=""
                    dst_dir="$(dirname "$dst")"
                    if mkdir -p "$dst_dir" 2>/dev/null && [ -d "$dst_dir" ] && [ ! -L "$dst_dir" ]; then
                        rb_tmp="$(mktemp "${dst}.emocon-rb.XXXXXX" 2>/dev/null || true)"
                        if [ -n "$rb_tmp" ] && cp -p "${base}.data" "$rb_tmp" 2>/dev/null; then
                            if [ -n "$mode" ]; then
                                chmod "$mode" "$rb_tmp" 2>/dev/null || rb_ok=0
                            fi
                            if ! mv -Tf -- "$rb_tmp" "$dst" 2>/dev/null; then
                                rm -f "$rb_tmp" 2>/dev/null || true
                                rb_ok=0
                            fi
                        else
                            [ -n "$rb_tmp" ] && rm -f "$rb_tmp" 2>/dev/null || true
                            rb_ok=0
                        fi
                    else
                        rb_ok=0
                    fi
                elif [ -n "$mode" ]; then
                    cur_mode="$(stat -c '%a' "$dst" 2>/dev/null || true)"
                    if [ "$cur_mode" != "$mode" ]; then
                        if [ -z "$gen_file" ] || _emocon_matches_generated_artifact "$dst" "$gen_file" "$gen_mode"; then
                            chmod "$mode" "$dst" 2>/dev/null || rb_ok=0
                        fi
                    fi
                fi
            fi
            ;;
        other)
            # Never remove or clobber a pre-existing directory/special file
            ;;
        absent)
            if [ -e "$dst" ] || [ -L "$dst" ]; then
                if [ -z "$gen_file" ] || _emocon_matches_generated_artifact "$dst" "$gen_file" "$gen_mode"; then
                    rm -f "$dst" 2>/dev/null || rb_ok=0
                fi
            fi
            ;;
    esac
    if [ "$rb_ok" -eq 0 ]; then
        printf '[ warn ] Failed to fully restore "%s" during rollback.\n' "$dst" >&2
        return 1
    fi
    return 0
}

_emocon_cleanup() {
    local cur_restored=1 rb_err=0
    if [ "${_EMOCON_ROLLBACK_NEEDED:-0}" -eq 1 ] && [ -n "${_EMOCON_APP_DIR:-}" ]; then
        if [ "${_EMOCON_ROLLBACK_SETUP:-0}" -eq 1 ] && [ -n "${_EMOCON_PREV_DESKTOP_DIR:-}" ] && [ -d "${_EMOCON_PREV_DESKTOP_DIR}" ]; then
            # emocon-blood --setup is the SOLE authoritative in-lock rollback owner for GNOME
            # shortcuts, config.json, and integration.json (preventing any stale pre-lock shell
            # snapshot from clobbering snippets saved right before lock acquisition). Restore only
            # our exact desktop launcher file/symlink/mode snapshots here!
            _emocon_restore_desktop_item "${_EMOCON_PREV_DESKTOP_DIR}/emocon-toggle" "${_EMOCON_DESKTOP_TOGGLE:-}" 0755 || rb_err=1
            _emocon_restore_desktop_item "${_EMOCON_PREV_DESKTOP_DIR}/emocon.desktop" "${_EMOCON_DESKTOP_ENTRY:-}" || rb_err=1
            _emocon_restore_desktop_item "${_EMOCON_PREV_DESKTOP_DIR}/emocon.svg" "${_EMOCON_DESKTOP_ICON:-}" 644 "${_EMOCON_GEN_ICON:-}" 644 || rb_err=1
            _emocon_restore_desktop_item "${_EMOCON_PREV_DESKTOP_DIR}/emocon-symbolic.svg" "${_EMOCON_DESKTOP_SYM_ICON:-}" 644 "${_EMOCON_GEN_SYM_ICON:-}" 644 || rb_err=1
        fi
        # Restore each artifact independently (so pre-versioned upgrades without `current` still restore `install.sh`!)
        if [ -n "${_EMOCON_PREV_TARGET:-}" ]; then
            local rb_link="${_EMOCON_APP_DIR}/.current.rb.$$"
            if ! { ln -sfn "${_EMOCON_PREV_TARGET}" "$rb_link" 2>/dev/null && mv -Tf "$rb_link" "${_EMOCON_APP_DIR}/current" 2>/dev/null; }; then
                rm -f "$rb_link" 2>/dev/null || true
                printf '[ warn ] Failed to restore "%s/current" -> "%s" during rollback.\n' "${_EMOCON_APP_DIR}" "${_EMOCON_PREV_TARGET}" >&2
                cur_restored=0
                rb_err=1
            fi
        else
            if [ -e "${_EMOCON_APP_DIR}/current" ] || [ -L "${_EMOCON_APP_DIR}/current" ]; then
                if ! rm -f "${_EMOCON_APP_DIR}/current" 2>/dev/null; then
                    printf '[ warn ] Failed to remove "%s/current" during rollback.\n' "${_EMOCON_APP_DIR}" >&2
                    cur_restored=0
                    rb_err=1
                fi
            fi
        fi
        if [ -n "${_EMOCON_PREV_MANIFEST:-}" ] && [ -f "${_EMOCON_PREV_MANIFEST}" ]; then
            if ! cp "${_EMOCON_PREV_MANIFEST}" "${_EMOCON_APP_DIR}/install.json" 2>/dev/null; then
                printf '[ warn ] Failed to restore "%s/install.json" during rollback.\n' "${_EMOCON_APP_DIR}" >&2
                rb_err=1
            fi
        elif [ -e "${_EMOCON_APP_DIR}/install.json" ] || [ -L "${_EMOCON_APP_DIR}/install.json" ]; then
            if ! rm -f "${_EMOCON_APP_DIR}/install.json" 2>/dev/null; then
                printf '[ warn ] Failed to remove "%s/install.json" during rollback.\n' "${_EMOCON_APP_DIR}" >&2
                rb_err=1
            fi
        fi
        if [ -n "${_EMOCON_PREV_INSTALLER:-}" ] && [ -f "${_EMOCON_PREV_INSTALLER}" ]; then
            if ! { cp "${_EMOCON_PREV_INSTALLER}" "${_EMOCON_APP_DIR}/install.sh" 2>/dev/null && chmod 0755 "${_EMOCON_APP_DIR}/install.sh" 2>/dev/null; }; then
                printf '[ warn ] Failed to restore "%s/install.sh" during rollback.\n' "${_EMOCON_APP_DIR}" >&2
                rb_err=1
            fi
        elif [ -e "${_EMOCON_APP_DIR}/install.sh" ] || [ -L "${_EMOCON_APP_DIR}/install.sh" ]; then
            if ! rm -f "${_EMOCON_APP_DIR}/install.sh" 2>/dev/null; then
                printf '[ warn ] Failed to remove "%s/install.sh" during rollback.\n' "${_EMOCON_APP_DIR}" >&2
                rb_err=1
            fi
        fi
        if [ "${_EMOCON_CREATED_BIN_LINK:-0}" -eq 1 ] && [ -n "${_EMOCON_BIN_LINK:-}" ]; then
            if ! rm -f "${_EMOCON_BIN_LINK}" 2>/dev/null; then
                printf '[ warn ] Failed to remove "%s" during rollback.\n' "${_EMOCON_BIN_LINK}" >&2
                rb_err=1
            fi
        elif [ -n "${_EMOCON_PREV_BIN_TARGET:-}" ] && [ -n "${_EMOCON_BIN_LINK:-}" ]; then
            if ! ln -sfn "${_EMOCON_PREV_BIN_TARGET}" "${_EMOCON_BIN_LINK}" 2>/dev/null; then
                printf '[ warn ] Failed to restore "%s" -> "%s" during rollback.\n' "${_EMOCON_BIN_LINK}" "${_EMOCON_PREV_BIN_TARGET}" >&2
                rb_err=1
            fi
        fi
        if [ "$rb_err" -ne 0 ]; then
            printf '[ warn ] Rollback encountered errors; inspect "%s" and run emocon --doctor to verify state.\n' "${_EMOCON_APP_DIR}" >&2
        fi
    fi
    if [ -n "${_EMOCON_CAND_DIR:-}" ] && [ -d "${_EMOCON_CAND_DIR}" ]; then
        if [ "$cur_restored" -eq 1 ]; then
            rm -rf "${_EMOCON_CAND_DIR}"
        else
            printf '[ warn ] Preserved staged directory "%s" because restoring current symlink failed.\n' "${_EMOCON_CAND_DIR}" >&2
        fi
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
    local NO_SNIPS_SHORTCUT=0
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
  (tmp="$(mktemp)" && trap 'rm -f "$tmp"' EXIT && curl -fsSL https://github.com/Reneromero08/Emocon/releases/latest/download/install.sh -o "$tmp" && bash "$tmp")
  ./install.sh [OPTIONS]

Options:
  --version <tag>       Install a specific release tag (e.g. v2.2.0, default: latest)
  --local               Install from the local checkout/tarball directory (required for offline installs)
  --no-shortcuts        Skip desktop launcher, GNOME shortcuts and Shell bridge setup
  --no-snips-shortcut   Keep GNOME's default Super+V notification-tray binding during setup
  --uninstall           Stop Emocon and remove app, launcher, shortcuts & GNOME bridge (keeps Snips/GIFs)
  --purge               With --uninstall, also delete Emocon config, cache, and GIF/snippet data
  -h, --help            Show this help
EOF
    }

    while [ "$#" -gt 0 ]; do
        case "$1" in
            --version)
                [ "$#" -ge 2 ] || die "--version requires a tag (e.g. v2.2.0)"
                VERSION="$2"
                shift 2
                ;;
            --local)             FORCE_LOCAL=1; shift ;;
            --no-shortcuts)      NO_SHORTCUTS=1; shift ;;
            --no-snips-shortcut) NO_SNIPS_SHORTCUT=1; shift ;;
            --uninstall)         DO_UNINSTALL=1; shift ;;
            --purge)             DO_PURGE=1; shift ;;
            -h|--help)           usage; exit 0 ;;
            *)                   die "Unknown option: $1 (try --help)" ;;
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

    # Shared strict RFC-8259 JSON core tokenizer (single source of truth across manifest, index, and
    # config parsers; normalizes all BMP \uXXXX escapes to canonical UTF-8 bytes and rejects duplicate
    # keys at every object depth under both GNU awk and mawk).
    local AWK_JSON_CORE='
        function fail() { exit 1 }
        function ch() { return (pos <= len) ? substr(src, pos, 1) : "" }
        function skip_ws(    c) {
            while (pos <= len) {
                c = substr(src, pos, 1)
                if (c == " " || c == "\t" || c == "\r" || c == "\n") pos++
                else break
            }
        }
        function hex_val(c1) { return index("0123456789abcdef", tolower(c1)) - 1 }
        function parse_hex4(h4,    v, i, d) {
            if (length(h4) != 4) return -1
            v = 0
            for (i = 1; i <= 4; i++) {
                d = hex_val(substr(h4, i, 1))
                if (d < 0) return -1
                v = v * 16 + d
            }
            return v
        }
        function encode_utf8_bmp(cp,    b1, b2, b3) {
            if (cp < 128) return sprintf("%c", cp)
            if (cp < 2048) {
                b1 = 192 + int(cp / 64)
                b2 = 128 + (cp % 64)
                return sprintf("%c%c", b1, b2)
            }
            b1 = 224 + int(cp / 4096)
            b2 = 128 + (int(cp / 64) % 64)
            b3 = 128 + (cp % 64)
            return sprintf("%c%c%c", b1, b2, b3)
        }
        function parse_string(    c, out, h4, cp) {
            if (ch() != "\"") fail()
            pos++
            out = ""
            while (pos <= len) {
                c = substr(src, pos, 1)
                if (c == "\"") { pos++; str_val = out; return 1 }
                if (c == "\\") {
                    pos++
                    if (pos > len) fail()
                    c = substr(src, pos, 1)
                    if (c == "\"" || c == "\\" || c == "/") { out = out c; pos++ }
                    else if (c == "b") { out = out "\b"; pos++ }
                    else if (c == "f") { out = out "\f"; pos++ }
                    else if (c == "n") { out = out "\n"; pos++ }
                    else if (c == "r") { out = out "\r"; pos++ }
                    else if (c == "t") { out = out "\t"; pos++ }
                    else if (c == "u") {
                        h4 = substr(src, pos + 1, 4)
                        cp = parse_hex4(h4)
                        if (cp < 0) fail()
                        if (reject_ctrl_u && (cp < 32 || cp == 127)) fail()
                        pos += 5
                        if (cp == 0) out = out "\\u0000"
                        else out = out encode_utf8_bmp(cp)
                    } else fail()
                } else {
                    if (index(ctrl, c) > 0) fail()
                    out = out c
                    pos++
                }
            }
            fail()
        }
        function parse_number(    start) {
            start = pos
            if (ch() == "-") pos++
            if (ch() == "0") pos++
            else if (ch() ~ /^[1-9]$/) { while (pos <= len && substr(src, pos, 1) ~ /^[0-9]$/) pos++ }
            else fail()
            if (ch() == ".") {
                pos++
                if (ch() !~ /^[0-9]$/) fail()
                while (pos <= len && substr(src, pos, 1) ~ /^[0-9]$/) pos++
            }
            if (ch() == "e" || ch() == "E") {
                pos++
                if (ch() == "+" || ch() == "-") pos++
                if (ch() !~ /^[0-9]$/) fail()
                while (pos <= len && substr(src, pos, 1) ~ /^[0-9]$/) pos++
            }
            num_val = substr(src, start, pos - start)
            return 1
        }
        function parse_any(depth,    c, oid, k) {
            if (depth > 24) fail()
            skip_ws()
            c = ch()
            if (c == "\"") { parse_string(); return 1 }
            if (c == "{") {
                pos++; skip_ws()
                if (ch() == "}") { pos++; return 1 }
                oid = ++next_obj_id
                while (1) {
                    skip_ws(); parse_string(); k = str_val; skip_ws()
                    if ((oid SUBSEP k) in seen_any) fail()
                    seen_any[oid SUBSEP k] = 1
                    if (ch() != ":") fail()
                    pos++; parse_any(depth + 1); skip_ws()
                    c = ch()
                    if (c == ",") { pos++; continue }
                    if (c == "}") { pos++; return 1 }
                    fail()
                }
            }
            if (c == "[") {
                pos++; skip_ws()
                if (ch() == "]") { pos++; return 1 }
                while (1) {
                    parse_any(depth + 1); skip_ws()
                    c = ch()
                    if (c == ",") { pos++; continue }
                    if (c == "]") { pos++; return 1 }
                    fail()
                }
            }
            if (substr(src, pos, 4) == "true") { pos += 4; return 1 }
            if (substr(src, pos, 5) == "false") { pos += 5; return 1 }
            if (substr(src, pos, 4) == "null") { pos += 4; return 1 }
            if (c == "-" || c ~ /^[0-9]$/) { parse_number(); return 1 }
            fail()
        }
        function init_json_core(strict_ctrl_u,    i) {
            src = ""; first = 1; ctrl = ""; next_obj_id = 0; reject_ctrl_u = strict_ctrl_u
            for (i = 1; i < 32; i++) ctrl = ctrl sprintf("%c", i)
        }
    '

    # Strict structural RFC-8259 JSON parser for install.json (rejects malformed JSON, duplicate keys,
    # unquoted array tokens, invalid slugs, wrong schema, trailing garbage, or mismatched app_dir).
    parse_install_manifest() {
        local mf="$1" mode="$2" expected_dir="${3:-}"
        [ -f "$mf" ] && [ ! -L "$mf" ] || return 1
        EMOCON_EXP_DIR="$expected_dir" LC_ALL=C awk -v mode="$mode" "${AWK_JSON_CORE}"'
            function valid_slug(s) {
                return (s != "" && s != "." && s != ".." && s ~ /^[0-9A-Za-z._-]+$/)
            }
            function parse_owned_array(    c) {
                skip_ws()
                if (ch() != "[") fail()
                pos++; skip_ws()
                if (ch() == "]") { pos++; return 1 }
                while (1) {
                    skip_ws(); parse_string()
                    if (!valid_slug(str_val)) fail()
                    owned[++owned_n] = str_val
                    skip_ws(); c = ch()
                    if (c == ",") { pos++; continue }
                    if (c == "]") { pos++; return 1 }
                    fail()
                }
            }
            BEGIN { init_json_core(1); owned_n = 0 }
            { if (!first) src = src "\n"; src = src $0; first = 0 }
            END {
                if (first) fail()
                len = length(src); pos = 1
                skip_ws()
                if (ch() != "{") fail()
                pos++; skip_ws()
                if (ch() == "}") fail()
                while (1) {
                    skip_ws(); parse_string(); k = str_val
                    if (k in seen) fail()
                    seen[k] = 1
                    skip_ws()
                    if (ch() != ":") fail()
                    pos++; skip_ws()
                    if (k == "schema") {
                        parse_number()
                        if (num_val != "1" && num_val != "2") fail()
                        v_schema = num_val
                    } else if (k == "app") {
                        parse_string(); v_app = str_val
                    } else if (k == "install_mode") {
                        parse_string(); v_mode = str_val
                    } else if (k == "app_dir") {
                        parse_string(); v_dir = str_val
                    } else if (k == "active") {
                        parse_string()
                        if (!valid_slug(str_val)) fail()
                        v_active = str_val
                    } else if (k == "version") {
                        parse_string(); v_ver = str_val
                    } else if (k == "owned_versions") {
                        parse_owned_array()
                    } else {
                        parse_any(0)
                    }
                    skip_ws(); c = ch()
                    if (c == ",") { pos++; continue }
                    if (c == "}") { pos++; break }
                    fail()
                }
                skip_ws()
                if (pos <= len) fail()
                if (!(("schema" in seen) && ("app" in seen) && ("install_mode" in seen) && ("app_dir" in seen) && ("active" in seen))) fail()
                if (v_app != "emocon" || v_mode != "portable" || v_dir == "") fail()
                if (v_schema == "2") {
                    if (!("owned_versions" in seen)) fail()
                    act_found = 0
                    for (i = 1; i <= owned_n; i++) {
                        if (owned[i] == v_active) act_found = 1
                    }
                    if (!act_found) fail()
                }
                exp_dir = ENVIRON["EMOCON_EXP_DIR"]
                if (exp_dir != "" && v_dir != exp_dir) fail()
                if (mode == "owned") {
                    print v_active
                    for (i = 1; i <= owned_n; i++) print owned[i]
                }
                exit 0
            }
        ' "$mf"
    }

    manifest_get_owned_versions() {
        local mf="$1" expected_dir="${2:-}"
        parse_install_manifest "$mf" "owned" "$expected_dir"
    }

    is_valid_manifest_for_dir() {
        local d="$1"
        local mf="$d/install.json"
        [ -f "$mf" ] && [ ! -L "$mf" ] || return 1
        local d_canon
        d_canon="$(canon_dir_path "$d")"
        parse_install_manifest "$mf" "validate" "$d_canon"
    }

    is_owned_emocon_dir() {
        local d="$1"
        # NEVER treat a Git checkout as an installed portable directory!
        if [ -e "$d/.git" ]; then
            return 1
        fi
        # If install.json exists (regular file or symlink), NEVER fall back to legacy recognition on failure!
        if [ -e "$d/install.json" ] || [ -L "$d/install.json" ]; then
            is_valid_manifest_for_dir "$d"
            return $?
        fi
        # Pre-versioned legacy portable layout: ONLY recognized when NO install.json exists at exact default APP_DIR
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

    file_sha256() {
        local p="$1"
        [ -f "$p" ] && [ ! -L "$p" ] || return 1
        sha256sum "$p" 2>/dev/null | awk '{print $1}'
    }

    # Stock legacy payloads through v2.1.2. CI checks the bridge files against Git tags.
    is_known_shipped_legacy_sha256() {
        local kind="$1" h="$2"
        case "${kind}:${h}" in
            svg:4414df6fc31ccd35e91a182a18ad6415f9272f61b8b5394e2e1ceac3e70ea03d|\
            css:7d2fd1f8ed510ab9a3ff0fb6920c67b095790bd25463b43e986189c0009da280|\
            css:a4d3af4254bedb9c5943dbf2fd2bd4086eee0377d6b5a80c06a7c229c3aaabf3|\
            css:7b98a358744582d183bcc016bcffd22562a871312b58ef3c86875696bce17eeb|\
            ulic:52628a63ba16da848503b8b1d2463064cb1a88f1d50c5cd840efda0d8ff2ed4d|\
            readme:a85c1a5ecc0abd7ea8ea1207f9843718c736bbc6d9bfc93ba375955d6bbe4d83|\
            readme:ba283fe2581844d9783963e65e475f5c615d579e2fc512cd77bb6125f91b2256|\
            readme:c1eba6cee0e4cb69e5dc55c3d8d5e6ee47afc1b6ff5124e081dadf2f05122c5c|\
            etest:8f3735cda1f92a779d78af67cf86066bb1f07143dc22f2ac29394d9bc57ab21a|\
            wpan:bd7a40d745342eca17faa3a6f76d07c379fa2775cc34fd20128aeff65c8a6c62|\
            cldr:6e892103b3cdb02404e4b55e67a4e1442287b91eeff4b552233dd87cfaa801b8|\
            ejson:938220dbe65fa4be9ff6150d6a57587f883b76e71f39a7593475aa2b9ac33f4e|\
            meta:31b8df4f6dbabdb977293e44829c34cb19185ee35048f277a5bc4fb87da0285e|\
            meta:6593dab61a40ee68d32c0ef23a71b83c25e52dc0bfd41ea1020b5f1f5eddb276|\
            ext:2d07903871664810d50ee86da9b3950ee50032d7e50e4e5ae6176a3d3bb5e48f|\
            ext:a12846bf64d7c4c55320267c21e38e4e917208dac1b83daa831fa82184e5a5b8|\
            ext:b5c2ded27d754ac7a463c36b66c01b04604d80a12a36b75abc5ee27550a4cf47|\
            impl:584e1f27a9b34106a3f35f87b5ee67af2e9b18887f76c57ea7eaa2debd268f83|\
            impl:7d826c62895b2454e3c3e972f21d020ecd035ad8dd88f705f08667be9ef11316|\
            impl:381eac3aae0539cc9610cf43e976e194c406eed455f155c81bbf9c18c66d1fec)
                return 0 ;;
        esac
        return 1
    }

    remove_legacy_emocon_files() {
        local d="$1" f h
        if [ -d "$d/assets" ] && [ ! -L "$d/assets" ] && [ -f "$d/assets/emocon.svg" ] && [ ! -e "$d/assets/.git" ]; then
            if [ -f "$d/assets/style.css" ] && [ ! -L "$d/assets/style.css" ]; then
                h="$(file_sha256 "$d/assets/style.css" || true)"
                if is_known_shipped_legacy_sha256 css "$h"; then
                    rm -f "$d/assets/style.css" 2>/dev/null || true
                fi
            fi
            if [ -f "$d/assets/emocon.svg" ] && [ ! -L "$d/assets/emocon.svg" ]; then
                h="$(file_sha256 "$d/assets/emocon.svg" || true)"
                if is_known_shipped_legacy_sha256 svg "$h"; then
                    rm -f "$d/assets/emocon.svg" 2>/dev/null || true
                fi
            fi
            rmdir "$d/assets" 2>/dev/null || true
        fi
        if [ -d "$d/data" ] && [ ! -L "$d/data" ] && [ -f "$d/data/emoji.json" ] && [ ! -e "$d/data/.git" ]; then
            local pair kind_k fn_k
            for pair in "etest:emoji-test.txt" "wpan:windows_panels.json" "cldr:cldr-emoji-en.tsv"; do
                kind_k="${pair%%:*}"
                fn_k="${pair#*:}"
                if [ -f "$d/data/$fn_k" ] && [ ! -L "$d/data/$fn_k" ]; then
                    h="$(file_sha256 "$d/data/$fn_k" || true)"
                    if is_known_shipped_legacy_sha256 "$kind_k" "$h"; then
                        rm -f "$d/data/$fn_k" 2>/dev/null || true
                    fi
                fi
            done
            if [ -f "$d/data/emoji.json" ] && [ ! -L "$d/data/emoji.json" ]; then
                h="$(file_sha256 "$d/data/emoji.json" || true)"
                if is_known_shipped_legacy_sha256 ejson "$h"; then
                    rm -f "$d/data/emoji.json" 2>/dev/null || true
                else
                    warn "Preserved customized or unrecognized legacy catalog '$d/data/emoji.json'."
                fi
            fi
            if [ -f "$d/data/README.md" ] && [ ! -L "$d/data/README.md" ]; then
                h="$(file_sha256 "$d/data/README.md" || true)"
                if is_known_shipped_legacy_sha256 readme "$h"; then
                    rm -f "$d/data/README.md" 2>/dev/null || true
                fi
            fi
            if [ -f "$d/data/UNICODE-LICENSE.txt" ] && [ ! -L "$d/data/UNICODE-LICENSE.txt" ]; then
                h="$(file_sha256 "$d/data/UNICODE-LICENSE.txt" || true)"
                if is_known_shipped_legacy_sha256 ulic "$h"; then
                    rm -f "$d/data/UNICODE-LICENSE.txt" 2>/dev/null || true
                fi
            fi
            rmdir "$d/data" 2>/dev/null || true
        fi
        if [ -d "$d/gnome-extension/emocon-bridge@emocon" ] && [ ! -L "$d/gnome-extension" ] && [ ! -L "$d/gnome-extension/emocon-bridge@emocon" ] && [ ! -e "$d/gnome-extension/emocon-bridge@emocon/.git" ]; then
            local bdir="$d/gnome-extension/emocon-bridge@emocon"
            local extra_found=0 ent bn
            while IFS= read -r -d '' ent; do
                bn="${ent##*/}"
                case "$bn" in
                    metadata.json|extension.js|bridge_impl.js)
                        if [ -L "$ent" ] || [ ! -f "$ent" ]; then extra_found=1; fi
                        ;;
                    *) extra_found=1 ;;
                esac
            done < <(find "$bdir" -maxdepth 1 -mindepth 1 -print0 2>/dev/null)
            if [ "$extra_found" -eq 0 ] && [ -f "$bdir/metadata.json" ]; then
                local hm he hi
                hm="$(file_sha256 "$bdir/metadata.json" || true)"
                he="$(file_sha256 "$bdir/extension.js" || true)"
                hi="$(file_sha256 "$bdir/bridge_impl.js" || true)"
                if is_known_shipped_legacy_sha256 meta "$hm" \
                    && { [ ! -e "$bdir/extension.js" ] || is_known_shipped_legacy_sha256 ext "$he"; } \
                    && { [ ! -e "$bdir/bridge_impl.js" ] || is_known_shipped_legacy_sha256 impl "$hi"; }; then
                    for f in metadata.json extension.js bridge_impl.js; do
                        rm -f "$bdir/$f" 2>/dev/null || true
                    done
                    rmdir "$bdir" 2>/dev/null || true
                    rmdir "$d/gnome-extension" 2>/dev/null || true
                fi
            fi
        fi
    }

    # Verified per-payload purge: NEVER runs rm -rf on an XDG root and NEVER uses broad extension
    # globs (*.txt, *.png, *.gif, *.webp). Removes ONLY structurally validated index entries,
    # Emocon's 16-hex generated payloads, clip-<16-hex>.txt edit files, prefixed online thumbs,
    # and hidden interrupted-ingestion temp files! Propagates find & rm errors via PURGE_RM_FAILED.
    purge_rm_verified_file() {
        local path="$1"
        [ -f "$path" ] && [ ! -L "$path" ] || return 0
        if ! rm -f "$path"; then
            warn "Failed to remove verified Emocon file: '$path'"
            PURGE_RM_FAILED=1
            return 1
        fi
        if [ -e "$path" ]; then
            warn "Verified Emocon file still exists after removal attempt: '$path'"
            PURGE_RM_FAILED=1
            return 1
        fi
        return 0
    }

    purge_list_files_to() {
        local dir="$1" out_file="$2"
        if ! find "$dir" -maxdepth 1 -mindepth 1 -type f -print0 > "$out_file" 2>/dev/null; then
            warn "Failed to enumerate directory during --purge: '$dir'"
            PURGE_RM_FAILED=1
            : > "$out_file"
            return 1
        fi
        return 0
    }

    # Strict structural RFC-8259 JSON parser for clip/index.json & gifs/index.json (shared AWK core):
    extract_index_ids() {
        local idx_file="$1" kind="${2:-clip}"
        [ -e "$idx_file" ] || [ -L "$idx_file" ] || return 0
        [ -f "$idx_file" ] && [ ! -L "$idx_file" ] || return 1
        EMOCON_INDEX_KIND="$kind" LC_ALL=C awk "${AWK_JSON_CORE}"'
            function parse_item_obj(    c, k, oid, item_id, has_id, item_is_img, has_is_img, tok) {
                skip_ws()
                if (ch() != "{") fail()
                pos++; skip_ws()
                oid = ++next_obj_id
                item_id = ""; has_id = 0; item_is_img = 0; has_is_img = 0
                if (ch() == "}") fail()
                while (1) {
                    skip_ws(); parse_string(); k = str_val; skip_ws()
                    if ((oid SUBSEP k) in seen_obj) fail()
                    seen_obj[oid SUBSEP k] = 1
                    if (ch() != ":") fail()
                    pos++; skip_ws()
                    if (k == "id") {
                        parse_string()
                        item_id = str_val
                        has_id = 1
                    } else if (kind == "clip" && k == "is_image") {
                        if (substr(src, pos, 4) == "true") { pos += 4; item_is_img = 1; has_is_img = 1 }
                        else if (substr(src, pos, 5) == "false") { pos += 5; item_is_img = 0; has_is_img = 1 }
                        else fail()
                    } else {
                        parse_any(1)
                    }
                    skip_ws(); c = ch()
                    if (c == ",") { pos++; continue }
                    if (c == "}") { pos++; break }
                    fail()
                }
                if (!has_id) fail()
                if (kind == "clip" && !has_is_img) fail()
                if (item_id == "" || item_id == "." || item_id == ".." || item_id !~ /^[0-9A-Za-z._-]+$/) fail()
                tok = (kind == "clip") ? ((item_is_img ? "img:" : "txt:") item_id) : ("gif:" item_id)
                ids[++id_n] = tok
                return 1
            }
            function parse_item_array(    c) {
                skip_ws()
                if (ch() != "[") fail()
                pos++; skip_ws()
                if (ch() == "]") { pos++; return 1 }
                while (1) {
                    parse_item_obj()
                    skip_ws(); c = ch()
                    if (c == ",") { pos++; continue }
                    if (c == "]") { pos++; return 1 }
                    fail()
                }
            }
            BEGIN {
                init_json_core(0); id_n = 0
                kind = ENVIRON["EMOCON_INDEX_KIND"]
                if (kind != "clip" && kind != "gif") fail()
            }
            { if (!first) src = src "\n"; src = src $0; first = 0 }
            END {
                if (first) fail()
                len = length(src); pos = 1
                skip_ws()
                if (ch() != "{") fail()
                pos++; skip_ws()
                if (ch() != "}") {
                    while (1) {
                        skip_ws(); parse_string(); k = str_val; skip_ws()
                        if (k in seen_top) fail()
                        seen_top[k] = 1
                        if (ch() != ":") fail()
                        pos++; skip_ws()
                        if (k == "items" || k == "trash") {
                            parse_item_array()
                        } else {
                            parse_any(0)
                        }
                        skip_ws(); c = ch()
                        if (c == ",") { pos++; continue }
                        if (c == "}") { pos++; break }
                        fail()
                    }
                } else {
                    pos++
                }
                skip_ws()
                if (pos <= len) fail()
                for (i = 1; i <= id_n; i++) {
                    if (!(ids[i] in emitted)) {
                        emitted[ids[i]] = 1
                        print ids[i]
                    }
                }
                exit 0
            }
        ' "$idx_file"
    }

    # Strict structural RFC-8259 JSON parser for config.json snippet image ownership (shared AWK core):
    extract_config_snippet_pngs() {
        local cfg_file="$1" target_dir_canon="$2"
        [ -e "$cfg_file" ] || [ -L "$cfg_file" ] || return 0
        [ -f "$cfg_file" ] && [ ! -L "$cfg_file" ] || return 1
        EMOCON_SNIP_DIR="$target_dir_canon" LC_ALL=C awk "${AWK_JSON_CORE}"'
            function parse_snippet_obj(    c, k, oid, sn_text, sn_is_img, pfx, base) {
                skip_ws()
                if (ch() != "{") fail()
                pos++; skip_ws()
                oid = ++next_obj_id
                sn_text = ""; sn_is_img = 0
                if (ch() == "}") { pos++; return 1 }
                while (1) {
                    skip_ws(); parse_string(); k = str_val; skip_ws()
                    if ((oid SUBSEP k) in seen_obj) fail()
                    seen_obj[oid SUBSEP k] = 1
                    if (ch() != ":") fail()
                    pos++; skip_ws()
                    if (k == "text") {
                        parse_string(); sn_text = str_val
                    } else if (k == "is_image") {
                        if (substr(src, pos, 4) == "true") { pos += 4; sn_is_img = 1 }
                        else if (substr(src, pos, 5) == "false") { pos += 5; sn_is_img = 0 }
                        else fail()
                    } else {
                        parse_any(1)
                    }
                    skip_ws(); c = ch()
                    if (c == ",") { pos++; continue }
                    if (c == "}") { pos++; break }
                    fail()
                }
                if (sn_is_img == 1 && snip_dir != "") {
                    pfx = snip_dir "/"
                    if (substr(sn_text, 1, length(pfx)) == pfx) {
                        base = substr(sn_text, length(pfx) + 1)
                        if (base != "" && base !~ /^\./ && index(base, "/") == 0 && index(base, "\\") == 0 && base ~ /^[0-9A-Za-z._-]+\.png$/) {
                            pngs[++png_n] = base
                        }
                    }
                }
                return 1
            }
            function parse_snippet_array(    c) {
                skip_ws()
                if (ch() != "[") fail()
                pos++; skip_ws()
                if (ch() == "]") { pos++; return 1 }
                while (1) {
                    parse_snippet_obj()
                    skip_ws(); c = ch()
                    if (c == ",") { pos++; continue }
                    if (c == "]") { pos++; return 1 }
                    fail()
                }
            }
            BEGIN {
                init_json_core(0); png_n = 0
                snip_dir = ENVIRON["EMOCON_SNIP_DIR"]
                sub(/\/+$/, "", snip_dir)
            }
            { if (!first) src = src "\n"; src = src $0; first = 0 }
            END {
                if (first) fail()
                len = length(src); pos = 1
                skip_ws()
                if (ch() != "{") fail()
                pos++; skip_ws()
                if (ch() != "}") {
                    while (1) {
                        skip_ws(); parse_string(); k = str_val; skip_ws()
                        if (k in seen_top) fail()
                        seen_top[k] = 1
                        if (ch() != ":") fail()
                        pos++; skip_ws()
                        if (k == "text_snippets" || k == "snippet_trash") {
                            parse_snippet_array()
                        } else {
                            parse_any(0)
                        }
                        skip_ws(); c = ch()
                        if (c == ",") { pos++; continue }
                        if (c == "}") { pos++; break }
                        fail()
                    }
                } else {
                    pos++
                }
                skip_ws()
                if (pos <= len) fail()
                for (i = 1; i <= png_n; i++) {
                    if (!(pngs[i] in emitted)) {
                        emitted[pngs[i]] = 1
                        print pngs[i]
                    }
                }
                exit 0
            }
        ' "$cfg_file"
    }

    has_ctrl_or_nl() {
        case "$1" in
            *$'\n'*|*$'\r'*) return 0 ;;
        esac
        [[ "$1" =~ [[:cntrl:]] ]]
    }

    name_in_newline_list() {
        local needle="$1" list="$2"
        [ -n "$needle" ] && [ -n "$list" ] || return 1
        ! has_ctrl_or_nl "$needle" || return 1
        printf '%s\n' "$list" | grep -Fqx -- "$needle"
    }

    purge_emocon_cfg_dir_payloads() {
        local d="$1"
        [ -d "$d" ] && [ ! -L "$d" ] || return 0
        if [ -e "$d/.git" ]; then
            warn "Skipped purging repository directory: '$d'"
            return 1
        fi
        local f
        for f in config.json integration.json next_pos.json; do
            if [ -f "$d/$f" ] && [ ! -L "$d/$f" ]; then
                purge_rm_verified_file "$d/$f" || true
            fi
        done
        return 0
    }

    purge_emocon_cache_dir_payloads() {
        local d="$1" cache_snip_pngs="$2" list_tmp="$3"
        local had_incomplete=0
        [ -d "$d" ] && [ ! -L "$d" ] || return 0
        if [ -e "$d/.git" ]; then
            warn "Skipped purging repository directory: '$d'"
            return 1
        fi
        if [ -f "$d/catalog-v2.bin" ] && [ ! -L "$d/catalog-v2.bin" ]; then
            purge_rm_verified_file "$d/catalog-v2.bin" || true
        fi
        if [ -d "$d/clip" ] && [ ! -L "$d/clip" ] && [ ! -e "$d/clip/.git" ]; then
            local clip_ids="" clip_idx_ok=1 ent bn stem
            if [ -e "$d/clip/index.json" ] || [ -L "$d/clip/index.json" ]; then
                if ! clip_ids="$(extract_index_ids "$d/clip/index.json" clip)"; then
                    warn "Could not validate '$d/clip/index.json'; preserving ambiguous non-hex files in clip/."
                    clip_ids=""
                    clip_idx_ok=0
                    had_incomplete=1
                fi
            fi
            if purge_list_files_to "$d/clip" "$list_tmp"; then
                while IFS= read -r -d '' ent; do
                    bn="${ent##*/}"
                    if has_ctrl_or_nl "$bn"; then continue; fi
                    if { [ "$bn" = "index.json" ] && [ "$clip_idx_ok" -eq 1 ]; } \
                        || [[ "$bn" =~ ^[0-9a-f]{16}\.(txt|png)$ ]] \
                        || [[ "$bn" =~ ^\.incoming-[0-9]+(-[0-9]+)?\.(tmp|png|gif|txt)$ ]] \
                        || [[ "$bn" =~ ^\.tmp-[0-9]+(-[0-9]+)?\.(tmp|png|gif|txt)$ ]]; then
                        purge_rm_verified_file "$ent" || true
                    elif [ "$clip_idx_ok" -eq 1 ] && [[ "$bn" == *.txt ]]; then
                        stem="${bn%.txt}"
                        if name_in_newline_list "txt:${stem}" "$clip_ids"; then
                            purge_rm_verified_file "$ent" || true
                        fi
                    elif [ "$clip_idx_ok" -eq 1 ] && [[ "$bn" == *.png ]]; then
                        stem="${bn%.png}"
                        if name_in_newline_list "img:${stem}" "$clip_ids"; then
                            purge_rm_verified_file "$ent" || true
                        fi
                    fi
                done < "$list_tmp"
            else
                had_incomplete=1
            fi

            if [ -d "$d/clip/edit" ] && [ ! -L "$d/clip/edit" ] && [ ! -e "$d/clip/edit/.git" ]; then
                if purge_list_files_to "$d/clip/edit" "$list_tmp"; then
                    while IFS= read -r -d '' ent; do
                        bn="${ent##*/}"
                        if has_ctrl_or_nl "$bn"; then continue; fi
                        if [[ "$bn" =~ ^clip-[0-9a-f]{16}\.txt$ ]] \
                            || [[ "$bn" =~ ^[0-9a-f]{16}\.txt$ ]] \
                            || [[ "$bn" =~ ^\.(incoming|tmp)-[0-9]+(-[0-9]+)?\.txt$ ]]; then
                            purge_rm_verified_file "$ent" || true
                        elif [ "$clip_idx_ok" -eq 1 ] && [[ "$bn" == clip-*.txt ]]; then
                            stem="${bn#clip-}"
                            stem="${stem%.txt}"
                            if name_in_newline_list "txt:${stem}" "$clip_ids"; then
                                purge_rm_verified_file "$ent" || true
                            fi
                        fi
                    done < "$list_tmp"
                else
                    had_incomplete=1
                fi
                rmdir "$d/clip/edit" 2>/dev/null || true
            fi

            if [ -d "$d/clip/snippets" ] && [ ! -L "$d/clip/snippets" ] && [ ! -e "$d/clip/snippets/.git" ]; then
                if purge_list_files_to "$d/clip/snippets" "$list_tmp"; then
                    while IFS= read -r -d '' ent; do
                        bn="${ent##*/}"
                        if has_ctrl_or_nl "$bn"; then continue; fi
                        if [[ "$bn" =~ ^[0-9a-f]{16}\.png$ ]] \
                            || [[ "$bn" =~ ^\.(incoming|tmp)-[0-9]+(-[0-9]+)?\.(tmp|png)$ ]] \
                            || name_in_newline_list "$bn" "$cache_snip_pngs"; then
                            purge_rm_verified_file "$ent" || true
                        fi
                    done < "$list_tmp"
                else
                    had_incomplete=1
                fi
                rmdir "$d/clip/snippets" 2>/dev/null || true
            fi
            rmdir "$d/clip" 2>/dev/null || true
        fi

        if [ -d "$d/gif-cache" ] && [ ! -L "$d/gif-cache" ] && [ ! -e "$d/gif-cache/.git" ]; then
            local ent bn
            if purge_list_files_to "$d/gif-cache" "$list_tmp"; then
                while IFS= read -r -d '' ent; do
                    bn="${ent##*/}"
                    if has_ctrl_or_nl "$bn"; then continue; fi
                    if [ "$bn" = "index.json" ] \
                        || [[ "$bn" =~ ^\.search-[0-9]+(-[0-9]+)?\.json$ ]] \
                        || [[ "$bn" =~ ^\.(dl|tmp|incoming)-[0-9]+(-[0-9]+)?\.(tmp|gif|json)$ ]]; then
                        purge_rm_verified_file "$ent" || true
                    fi
                done < "$list_tmp"
            else
                had_incomplete=1
            fi

            if [ -d "$d/gif-cache/thumbs" ] && [ ! -L "$d/gif-cache/thumbs" ] && [ ! -e "$d/gif-cache/thumbs/.git" ]; then
                if purge_list_files_to "$d/gif-cache/thumbs" "$list_tmp"; then
                    while IFS= read -r -d '' ent; do
                        bn="${ent##*/}"
                        if has_ctrl_or_nl "$bn"; then continue; fi
                        if [[ "$bn" =~ ^emocon_thumb_[0-9A-Za-z._-]+\.gif$ ]] \
                            || [[ "$bn" =~ ^[0-9a-f]{16}\.gif$ ]] \
                            || [[ "$bn" =~ ^\.(tmp|dl|incoming)-[0-9]+(-[0-9]+)?\.(tmp|gif)$ ]]; then
                            purge_rm_verified_file "$ent" || true
                        fi
                    done < "$list_tmp"
                else
                    had_incomplete=1
                fi
                rmdir "$d/gif-cache/thumbs" 2>/dev/null || true
            fi
            rmdir "$d/gif-cache" 2>/dev/null || true
        fi
        return "$had_incomplete"
    }

    purge_emocon_data_dir_payloads() {
        local d="$1" data_snip_pngs="$2" list_tmp="$3"
        local had_incomplete=0
        [ -d "$d" ] && [ ! -L "$d" ] || return 0
        if [ -e "$d/.git" ]; then
            warn "Skipped purging repository directory: '$d'"
            return 1
        fi
        if [ -d "$d/gifs" ] && [ ! -L "$d/gifs" ] && [ ! -e "$d/gifs/.git" ]; then
            local gif_ids="" gif_idx_ok=1 ent bn stem
            if [ -e "$d/gifs/index.json" ] || [ -L "$d/gifs/index.json" ]; then
                if ! gif_ids="$(extract_index_ids "$d/gifs/index.json" gif)"; then
                    warn "Could not validate '$d/gifs/index.json'; preserving ambiguous non-hex files in gifs/."
                    gif_ids=""
                    gif_idx_ok=0
                    had_incomplete=1
                fi
            fi
            if purge_list_files_to "$d/gifs" "$list_tmp"; then
                while IFS= read -r -d '' ent; do
                    bn="${ent##*/}"
                    if has_ctrl_or_nl "$bn"; then continue; fi
                    if { [ "$bn" = "index.json" ] && [ "$gif_idx_ok" -eq 1 ]; } \
                        || [[ "$bn" =~ ^[0-9a-f]{16}\.gif$ ]] \
                        || [[ "$bn" =~ ^\.(incoming|dl|tmp)-[0-9]+(-[0-9]+)?\.(tmp|gif)$ ]]; then
                        purge_rm_verified_file "$ent" || true
                    elif [ "$gif_idx_ok" -eq 1 ] && [[ "$bn" == *.gif ]]; then
                        stem="${bn%.gif}"
                        if name_in_newline_list "gif:${stem}" "$gif_ids"; then
                            purge_rm_verified_file "$ent" || true
                        fi
                    fi
                done < "$list_tmp"
            else
                had_incomplete=1
            fi
            rmdir "$d/gifs" 2>/dev/null || true
        fi
        if [ -d "$d/snippets" ] && [ ! -L "$d/snippets" ] && [ ! -e "$d/snippets/.git" ]; then
            local ent bn
            if purge_list_files_to "$d/snippets" "$list_tmp"; then
                while IFS= read -r -d '' ent; do
                    bn="${ent##*/}"
                    if has_ctrl_or_nl "$bn"; then continue; fi
                    if [[ "$bn" =~ ^[0-9a-f]{16}\.png$ ]] \
                        || [[ "$bn" =~ ^\.(incoming|tmp)-[0-9]+(-[0-9]+)?\.(tmp|png)$ ]] \
                        || name_in_newline_list "$bn" "$data_snip_pngs"; then
                        purge_rm_verified_file "$ent" || true
                    fi
                done < "$list_tmp"
            else
                had_incomplete=1
            fi
            rmdir "$d/snippets" 2>/dev/null || true
        fi
        if ! rmdir "$d" 2>/dev/null; then
            warn "Preserved unrecognized files left inside '$d' during --purge."
            had_incomplete=1
        fi
        return "$had_incomplete"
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

    is_emocon_proc_pid() {
        local pid="$1" comm="$2" exe_t
        if [ "$comm" = "emocon-blood" ] || [ "$comm" = "emocon" ]; then
            return 0
        fi
        exe_t="$(proc_exe_clean "$pid")"
        case "$exe_t" in
            */emocon-blood|*/emocon) return 0 ;;
        esac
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
            is_emocon_proc_pid "$pid" "$comm" || continue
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
            is_emocon_proc_pid "$pid" "$comm" || continue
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
    # Fail closed if an adjacent install.json exists (outside a Git checkout) but is invalid/tampered!
    if [ -z "$EXPLICIT_APP_DIR" ] && [ -n "$SCRIPT_DIR" ]; then
        if [ ! -e "$SCRIPT_DIR/.git" ] && { [ -e "$SCRIPT_DIR/install.json" ] || [ -L "$SCRIPT_DIR/install.json" ]; }; then
            if is_valid_manifest_for_dir "$SCRIPT_DIR"; then
                APP_DIR="$SCRIPT_DIR"
            else
                die "Refusing to proceed: adjacent manifest '$SCRIPT_DIR/install.json' is invalid or tampered."
            fi
        fi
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
            local app_canon_rm
            app_canon_rm="$(canon_dir_path "$APP_DIR")"
            if [ -f "$mf" ] && [ ! -L "$mf" ]; then
                had_manifest=1
                local owned_out slug
                if ! owned_out="$(manifest_get_owned_versions "$mf" "$app_canon_rm")"; then
                    die "Refusing to remove '$APP_DIR': invalid or tampered install.json manifest."
                fi
                while IFS= read -r slug; do
                    [ -n "$slug" ] || continue
                    is_valid_slug "$slug" || continue
                    if [ -d "$APP_DIR/versions/$slug" ] && [ ! -L "$APP_DIR/versions/$slug" ]; then
                        rm -rf "$APP_DIR/versions/$slug"
                    fi
                done < <(printf '%s\n' "$owned_out" | sort -u)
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
            local cfg_canon cache_canon held_cfg_lock=0 held_cache_lock=0 same_lock_inode=0
            local old_umask_p PURGE_RM_FAILED=0
            cfg_canon="$(canon_dir_path "$cfg_dir")"
            cache_canon="$(canon_dir_path "$cache_dir")"
            if [ -L "$cfg_dir" ] || [ -e "$cfg_dir/.git" ]; then
                die "Refusing to --purge symlink or repository directory: '${cfg_dir}'."
            fi
            if [ -L "$cfg_dir/instance.lock" ]; then
                die "Refusing symlink profile lock '${cfg_dir}/instance.lock'."
            fi
            # Create and acquire primary profile lock EVEN IF initially absent, and keep its pathname
            # intact + fd locked across ALL THREE payload purges (cfg, cache, data) so no concurrent
            # Emocon instance can acquire ownership mid-purge!
            if [ ! -e "$cfg_dir" ]; then
                mkdir -p "$cfg_dir" || die "Could not create '${cfg_dir}' for exclusive purge lock."
                chmod 0700 "$cfg_dir" 2>/dev/null || true
            fi
            old_umask_p="$(umask)"
            umask 077
            exec 8>>"$cfg_dir/instance.lock" || {
                umask "$old_umask_p"
                die "Could not open profile lock '${cfg_dir}/instance.lock'."
            }
            umask "$old_umask_p"
            if [ -L "$cfg_dir/instance.lock" ] || [ ! -f "$cfg_dir/instance.lock" ]; then
                exec 8<&-
                die "Refusing unsafe profile lock '${cfg_dir}/instance.lock'."
            fi
            if ! flock -n 8; then
                exec 8<&-
                die "Profile lock '${cfg_dir}/instance.lock' is held by a running Emocon instance; quit it (Ctrl+Q) before --purge."
            fi
            held_cfg_lock=1

            # Also create & hold any distinct legacy cache lock EVEN IF cache_dir/instance.lock is absent!
            if [ "$cfg_canon" = "$cache_canon" ]; then
                same_lock_inode=1
            else
                if [ -L "$cache_dir" ] || [ -e "$cache_dir/.git" ]; then
                    exec 8<&-
                    die "Refusing to --purge symlink or repository cache directory: '${cache_dir}'."
                fi
                if [ ! -e "$cache_dir" ]; then
                    mkdir -p "$cache_dir" || {
                        exec 8<&-
                        die "Could not create '${cache_dir}' for exclusive legacy purge lock."
                    }
                    chmod 0700 "$cache_dir" 2>/dev/null || true
                fi
                if [ -e "$cache_dir/instance.lock" ] && [ "$cfg_dir/instance.lock" -ef "$cache_dir/instance.lock" ]; then
                    same_lock_inode=1
                fi
                if [ "$same_lock_inode" -eq 0 ]; then
                    if [ -L "$cache_dir/instance.lock" ]; then
                        exec 8<&-
                        die "Refusing symlink legacy profile lock '${cache_dir}/instance.lock'."
                    fi
                    old_umask_p="$(umask)"
                    umask 077
                    exec 7>>"$cache_dir/instance.lock" || {
                        umask "$old_umask_p"
                        exec 8<&-
                        die "Could not open legacy profile lock '${cache_dir}/instance.lock'."
                    }
                    umask "$old_umask_p"
                    if [ -L "$cache_dir/instance.lock" ] || [ ! -f "$cache_dir/instance.lock" ]; then
                        exec 7<&-
                        exec 8<&-
                        die "Refusing unsafe legacy profile lock '${cache_dir}/instance.lock'."
                    fi
                    if ! flock -n 7; then
                        exec 7<&-
                        exec 8<&-
                        die "Legacy profile lock '${cache_dir}/instance.lock' is held by a running Emocon instance; quit it (Ctrl+Q) before --purge."
                    fi
                    held_cache_lock=1
                fi
            fi

            # Refuse to purge shared profile data if ANY Emocon process (emocon-blood or emocon) still uses it!
            if [ -n "$(list_emocon_pids_for_profile "$cfg_canon")" ]; then
                [ "$held_cache_lock" -eq 1 ] && exec 7<&-
                [ "$held_cfg_lock" -eq 1 ] && exec 8<&-
                die "Another Emocon process (for example, a system package install) is still using '${cfg_dir}'; quit it (Ctrl+Q) before --purge."
            fi

            # Snapshot config-referenced snippet PNG basenames per exact storage root BEFORE deleting config.json
            local cfg_data_snip_pngs="" cfg_cache_snip_pngs="" partial_purge=0
            if [ -e "$cfg_dir/config.json" ] || [ -L "$cfg_dir/config.json" ]; then
                if ! cfg_data_snip_pngs="$(extract_config_snippet_pngs "$cfg_dir/config.json" "$(canon_dir_path "$data_dir/snippets")")"; then
                    warn "Could not validate '$cfg_dir/config.json'; preserving ambiguous non-hex snippet PNGs."
                    cfg_data_snip_pngs=""
                    cfg_cache_snip_pngs=""
                    partial_purge=1
                else
                    cfg_cache_snip_pngs="$(extract_config_snippet_pngs "$cfg_dir/config.json" "$(canon_dir_path "$cache_dir/clip/snippets")" || true)"
                fi
            fi

            _EMOCON_TMP_DIR="$(mktemp -d "${TMPDIR:-/tmp}/emocon-purge.XXXXXX")"
            local purge_list_tmp="${_EMOCON_TMP_DIR}/files.list"
            purge_emocon_cfg_dir_payloads "$cfg_dir" || partial_purge=1
            purge_emocon_cache_dir_payloads "$cache_dir" "$cfg_cache_snip_pngs" "$purge_list_tmp" || partial_purge=1
            purge_emocon_data_dir_payloads "$data_dir" "$cfg_data_snip_pngs" "$purge_list_tmp" || partial_purge=1
            # Explicitly enumerate preserved recovery backups (*.corrupt*.bak) because they may contain settings, keys, or history!
            local bak_f bak_dir
            for bak_dir in "$cfg_dir" "$cache_dir/clip" "$data_dir/gifs"; do
                if [ -d "$bak_dir" ] && [ ! -L "$bak_dir" ]; then
                    while IFS= read -r -d '' bak_f; do
                        warn "Preserved recovery backup '${bak_f}' during --purge (may contain settings, API keys, or history; remove manually if no longer needed)."
                        partial_purge=1
                    done < <(find "$bak_dir" -maxdepth 1 -mindepth 1 -name '*.corrupt*.bak*' -print0 2>/dev/null)
                fi
            done

            # ONLY AFTER ALL 3 PAYLOAD PURGES COMPLETE: unlink lock pathnames, rmdir empty dirs, close fds!
            if [ "$held_cache_lock" -eq 1 ]; then
                purge_rm_verified_file "$cache_dir/instance.lock" || true
                if [ -d "$cache_dir" ] && ! rmdir "$cache_dir" 2>/dev/null; then
                    warn "Preserved unrecognized files left inside '$cache_dir' during --purge."
                    partial_purge=1
                fi
                exec 7<&-
            elif [ -d "$cache_dir" ] && [ ! -L "$cache_dir" ] && [ ! -e "$cache_dir/.git" ] && [ "$same_lock_inode" -eq 0 ]; then
                if ! rmdir "$cache_dir" 2>/dev/null; then
                    warn "Preserved unrecognized files left inside '$cache_dir' during --purge."
                    partial_purge=1
                fi
            fi
            if [ "$held_cfg_lock" -eq 1 ]; then
                purge_rm_verified_file "$cfg_dir/instance.lock" || true
                if [ -d "$cfg_dir" ] && ! rmdir "$cfg_dir" 2>/dev/null; then
                    warn "Preserved unrecognized files left inside '$cfg_dir' during --purge."
                    partial_purge=1
                fi
                exec 8<&-
            fi

            if [ "$PURGE_RM_FAILED" -ne 0 ]; then
                die "Failed to remove one or more verified Emocon data files during --purge."
            fi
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

    # Require explicit --local for offline/local installation so an online bootstrap can NEVER be
    # silently redirected to unverified adjacent files (e.g. in /tmp) bypassing SHA-256 verification!
    local LOCAL_SRC=""
    if [ "$FORCE_LOCAL" -eq 1 ]; then
        if [ -f "./emocon-blood" ] && [ -f "./data/emoji.json" ] && [ -f "./data/windows_panels.json" ] && [ -f "./assets/style.css" ]; then
            LOCAL_SRC="$(pwd -P)"
        elif [ -n "$SCRIPT_DIR" ] && [ -f "$SCRIPT_DIR/emocon-blood" ] && [ -f "$SCRIPT_DIR/data/emoji.json" ] && [ -f "$SCRIPT_DIR/data/windows_panels.json" ] && [ -f "$SCRIPT_DIR/assets/style.css" ]; then
            LOCAL_SRC="$SCRIPT_DIR"
        else
            die "--local requested, but emocon-blood, data/emoji.json, data/windows_panels.json, and assets/style.css were not found (run 'make build-data' first in a fresh checkout)."
        fi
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
    local APP_DIR_CANON_PRE
    APP_DIR_CANON_PRE="$(canon_dir_path "$APP_DIR")"
    local -a OLD_OWNED_SLUGS=()
    if [ -f "$APP_DIR/install.json" ] && [ ! -L "$APP_DIR/install.json" ]; then
        cp "$APP_DIR/install.json" "$TMP_DIR/prev_install.json"
        _EMOCON_PREV_MANIFEST="$TMP_DIR/prev_install.json"
        local old_owned_out old_s
        if ! old_owned_out="$(manifest_get_owned_versions "$APP_DIR/install.json" "$APP_DIR_CANON_PRE")"; then
            die "Existing '$APP_DIR/install.json' is invalid or tampered; refusing to upgrade."
        fi
        while IFS= read -r old_s; do
            [ -n "$old_s" ] && OLD_OWNED_SLUGS+=("$old_s")
        done < <(printf '%s\n' "$old_owned_out" | sort -u)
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

    # Snapshot pre-existing user desktop launcher files (including symlinks & modes) ONLY when
    # running --setup (never config.json / integration.json, whose rollback is owned authoritatively
    # inside Blood's exclusive profile lock, and never under --no-shortcuts!).
    if [ -n "${_EMOCON_PREV_TARGET:-}" ] || [ "$HAD_LEGACY_LAYOUT" -eq 1 ]; then
        _EMOCON_HAD_PRE_DESKTOP=1
    fi
    if [ "$NO_SHORTCUTS" -eq 0 ]; then
        _EMOCON_PREV_DESKTOP_DIR="$TMP_DIR/prev_desktop"
        mkdir -p "$_EMOCON_PREV_DESKTOP_DIR"
        _EMOCON_DESKTOP_TOGGLE="${BIN_DIR%/}/emocon-toggle"
        _EMOCON_DESKTOP_ENTRY="${XDG_DATA_ROOT%/}/applications/emocon.desktop"
        _EMOCON_DESKTOP_ICON="${XDG_DATA_ROOT%/}/icons/hicolor/scalable/apps/emocon.svg"
        _EMOCON_DESKTOP_SYM_ICON="${XDG_DATA_ROOT%/}/icons/hicolor/symbolic/apps/emocon-symbolic.svg"
        _emocon_snapshot_desktop_item "$_EMOCON_DESKTOP_TOGGLE" "$_EMOCON_PREV_DESKTOP_DIR/emocon-toggle"
        _emocon_snapshot_desktop_item "$_EMOCON_DESKTOP_ENTRY" "$_EMOCON_PREV_DESKTOP_DIR/emocon.desktop"
        _emocon_snapshot_desktop_item "$_EMOCON_DESKTOP_ICON" "$_EMOCON_PREV_DESKTOP_DIR/emocon.svg"
        _emocon_snapshot_desktop_item "$_EMOCON_DESKTOP_SYM_ICON" "$_EMOCON_PREV_DESKTOP_DIR/emocon-symbolic.svg"
    fi

    mkdir -p "$APP_DIR/versions" "$BIN_DIR"
    local APP_DIR_CANON
    APP_DIR_CANON="$(canon_dir_path "$APP_DIR")"

    # Stage immutable version directory exclusively on the SAME filesystem as APP_DIR
    local VER_SLUG CAND_DIR
    VER_SLUG="$(printf '%s-%s-%s' "$RESOLVED_TAG" "$(date -u +%Y%m%d%H%M%S)" "$$" | tr -cd '0-9A-Za-z._-')"
    CAND_DIR="$APP_DIR/versions/$VER_SLUG"
    mkdir "$CAND_DIR" || die "Failed to create exclusive staging directory: '$CAND_DIR'"
    _EMOCON_CAND_DIR="$CAND_DIR"
    cp "$SRC_ROOT/emocon-blood" "$CAND_DIR/emocon-blood"
    chmod 0755 "$CAND_DIR/emocon-blood"
    cp -R "$SRC_ROOT/assets" "$CAND_DIR/assets"
    _EMOCON_GEN_ICON="$CAND_DIR/assets/emocon.svg"
    _EMOCON_GEN_SYM_ICON="$CAND_DIR/assets/emocon-symbolic.svg"
    cp -R "$SRC_ROOT/data" "$CAND_DIR/data"
    if [ -d "$SRC_ROOT/gnome-extension" ]; then
        cp -R "$SRC_ROOT/gnome-extension" "$CAND_DIR/gnome-extension"
    fi
    local doc
    for doc in README.md DESIGN.md GIF_DESIGN.md UI_GOVERNANCE.md PRIVACY.md LICENSE; do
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
        local setup_rc=0
        local -a setup_args=(--setup)
        if [ "$NO_SNIPS_SHORTCUT" -eq 1 ]; then
            setup_args+=(--no-snips-shortcut)
        fi
        (cd "$APP_DIR/current" && "$APP_DIR/current/emocon-blood" "${setup_args[@]}") >"$TMP_DIR/setup.log" 2>&1 || setup_rc=$?
        if [ -s "$TMP_DIR/setup.log" ]; then
            sed 's/^/  /' "$TMP_DIR/setup.log"
        fi
        if [ "$setup_rc" -ne 0 ]; then
            if [ "$setup_rc" -eq 75 ]; then
                # Explicit pre-mutation rejection (exit 75: lock conflict, bridge preflight, or shortcut preflight):
                # zero desktop files or GNOME settings were modified, so leave existing symlinks/files untouched!
                _EMOCON_ROLLBACK_SETUP=0
            fi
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
            if ! rm -rf "$APP_DIR/versions/$old_slug" 2>/dev/null || [ -e "$APP_DIR/versions/$old_slug" ]; then
                warn "Could not prune old version '$old_slug'; keeping tracked in manifest for future cleanup."
                KEPT_LIVE_SLUGS+=("$old_slug")
            fi
        fi
    done
    # Rewrite final manifest keeping any live old version tracked so future cleanup removes it
    write_install_manifest "${KEPT_LIVE_SLUGS[@]+"${KEPT_LIVE_SLUGS[@]}"}"

    ok "Installed ${INSTALLED_VER} to ${APP_DIR}"

    local DOC_JSON=""
    DOC_JSON="$("$APP_DIR/current/emocon-blood" --doctor --json 2>/dev/null || true)"
    local DOC_BRIDGE_READY=0 DOC_BRIDGE_TEXT=0 DOC_BRIDGE_PASTE=0 DOC_IBUS_READY=0 DOC_MAIN_BOUND=0 DOC_PERIOD_BOUND=0 DOC_SEMI_BOUND=0 DOC_SNIPS_BOUND=0 DOC_CLIP_ON=0
    local DOC_BRIDGE_ST=""
    grep -q '"bridge_ready":true' <<< "$DOC_JSON" && DOC_BRIDGE_READY=1 || true
    grep -q '"bridge_text_ready":true' <<< "$DOC_JSON" && DOC_BRIDGE_TEXT=1 || true
    grep -q '"bridge_paste_ready":true' <<< "$DOC_JSON" && DOC_BRIDGE_PASTE=1 || true
    grep -q '"ibus_ready":true' <<< "$DOC_JSON" && DOC_IBUS_READY=1 || true
    grep -q '"main_shortcut_bound":true' <<< "$DOC_JSON" && DOC_MAIN_BOUND=1 || true
    grep -q '"shortcut_period_bound":true' <<< "$DOC_JSON" && DOC_PERIOD_BOUND=1 || true
    grep -q '"shortcut_semicolon_bound":true' <<< "$DOC_JSON" && DOC_SEMI_BOUND=1 || true
    grep -q '"snips_shortcut_bound":true' <<< "$DOC_JSON" && DOC_SNIPS_BOUND=1 || true
    grep -q '"clipboard_enabled":true' <<< "$DOC_JSON" && DOC_CLIP_ON=1 || true
    DOC_BRIDGE_ST="$(printf '%s' "$DOC_JSON" | sed -n 's/.*"bridge_status":"\([^"]*\)".*/\1/p' | head -n1)"
    local MAIN_KEY_LABEL="Super+."
    if [ "$DOC_PERIOD_BOUND" -eq 0 ] && [ "$DOC_SEMI_BOUND" -eq 1 ]; then
        MAIN_KEY_LABEL="Super+;"
    fi

    if [ "$NO_SHORTCUTS" -eq 1 ]; then
        printf '\n%s✓ Emocon installed%s\n' "${BOLD}" "${RESET}"
        printf '  • Launch Emocon: %s%s/emocon%s\n' "${BOLD}" "$BIN_DIR" "${RESET}"
        printf '  • Enable desktop launcher, shortcuts & GNOME bridge anytime: %s%s/emocon --setup%s\n' "${BOLD}" "$BIN_DIR" "${RESET}"
    elif is_gnome_desktop; then
        if [ -z "${EMOCON_NO_GSETTINGS:-}" ] && [ "$DOC_MAIN_BOUND" -eq 0 ]; then
            printf '\n%s✓ Emocon installed%s\n' "${BOLD}" "${RESET}"
            printf '  Your preferred shortcut is not bound or already in use.\n'
            printf '  Open Emocon from the applications menu or run %s%s/emocon --setup%s.\n' "${BOLD}" "$BIN_DIR" "${RESET}"
        elif [ "${XDG_SESSION_TYPE:-}" = "wayland" ] && [ "$DOC_BRIDGE_READY" -eq 0 ]; then
            printf '\n%s✓ Emocon is ready to use%s\n' "${BOLD}" "${RESET}"
            printf '  1. Click inside a message or document.\n'
            printf '  2. Press %s%s%s, type %slaugh%s, and press %sEnter%s.\n\n' "${BOLD}" "$MAIN_KEY_LABEL" "${RESET}" "${BOLD}" "${RESET}" "${BOLD}" "${RESET}"
            if [ "$DOC_BRIDGE_TEXT" -eq 1 ]; then
                printf '  Text insertion:   Direct (GNOME Wayland bridge v2)\n'
            elif [ "$DOC_IBUS_READY" -eq 1 ]; then
                printf '  Text insertion:   IBus available\n'
            else
                printf '  Text insertion:   Copy, then Ctrl+V\n'
            fi
            if [ "$DOC_BRIDGE_PASTE" -eq 1 ]; then
                printf '  GIFs and images:  Automated paste + drag-and-drop\n'
            else
                printf '  GIFs and images:  Copy, then Ctrl+V\n'
            fi
            if [ "$DOC_SNIPS_BOUND" -eq 1 ]; then
                printf '  Snips shortcut:   %sSuper+V%s (GNOME notification tray stays on Super+M)\n' "${BOLD}" "${RESET}"
            fi
            case "$DOC_BRIDGE_ST" in
                disabled)
                    printf '\n  %sGNOME bridge extension is currently disabled in GNOME Shell.%s\n' "${YELLOW}${BOLD}" "${RESET}"
                    printf '  Re-enable it anytime in the Extensions app or with %sgnome-extensions enable emocon-bridge@emocon%s.\n' "${BOLD}" "${RESET}"
                    ;;
                user_extensions_disabled)
                    printf '\n  %sGNOME user extensions are globally disabled.%s\n' "${YELLOW}${BOLD}" "${RESET}"
                    printf '  Emocon works via IBus/clipboard; enable user extensions in GNOME Extensions for Wayland auto-paste.\n'
                    ;;
                partial|unavailable)
                    printf '\n  %sGNOME integration is partially active or unavailable%s — run %s%s/emocon --doctor%s for details.\n' "${YELLOW}${BOLD}" "${RESET}" "${BOLD}" "$BIN_DIR" "${RESET}"
                    ;;
                *)
                    printf '\n  %sLog out and back in once to activate GNOME integration.%s\n' "${YELLOW}${BOLD}" "${RESET}"
                    printf '  You can keep using Emocon in the meantime.\n'
                    ;;
            esac
        else
            printf '\n%s✓ Emocon is ready%s\n' "${BOLD}" "${RESET}"
            printf '  1. Click inside a message or document.\n'
            printf '  2. Press %s%s%s\n' "${BOLD}" "$MAIN_KEY_LABEL" "${RESET}"
            printf '  3. Type %slaugh%s and press %sEnter%s.\n\n' "${BOLD}" "${RESET}" "${BOLD}" "${RESET}"
            if [ "$DOC_SNIPS_BOUND" -eq 1 ]; then
                printf '  %sSuper+V%s opens Snips & Clipboard.\n' "${BOLD}" "${RESET}"
            fi
            if [ "$DOC_CLIP_ON" -eq 1 ]; then
                printf '  Clipboard history is on and stored locally.\n'
            fi
            printf '  Settings & shortcuts: %sCtrl+/%s\n' "${BOLD}" "${RESET}"
        fi
    else
        printf '\n%s✓ Emocon installed%s\n' "${BOLD}" "${RESET}"
        printf '  • Open Emocon from your applications menu or run %s%s/emocon%s\n' "${BOLD}" "$BIN_DIR" "${RESET}"
        printf '  • Bind these commands in your desktop shortcut settings (KDE / Hyprland / Sway / XFCE):\n'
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
        printf '  • Uninstall anytime: %s(tmp="$(mktemp)" && trap '\''rm -f "$tmp"'\'' EXIT && curl -fsSL https://github.com/%s/releases/latest/download/install.sh -o "$tmp" && bash "$tmp" --uninstall)%s\n' "${DIM}" "$REPO" "${RESET}"
    fi
}

main "$@"
