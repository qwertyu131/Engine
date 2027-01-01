#!/usr/bin/env bash
# The Android emulator on a hosted Linux runner (plan F11 Task 2): no window, no sound, no camera, software GPU.
#
# usage: bash scripts/ci/android_emulator.sh install <api>   the emulator and the AOSP x86_64 image, after the licence check,
#                                                           both in the revisions of android_sdk_pins.json
#        bash scripts/ci/android_emulator.sh start <api>     KVM, a new AVD, boot, adb root
#        bash scripts/ci/android_emulator.sh stop            the emulator that `start` started, by its process id
# The output of the emulator is emulator.log.
set -euo pipefail

sdk=${ANDROID_HOME:?ANDROID_HOME is not set}
tools=$sdk/cmdline-tools/latest/bin
adb=$sdk/platform-tools/adb
pid_file=${RUNNER_TEMP:-/tmp}/android-emulator.pid
export ANDROID_AVD_HOME=${RUNNER_TEMP:-/tmp}/avd # avdmanager follows XDG_CONFIG_HOME, the emulator does not
image="system-images;android-${2:-};default;x86_64"

case ${1:-} in
install)
  check=$(dirname "$0")/android_sdk_licences.py
  python3 "$check" emulator "$image"
  # One "y": the only licence that sdkmanager can ask for here is the one that was just checked.
  for i in 1 2 3; do
    echo y | "$tools/sdkmanager" --install emulator "$image" > sdkmanager.log 2>&1 && break
    tail -5 sdkmanager.log; [ "$i" -lt 3 ] || exit 1; sleep $((i * 20))
  done
  # sdkmanager has only the newest emulator (an image depends on it, so it comes in any case): the pinned one takes its place.
  for i in 1 2 3; do
    python3 "$check" --emulator "$sdk" && break
    [ "$i" -lt 3 ] || exit 1; sleep $((i * 20))
  done
  python3 "$check" --installed "$sdk" emulator "$image"
  ;;
start)
  echo 'KERNEL=="kvm", GROUP="kvm", MODE="0666", OPTIONS+="static_node=kvm"' | sudo tee /etc/udev/rules.d/99-kvm4all.rules > /dev/null
  sudo udevadm control --reload-rules && sudo udevadm trigger --name-match=kvm
  "$sdk/emulator/emulator" -accel-check
  "$sdk/emulator/emulator" -help-allow-host-audio # the microphone of this machine: off without this option, which is not used
  mkdir -p "$ANDROID_AVD_HOME"
  echo no | "$tools/avdmanager" create avd --force --name eng --package "$image" > /dev/null
  nohup "$sdk/emulator/emulator" -avd eng -no-window -no-audio -no-boot-anim -no-snapshot -no-metrics -camera-back none \
    -camera-front none -gpu software -cores 4 -memory 6144 -partition-size 6144 > emulator.log 2>&1 &
  echo $! > "$pid_file"
  begin=$SECONDS
  until [ "$(timeout 20 "$adb" shell getprop sys.boot_completed 2> /dev/null | tr -d '\r')" = 1 ]; do
    kill -0 "$(cat "$pid_file")" 2> /dev/null || { echo "the emulator ended"; tail -30 emulator.log; exit 1; }
    [ $((SECONDS - begin)) -lt 420 ] || { echo "no boot after 420 s"; tail -30 emulator.log; exit 1; }
    sleep 3
  done
  echo "booted after $((SECONDS - begin)) s"
  "$adb" root && "$adb" wait-for-device
  "$adb" shell 'id -un; getprop ro.build.fingerprint; getprop ro.hardware.vulkan; getprop ro.hardware.egl; getconf PAGE_SIZE'
  ;;
stop)
  if kill "$(cat "$pid_file")" 2> /dev/null; then echo "stopped"; else echo "it was not running"; fi
  ;;
*)
  sed -n '4,8p' "$0" >&2
  exit 2
  ;;
esac
