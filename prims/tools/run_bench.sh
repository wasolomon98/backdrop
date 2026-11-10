#!/bin/sh
# Build the dispatch harness with gcc and clang at -O2, -O3 and LTO.
# Wall time comes from clock_gettime. perf stat is attempted once;
# this machine's perf_event_paranoid may refuse cycles and branch-misses.
set -eu
cd "$(dirname "$0")/.."
out=results/dispatch.txt
mkdir -p results
clang=${CLANG:-/tmp/clang-root/usr/bin/clang-21}
flags_base="-std=c99 -pedantic -Wall -Wextra -D_POSIX_C_SOURCE=200809L -Iinclude"

{
  echo "prims dispatch and span benchmark"
  echo "1e6 mixed commands. Median of 5 runs. empty = volatile sink. full = 16-pixel opaque fill."
  echo "compilers: gcc $(gcc -dumpversion), clang $("$clang" -dumpversion 2>/dev/null || echo missing)"
  echo "perf_event_paranoid=$(cat /proc/sys/kernel/perf_event_paranoid 2>/dev/null || echo unknown)"
  echo
} > "$out"

build_run() {
  cc=$1
  opt=$2
  name=$3
  grid=$4
  echo "=== $name ===" >> "$out"
  "$cc" $flags_base $opt -o "bench_$name" src/bench.c src/bench_rast.c src/grid.c -lm
  ./bench_$name $grid >> "$out"
  echo >> "$out"
}

build_run gcc "-O2" gcc-O2 --no-grid
build_run gcc "-O3" gcc-O3 --no-grid
build_run gcc "-O3 -flto" gcc-lto --no-grid
build_run "$clang" "-O2" clang-O2 --no-grid
build_run "$clang" "-O3" clang-O3 --no-grid
build_run "$clang" "-O3 -flto" clang-lto --no-grid

echo "=== grid rungs (gcc -O2) ===" >> "$out"
build_run gcc "-O2" gcc-grid ""

{
  echo "=== perf stat ==="
  if perf stat -e cycles,branch-misses -x, -- true >/tmp/prims-perf-out 2>/tmp/prims-perf-err; then
    echo "perf accepted events"
  else
    echo "perf stat could not read cycles or branch-misses."
    sed -n '1,12p' /tmp/prims-perf-err
  fi
} >> "$out"

echo "wrote $out"
