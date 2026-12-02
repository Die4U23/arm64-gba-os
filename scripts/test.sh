#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
make --no-print-directory build/kernel.elf
export PYTHONDONTWRITEBYTECODE=1
exec python3 tools/run_qemu_tests.py "$@"
