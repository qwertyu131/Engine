#!/bin/bash
# Configures and builds one iOS preset without a signature: build_ios.sh ios-device|ios-simulator   (plan F13 Task 10)
# Needs the MSL trees of the job `msl` in msl/. Release: the renderer builds its environment on the CPU, which takes minutes in
# a Debug build.
set -euo pipefail
preset="${1:?usage: build_ios.sh <preset>}"
configure=(cmake --preset "$preset" "-DENG_PREBUILT_MSL_DIR=$PWD/msl/ios/shaders" -DENG_REQUIRE_RHI_BACKENDS=metal)
[ "$preset" != ios-simulator ] || configure+=(-DENG_METAL_SIMULATOR=ON) # else the engine refuses its device (plan F13, D11)
"${configure[@]}" || { sleep 60; "${configure[@]}"; } # a download can fail
# Go on after an error: every one in one run.
cmake --build --preset "$preset" --config Release -- CODE_SIGNING_ALLOWED=NO -IDEBuildingContinueBuildingAfterErrors=YES
