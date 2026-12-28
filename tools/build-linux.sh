#!/usr/bin/env bash
set -euo pipefail

config="${1:-Release}"
case "$config" in
  Debug) preset="linux-clang-debug" ;;
  Release) preset="linux-clang-release" ;;
  *)
    echo "Usage: tools/build-linux.sh [Debug|Release]" >&2
    exit 1
    ;;
esac

root="$(cd "$(dirname "$0")/.." && pwd)"

command -v clang++ >/dev/null || { echo "clang++ was not found. Install Clang/LLVM and put it on PATH." >&2; exit 1; }
command -v cmake >/dev/null || { echo "cmake was not found. Install CMake and put it on PATH." >&2; exit 1; }
command -v ninja >/dev/null || { echo "ninja was not found. Install Ninja and put it on PATH." >&2; exit 1; }

cmake --preset "$preset" -S "$root"
cmake --build --preset "$preset"

echo "Built $root/build/$preset/bin/BareNotes"
