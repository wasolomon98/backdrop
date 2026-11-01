#!/bin/sh
# run.sh -- try the extension in a private headless gnome-shell (its own session bus, a 1280x800
# virtual monitor, settings in memory, a scratch canvas): nothing here touches the real session.
# Prints what the extension and a probe extension (probe@local: windows, workspaces, a switch) log.
# FAKE_ICONS=before|after starts a stand-in for the desktop-icons window (fakeicons@local) before or after
# the backdrop extension; WITH_DING=1 also enables the real DING (which maps no window headless).
# APP_CMD="..." writes the app config; DISABLE_TEST=1 checks the canvas, disables the extension and looks for orphans.
# Usage: dbus-run-session -- sh extension/headless-test/run.sh   (needs the spellbook's bin/frame)
here=$(cd "$(dirname "$0")" && pwd)
work=${TMPDIR:-/tmp}/backdrop-headless.$$
mkdir -p "$work/data/gnome-shell/extensions" || exit 1
ln -s "$here/../backdrop@goetia.works" "$work/data/gnome-shell/extensions/backdrop@goetia.works"
ln -s "$here/probe@local" "$work/data/gnome-shell/extensions/probe@local"
ln -s "$here/fakeicons@local" "$work/data/gnome-shell/extensions/fakeicons@local"
printf '#!/bin/sh\nexec "${BACKDROP_REAL_FRAME:-$HOME/code/spellbook/bin/frame}" -v "$@"\n' > "$work/frame.sh"
chmod +x "$work/frame.sh"
mkdir -p "$work/config/backdrop"
[ -n "$APP_CMD" ] && printf '# test\n\n%s\n' "$APP_CMD" > "$work/config/backdrop/app"
export XDG_CONFIG_HOME=$work/config XDG_DATA_HOME=$work/data GSETTINGS_BACKEND=memory SIGL_CANVAS=$work/canvas FAKEICONS_CANVAS=$work/canvas-icons BACKDROP_FRAME=$work/frame.sh
gnome-shell --headless --wayland --no-x11 --virtual-monitor 1280x800 > "$work/shell.log" 2>&1 &
shell=$!
[ -n "$PRESTART" ] && { sh -c "exec $PRESTART" & prestart=$!; }   # PRESTART="/bin/sleep 300": a process already running the app command
sleep 6
gnome-extensions enable probe@local
[ -n "$WITH_DING" ] && gnome-extensions enable ding@rastersoft.com
[ "$FAKE_ICONS" = before ] && gnome-extensions enable fakeicons@local
gnome-extensions enable backdrop@goetia.works
[ "$FAKE_ICONS" = after ] && { sleep 3; gnome-extensions enable fakeicons@local; }
if [ -n "$FRAME_KILL" ]; then   # FRAME_KILL=1: frame (the pid the extension logged) dies of SIGKILL once, at 6 s
    sleep 6
    kpid=$(sed -n 's/.*started .*frame.sh .*(pid \([0-9]*\)).*/\1/p' "$work/shell.log" | head -1)
    [ -n "$kpid" ] && kill -KILL "$kpid"
fi
sleep ${HEADLESS_SECONDS:-14}
if [ -n "$DISABLE_TEST" ]; then
    # the writer drew into the canvas; then disable must leave no frame and no writer behind
    seq() { od -An -tu4 -j28 -N4 "$work/canvas" | tr -d ' '; }
    s1=$(seq); sleep 1; s2=$(seq)
    echo "canvas: seq $s1 -> $s2 in one second"
    wpid=$(sed -n 's/.*started the writer .*(pid \([0-9]*\)).*/\1/p' "$work/shell.log" | tail -1)
    fpid=$(sed -n 's/.*started .*frame.sh .*(pid \([0-9]*\)).*/\1/p' "$work/shell.log" | tail -1)
    echo "before disable: writer $wpid alive=$(kill -0 "$wpid" 2>/dev/null && echo yes || echo no) frame $fpid alive=$(kill -0 "$fpid" 2>/dev/null && echo yes || echo no)"
    gnome-extensions disable backdrop@goetia.works
    sleep 2
    echo "after disable: writer alive=$(kill -0 "$wpid" 2>/dev/null && echo yes || echo no) frame alive=$(kill -0 "$fpid" 2>/dev/null && echo yes || echo no)"
fi
[ -n "$prestart" ] && kill $prestart
kill $shell
sleep 1
[ -n "$KEEP_LOG" ] && cp "$work/shell.log" "$KEEP_LOG"
grep -i "backdrop\|probe\|^frame\|ding\|fakeicons" "$work/shell.log"
rm -rf "$work"
