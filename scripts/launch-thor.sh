#!/usr/bin/env bash
set -euo pipefail
# Copy this beside the native Starship executable and its asset archives.
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
# The game detects Armada's secondary Gamescope without changing the primary session.
export STARSHIP_DUAL="${STARSHIP_DUAL:-1}"
exec ./Starship "$@"
