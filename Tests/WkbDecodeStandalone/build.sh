#!/bin/bash
# Standalone validation for the native WKB decoder — no heavydb build
# needed. Generates shapely ground truth, compiles the in-tree decoder
# against the harness, runs correctness + throughput.
# Usage: bash Tests/WkbDecodeStandalone/build.sh
set -e
cd "$(dirname "$0")/../.."
WORK=${WORK:-/tmp/wkbtest}
mkdir -p "$WORK"
python3 -m venv "$WORK/venv" 2>/dev/null || true
"$WORK/venv/bin/pip" install --quiet shapely
"$WORK/venv/bin/python" Tests/WkbDecodeStandalone/gen.py
clang++ -std=c++17 -O2 -I. \
  Tests/WkbDecodeStandalone/harness.cpp \
  DataMgr/ForeignStorage/WkbDecoder.cpp \
  -o "$WORK/harness"
"$WORK/harness"
