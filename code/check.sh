#!/usr/bin/env bash
# Build a module and run its lab tests.
#   ./check.sh 04            test your work in lab/starter
#   ./check.sh 04 solution   test the reference solution
#   SAN=1 ./check.sh 04      the same, with the memory checkers on
# On affected Raspberry Pi OS kernels SAN=1 needs Valgrind and matching libc debug symbols.
# Use the distro's valgrind and libc6-dbg packages, or put an unpacked Valgrind on PATH
# with VALGRIND_LIB and VALGRIND_OPTS=--extra-debuginfo-path=... set for that unpacking.
set -euo pipefail
cd "$(dirname "$0")"
module="${1:?usage: ./check.sh NN [starter|solution]}"; lab="${2:-starter}"
dir=$(ls -d m"$module"-* 2>/dev/null | head -1) || true
[ -n "$dir" ] || { echo "no module $module here"; exit 2; }
san=OFF; [ "${SAN:-0}" = 1 ] && san=ON
build="${BUILD_ROOT:-build}/$dir-$lab-$san"
mkdir -p "$build"
cmake -S "$dir" -B "$build" -DLAB="$lab" -DSAN="$san" >"$build/configure.log" 2>&1 || { cat "$build/configure.log"; exit 1; }
if [ "$san" = ON ]; then
  grep '^-- Memory checkers: ' "$build/configure.log" || {
    echo "SAN=1: no memory checker selected (see $build/configure.log)" >&2; exit 1;
  }
fi
if ! cmake --build "$build" -j2 -- --no-print-directory >"$build/build.log" 2>&1; then
  grep -E 'error|warning|undefined' -A4 "$build/build.log" | head -60
  echo "BUILD FAILED (full log: $build/build.log)"; exit 1
fi
grep -E 'warning:' -A4 "$build/build.log" || true
ctest --test-dir "$build" --output-on-failure --no-tests=error
# ctest counts programs; each program holds several checks. Show those counts too.
grep -E '^[0-9]+/[0-9]+ passed|^ +SKIP ' "$build/Testing/Temporary/LastTest.log" || true
