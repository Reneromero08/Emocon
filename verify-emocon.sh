#!/usr/bin/env bash
# Legacy entry point kept for compatibility: the canonical gate is tools/check.sh.
set -euo pipefail
cd "$(dirname "$0")"
exec make check
