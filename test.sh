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

# Defs are vendored under defs/; tests may chdir, so pin the path.
if [ -z "$HAMLET_DEFS" ]; then
    HAMLET_DEFS=$(pwd)/defs
    export HAMLET_DEFS
fi

# C28: the loader also compiles against the embedded tables.
if [ ! -f hamlet_defs_embed.h ]; then
    python3 scripts/embed_defs.py defs hamlet_defs_embed.h || {
        echo "test.sh: failed to generate hamlet_defs_embed.h" >&2
        exit 1
    }
fi

USAGE="usage: hamlet [--seed N] [--ticks N] [--time SEC] [--ppm PATH] [--cycle-stats] [-h | --help]"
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
# N1: --ticks is capped so a huge N cannot overflow a counter.
dies ticks-cap    "$BIN" --ticks 10000001
dies time-missing "$BIN" --time
dies time-bad     "$BIN" --time abc
dies time-minus   "$BIN" --time -1
dies ppm-missing  "$BIN" --ppm
dies time-and-ticks sh -c "$BIN --seed 1 --ticks 0 --time 0"
dies stats-and-time sh -c "$BIN --seed 1 --time 0 --cycle-stats"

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

# Live-scene cap: the village at (0,0) stays live and does not count
# toward the 3-scene cap (default, open to Solomon's ruling).
# 6+11+11=28 east enters (3,0) with the village still held.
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
if [ "$live" = "live 4 0,0 1,0 2,0 3,0" ] && [ "$view" = "view 3 0" ]; then
    pass live-cap
else
    fail live-cap "want live 4 0,0 1,0 2,0 3,0 and view 3 0; got [$live] [$view]"
    cat "$dir/cap"
fi

# One more room evicts the oldest transient (1,0), not the village.
{
    echo create
    i=0
    while [ "$i" -lt 39 ]; do
        echo e
        i=$((i+1))
    done
} | "$BIN" --seed 1 --ticks 0 > "$dir/cap4" 2>/dev/null
live=$(awk '/^live /{print; exit}' "$dir/cap4")
view=$(awk '/^view /{print; exit}' "$dir/cap4")
if [ "$live" = "live 4 0,0 2,0 3,0 4,0" ] && [ "$view" = "view 4 0" ] &&
    awk '/^log$/{p=1;next} p && $1=="evict" && $2==1 && $3==0{
        found=1
    } END{exit found?0:1}' "$dir/cap4"
then
    if awk '/^log$/{p=1;next} p && $1=="evict" && $2==0 && $3==0{
        found=1
    } END{exit found?0:1}' "$dir/cap4"
    then
        fail evict-transient "village (0,0) was evicted"
    else
        pass evict-transient
    fi
else
    fail evict-transient "want live 4 0,0 2,0 3,0 4,0, view 4 0, evict 1 0; got [$live] [$view]"
    cat "$dir/cap4"
fi

# LRU vs FIFO: revisit (1,0), then walk south into a fourth transient
# room (1,1). LRU evicts (3,0), the least recently visited. FIFO would
# evict (1,0).
{
    echo create
    i=0
    while [ "$i" -lt 28 ]; do
        echo e
        i=$((i+1))
    done
    i=0
    while [ "$i" -lt 12 ]; do
        echo w
        i=$((i+1))
    done
    i=0
    while [ "$i" -lt 5 ]; do
        echo w
        i=$((i+1))
    done
    i=0
    while [ "$i" -lt 6 ]; do
        echo s
        i=$((i+1))
    done
} | "$BIN" --seed 1 --ticks 0 > "$dir/lru" 2>/dev/null
live=$(awk '/^live /{print; exit}' "$dir/lru")
view=$(awk '/^view /{print; exit}' "$dir/lru")
if [ "$view" = "view 1 1" ] && [ "$live" = "live 4 0,0 1,0 1,1 2,0" ] &&
    awk '/^log$/{p=1;next} p && $1=="evict" && $2==3 && $3==0{
        found=1
    } END{exit found?0:1}' "$dir/lru"
then
    if awk '/^log$/{p=1;next} p && $1=="evict" && $2==1 && $3==0{
        found=1
    } END{exit found?0:1}' "$dir/lru"
    then
        fail lru-revisit "evicted (1,0) like FIFO, not (3,0)"
    else
        pass lru-revisit
    fi
else
    fail lru-revisit "want view 1 1, live 4 0,0 1,0 1,1 2,0, evict 3 0; got [$view] [$live]"
    cat "$dir/lru"
fi


# A freshly generated scene is stamped as visited. Walk only through
# empty rooms: (1,0), (1,1), (0,1), then (0,2). LRU evicts the oldest,
# (1,0). If new rooms are not stamped, the coordinate tie-break evicts
# (0,1) instead.
{
    echo create
    i=0
    while [ "$i" -lt 6 ]; do
        echo e
        i=$((i+1))
    done
    i=0
    while [ "$i" -lt 5 ]; do
        echo e
        i=$((i+1))
    done
    i=0
    while [ "$i" -lt 6 ]; do
        echo s
        i=$((i+1))
    done
    i=0
    while [ "$i" -lt 5 ]; do
        echo s
        i=$((i+1))
    done
    i=0
    while [ "$i" -lt 6 ]; do
        echo w
        i=$((i+1))
    done
    i=0
    while [ "$i" -lt 5 ]; do
        echo w
        i=$((i+1))
    done
    i=0
    while [ "$i" -lt 6 ]; do
        echo s
        i=$((i+1))
    done
} | "$BIN" --seed 1 --ticks 0 > "$dir/fresh" 2>/dev/null
live=$(awk '/^live /{print; exit}' "$dir/fresh")
view=$(awk '/^view /{print; exit}' "$dir/fresh")
if [ "$view" = "view 0 2" ] && [ "$live" = "live 4 0,0 0,1 0,2 1,1" ] &&
    awk '/^log$/{p=1;next} p && $1=="evict" && $2==1 && $3==0{
        found=1
    } END{exit found?0:1}' "$dir/fresh"
then
    pass fresh-visit
else
    fail fresh-visit "want view 0 2, live 4 0,0 0,1 0,2 1,1, evict 1 0; got [$view] [$live]"
    cat "$dir/fresh"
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
# 23 west (1+11+11) regenerates (1,0). The village stays live.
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

# Two different rooms must not share a terrain (the scene seed uses both
# coordinates). 17 east enters (2,0).
{
    echo create
    i=0
    while [ "$i" -lt 17 ]; do
        echo e
        i=$((i+1))
    done
} | "$BIN" --seed 1 --ticks 0 > "$dir/east17" 2>/dev/null
if grep -q '^view 2 0$' "$dir/east17"; then
    terrain "$dir/east17" > "$dir/t20"
    if cmp -s "$dir/t1" "$dir/t20"; then
        fail rooms-differ "(1,0) and (2,0) had the same terrain"
    else
        pass rooms-differ
    fi
else
    fail rooms-differ "17 east did not reach view 2 0"
    cat "$dir/east17"
fi

# Same sx, different sy: (1,0) vs (1,1) from the LRU walk. This dies if
# the scene seed ignores sy.
if grep -q '^view 1 1$' "$dir/lru"; then
    terrain "$dir/lru" > "$dir/t11"
    if cmp -s "$dir/t1" "$dir/t11"; then
        fail rooms-differ-sy "(1,0) and (1,1) had the same terrain"
    else
        pass rooms-differ-sy
    fi
else
    fail rooms-differ-sy "lru walk did not end at view 1 1"
fi

# Age and strength: a created character grows at age 10.
printf 'create\ntick 10\n' | "$BIN" --seed 1 --ticks 0 > "$dir/grow" 2>/dev/null
age=$(awk '/^chars$/{p=1;next} p&&/^log$/{exit} p && $1==3{print $3; exit}' "$dir/grow")
str=$(awk '/^chars$/{p=1;next} p&&/^log$/{exit} p && $1==3{print $4; exit}' "$dir/grow")
if [ "$age" = "10" ] && [ "$str" = "3" ] &&
    awk '/^log$/{p=1;next} p && $1=="grow" && $2==3{found=1} END{exit found?0:1}' "$dir/grow"
then
    pass grow
else
    fail grow "want id 3 age 10 str 3 and a grow 3 line; age=$age str=$str"
    cat "$dir/grow"
fi

# A spawn appears within 40 ticks.
"$BIN" --seed 1 --ticks 40 < /dev/null > "$dir/sp" 2>/dev/null
if awk '/^log$/{p=1;next} p && $1=="spawn"{found=1} END{exit found?0:1}' "$dir/sp"
then
    pass spawn
else
    fail spawn "no spawn line within 40 ticks"
    cat "$dir/sp"
fi

# Same-faction pairs do not fight. Founders are 0 and 1; spawn lines
# record the faction of later ids.
if awk '
    /^log$/{p=1;next}
    !p{next}
    $1=="spawn"{fac[$2]=$3}
    $1=="create"{fac[$2]=0}
    $1=="fight"{
        a=$2; b=$3
        fa=(a==1)?0:(a==2)?1:fac[a]
        fb=(b==1)?0:(b==2)?1:fac[b]
        if (fa==fb){bad=1}
    }
    END{exit bad?1:0}
' "$dir/sp"
then
    pass hostility
else
    fail hostility "a same-faction fight was logged"
    cat "$dir/sp"
fi

# NPCs never stand on the door corridors.
"$BIN" --seed 1 --ticks 200 < /dev/null > "$dir/corr" 2>/dev/null
if awk '/^chars$/{p=1;next} p&&/^log$/{exit} p && ($6==5 || $7==5){bad=1} END{exit bad?1:0}' "$dir/corr"
then
    pass no-corridor
else
    fail no-corridor "an NPC stood on a corridor tile"
    awk '/^chars$/{p=1;next} p&&/^log$/{exit} p' "$dir/corr"
fi

# Wander is not a fixed direction: some living spawned NPC has moved
# on x and some (or the same) on y from their spawn tile.
if awk '
    /^chars$/{in_ch=1;next}
    in_ch && /^log$/{in_ch=0; in_log=1; next}
    in_ch{x[$1]=$6; y[$1]=$7; ok[$1]=1}
    in_log && $1=="spawn"{sx[$2]=$4; sy[$2]=$5; sp[$2]=1}
    END{
        dx=0; dy=0
        for (id in sp) {
            if (!ok[id]) continue
            if (x[id]!=sx[id]) dx=1
            if (y[id]!=sy[id]) dy=1
        }
        exit (dx && dy)?0:1
    }
' "$dir/corr"
then
    pass wander
else
    fail wander "no spawned NPC had moved on both axes"
fi

# Village spawn cap: at most 16 living characters in (0,0).
"$BIN" --seed 1 --ticks 3000 < /dev/null > "$dir/vcap" 2>/dev/null
nv=$(awk '/^chars$/{p=1;next} p&&/^log$/{exit} p && $8==0 && $9==0{n++} END{print n+0}' "$dir/vcap")
if [ "$nv" -le 16 ] && [ "$nv" -gt 0 ]; then
    pass village-cap
else
    fail village-cap "village living count $nv, want 1..16"
fi

# possess of a character in another live room moves the view.
{
    echo create
    i=0
    while [ "$i" -lt 6 ]; do
        echo e
        i=$((i+1))
    done
} | "$BIN" --seed 1 --ticks 0 > "$dir/prepos" 2>/dev/null
vid=$(awk '/^chars$/{p=1;next} p&&/^log$/{exit} p && $8==0 && $9==0{print $1; exit}' "$dir/prepos")
if [ -z "$vid" ]; then
    fail possess-view "no living character left in the village"
else
    {
        echo create
        i=0
        while [ "$i" -lt 6 ]; do
            echo e
            i=$((i+1))
        done
        echo "possess $vid"
    } | "$BIN" --seed 1 --ticks 0 > "$dir/posview" 2>/dev/null
    if grep -q '^view 0 0$' "$dir/posview" &&
        grep -q "^player $vid\$" "$dir/posview"
    then
        pass possess-view
    else
        fail possess-view "possess $vid did not move the view to 0 0"
        cat "$dir/posview"
    fi
fi

# CR at the end of a line is stripped.
if printf 'possess 1\r\n' | "$BIN" --seed 1 --ticks 0 > "$dir/cr" 2>/dev/null &&
    grep -q '^player 1$' "$dir/cr"
then
    pass cr-strip
else
    fail cr-strip "possess 1 with CRLF did not take the character"
    cat "$dir/cr"
fi

# A bad command prints a refusal, skips, and still dumps; later
# commands still run. Exit 1.
printf 'e\npossess 1\n' | "$BIN" --seed 1 --ticks 0 > "$dir/ref" 2>"$dir/ref.err"
rc=$?
if [ "$rc" -eq 1 ] &&
    grep -q 'not possessing' "$dir/ref.err" &&
    grep -q '^seed 1$' "$dir/ref" &&
    grep -q '^map$' "$dir/ref" &&
    grep -q '^player 1$' "$dir/ref"
then
    pass refuse-keeps-dump
else
    fail refuse-keeps-dump "rc=$rc, wanted exit 1, a refusal, a dump, and possess 1"
    cat "$dir/ref.err"
    cat "$dir/ref"
fi

# C1: at 1000 ticks the ring is full and dropped events are counted.
"$BIN" --seed 1 --ticks 1000 < /dev/null > "$dir/t1000" 2>/dev/null
trunc=$(awk '/^log$/{p=1;next} p{print; exit}' "$dir/t1000")
nlog=$(awk '/^log$/{p=1;next} p && !seen{seen=1; if ($1=="log" && $2=="truncated") next} p{n++} END{print n+0}' "$dir/t1000")
ntrunc=$(printf '%s\n' "$trunc" | awk '$1=="log" && $2=="truncated" && $3+0>0{print $3; exit}')
if [ -n "$ntrunc" ] && [ "$nlog" -eq 256 ]; then
    pass log-1000
else
    fail log-1000 "want 'log truncated N' (N>0) and 256 kept lines; got [$trunc] kept=$nlog"
    awk '/^log$/{p=1} p' "$dir/t1000" | sed -n '1,8p'
fi

# Golden dump for seed 1 at 200 ticks, pinned by sha256.
gold=test/gold/seed1-ticks200.sha256
"$BIN" --seed 1 --ticks 200 < /dev/null > "$dir/goldrun" 2>/dev/null
if [ ! -f "$gold" ]; then
    fail gold-200 "missing $gold"
else
    got=$(sha256sum "$dir/goldrun" | awk '{print $1}')
    exp=$(tr -d ' \t\r\n' < "$gold")
    if [ "$got" = "$exp" ]; then
        pass gold-200
    else
        fail gold-200 "sha256 $got != $exp"
    fi
fi


# Display clock: --time 0 is cycle 1 of the starting village (seed == base).
"$BIN" --seed 1 --time 0 > "$dir/t0" 2>/dev/null
if grep -q '^base 1$' "$dir/t0" &&
    grep -q '^cycle 1$' "$dir/t0" &&
    grep -q '^seed 1$' "$dir/t0" &&
    grep -q '^tick 0$' "$dir/t0" &&
    grep -q '^time 0.000$' "$dir/t0"
then
    pass time-zero
else
    fail time-zero "unexpected frame meta"; cat "$dir/t0"
fi

# Display mode spaces the founders, so seed 1 is still on cycle 1 at 25 s.
"$BIN" --seed 1 --time 25 > "$dir/t25a" 2>/dev/null
if grep -q '^base 1$' "$dir/t25a" &&
    grep -q '^cycle 1$' "$dir/t25a" &&
    grep -q '^seed 1$' "$dir/t25a" &&
    grep -q '^tick 100$' "$dir/t25a"
then
    pass cycle-watchable
else
    fail cycle-watchable "want cycle 1 seed 1 tick 100"; cat "$dir/t25a"
fi

"$BIN" --seed 1 --time 25 > "$dir/t25b" 2>/dev/null
if cmp -s "$dir/t25a" "$dir/t25b"; then
    pass time-determinism
else
    fail time-determinism "stdout differed"
fi

# A later time must not silently stay on the same cycle tick.
"$BIN" --seed 1 --time 50 > "$dir/t50" 2>/dev/null
if cmp -s "$dir/t25a" "$dir/t50"; then
    fail time-advances "time 25 and time 50 were identical"
else
    pass time-advances
fi

# PPM still: 1920x1080 Graphite, title in the top band, log in the bottom.
"$BIN" --seed 1 --time 25 --ppm "$dir/still.ppm" > "$dir/t25ppm" 2>/dev/null
ppm_ok=0
if cmp -s "$dir/t25a" "$dir/t25ppm"; then
    python3 - "$dir/still.ppm" <<'PY'
import sys
path = sys.argv[1]
with open(path, 'rb') as f:
    magic = f.readline()
    dim = f.readline()
    maxv = f.readline()
    if magic != b'P6\n' or maxv != b'255\n':
        sys.exit('bad header')
    w, h = map(int, dim.split())
    if w != 1920 or h != 1080:
        sys.exit('size %dx%d' % (w, h))
    data = f.read()
if len(data) != w * h * 3:
    sys.exit('payload %d' % len(data))

def pix(x, y):
    o = (y * w + x) * 3
    return data[o], data[o+1], data[o+2]

if pix(0, 0) != (0xFA, 0xFA, 0xFA):
    sys.exit('bg at 0,0 is %s' % (pix(0, 0),))

accent = 0
accent_y_ok = True
for y in range(1080):
    for x in range(1920):
        if pix(x, y) == (0xC8, 0x10, 0x2E):
            accent += 1
            if y >= 280 or (480 <= x < 1440 and 280 <= y < 800):
                accent_y_ok = False
if accent < 100:
    sys.exit('title accent pixels %d' % accent)
if not accent_y_ok:
    sys.exit('accent leaked into the write-panel box')

dim = (0x5F, 0x63, 0x68)
found = False
for y in range(816, 832):
    for x in range(32, 80):
        if pix(x, y) == dim:
            found = True
            break
    if found:
        break
if not found:
    sys.exit('no log label in the bottom band')
sys.exit(0)
PY
    if [ $? -eq 0 ]; then
        ppm_ok=1
    fi
fi
if [ "$ppm_ok" -eq 1 ]; then
    pass ppm-still
else
    fail ppm-still "ppm failed checks"
fi

"$BIN" --seed 1 --time 25 --ppm "$dir/still2.ppm" > /dev/null 2>&1
if cmp -s "$dir/still.ppm" "$dir/still2.ppm"; then
    pass ppm-determinism
else
    fail ppm-determinism "ppm bytes differed"
fi


# Over 8 display hours, no cycle should die in the first 10 ticks.
"$BIN" --seed 1 --cycle-stats > "$dir/stats" 2>/dev/null
if grep -q '^cycles 192$' "$dir/stats" &&
    grep -q '^short10 0$' "$dir/stats" &&
    grep -q '^full 192$' "$dir/stats"
then
    pass cycle-stats-8h
else
    fail cycle-stats-8h "want 192/0/192"; cat "$dir/stats"
fi

# Re-seed from hamlet.seed without a rebuild; --seed still wins.
abs=$(pwd)/$BIN
mkdir -p "$dir/seedcwd"
echo 7 > "$dir/seedcwd/hamlet.seed"
( cd "$dir/seedcwd" && "$abs" --time 0 > "../fromfile" 2>/dev/null )
if grep -q '^base 7$' "$dir/fromfile" && grep -q '^seed 7$' "$dir/fromfile"
then
    pass seed-file
else
    fail seed-file "want base/seed 7"; cat "$dir/fromfile"
fi
( cd "$dir/seedcwd" && "$abs" --seed 3 --time 0 > "../fromflag" 2>/dev/null )
if grep -q '^base 3$' "$dir/fromflag" && grep -q '^seed 3$' "$dir/fromflag"
then
    pass seed-flag-wins
else
    fail seed-flag-wins "want base/seed 3"; cat "$dir/fromflag"
fi
echo abc > "$dir/seedcwd/hamlet.seed"
( cd "$dir/seedcwd" && "$abs" --time 0 > "../badfile" 2>/dev/null )
if grep -q '^base 1$' "$dir/badfile" && grep -q '^seed 1$' "$dir/badfile"
then
    pass seed-file-bad
else
    fail seed-file-bad "want fallback 1"; cat "$dir/badfile"
fi

# N49: a leading + is refused; a trailing CR is stripped.
printf '+7\n' > "$dir/seedcwd/hamlet.seed"
( cd "$dir/seedcwd" && "$abs" --time 0 > "../plusfile" 2>/dev/null )
if grep -q '^base 1$' "$dir/plusfile" && grep -q '^seed 1$' "$dir/plusfile"
then
    pass seed-file-plus
else
    fail seed-file-plus "want fallback 1"; cat "$dir/plusfile"
fi
printf '7\r\n' > "$dir/seedcwd/hamlet.seed"
( cd "$dir/seedcwd" && "$abs" --time 0 > "../crfile" 2>/dev/null )
if grep -q '^base 7$' "$dir/crfile" && grep -q '^seed 7$' "$dir/crfile"
then
    pass seed-file-cr
else
    fail seed-file-cr "want base/seed 7"; cat "$dir/crfile"
fi

# R3: a FIFO named hamlet.seed must not block, and is ignored.
mkdir -p "$dir/fifocwd"
mkfifo "$dir/fifocwd/hamlet.seed"
if timeout 2 sh -c "cd \"$dir/fifocwd\" && \"$abs\" --time 0 > \"../fiforun\" 2>/dev/null"
then
    if grep -q '^base 1$' "$dir/fiforun" && grep -q '^seed 1$' "$dir/fiforun"
    then
        pass seed-file-fifo
    else
        fail seed-file-fifo "want fallback 1"; cat "$dir/fiforun"
    fi
else
    fail seed-file-fifo "blocked or failed (status $?)"
fi

# N48: changing hamlet.seed mid-cycle takes effect at the next cycle.
hcc="cc -std=c99 -D_POSIX_C_SOURCE=200809L -O2 -Wall -Wextra -Wpedantic"
case $BIN in
    *sanitize*)
        hcc="cc -std=c99 -D_POSIX_C_SOURCE=200809L -O1 -g -Wall -Wextra -Wpedantic -fsanitize=address,undefined -fno-omit-frame-pointer"
        ;;
esac
mkdir -p "$dir/cyclecwd"
defs_c=
[ -f hamlet_defs.c ] && defs_c=hamlet_defs.c

# Combat math: two trapped, willing hostiles trade blows (hp 6,
# strength 2). Both die on the third clash. The old "they rush and
# fight within 10 ticks" contract no longer holds: folk flee and
# do not hunt until aggression is high.
if $hcc -I. -o "$dir/combat" test/combat.c hamlet_world.c $defs_c
then
    if HAMLET_DEFS="$HAMLET_DEFS" "$dir/combat"
    then
        pass combat
    else
        fail combat "trapped hostiles did not trade blows to death"
    fi
else
    fail combat "harness did not compile"
fi

if $hcc -I. -o "$dir/seed_cycle" test/seed_cycle.c hamlet_view.c hamlet_world.c $defs_c
then
    hcyc=$(pwd)/$dir/seed_cycle
    if ( cd "$dir/cyclecwd" && "$hcyc" )
    then
        pass seed-file-cycle
    else
        fail seed-file-cycle "harness exit $?"
    fi
else
    fail seed-file-cycle "harness did not compile"
fi

# D1: gold sha of the 25 s PPM, palette-only, and the four frame mutants.
goldppm=test/gold/seed1-time25.ppm.sha256
"$BIN" --seed 1 --time 25 --ppm "$dir/still.ppm" > /dev/null 2>&1
if [ ! -f "$goldppm" ]; then
    fail ppm-gold "missing $goldppm"
else
    got=$(sha256sum "$dir/still.ppm" | awk '{print $1}')
    exp=$(tr -d ' \t\r\n' < "$goldppm")
    if [ "$got" = "$exp" ]; then
        pass ppm-gold
    else
        fail ppm-gold "sha256 $got != $exp"
    fi
fi

# Palette, grid origin, log ink (kills magenta border, moved grid, blank log).
# The gold already kills a host name painted into the header.
if python3 - "$dir/still.ppm" <<'PY'
import sys
path = sys.argv[1]
roles = {
    (0xFA, 0xFA, 0xFA),
    (0xEE, 0xEE, 0xEF),
    (0xD0, 0xD0, 0xD4),
    (0x20, 0x21, 0x24),
    (0x00, 0x55, 0xC3),
    (0xC8, 0x10, 0x2E),
    (0x2E, 0x6E, 0x32),
    (0x5F, 0x63, 0x68),
}
with open(path, 'rb') as f:
    if f.readline() != b'P6\n':
        sys.exit('magic')
    dim = f.readline()
    if f.readline() != b'255\n':
        sys.exit('maxv')
    w, h = map(int, dim.split())
    data = f.read()
if w != 1920 or h != 1080 or len(data) != w * h * 3:
    sys.exit('size')

def pix(x, y):
    o = (y * w + x) * 3
    return data[o], data[o+1], data[o+2]

for y in range(h):
    for x in range(w):
        if pix(x, y) not in roles:
            sys.exit('non-graphite at %d,%d %s' % (x, y, pix(x, y)))

# Grid origin is a wall (border). A 124 px shift would land on bg.
if pix(696, 176) != (0xD0, 0xD0, 0xD4):
    sys.exit('grid origin %s' % (pix(696, 176),))

# Log body (below the "log" label) must have fg ink.
fg = (0x20, 0x21, 0x24)
found = False
for y in range(836, 1056):
    for x in range(32, 800):
        if pix(x, y) == fg:
            found = True
            break
    if found:
        break
if not found:
    sys.exit('blank log body')
sys.exit(0)
PY
then
    pass ppm-palette
else
    fail ppm-palette "ppm palette/grid/log checks failed"
fi

# Kind glyphs (not faction letters) on the batch map.
"$BIN" --seed 1 --ticks 0 < /dev/null > "$dir/glyphs" 2>/dev/null
map=$(awk '/^map$/{p=1;next} /^chars$/{exit} p' "$dir/glyphs")
if printf '%s\n' "$map" | grep -q '@' &&
   ! printf '%s\n' "$map" | grep -q 'A' &&
   ! printf '%s\n' "$map" | grep -q 'B'
then
    pass map-kind-glyphs
else
    fail map-kind-glyphs "want kind glyph @, not faction letters"; printf '%s\n' "$map"
fi

# Over 8 display hours, both factions should usually last the cycle
# and not be wiped in the first 50 ticks.
if $hcc -I. -o "$dir/faction_cycle" test/faction_cycle.c hamlet_view.c hamlet_world.c $defs_c
then
    if HAMLET_DEFS="$HAMLET_DEFS" "$dir/faction_cycle" > "$dir/faction_cycle.out"
    then
        pass faction-cycle-8h
    else
        fail faction-cycle-8h "survival thresholds not met"; cat "$dir/faction_cycle.out"
    fi
else
    fail faction-cycle-8h "harness did not compile"
fi

# Lexicon tables load from defs/ and resolve names to ids.
# C27/N105/N106 refuse cases run inside the harness before the good load.
if $hcc -I. -o "$dir/defs_load" test/defs_load.c hamlet_defs.c
then
    if HAMLET_DEFS="$HAMLET_DEFS" "$dir/defs_load"
    then
        pass defs-load
    else
        fail defs-load "harness exit $?"
    fi
else
    fail defs-load "harness did not compile"
fi

# N107: needs cap at 100; hunger at the cap does no damage.
if $hcc -I. -o "$dir/need_cap" test/need_cap.c hamlet_world.c hamlet_defs.c
then
    if HAMLET_DEFS="$HAMLET_DEFS" "$dir/need_cap"
    then
        pass need-cap
    else
        fail need-cap "hunger cap or starvation-damage check failed"
    fi
else
    fail need-cap "harness did not compile"
fi

# C28: embedded defs load with no path, no $HAMLET_DEFS, and no defs/ in cwd.
absbin=$(CDPATH= cd -- "$(dirname "$BIN")" && pwd)/$(basename "$BIN")
absdir=$(CDPATH= cd -- "$dir" && pwd)
mkdir -p "$absdir/emptycwd"
if ( cd "$absdir/emptycwd" && env -u HAMLET_DEFS "$absbin" --seed 1 --ticks 0 < /dev/null > "$absdir/embed.out" )
then
    if grep -q '^seed 1$' "$absdir/embed.out" && grep -q '^tick 0$' "$absdir/embed.out"
    then
        pass defs-embed
    else
        fail defs-embed "dump missing seed/tick"; cat "$absdir/embed.out"
    fi
else
    fail defs-embed "binary exited without defs/ in cwd"
fi

echo "== $p pass, $f fail"
[ "$f" -eq 0 ]
