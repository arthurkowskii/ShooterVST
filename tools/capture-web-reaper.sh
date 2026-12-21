#!/usr/bin/env bash
# Capture the real VST3 UI without touching any user REAPER session or settings.
set -euo pipefail
if (( $# != 3 )); then
    printf 'Usage: bash %s /path/to/reaper /path/to/Shooter\ Kit.vst3 /path/to/output.png\n' "$0" >&2
    exit 64
fi
reaper=$(realpath "$1")
bundle=$(realpath "$2")
output=$(realpath -m "$3")
script=$(realpath "$(dirname "$0")/ReaperWebSmoke.lua")
root=$(mktemp -d "${TMPDIR:?Set TMPDIR to a scratch directory}/shooter-web-reaper.XXXXXX")
mkdir -p "$root/home" "$root/vst3" "$root/profile"
ln -s "$bundle" "$root/vst3/$(basename "$bundle")"
printf '[reaper]\nloadlastproj=0\nvstpath64=%s/vst3\n' "$root" > "$root/profile/reaper.ini"
export HOME="$root/home" XDG_CONFIG_HOME="$root/home/.config" SHOOTER_SMOKE_DIR="$root"
export GDK_BACKEND=x11
printf 'Probe logs: %s\n' "$root"
xvfb-run -a -s '-screen 0 1440x1050x24' bash -c '
    set -euo pipefail
    "$1" -newinst -nosplash -ignoreerrors -cfgfile "$SHOOTER_SMOKE_DIR/profile/reaper.ini" -new "$2" > "$SHOOTER_SMOKE_DIR/reaper.log" 2>&1 &
    reaper_pid=$!
    trap '\''kill "$reaper_pid" 2>/dev/null || true; wait "$reaper_pid" 2>/dev/null || true'\'' EXIT
    for ((i = 0; i < 50; i++)); do
        [[ -s "$SHOOTER_SMOKE_DIR/reaper-smoke.txt" ]] && break
        kill -0 "$reaper_pid" || exit 1
        sleep 1
    done
    if [[ -s "$SHOOTER_SMOKE_DIR/reaper-smoke.txt" ]]; then
        sleep 4
    fi
    xwininfo -root -tree > "$SHOOTER_SMOKE_DIR/windows.txt"
    /usr/bin/python3 -c '\''import gi, sys

gi.require_version("Gdk", "3.0")
from gi.repository import Gdk
Gdk.init([])
root = Gdk.get_default_root_window()
image = Gdk.pixbuf_get_from_window(root, 0, 0, root.get_width(), root.get_height())
image.savev(sys.argv[1], "png", [], [])
'\'' "$3"
    test -s "$SHOOTER_SMOKE_DIR/reaper-smoke.txt"
    grep -F "OPEN:" "$SHOOTER_SMOKE_DIR/reaper-smoke.txt"
    grep -F "IDENT:" "$SHOOTER_SMOKE_DIR/reaper-smoke.txt"
' smoke "$reaper" "$script" "$output"
printf 'Capture: %s\n' "$output"
