#!/usr/bin/env bash
# The viewer in a real window on Linux (plan F12 Task 9): what tests/viewer/run_viewer.py does not look at.
#
# usage: check_viewer_linux.sh x11 <viewer> <out dir>       with an X server without a window manager, whose framebuffer file is
#                                                           <out dir>/Xvfb_screen0 (Xvfb -fbdir <out dir>)
#        check_viewer_linux.sh wayland <viewer> <out dir> <pid>   with a compositor at WAYLAND_DISPLAY, whose process is <pid>
#
# x11: a run with a screenshot; the frame counter (property _ENG_VIEWER_FRAMES) grows; the --compare window shows both images.
# wayland: a run of 30 frames; and a screenshot while the compositor stands still: the frames have no back buffer then (the
# swapchain waits 0.1 s for the compositor), and the viewer has to draw the last one again when the compositor goes on.
set -euo pipefail
mode=$1 viewer=$2 out=$3
mkdir -p "$out"
log() { # <file> <pattern>: until the viewer $pid has logged it; at most 60 s
  local i
  for ((i = 0; i < 600; i++)); do
    grep -q "$2" "$1" 2> /dev/null && return 0
    kill -0 "$pid" 2> /dev/null || break
    sleep 0.1
  done
  grep -q "$2" "$1" || { echo "check_viewer_linux.sh: $1 has no '$2'" >&2; return 1; }
}
trap 'code=$?; [ "$code" = 0 ] || tail -n 5 "$out"/*.log' EXIT # what a run in the background said

finished() { # <log>: what every run must print
  grep -q '^viewer: first frame presented$' "$1" && grep -q '^viewer: validation messages: 0$' "$1" ||
    { echo "check_viewer_linux.sh: $1 has no first frame or validation messages" >&2; return 1; }
}

if [ "$mode" = wayland ]; then
  ENG_WINDOW_SYSTEM=wayland timeout 120 "$viewer" --backend vulkan --frames 30 2>&1 | tee "$out/wayland.log"
  finished "$out/wayland.log"

  compositor=$4
  trap 'code=$?; kill -CONT "$compositor"; [ "$code" = 0 ] || tail -n 5 "$out"/*.log' EXIT
  # 300 frames: the compositor has to stop while the viewer still draws, also on a slow runner.
  ENG_WINDOW_SYSTEM=wayland timeout 120 "$viewer" --backend vulkan --frames 300 --screenshot "$out/wayland.png" \
    > "$out/wayland-stopped.log" 2>&1 & pid=$!
  log "$out/wayland-stopped.log" '^viewer: first frame presented$'
  kill -STOP "$compositor"
  log "$out/wayland-stopped.log" '^viewer: frame 299 had no back buffer: drawn again for the screenshot$'
  kill -CONT "$compositor"
  wait "$pid"
  finished "$out/wayland-stopped.log"
  test -s "$out/wayland.png"
  echo "screenshot after a stopped compositor: $(grep -c 'had no back buffer' "$out/wayland-stopped.log") frame drawn again"
  exit 0
fi

timeout 120 "$viewer" --backend vulkan --frames 30 --screenshot "$out/out.png" 2>&1 | tee "$out/x11.log"
finished "$out/x11.log"
test -s "$out/out.png"

window() { # the id of the viewer's window; at most 30 s
  local i id
  for ((i = 0; i < 300; i++)); do
    id=$(xdotool search --onlyvisible --class '^eng$' 2> /dev/null | head -1) && [ -n "$id" ] && { echo "$id"; return 0; }
    sleep 0.1
  done
  echo "check_viewer_linux.sh: no window" >&2
  return 1
}
frames() { xprop -id "$1" _ENG_VIEWER_FRAMES 2> /dev/null | sed -n 's/^_ENG_VIEWER_FRAMES(CARDINAL) = //p'; }
wait_frames() { # <window> <n>: until the counter is n or more; at most 60 s
  local i n
  for ((i = 0; i < 600; i++)); do
    n=$(frames "$1") && [ "${n:-0}" -ge "$2" ] && { echo "frame counter: $n"; return 0; }
    sleep 0.1
  done
  echo "check_viewer_linux.sh: the frame counter is '${n:-}', not $2" >&2
  return 1
}

timeout 180 "$viewer" --backend vulkan --frames 200 > "$out/counter.log" 2>&1 & pid=$!
id=$(window)
wait_frames "$id" 1
wait_frames "$id" 20
wait "$pid"
finished "$out/counter.log"

box=tests/assets/glTF-Sample-Assets/Models/Box/glTF-Binary/Box.glb
timeout 180 "$viewer" --compare vulkan,vulkan "$box" --size 400x300 --frames 200 \
  --cvar r.Background=Color --cvar r.Background.Color=0,0,1 > "$out/compare.log" 2>&1 & pid=$!
id=$(window)
wait_frames "$id" 5
geometry=$(xdotool getwindowgeometry --shell "$id")
cp "$out/Xvfb_screen0" "$out/compare.xwd"
wait "$pid"
finished "$out/compare.log"
python3 - "$out/compare.xwd" $geometry <<'PY'
import struct, sys
data = open(sys.argv[1], "rb").read()
h = struct.unpack(">25I", data[:100])  # XWDFileHeader; rows of 0x00RRGGBB, little-endian on this machine
assert h[7] == 0 and h[11] == 32, h
at = dict(a.split("=") for a in sys.argv[2:])
x0, y0, width, height = (int(at[k]) for k in ("X", "Y", "WIDTH", "HEIGHT"))
def pixel(x, y):
    p = h[0] + h[19] * 12 + (y0 + y) * h[12] + (x0 + x) * 4
    return data[p + 2], data[p + 1], data[p]
half = width // 2
assert (width, height) == (800, 324), (width, height)
for left in (0, half):  # the title, then the image: a box in front of blue
    title = [pixel(left + x, y) for y in range(24) for x in range(half)]
    assert set(title) == {(30, 30, 30), (230, 230, 230)}, sorted(set(title))[:9]
    corner, centre = pixel(left + 2, 26), pixel(left + half // 2, 24 + 150)
    print(f"compare window: {title.count((230, 230, 230))} text pixels, corner {corner}, centre {centre}")
    assert corner[2] > 200 > 30 > max(corner[:2]) and centre[0] > centre[2], (corner, centre)  # tone-mapped blue, the red box
assert all(pixel(x, y) == pixel(half + x, y) for y in range(24, height) for x in range(half)), "the halves differ"
PY
