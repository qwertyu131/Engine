#!/bin/bash
# Builds metal_probe for this Mac and for the iOS simulator: build.sh <output directory>
# The shaders are compiled at run time, so the separate Metal toolchain of Xcode is not needed.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
out="${1:?usage: build.sh <output directory>}"
mkdir -p "$out"
sha="$(shasum -a 256 "$here/main.mm" | cut -d ' ' -f 1)"
flags=(-std=c++20 -fobjc-arc -O1 -g -Wall -Wextra -Wpedantic -Werror -ferror-limit=0 "-DPROBE_SOURCE_SHA256=\"$sha\"")
frameworks=(-framework Foundation -framework Metal -framework QuartzCore -framework CoreGraphics)

xcrun -sdk macosx clang++ -arch arm64 -mmacosx-version-min=13.0 "${flags[@]}" "$here/main.mm" \
    "${frameworks[@]}" -framework MetalFX -o "$out/metal_probe"
xcrun -sdk iphonesimulator clang++ -target arm64-apple-ios16.0-simulator "${flags[@]}" "$here/main.mm" \
    "${frameworks[@]}" -o "$out/metal_probe_simulator"

# A rerun of a job needs a login; a changed number here starts the probe again: 2
