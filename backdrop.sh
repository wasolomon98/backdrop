#!/bin/sh
# backdrop.sh -- drive the animated desktop background: render a frame, point GNOME at it.
#
#   backdrop.sh run [-r RATE] [-S SEED] [-f FIRST] [-n COUNT] [-s WxH] [-z LEVEL] [-d DIR] [-k]
#   backdrop.sh once [-S SEED] [-f FRAME] [-s WxH] [-z LEVEL] [-d DIR]
#   backdrop.sh stop [-d DIR]
#   backdrop.sh restore
#
# run     renders frame FIRST, FIRST+1, ... with `backdrop | p6png`, writes each to one of two
#         files in DIR (frame-a.png, frame-b.png, alternately, so the file GNOME is showing is
#         never the one being rewritten, and the picture-uri value changes every frame so GNOME
#         reloads it), and sets picture-uri and picture-uri-dark to it. RATE is frames per second,
#         a whole number 1 to 4 (default 1). It stops after COUNT frames, or on Ctrl-C or
#         `backdrop.sh stop`, and then puts the original wallpaper back, unless -k is given.
# once    renders one frame and points GNOME at it; leaves it there (undo with `restore`).
# stop    asks the running driver for DIR to stop; it restores on its way out.
# restore sets picture-uri, picture-uri-dark and picture-options back to restore/original.settings.
#
# Nothing here installs anything or starts at login. The original wallpaper file is never written.
# picture-options is never changed. DIR defaults to $XDG_RUNTIME_DIR/backdrop (memory, not disk); with no
# $XDG_RUNTIME_DIR it must be given: nothing is ever put under /tmp.
# Environment: GSETTINGS names the gsettings program (the sheet puts a fake there).

here=$(cd "$(dirname "$0")" && pwd)
prog=backdrop.sh
schema=org.gnome.desktop.background
gs=${GSETTINGS:-gsettings}
bin=${BACKDROP_BIN:-$here}
saved=$here/restore/original.settings

usage() {
    cat <<'USAGE'
usage: backdrop.sh run [-r RATE] [-S SEED] [-f FIRST] [-n COUNT] [-s WxH] [-z LEVEL] [-d DIR] [-k]
       backdrop.sh once [-S SEED] [-f FRAME] [-s WxH] [-z LEVEL] [-d DIR]
       backdrop.sh stop [-d DIR]
       backdrop.sh restore
       backdrop.sh --help
USAGE
}

die() { printf '%s: %s\n' "$prog" "$*" >&2; exit 1; }
misuse() { printf '%s: %s\n' "$prog" "$*" >&2; usage >&2; exit 1; }

# A whole number, digits only.
is_count() { case $1 in ''|*[!0-9]*) return 1 ;; *) return 0 ;; esac; }

# Remember the wallpaper as it is, once, before anything changes it. Never overwrites a record.
record_original() {
    [ -f "$saved" ] && return 0
    uri=$($gs get $schema picture-uri) || die "cannot read picture-uri with $gs"
    case $uri in *"/backdrop/frame-"*) die "picture-uri already points at a backdrop frame and there is no $saved to restore from" ;; esac
    mkdir -p "$here/restore" || die "cannot create $here/restore"
    for k in picture-uri picture-uri-dark picture-options; do
        printf '%s %s\n' "$k" "$($gs get $schema $k)"
    done > "$saved" || die "cannot write $saved"
}

restore() {
    [ -f "$saved" ] || die "no $saved: nothing to restore from"
    GSETTINGS=$gs sh "$here/restore/restore.sh"
}

need_bins() {
    [ -x "$bin/backdrop" ] && [ -x "$bin/p6png" ] || die "backdrop and p6png are not built in $bin: run make"
}

# render_to FILE FRAME: one frame, through a temporary name and a rename, so the file is whole or absent.
render_to() {
    "$bin/backdrop" -S "$seed" -n "$2" -s "$size" | "$bin/p6png" -z "$zlevel" > "$dir/.tmp.png" || return 1
    mv -f "$dir/.tmp.png" "$1"
}

point_at() {
    uri=file://$1
    $gs set $schema picture-uri "'$uri'" && $gs set $schema picture-uri-dark "'$uri'"
}

# Common flags. Sets rate seed first count size dir keep; the command says which it accepts.
rate=1 seed=0 first=0 count= size=1920x1200 zlevel=0 keep=0
dir=${XDG_RUNTIME_DIR:+$XDG_RUNTIME_DIR/backdrop}      # no default under /tmp: world-writable, guessable
parse_flags() {
    allowed=$1; shift
    while [ $# -gt 0 ]; do
        case $1 in
        -r|-S|-f|-n|-s|-z|-d)
            f=$1
            case $allowed in *"$f"*) ;; *) misuse "$f does not apply to $cmd" ;; esac
            [ $# -ge 2 ] || misuse "$f needs a value"
            v=$2; shift 2
            case $f in
            -r) is_count "$v" && [ "$v" -ge 1 ] && [ "$v" -le 4 ] || die "rate is not a whole number of frames a second, 1 to 4: '$v'"; rate=$v ;;
            -S) is_count "$v" || die "seed is not a whole number: '$v'"; seed=$v ;;
            -f) is_count "$v" || die "frame is not a whole number: '$v'"; first=$v ;;
            -n) is_count "$v" && [ "$v" -ge 1 ] || die "count is not a whole number, 1 or more: '$v'"; count=$v ;;
            -s) case $v in [0-9]*x[0-9]*) ;; *) die "size is not WxH: '$v'" ;; esac
                case $v in *[!0-9x]*|*x*x*) die "size is not WxH: '$v'" ;; esac
                size=$v ;;
            -z) case $v in [0-9]) zlevel=$v ;; *) die "level is not 0 to 9: '$v'" ;; esac ;;
            -d) [ -n "$v" ] || die "directory is empty"; dir=$v ;;
            esac ;;
        -k) case $allowed in *-k*) keep=1; shift ;; *) misuse "-k does not apply to $cmd" ;; esac ;;
        -h|--help) usage; exit 0 ;;
        -*) misuse "unknown flag '$1'" ;;
        *) misuse "takes no operands, got '$1'" ;;
        esac
    done
    [ -n "$dir" ] || die "XDG_RUNTIME_DIR is not set; give -d DIR"
}

case ${1:-} in
-h|--help) usage; exit 0 ;;
'') misuse "needs a command: run, once, stop or restore" ;;
esac
cmd=$1; shift

case $cmd in
restore)
    case ${1:-} in
    '') ;;
    -h|--help) usage; exit 0 ;;
    *) misuse "restore takes no arguments" ;;
    esac
    restore ;;
once)
    parse_flags "-S -f -s -z -d" "$@"
    need_bins
    mkdir -p "$dir" || die "cannot create $dir"
    record_original
    render_to "$dir/frame-a.png" "$first" || die "cannot render a frame"
    point_at "$dir/frame-a.png" || die "cannot set the wallpaper with $gs" ;;
stop)
    parse_flags "-d" "$@"
    [ -f "$dir/pid" ] || die "no driver is running for $dir"
    pid=$(cat "$dir/pid")
    kill -0 "$pid" 2>/dev/null || die "no driver is running for $dir (stale pid $pid)"
    kill -TERM "$pid" ;;
run)
    parse_flags "-r -S -f -n -s -z -d -k" "$@"
    need_bins
    mkdir -p "$dir" || die "cannot create $dir"
    chmod 700 "$dir"
    if [ -f "$dir/pid" ] && kill -0 "$(cat "$dir/pid")" 2>/dev/null; then
        die "already running for $dir (pid $(cat "$dir/pid"))"
    fi
    record_original
    echo $$ > "$dir/pid"
    finish() {
        trap - EXIT INT TERM HUP
        rm -f "$dir/pid" "$dir/.tmp.png"
        [ "$keep" -eq 1 ] || restore
    }
    trap 'exit 130' INT
    trap 'exit 143' TERM HUP
    trap finish EXIT

    interval_ms=$((1000 / rate))
    n=$first
    k=0
    next_ms=$(date +%s%3N)
    while [ -z "$count" ] || [ "$k" -lt "$count" ]; do
        if [ $((k % 2)) -eq 0 ]; then target=$dir/frame-a.png; else target=$dir/frame-b.png; fi
        render_to "$target" "$n" || die "cannot render frame $n"
        point_at "$target" || die "cannot set the wallpaper with $gs"
        n=$((n + 1))
        k=$((k + 1))
        next_ms=$((next_ms + interval_ms))
        wait_ms=$((next_ms - $(date +%s%3N)))
        if [ "$wait_ms" -gt 0 ]; then
            sleep "$((wait_ms / 1000)).$(printf '%03d' $((wait_ms % 1000)))"
        else
            next_ms=$(date +%s%3N)          # behind: do not try to catch up with a burst
        fi
    done ;;
*) misuse "unknown command '$cmd'" ;;
esac
