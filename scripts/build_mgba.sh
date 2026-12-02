#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
make -f tools/mgba.mk -j"${JOBS:-$(nproc)}" all
