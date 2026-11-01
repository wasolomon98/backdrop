#!/bin/sh
# run.sh -- try the extension in a private headless gnome-shell (its own session bus, a 1280x800
# virtual monitor, settings in memory, a scratch canvas): nothing here touches the real session.
# Prints what the extension and a probe extension (probe@local: windows, workspaces, a switch) log.
# Usage: dbus-run-session -- sh extension/headless-test/run.sh   (needs the spellbook's bin/frame)
here=$(cd "$(dirname "$0")" && pwd)
work=${TMPDIR:-/tmp}/backdrop-headless.$$
mkdir -p "$work/data/gnome-shell/extensions" || exit 1
ln -s "$here/../backdrop@goetia.works" "$work/data/gnome-shell/extensions/backdrop@goetia.works"
ln -s "$here/probe@local" "$work/data/gnome-shell/extensions/probe@local"
printf '#!/bin/sh\nexec "${BACKDROP_REAL_FRAME:-$HOME/code/spellbook/bin/frame}" -v "$@"\n' > "$work/frame.sh"
chmod +x "$work/frame.sh"
export XDG_DATA_HOME=$work/data GSETTINGS_BACKEND=memory SIGL_CANVAS=$work/canvas BACKDROP_FRAME=$work/frame.sh
gnome-shell --headless --wayland --no-x11 --virtual-monitor 1280x800 > "$work/shell.log" 2>&1 &
shell=$!
sleep 6
gnome-extensions enable probe@local
gnome-extensions enable backdrop@goetia.works
sleep 14
kill $shell
sleep 1
grep -i "backdrop\|probe\|^frame" "$work/shell.log"
rm -rf "$work"
