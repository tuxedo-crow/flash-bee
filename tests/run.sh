#!/usr/bin/env bash
# Host tests: the parts of the firmware that have no Arduino dependency, compiled and run on this computer.
# Usage: bash tests/run.sh   (needs a C++17 compiler as `c++`; exit code 0 = all passed)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
for t in "$ROOT"/tests/*_test.cpp; do
  name="$(basename "$t" .cpp)"
  c++ -std=c++17 -Wall -Wextra -Werror -I "$ROOT/FlashBee" "$t" -o "$OUT/$name"
  printf '%s: ' "$name"
  "$OUT/$name" "$ROOT/FlashBee"
done
