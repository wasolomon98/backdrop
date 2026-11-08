#!/bin/sh
# choreograph_test.sh -- a tiny deterministic phase search, off the desktop.
set -eu
unset DISPLAY WAYLAND_DISPLAY
bin=${CHOREOGRAPH:-./choreograph}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
"$bin" --help > "$work/help"
grep -q '^usage: choreograph' "$work/help"
for args in '-s 0' '-s 15' '-n 1' '--steps 1' '--bogus' 'operand' '--seed'; do
    if "$bin" $args > "$work/out" 2> "$work/err"; then
        echo "FAIL accepted $args"; exit 1
    fi
    test ! -s "$work/out"
    test -s "$work/err"
done
set -- -s 32 -n 4 --dense-size 36 --dense-samples 6 --confirm-size 40 \
    --confirm-samples 8 --passes 1 --steps 3 --seed 20261108
"$bin" "$@" > "$work/a" 2> "$work/err1"
"$bin" "$@" > "$work/b" 2> "$work/err2"
grep -v '^cpu_s ' "$work/a" > "$work/a2"
grep -v '^cpu_s ' "$work/b" > "$work/b2"
cmp "$work/a2" "$work/b2"
grep -q '^seed 20261108$' "$work/a"
grep -q '^loop_frames 240$' "$work/a"
grep -q '^evaluations ' "$work/a"
grep -q '^objective pile_square_plus_neighbor$' "$work/a"
if grep -q '^improved yes$' "$work/a" || grep -q '^improved no$' "$work/a"; then
    :
else
    echo "FAIL improved line"; exit 1
fi
echo 'choreograph: deterministic phase search PASS'
set -- --objective motif -s 32 -n 4 --confirm-size 40 --confirm-samples 8 \
    --passes 1 --steps 4 --seed 20261109
"$bin" "$@" > "$work/m1" 2> "$work/merr1"
"$bin" "$@" > "$work/m2" 2> "$work/merr2"
grep -v '^cpu_s ' "$work/m1" > "$work/m1b"
grep -v '^cpu_s ' "$work/m2" > "$work/m2b"
cmp "$work/m1b" "$work/m2b"
grep -q '^objective motif_then_between_pile$' "$work/m1"
grep -q '^exact_hexagram no$' "$work/m1"
grep -q '^exact_vesica no$' "$work/m1"
grep -q '^exact_pentagram no$' "$work/m1"
grep -q '^exact_octagram no$' "$work/m1"
grep -q '^exact_golden_ratio no$' "$work/m1"
echo 'choreograph: deterministic motif search PASS'
