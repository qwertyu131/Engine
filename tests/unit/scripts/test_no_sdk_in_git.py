"""No file of the AMD FSR SDK, NVIDIA DLSS or Intel XeSS is in the git index (plan F9, Global Constraints).

FSR1 (ffx_a.h, ffx_fsr1.h) is MIT and may be committed; its names do not match.
"""
from __future__ import annotations

import re
import subprocess
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
# XessApi.h is our own loader header (plan F9 Task 7); every other xess*.h counts as a file of the SDK.
SDK_NAME = re.compile(r"nvngx|nvsdk_ngx|libxess|xess_sdk|amd_fidelityfx"
                      r"|(^|/)xess(?!Api\.h$)[^/]*\.h$|(^|/)ffx_(api|upscale)[^/]*\.h(pp)?$", re.IGNORECASE)


def git_ls_files() -> list[str]:
    out = subprocess.run(["git", "ls-files", "-z"], cwd=REPO, capture_output=True, check=True).stdout
    return [n for n in out.decode("utf-8").split("\0") if n]


def sdk_files(names: list[str]) -> list[str]:
    return [n for n in names if SDK_NAME.search(n)]


class NoSdkInGitTest(unittest.TestCase):
    def test_no_sdk_file_in_the_index(self):
        names = git_ls_files()
        self.assertIn("CMakeLists.txt", names)
        self.assertEqual(sdk_files(names), [])

    def test_sdk_names_are_found(self):
        sdk = ["third_party/x/nvngx_dlss.dll", "a/NVNGX_DLSS.DLL", "lib/nvsdk_ngx_d.lib", "include/nvsdk_ngx_helpers.h",
               "bin/libxess.dll", "inc/xess/xess.h", "xess_d3d12.h", "inc/xess/XeSS_VK.h", "XeSS_SDK_3.0.2.zip",
               "bin/amd_fidelityfx_loader_dx12.dll", "include/ffx_api.h", "ffx_api_types.h", "ffx_api.hpp",
               "include/ffx_upscale.h"]
        self.assertEqual(sdk_files(sdk), sdk)

    def test_our_own_names_are_not(self):
        self.assertEqual(sdk_files(["third_party/fsr1/ffx_a.h", "third_party/fsr1/ffx_fsr1.h",
                                    "engine/upscale/xess/Xess.cpp", "engine/upscale/xess/XessApi.h",
                                    "engine/upscale/xess/XessVulkanNeeds.cpp", "engine/upscale/dlss/NgxInstance.h",
                                    "engine/upscale/fsr/FsrApi.h", "tests/unit/upscale/xess.cmake",
                                    "scripts/upscaler_sdks.lock.json"]), [])


if __name__ == "__main__":
    unittest.main()
