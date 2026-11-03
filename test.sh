#!/bin/sh
# test.sh -- the sheet for the programs: backdrop (source), p6png (filter) and backdrop.sh (driver).
# Run by `make test` after the module tests; expects ./backdrop and ./p6png built.
# The drawing is tested in aa.c and scene.c; this checks the borders, the pipeline and the driver.
# The driver runs against a fake gsettings, never the real one: the sheet cannot touch the desktop.

pass=0
fail=0
here=$(cd "$(dirname "$0")" && pwd)
tmp=${TMPDIR:-/tmp}/backdrop-test.$$
mkdir -p "$tmp" || exit 1
trap 'rm -rf "$tmp"' EXIT

ok()  { pass=$((pass + 1)); }
bad() { fail=$((fail + 1)); printf 'FAIL: %s\n' "$1"; }

# now_ms: milliseconds on a monotonic clock (the kernel's uptime) when there is one, so a
# wall-clock step cannot skew a timing check; the date clock otherwise
now_ms() {
    [ -r /proc/uptime ] && awk '{ printf "%d\n", $1 * 1000 }' /proc/uptime && return
    date +%s%3N
}

# want NAME EXPECTED-EXIT CMD...: stdout to $tmp/out, stderr to $tmp/err
want() {
    name=$1; code=$2; shift 2
    "$@" > "$tmp/out" 2> "$tmp/err" < /dev/null
    got=$?
    if [ "$got" -eq "$code" ]; then ok; else bad "$name (exit $got, want $code)"; fi
}

# stderr must start with the program name and mention WORD
says() {
    name=$1; word=$2; prog=$3
    if grep -q "^$prog: .*$word" "$tmp/err"; then ok; else bad "$name (stderr: $(head -c 150 "$tmp/err"))"; fi
}

# ---- backdrop: a source -----------------------------------------------------------------------
want "help" 0 ./backdrop --help
grep -q '^usage: backdrop' "$tmp/out" && ok || bad "help prints usage on stdout"
[ ! -s "$tmp/err" ] && ok || bad "help is silent on stderr"
want "help -h" 0 ./backdrop -h
want "misuse" 1 ./backdrop --bogus
grep -q '^usage: backdrop' "$tmp/err" && [ ! -s "$tmp/out" ] && ok || bad "misuse prints usage on stderr only"
says "misuse names the flag" "bogus" backdrop

want "operand refused" 1 ./backdrop extra
says "operand refused" "no operands" backdrop
want "flag without value" 1 ./backdrop -S
says "flag without value" "needs a value" backdrop
want "seed not a number" 1 ./backdrop -S abc
says "seed not a number" "seed" backdrop
want "seed negative" 1 ./backdrop -S -3
says "seed negative" "seed" backdrop
want "seed with text after" 1 ./backdrop -S 12x
says "seed with text after" "seed" backdrop
want "seed overflow" 1 ./backdrop -S 99999999999999999999999
says "seed overflow" "seed" backdrop
want "frame not a number" 1 ./backdrop -n 1.5
says "frame not a number" "frame" backdrop
want "frame empty" 1 ./backdrop -n ""
says "frame empty" "frame" backdrop
want "period zero" 1 ./backdrop -p 0
says "period zero" "period" backdrop
want "period huge" 1 ./backdrop -p 5000000000
says "period huge" "period" backdrop
for sz in 100 100x 0x0 15x100 100x15 8193x100 axb 100x100x100 -5x100 100x-5 " 100x100" 1e2x100; do
    want "size '$sz'" 1 ./backdrop -s "$sz"
    says "size '$sz'" "size" backdrop
done

want "default size" 0 ./backdrop
[ "$(head -c 17 "$tmp/out" | tr '\n' ' ')" = "P6 1920 1200 255 " ] && ok || bad "default header is P6 1920 1200 255"
[ "$(wc -c < "$tmp/out")" -eq $((17 + 1920 * 1200 * 3)) ] && ok || bad "default body is 1920x1200x3 bytes"
[ ! -s "$tmp/err" ] && ok || bad "a clean run is silent on stderr"

want "small frame" 0 ./backdrop -s 160x100 -p 60
[ "$(head -c 15 "$tmp/out" | tr '\n' ' ')" = "P6 160 100 255 " ] && ok || bad "small header is P6 160 100 255"
[ "$(wc -c < "$tmp/out")" -eq $((15 + 160 * 100 * 3)) ] && ok || bad "small body is 160x100x3 bytes"
cp "$tmp/out" "$tmp/a.ppm"

want "same flags, same bytes" 0 ./backdrop -s 160x100 -p 60
cmp -s "$tmp/out" "$tmp/a.ppm" && ok || bad "two runs differ"
want "other frame" 0 ./backdrop -s 160x100 -p 60 -n 1
cmp -s "$tmp/out" "$tmp/a.ppm" && bad "frame has no effect" || ok
want "seed 0 by name is the default" 0 ./backdrop -s 160x100 -p 60 -S 0 -n 0
cmp -s "$tmp/out" "$tmp/a.ppm" && ok || bad "-S 0 -n 0 is not the default"
want "other seed" 0 ./backdrop -s 160x100 -p 60 -S 9
cmp -s "$tmp/out" "$tmp/a.ppm" && bad "seed has no effect" || ok
want "flags in another order" 0 ./backdrop -n 7 -p 60 -S 9 -s 160x100
cp "$tmp/out" "$tmp/b.ppm"
want "flags in the first order" 0 ./backdrop -s 160x100 -S 9 -p 60 -n 7
cmp -s "$tmp/out" "$tmp/b.ppm" && ok || bad "flag order changes the picture"
want "the loop closes" 0 ./backdrop -s 160x100 -p 60 -n 60
cmp -s "$tmp/out" "$tmp/a.ppm" && ok || bad "frame 60 of a 60-frame loop is not frame 0"
want "a late frame of a loop" 0 ./backdrop -s 160x100 -p 60 -S 9 -n 607
cmp -s "$tmp/out" "$tmp/b.ppm" && ok || bad "frame 607 of a 60-frame loop is not frame 7"

# a source reads no stdin: closed stdin and a pipe of junk change nothing
./backdrop -s 160x100 -p 60 < /dev/null | cmp -s - "$tmp/a.ppm" && ok || bad "stdin from /dev/null changes the picture"
echo junk | ./backdrop -s 160x100 -p 60 | cmp -s - "$tmp/a.ppm" && ok || bad "stdin junk changes the picture"
./backdrop -s 160x100 -p 60 <&- | cmp -s - "$tmp/a.ppm" && ok || bad "closed stdin changes the picture"

# ---- -r: the run. Frames back to back on the pipe; into the shared canvas, seq counts them ----
want "rate zero" 1 ./backdrop -r 0
says "rate zero" "rate" backdrop
want "rate huge" 1 ./backdrop -r 241
says "rate huge" "rate" backdrop
want "rate not a number" 1 ./backdrop -r x
says "rate not a number" "rate" backdrop
want "count zero" 1 ./backdrop -r 1 -c 0
says "count zero" "count" backdrop
want "count without rate" 1 ./backdrop -c 3
says "count without rate" "needs -r" backdrop
want "surface unknown" 1 ./backdrop -o png:-
says "surface unknown" "surface" backdrop
want "surface bare shm" 1 ./backdrop -o shm
says "surface bare shm" "surface" backdrop

want "three frames on the pipe" 0 ./backdrop -r 240 -c 3 -s 16x16
[ "$(wc -c < "$tmp/out")" -eq $((3 * (13 + 16 * 16 * 3))) ] && ok || bad "three 16x16 frames are 3 x (13 + 768) bytes"
./backdrop -s 16x16 -n 0 > "$tmp/f0.ppm"; ./backdrop -s 16x16 -n 1 > "$tmp/f1.ppm"
head -c 781 "$tmp/out" | cmp -s - "$tmp/f0.ppm" && ok || bad "the run's first frame is frame 0"
tail -c +782 "$tmp/out" | head -c 781 | cmp -s - "$tmp/f1.ppm" && ok || bad "the run's second frame is frame 1"
want "run from frame 7" 0 ./backdrop -r 240 -c 1 -s 16x16 -n 7 -p 60
./backdrop -s 16x16 -n 7 -p 60 | cmp -s - "$tmp/out" && ok || bad "-n is where the run starts"

# into the shared canvas: a fresh one at -s, "SIGL" at byte 0, seq counts the frames, nothing on stdout
want "run into a canvas" 0 ./backdrop -r 240 -c 3 -s 16x16 -o "shm:$tmp/canvas"
[ ! -s "$tmp/out" ] && ok || bad "a canvas run prints nothing"
[ "$(head -c 4 "$tmp/canvas")" = "SIGL" ] && ok || bad "the canvas file starts with SIGL"
[ "$(od -An -tu4 -j 28 -N 4 "$tmp/canvas" | tr -d ' ')" = "3" ] && ok || bad "seq is 3 after three frames"
[ "$(wc -c < "$tmp/canvas")" -eq $((64 + 64 * 16)) ] && ok || bad "a 16x16 canvas is 64 + 64*16 bytes"
# the one that is there is adopted at ITS size, whatever -s says, and seq goes on counting
want "adopt the canvas" 0 ./backdrop -r 240 -c 2 -s 160x100 -o "shm:$tmp/canvas"
[ "$(od -An -tu4 -j 8 -N 4 "$tmp/canvas" | tr -d ' ')" = "16" ] && ok || bad "the canvas kept its width"
[ "$(od -An -tu4 -j 28 -N 4 "$tmp/canvas" | tr -d ' ')" = "5" ] && ok || bad "seq is 5 after two more frames"
# the picture in the canvas is the picture on the pipe: frame 0's pixel (0,0), B G R X against R G B
want "one frame into a fresh canvas" 0 ./backdrop -r 240 -c 1 -s 16x16 -o "shm:$tmp/c0"
[ "$(od -An -tx1 -j 64 -N 3 "$tmp/c0" | tr -d ' \n')" = "$(od -An -tx1 -j 13 -N 3 "$tmp/f0.ppm" | awk '{print $3 $2 $1}')" ] && ok || bad "canvas pixel (0,0) is frame 0's, bytes reversed"
# the picture a presenter reads is never half drawn: a reader that ignores the writer (canvas_sample) and
# reads the canvas over and over while backdrop runs at 240 a second never sees the bare ground or a
# partial figure. Drawn in place into the canvas, the ground goes down first and the shapes follow, so a
# reader that comes between sees the ground alone; the frame is drawn off to the side and copied in.
./backdrop -r 240 -c 1 -s 480x300 -o "shm:$tmp/c3"
./backdrop -r 240 -c 400 -s 480x300 -o "shm:$tmp/c3" & pid=$!
./canvas_sample "$tmp/c3" 401 > "$tmp/out" 2> "$tmp/err"; got=$?
wait $pid
[ "$got" -eq 0 ] && ok || bad "canvas_sample could not read the canvas (exit $got: $(head -c 100 "$tmp/err"))"
set -- $(cat "$tmp/out")
[ "$2" -gt 100 ] && ok || bad "canvas_sample took fewer than 100 samples ($(cat "$tmp/out"))"
[ "$4" -eq 0 ] && ok || bad "a reader saw a torn picture: $(cat "$tmp/out")"
# a run stops on SIGTERM with exit 0, after the frame it was on
./backdrop -r 100 -s 16x16 -o "shm:$tmp/c1" & pid=$!
sleep 0.3; kill -TERM $pid; wait $pid; [ $? -eq 0 ] && ok || bad "SIGTERM ends a run with exit 0"
[ "$(od -An -tu4 -j 28 -N 4 "$tmp/c1" | tr -d ' ')" -ge 10 ] && ok || bad "a 100 fps run drew at least 10 frames in 0.3 s"
# a run follows a canvas replaced under it by rename (what frame does when the screen size differs)
./backdrop -r 100 -s 16x16 -o "shm:$tmp/c2" & pid=$!
sleep 0.15; ./backdrop -r 240 -c 1 -s 32x32 -o "shm:$tmp/c2.new"; mv -f "$tmp/c2.new" "$tmp/c2"
sleep 0.25; kill -TERM $pid; wait $pid
[ "$(od -An -tu4 -j 8 -N 4 "$tmp/c2" | tr -d ' ')" = "32" ] && [ "$(od -An -tu4 -j 28 -N 4 "$tmp/c2" | tr -d ' ')" -ge 5 ] && ok || bad "the run moved to the replacement canvas"

# ---- p6png: a filter --------------------------------------------------------------------------
want "p6png help" 0 ./p6png --help
grep -q '^usage: p6png' "$tmp/out" && ok || bad "p6png help prints usage on stdout"
want "p6png misuse" 1 ./p6png --bogus
grep -q '^usage: p6png' "$tmp/err" && ok || bad "p6png misuse prints usage on stderr"
want "p6png operand" 1 ./p6png extra
says "p6png operand" "no operands" p6png
want "p6png -z needs value" 1 ./p6png -z
says "p6png -z needs value" "needs a value" p6png
want "p6png -z 10" 1 ./p6png -z 10
says "p6png -z 10" "level" p6png
want "p6png -z x" 1 ./p6png -z x
says "p6png -z x" "level" p6png

png() { ./p6png "$@" < "$tmp/in.ppm" > "$tmp/out" 2> "$tmp/err"; }
refuses() {
    name=$1; word=$2
    png
    got=$?
    if [ "$got" -eq 1 ] && grep -q "^p6png: .*$word" "$tmp/err" && [ ! -s "$tmp/out" ]; then ok
    else bad "$name (exit $got, stderr: $(head -c 120 "$tmp/err"), stdout $(wc -c < "$tmp/out") bytes)"; fi
}

printf 'P6\n2 2\n255\n' > "$tmp/in.ppm"; printf '\377\000\000\000\377\000\000\000\377\377\377\377' >> "$tmp/in.ppm"
png; [ $? -eq 0 ] && ok || bad "a 2x2 picture converts"
[ "$(head -c 8 "$tmp/out" | od -An -tx1 | tr -d ' \n')" = "89504e470d0a1a0a" ] && ok || bad "PNG signature"
[ "$(tail -c 12 "$tmp/out" | od -An -tx1 | tr -d ' \n')" = "0000000049454e44ae426082" ] && ok || bad "IEND chunk, with its CRC"
[ "$(dd if="$tmp/out" bs=1 skip=12 count=4 2>/dev/null)" = "IHDR" ] && ok || bad "IHDR comes first"
[ "$(dd if="$tmp/out" bs=1 skip=16 count=8 2>/dev/null | od -An -tx1 | tr -d ' \n')" = "0000000200000002" ] && ok || bad "IHDR says 2 x 2"
[ "$(dd if="$tmp/out" bs=1 skip=24 count=5 2>/dev/null | od -An -tx1 | tr -d ' \n')" = "0802000000" ] && ok || bad "IHDR says 8-bit truecolour"
png -z 9; [ $? -eq 0 ] && ok || bad "-z 9 converts"

# the picture comes back out, pixel for pixel, when a decoder is at hand (python3 with PIL; otherwise skipped)
if python3 -c 'import PIL' 2>/dev/null; then
    ./backdrop -s 160x100 -p 60 -S 3 -n 5 > "$tmp/in.ppm"
    for z in 0 1 9; do
        ./p6png -z $z < "$tmp/in.ppm" > "$tmp/out.png"
        python3 - "$tmp/in.ppm" "$tmp/out.png" <<'PY' && ok || bad "round trip at -z $z"
import sys
from PIL import Image
a = Image.open(sys.argv[1]).convert('RGB'); b = Image.open(sys.argv[2]).convert('RGB')
sys.exit(0 if a.size == b.size == (160, 100) and a.tobytes() == b.tobytes() else 1)
PY
    done
    [ "$(wc -c < "$tmp/out.png")" -lt "$(./p6png -z 0 < "$tmp/in.ppm" | wc -c)" ] && ok || bad "-z 9 is smaller than -z 0"
else
    echo "SKIP round trips (no python3 with PIL)"
fi

printf 'P5\n2 2\n255\n\000\000\000\000' > "$tmp/in.ppm";                  refuses "P5 is not P6" "P6"
printf 'P6\n2 2\n65535\n' > "$tmp/in.ppm"; head -c 24 /dev/zero >> "$tmp/in.ppm"; refuses "maxval 65535" "maxval"
printf 'P6\n2 2\n255\n\000\000\000\000\000\000\000\000\000\000\000' > "$tmp/in.ppm"; refuses "short by one byte" "shorter"
printf 'P6\n2 2\n255\n\000\000\000\000\000\000\000\000\000\000\000\000\000' > "$tmp/in.ppm"; refuses "one trailing byte" "after"
printf 'P6\n0 2\n255\n' > "$tmp/in.ppm";                                   refuses "zero width" "width"
printf 'P6\n2\n' > "$tmp/in.ppm";                                          refuses "no height" "width"
printf 'P6\n20000 2\n255\n' > "$tmp/in.ppm";                               refuses "too wide" "larger"
printf 'P6\n2 2\n255' > "$tmp/in.ppm";                                     refuses "no separator after maxval" "white space"
printf '' > "$tmp/in.ppm";                                                 refuses "empty input" "P6"
printf 'P6\n# a comment\n1 1\n255\n\001\002\003' > "$tmp/in.ppm"
png; [ $? -eq 0 ] && ok || bad "a header comment is allowed"

# ---- the two together: a frame becomes a PNG of the right size ---------------------------------
./backdrop -s 320x200 -p 60 | ./p6png > "$tmp/out.png"
[ "$(dd if="$tmp/out.png" bs=1 skip=16 count=8 2>/dev/null | od -An -tx1 | tr -d ' \n')" = "00000140000000c8" ] && ok || bad "pipeline: PNG says 320 x 200"
command -v file >/dev/null && { file "$tmp/out.png" | grep -q '320 x 200, 8-bit/color RGB' && ok || bad "file(1) reads the PNG"; }

# ---- backdrop.sh: the driver, against a fake gsettings ----------------------------------------
proj=$tmp/proj
mkdir -p "$proj/restore" "$tmp/state" "$tmp/run"
cp backdrop.sh "$proj/"; cp restore/restore.sh "$proj/restore/"
ln -s "$here/backdrop" "$proj/backdrop"; ln -s "$here/p6png" "$proj/p6png"
cat > "$tmp/gs" <<'FAKE'
#!/bin/sh
# fake gsettings: "get SCHEMA KEY" prints $STATE/KEY; "set SCHEMA KEY VALUE" stores it and logs the call.
case $1 in
get) cat "$STATE/$3" ;;
set) printf '%s\n' "$4" > "$STATE/$3"; printf 'set %s %s\n' "$3" "$4" >> "$STATE/log" ;;
*) exit 2 ;;
esac
FAKE
chmod +x "$tmp/gs"
STATE=$tmp/state; export STATE
GSETTINGS=$tmp/gs; export GSETTINGS
put_state() { printf "%s\n" "'file:///home/test/original.png'" > "$STATE/picture-uri"; printf "%s\n" "'file:///home/test/original-dark.png'" > "$STATE/picture-uri-dark"; printf "%s\n" "'zoom'" > "$STATE/picture-options"; : > "$STATE/log"; }
drv() { sh "$proj/backdrop.sh" "$@"; }
drvwant() { name=$1; code=$2; shift 2; drv "$@" > "$tmp/out" 2> "$tmp/err" < /dev/null; got=$?
            if [ "$got" -eq "$code" ]; then ok; else bad "$name (exit $got, want $code; stderr: $(head -c 150 "$tmp/err"))"; fi; }

put_state
drvwant "driver help" 0 --help
grep -q '^usage: backdrop.sh run' "$tmp/out" && ok || bad "driver help on stdout"
drvwant "driver no command" 1
says "driver no command" "needs a command" backdrop.sh
drvwant "driver bad command" 1 jump
says "driver bad command" "unknown command" backdrop.sh
for r in 0 5 9 2.5 abc -1 ""; do
    drvwant "rate '$r'" 1 run -r "$r" -n 1 -d "$tmp/run"
    says "rate '$r'" "rate" backdrop.sh
done
drvwant "count zero" 1 run -n 0 -d "$tmp/run"
says "count zero" "count" backdrop.sh
drvwant "bad level" 1 run -z 10 -n 1 -d "$tmp/run"
says "bad level" "level" backdrop.sh
drvwant "bad level 2" 1 run -z x -n 1 -d "$tmp/run"
says "bad level 2" "level" backdrop.sh
drvwant "bad size" 1 run -s 100x -n 1 -d "$tmp/run"
says "bad size" "size" backdrop.sh
drvwant "bad size 2" 1 run -s "1920 x 1200" -n 1 -d "$tmp/run"
says "bad size 2" "size" backdrop.sh
# no $XDG_RUNTIME_DIR and no -d: refused, never a default under /tmp
for c in once "run -n 1" stop; do
    env -u XDG_RUNTIME_DIR sh "$proj/backdrop.sh" $c > "$tmp/out" 2> "$tmp/err" < /dev/null; got=$?
    [ "$got" -eq 1 ] && ok || bad "'$c' without XDG_RUNTIME_DIR or -d (exit $got, want 1)"
    says "'$c' without XDG_RUNTIME_DIR" "XDG_RUNTIME_DIR" backdrop.sh
done
drvwant "flag that does not apply" 1 once -r 2 -d "$tmp/run"
says "flag that does not apply" "does not apply" backdrop.sh
drvwant "operand" 1 run extra
says "operand" "no operands" backdrop.sh
drvwant "restore with argument" 1 restore now
[ ! -s "$STATE/log" ] && ok || bad "refused runs touched the settings: $(cat "$STATE/log")"
[ ! -e "$proj/restore/original.settings" ] && ok || bad "refused runs wrote a restore record"

# a first run with no record: it records the originals, then runs, then restores them
start=$(now_ms)
drvwant "run 5 frames at 4 a second" 0 run -r 4 -n 5 -s 160x100 -d "$tmp/run"
end=$(now_ms)
[ $((end - start)) -ge 500 ] && ok || bad "5 frames at 4/s finished in $((end - start)) ms: faster than the rate"
[ $((end - start)) -lt 8000 ] && ok || bad "5 frames at 4/s took $((end - start)) ms (limit 8000)"
[ -f "$proj/restore/original.settings" ] && ok || bad "the originals were not recorded"
[ "$(sed -n 1p "$proj/restore/original.settings")" = "picture-uri 'file:///home/test/original.png'" ] && ok || bad "record line 1: $(sed -n 1p "$proj/restore/original.settings")"
[ "$(sed -n 2p "$proj/restore/original.settings")" = "picture-uri-dark 'file:///home/test/original-dark.png'" ] && ok || bad "record line 2"
[ "$(sed -n 3p "$proj/restore/original.settings")" = "picture-options 'zoom'" ] && ok || bad "record line 3"
sets=$(grep -c '^set picture-uri ' "$STATE/log"); setd=$(grep -c '^set picture-uri-dark ' "$STATE/log")
# 5 frames: 5 sets of each key for the frames, plus 1 each for the restore
[ "$sets" -eq 6 ] && [ "$setd" -eq 6 ] && ok || bad "settings calls: uri $sets, dark $setd (want 6 and 6)"
grep '^set picture-uri ' "$STATE/log" | sed -n 1,5p | sed "s|$tmp/run/||" | tr '\n' ' ' | grep -q "frame-a.png'.*frame-b.png'.*frame-a.png'.*frame-b.png'.*frame-a.png'" && ok || bad "frames do not alternate a b a b a: $(grep '^set picture-uri ' "$STATE/log" | tr '\n' ' ')"
grep -v '^set picture-options' "$STATE/log" | head -2 | tr '\n' ' ' | grep -q "set picture-uri 'file://$tmp/run/frame-a.png' set picture-uri-dark 'file://$tmp/run/frame-a.png'" && ok || bad "first frame sets both keys to frame-a.png"
[ "$(cat "$STATE/picture-uri")" = "'file:///home/test/original.png'" ] && ok || bad "picture-uri is not restored: $(cat "$STATE/picture-uri")"
[ "$(cat "$STATE/picture-uri-dark")" = "'file:///home/test/original-dark.png'" ] && ok || bad "picture-uri-dark is not restored"
# only restore touches picture-options, and it writes back the value it saved
grep '^set picture-options' "$STATE/log" | grep -qv "^set picture-options 'zoom'$" && bad "picture-options was set to something new" || ok
[ ! -e "$tmp/run/pid" ] && ok || bad "the pid file is left behind"
[ -s "$tmp/run/frame-a.png" ] && [ -s "$tmp/run/frame-b.png" ] && ok || bad "both frame files exist"
[ "$(dd if="$tmp/run/frame-a.png" bs=1 skip=16 count=8 2>/dev/null | od -An -tx1 | tr -d ' \n')" = "000000a000000064" ] && ok || bad "the frame file is a 160 x 100 PNG"
[ ! -e "$tmp/run/.tmp.png" ] && ok || bad "the temporary file is left behind"

# frames are determined by seed and frame number: the file for frame k is the same whenever it is made
drvwant "run frame 0 and 1, seed 4" 0 run -r 4 -n 2 -S 4 -s 160x100 -d "$tmp/run"
./backdrop -S 4 -n 0 -s 160x100 | ./p6png | cmp -s - "$tmp/run/frame-a.png" && ok || bad "frame-a is not frame 0 of seed 4"
./backdrop -S 4 -n 1 -s 160x100 | ./p6png | cmp -s - "$tmp/run/frame-b.png" && ok || bad "frame-b is not frame 1 of seed 4"
drvwant "run from frame 40" 0 run -r 4 -n 1 -f 40 -S 4 -s 160x100 -d "$tmp/run"
./backdrop -S 4 -n 40 -s 160x100 | ./p6png | cmp -s - "$tmp/run/frame-a.png" && ok || bad "-f 40 does not start at frame 40"

# -z passes the deflate level on to p6png: level 9 makes a smaller file than level 0, and the same picture
drvwant "run -z 0" 0 run -r 4 -n 1 -z 0 -S 4 -s 160x100 -d "$tmp/run"
size0=$(wc -c < "$tmp/run/frame-a.png")
drvwant "run -z 9" 0 run -r 4 -n 1 -z 9 -S 4 -s 160x100 -d "$tmp/run"
size9=$(wc -c < "$tmp/run/frame-a.png")
[ "$size9" -lt "$size0" ] && ok || bad "-z 9 file ($size9 bytes) is not smaller than -z 0 ($size0)"
./backdrop -S 4 -n 0 -s 160x100 | ./p6png -z 9 | cmp -s - "$tmp/run/frame-a.png" && ok || bad "-z 9 frame is not p6png -z 9 of the frame"

# a second driver on the same directory is refused
drv run -r 1 -n 3 -s 160x100 -d "$tmp/run" > /dev/null 2>&1 &
first=$!
sleep 0.4
drvwant "second driver refused" 1 run -n 1 -s 160x100 -d "$tmp/run"
says "second driver refused" "already running" backdrop.sh
# stop asks the first to finish; it restores on the way out
drvwant "stop" 0 stop -d "$tmp/run"
wait $first
[ "$(cat "$STATE/picture-uri")" = "'file:///home/test/original.png'" ] && ok || bad "stop did not leave the original wallpaper: $(cat "$STATE/picture-uri")"
[ ! -e "$tmp/run/pid" ] && ok || bad "stop left a pid file"
drvwant "stop with nothing running" 1 stop -d "$tmp/run"
says "stop with nothing running" "no driver" backdrop.sh

# -k leaves the last frame in place; restore puts the original back
put_state
drvwant "run -k" 0 run -r 4 -n 2 -k -s 160x100 -d "$tmp/run"
case $(cat "$STATE/picture-uri") in *"$tmp/run/frame-b.png'") ok ;; *) bad "-k did not leave frame-b.png set: $(cat "$STATE/picture-uri")" ;; esac
drvwant "restore" 0 restore
[ "$(cat "$STATE/picture-uri")" = "'file:///home/test/original.png'" ] && [ "$(cat "$STATE/picture-uri-dark")" = "'file:///home/test/original-dark.png'" ] && ok || bad "restore did not put the originals back"

# once points at frame-a and leaves it
put_state
drvwant "once" 0 once -S 4 -f 3 -s 160x100 -d "$tmp/run"
case $(cat "$STATE/picture-uri") in *"$tmp/run/frame-a.png'") ok ;; *) bad "once did not point at frame-a.png" ;; esac
./backdrop -S 4 -n 3 -s 160x100 | ./p6png | cmp -s - "$tmp/run/frame-a.png" && ok || bad "once rendered the wrong frame"

# a killed driver: the next run still refuses nothing wrongly (stale pid), and the record is never overwritten
echo 99999999 > "$tmp/run/pid"
put_state
printf "%s\n" "'file:///home/test/changed.png'" > "$STATE/picture-uri"
drvwant "stale pid is not a running driver" 0 run -r 4 -n 1 -s 160x100 -d "$tmp/run"
[ "$(sed -n 1p "$proj/restore/original.settings")" = "picture-uri 'file:///home/test/original.png'" ] && ok || bad "the record was overwritten by a later run"
[ "$(cat "$STATE/picture-uri")" = "'file:///home/test/original.png'" ] && ok || bad "a later run restored from the wrong record"

# no record, and the current wallpaper is already a backdrop frame: refuse to record that as the original
rm -f "$proj/restore/original.settings"
printf "%s\n" "'file:///run/user/1000/backdrop/frame-a.png'" > "$STATE/picture-uri"
: > "$STATE/log"
drvwant "refuse to record our own frame as the original" 1 run -n 1 -s 160x100 -d "$tmp/run"
says "refuse to record our own frame" "restore from" backdrop.sh
[ ! -s "$STATE/log" ] && ok || bad "it changed the settings anyway"

# unbuilt: the driver says so
BACKDROP_BIN=$tmp/nowhere drvwant "binaries missing" 1 run -n 1 -d "$tmp/run"
says "binaries missing" "run make" backdrop.sh

# the real restore file in the project parses: three lines, each a key and a quoted value
[ "$(wc -l < "$here/restore/original.settings")" -eq 3 ] && ok || bad "restore/original.settings is not 3 lines"
grep -q "^picture-uri 'file:///" "$here/restore/original.settings" && grep -q "^picture-uri-dark 'file:///" "$here/restore/original.settings" && grep -q "^picture-options '" "$here/restore/original.settings" && ok || bad "restore/original.settings has the wrong keys"
[ "$(wc -l < "$here/restore/restore.sh")" -eq 2 ] && ok || bad "restore.sh is not a shebang and one line"

echo "== $pass pass, $fail fail"
[ "$fail" -eq 0 ]
