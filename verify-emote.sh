#!/usr/bin/env bash
# Prove Emote is its own artifact: identity, provenance, hashes, and a clean-room grep.
# The forbidden-name pattern is assembled at runtime so this script does not match itself.
set -uo pipefail

cd "$(dirname "$0")" || exit 1
P="s""mile|mij""orus"
APP_ID="io.github.reneshizzle.Emote"

echo "== git =="
git rev-parse --short HEAD 2>/dev/null || echo "not a git repository"
git log --oneline 2>/dev/null | head -20
echo "commits: $(git rev-list --count HEAD 2>/dev/null || echo 0)"

echo
echo "== identity =="
printf 'app id      %s\n' "$APP_ID"
printf 'config dir  %s\n' "$HOME/.config/emote"
printf 'entry point %s\n' "$PWD/emote.py"
printf 'desktop id  %s\n' "$APP_ID.desktop"

echo
echo "== clean-room grep, whole words (must be empty) =="
HITS="$(grep -rniE --exclude=verify-emote.sh --exclude-dir=.git "\\b($P)\\b" . 2>/dev/null)"
if [ -n "$HITS" ]; then printf '%s\n' "$HITS"; else echo "clean"; fi

echo
echo "== file hashes (source only) =="
find . -path ./.git -prune -o -path ./data -prune -o -type f -name '*.py' -print0 2>/dev/null \
  | sort -z | xargs -0 sha256sum 2>/dev/null | sed 's| \./| |'

echo
echo "== dataset origin =="
sed -n '1,3p' data/emoji-test.txt 2>/dev/null
sha256sum data/emoji-test.txt 2>/dev/null

echo
echo "== runtime (if running) =="
pgrep -af 'emote\.py' || echo "emote.py not running"
busctl --user list 2>/dev/null | grep -F "$APP_ID" || echo "no bus name owned"
