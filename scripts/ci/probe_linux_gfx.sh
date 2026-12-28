#!/usr/bin/env bash
# Asks the Linux runner what its software Vulkan driver can do (plan F12 Task 2). Run setup_linux_gfx.sh first.
#
# usage: bash scripts/ci/probe_linux_gfx.sh <out-dir>
#
# Every answer is a line `PROBE <name>=<value>` in the log and in <out-dir>/probe.txt, and an annotation (readable without
# a login). The raw output of each tool is kept next to it. A present probe is an answer, not a rule: its value is the exit
# code of vkcube (124 = no 60 frames in 60 s) and the device it chose. Exit code 1 only when a device other than llvmpipe
# is there, or when the validation layer is not 1.4.341 with VK_EXT_layer_settings: the later jobs cannot work then.
set -uo pipefail

out=${1:?usage: probe_linux_gfx.sh <out-dir>}
mkdir -p "$out"
: > "$out/probe.txt"

probe() { # <name> <value>
  echo "PROBE $1=$2" | tee -a "$out/probe.txt"
  echo "::notice title=PROBE $1::PROBE $1=${2//%/%25}"
}

# A field of every device in `vulkaninfo --summary`, joined with ';' (one device expected).
device_field() { sed -nE "s/^[[:space:]]+$1[[:space:]]*= (.*)$/\1/p" "$out/vulkaninfo-summary.txt" | paste -sd ';'; }

# 60 frames of vkcube; the exit code and the device in one answer, because GitHub shows at most 10 notices per step.
present() { # <probe name> <command...>
  local name=$1 code
  shift
  timeout --kill-after=5 60 "$@" > "$out/$name.log" 2>&1
  code=$?
  cat "$out/$name.log"
  probe "$name.present" "$code gpu=$(sed -nE 's/^Selected GPU [0-9]+: (.*)$/\1/p' "$out/$name.log" | head -n 1)"
}

echo "VK_DRIVER_FILES=${VK_DRIVER_FILES:-}"
vulkaninfo --summary > "$out/vulkaninfo-summary.txt" 2>&1 || echo "vulkaninfo --summary: exit $?"
vulkaninfo > "$out/vulkaninfo.txt" 2>&1 || echo "vulkaninfo: exit $?"
cat "$out/vulkaninfo-summary.txt"
device=$(device_field deviceName)
probe vulkan.device "${device:-missing}"
api=$(device_field apiVersion)
probe vulkan.api "${api:-missing}"

# The layer's own block in the full output: from its header to the empty line after it.
layer=$(sed -n '/^VK_LAYER_KHRONOS_validation (/,/^$/p' "$out/vulkaninfo.txt")
version=$(sed -nE '1s/.* Vulkan version ([0-9.]+),.*/\1/p' <<< "$layer")
settings=no
grep -q 'VK_EXT_layer_settings ' <<< "$layer" && settings=yes
probe vulkan.layer "${version:-missing} layer_settings=$settings"

vkcube --help 2>&1 | tee "$out/vkcube-help.txt" # exits 1 by design
present x11 env -u WAYLAND_DISPLAY xvfb-run -a vkcube --wsi xcb --c 60

# weston's headless backend: its default renderer, then pixman (which reads the clients' buffers on the CPU).
weston --version
weston --help > "$out/weston-help.txt" 2>&1
sed -n '/headless/,/^$/p' "$out/weston-help.txt"
XDG_RUNTIME_DIR=$(mktemp -d) # mode 0700
export XDG_RUNTIME_DIR
wayland() { # <probe name> <weston option...>
  local name=$1 socket=eng-$1 pid i
  shift
  weston --backend=headless --no-config --width=1280 --height=720 --socket="$socket" "$@" > "$out/$name-weston.log" 2>&1 &
  pid=$!
  for ((i = 0; i < 100; i++)); do
    [ -S "$XDG_RUNTIME_DIR/$socket" ] && break
    sleep 0.1
  done
  present "$name" env -u DISPLAY WAYLAND_DISPLAY="$socket" vkcube --wsi wayland --c 60
  kill "$pid"
  wait "$pid"
  cat "$out/$name-weston.log"
}
wayland wayland
wayland wayland-pixman --renderer=pixman

# LLVM picks its vector width by CPU, so render hashes may depend on it (finding 13 of the plan).
lscpu > "$out/lscpu.txt"
probe cpu "$(sed -nE 's/^Model name:[[:space:]]*//p' "$out/lscpu.txt" | head -n 1); $(grep -oE '\bavx[0-9a-z_]*' "$out/lscpu.txt" | paste -sd ' ')"

[[ $device == llvmpipe* && $device != *';'* && $version == 1.4.341 && $settings == yes ]] && exit 0
echo "::error title=probe::expected one llvmpipe device and VK_LAYER_KHRONOS_validation 1.4.341 with VK_EXT_layer_settings"
exit 1
