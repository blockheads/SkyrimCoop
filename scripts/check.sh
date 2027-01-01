#!/usr/bin/env bash
# The offline gate for code and harness changes: scripts/check.py, which lists its options.
cd "$(dirname "${BASH_SOURCE[0]}")/.." && exec scripts/py scripts/check.py "$@"
