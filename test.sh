#!/bin/sh
# Sheet before C (CONTRACT 10). Run from the project root: sh test.sh
# or: make test
p=0; f=0
BIN=${BIN:-bin/hamlet}

pass() { echo "PASS $1"; p=$((p+1)); }
fail() { echo "FAIL $1   $2"; f=$((f+1)); }

want() {
    name=$1
    exp=$2
    shift 2
    got=$("$@" 2>/dev/null)
    if [ "$got" = "$exp" ]; then
        pass "$name"
    else
        fail "$name" "want [$exp]   got [$got]"
    fi
}

dies() {
    name=$1
    shift
    "$@" >/dev/null 2>&1
    if [ $? -eq 1 ]; then
        pass "$name"
    else
        fail "$name" "(no honest death)"
    fi
}

if [ ! -x "$BIN" ]; then
    echo "test.sh: missing $BIN (run make first)" >&2
    exit 1
fi

USAGE="usage: hamlet [--seed N] [--ticks N] [-h | --help]"
want help-stdout "$USAGE" "$BIN" --help
want help-h      "$USAGE" "$BIN" -h

dies unknown-flag "$BIN" -x
dies unknown-long "$BIN" --foo
dies operand      "$BIN" 12
dies seed-missing "$BIN" --seed
dies seed-bad     "$BIN" --seed abc
dies ticks-missing "$BIN" --ticks
dies ticks-bad    "$BIN" --ticks abc

# A leading plus is not a whole number.
dies seed-plus    "$BIN" --seed +1

# --seed -1: minus before a digit is a numeral (CONTRACT 6), out of range.
dies seed-minus   "$BIN" --seed -1
dies ticks-minus  "$BIN" --ticks -1

# Determinism: two runs, same seed and inputs, byte-identical stdout.
mkdir -p out
dir=$(mktemp -d out/test.XXXXXX)
trap 'rm -rf "$dir"' EXIT
"$BIN" --seed 1 --ticks 20 < /dev/null > "$dir/a" 2>"$dir/a.err"
rc=$?
if [ "$rc" -ne 0 ]; then
    fail determinism-run "exit $rc, stderr: $(cat "$dir/a.err")"
else
    "$BIN" --seed 1 --ticks 20 < /dev/null > "$dir/b" 2>"$dir/b.err"
    if cmp -s "$dir/a" "$dir/b"; then
        pass determinism
    else
        fail determinism "stdout differed"
        diff -u "$dir/a" "$dir/b" | sed -n '1,40p'
    fi
fi

# A different seed must not silently reproduce the same stream.
"$BIN" --seed 2 --ticks 20 < /dev/null > "$dir/c" 2>/dev/null
if cmp -s "$dir/a" "$dir/c"; then
    fail seed-differs "seed 1 and seed 2 produced identical stdout"
else
    pass seed-differs
fi

# A dump has the expected headers and an 11x11 map of # and glyphs.
if [ -s "$dir/a" ] &&
    grep -q '^seed 1$' "$dir/a" &&
    grep -q '^tick 20$' "$dir/a" &&
    grep -q '^view ' "$dir/a" &&
    grep -q '^player ' "$dir/a" &&
    grep -q '^live ' "$dir/a" &&
    grep -q '^map$' "$dir/a" &&
    grep -q '^chars$' "$dir/a" &&
    grep -q '^log$' "$dir/a"
then
    maps=$(awk '/^map$/{p=1;next} p&&/^chars$/{exit} p' "$dir/a" | wc -l)
    # wc may pad with spaces
    maps=$(echo "$maps" | tr -d ' ')
    if [ "$maps" -eq 11 ]; then
        pass dump-shape
    else
        fail dump-shape "map rows=$maps want 11"
    fi
else
    fail dump-shape "missing headers"
fi

# Fight: the village's two hostiles meet and clash within 10 ticks.
"$BIN" --seed 1 --ticks 10 < /dev/null > "$dir/fight" 2>/dev/null
if awk '/^log$/{p=1;next} p && $1=="fight"{found=1} END{exit found?0:1}' "$dir/fight"
then
    pass fight
else
    fail fight "no fight line in the log"
    cat "$dir/fight"
fi

# possess 1 at tick 0: player is 1, and @ is on the map.
printf 'possess 1\n' | "$BIN" --seed 1 --ticks 0 > "$dir/pos" 2>/dev/null
if grep -q '^player 1$' "$dir/pos" &&
    awk '/^map$/{p=1;next} p&&/^chars$/{exit} p' "$dir/pos" | grep -q '@' &&
    grep -q '^1 0 ' "$dir/pos"
then
    pass possess
else
    fail possess "expected player 1 and @ on the map"
    cat "$dir/pos"
fi

dies possess-missing  sh -c "echo possess | $BIN --seed 1 --ticks 0"
dies possess-bad      sh -c "echo 'possess foo' | $BIN --seed 1 --ticks 0"
dies possess-absent   sh -c "echo 'possess 99' | $BIN --seed 1 --ticks 0"

# create makes a new character and possesses it (id 3 at tick 0).
printf 'create\n' | "$BIN" --seed 1 --ticks 0 > "$dir/cr" 2>/dev/null
if grep -q '^player 3$' "$dir/cr" &&
    grep -q '^3 0 ' "$dir/cr" &&
    awk '/^log$/{p=1;next} p && $1=="create" && $2==3{found=1} END{exit found?0:1}' "$dir/cr"
then
    pass create
else
    fail create "expected create of id 3, player 3"
    cat "$dir/cr"
fi

dies move-without-player  sh -c "echo e | $BIN --seed 1 --ticks 0"

# Live-scene cap: from a created character at the village centre, 6
# steps east enter (1,0); each later room is 11 steps (west door to
# east door, then one more). 6+11+11=28 enters (3,0) and evicts (0,0).
# At most three scenes stay live.
{
    echo create
    i=0
    while [ "$i" -lt 28 ]; do
        echo e
        i=$((i+1))
    done
} | "$BIN" --seed 1 --ticks 0 > "$dir/cap" 2>/dev/null
live=$(awk '/^live /{print; exit}' "$dir/cap")
view=$(awk '/^view /{print; exit}' "$dir/cap")
if [ "$live" = "live 3 1,0 2,0 3,0" ] && [ "$view" = "view 3 0" ]; then
    pass live-cap
else
    fail live-cap "want live 3 1,0 2,0 3,0 and view 3 0; got [$live] [$view]"
    cat "$dir/cap"
fi

# Evict of (0,0) is recorded.
if awk '/^log$/{p=1;next} p && $1=="evict" && $2==0 && $3==0{
        found=1
    } END{exit found?0:1}' "$dir/cap"
then
    pass evict-log
else
    fail evict-log "no evict 0 0 line"
fi

# Edge generation is a function of seed and coordinates: two runs that
# walk east into (1,0) match, and a regenerated (1,0) after eviction
# has the same terrain as the first visit.
{
    echo create
    i=0
    while [ "$i" -lt 6 ]; do
        echo e
        i=$((i+1))
    done
} | "$BIN" --seed 1 --ticks 0 > "$dir/east1" 2>/dev/null
{
    echo create
    i=0
    while [ "$i" -lt 6 ]; do
        echo e
        i=$((i+1))
    done
} | "$BIN" --seed 1 --ticks 0 > "$dir/east2" 2>/dev/null

if cmp -s "$dir/east1" "$dir/east2" &&
    grep -q '^view 1 0$' "$dir/east1"
then
    pass edge-stable-runs
else
    fail edge-stable-runs "two east walks into (1,0) differed or missed the view"
    diff -u "$dir/east1" "$dir/east2" | sed -n '1,40p'
fi

# Terrain of a first visit to (1,0) vs a regenerate after eviction.
# Path: 6 east into (1,0); 33 more east (3*11) into (4,0) evicts (1,0);
# 23 west (1+11+11) regenerates (1,0).
{
    echo create
    i=0
    while [ "$i" -lt 39 ]; do
        echo e
        i=$((i+1))
    done
    i=0
    while [ "$i" -lt 23 ]; do
        echo w
        i=$((i+1))
    done
} | "$BIN" --seed 1 --ticks 0 > "$dir/regen" 2>/dev/null

terrain() {
    awk '/^map$/{p=1;next} p&&/^chars$/{exit} p' "$1" | tr '@A-Za-z0-9' '.'
}

if grep -q '^view 1 0$' "$dir/regen"; then
    terrain "$dir/east1" > "$dir/t1"
    terrain "$dir/regen" > "$dir/t2"
    if cmp -s "$dir/t1" "$dir/t2"; then
        pass edge-stable-regen
    else
        fail edge-stable-regen "regenerated (1,0) terrain differed"
        diff -u "$dir/t1" "$dir/t2"
    fi
else
    view=$(awk '/^view /{print; exit}' "$dir/regen")
    fail edge-stable-regen "wanted view 1 0 after walking back, got $view"
    cat "$dir/regen"
fi

echo "== $p pass, $f fail"
[ "$f" -eq 0 ]
