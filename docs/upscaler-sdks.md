# Optional upscaler SDKs

`r.Upscaler.Mode` can use the AMD FSR SDK, NVIDIA DLSS and Intel XeSS. None of them is part of this repository: their files
are never committed, the build works without them, and the install package contains no SDK file. FSR1 is different: it is
MIT-licensed source and needs nothing from this page.

You fetch an SDK yourself, after you have read and accepted its licence. An automated agent must not accept a licence for you.

## What the licences ask for

This is a short summary (read on 2026-12-27), not legal advice. The licence text decides.

| SDK | Version | Licence id | Text | Main points |
|---|---|---|---|---|
| AMD FSR SDK | 2.4.0 | `amd-fidelityfx-sdk-2.4` | [license.md](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/7539ae8b6568ad29ed78a753404351daf3b5cca7/Kits/FidelityFX/docs/license.md) | API headers are MIT; the DLLs may be redistributed only as binaries and with the notice |
| NVIDIA DLSS | 310.9.16 | `nvidia-rtx-sdks-2024-03-14` | [LICENSE.txt](https://github.com/NVIDIA/DLSS/blob/9981c6350dc58c0ce21f024fd65e31e851c31689/LICENSE.txt) | accepted by a person of legal age; object code only, inside an application with its own functionality; never under an open source licence; only for NVIDIA GPUs; attribution in the application; NVIDIA informed before a commercial release |
| Intel XeSS | 3.0.2 | `intel-simplified-2022-10` | in the repository and the zip of the [release](https://github.com/intel/xess/releases/tag/v3.0.2) | redistribution of the unmodified binaries with notice and terms; no reverse engineering |

**NVIDIA attribution.** An application that uses DLSS must show the NVIDIA marks as the licence describes. While DLSS is in use, our
viewer shows a line of text in its upscaler section and in the titles of `--compare`. It has no logo, and nobody asked NVIDIA whether
the text is enough: do that before you give a build with DLSS to others. An application of your own has to do the same.

**Signatures.** NVIDIA's runtime loads `nvngx_dlss.dll` only with its original signature, and the machine learning part of FSR
needs the DLL signed by AMD. Never change or strip a DLL.

**Network.** DLSS uses the network, although the engine never asks NVIDIA's runtime (NGX) for an update. Measured on
2026-12-28 with DLSS 310.9.16, driver 621.40 and an RTX 3070 Ti, on D3D11, D3D12 and Vulkan:

- When NGX starts, and already when it is only asked whether the GPU is supported, it runs the driver's updater
  (`nvngx_update.exe -api update -feature dlss -bootstrap`) as child processes, up to five for each run of our program.
- These processes connect to port 443 of a server; the name `ngx.download.nvidia.com` was new in the DNS cache afterwards.
  Our own process opened no connection. What is sent was not examined.
- NGX works in `C:\ProgramData\NVIDIA\NGX\models`, outside the data directory that the engine gives it (`<temp>/eng-ngx`, which
  stays empty). It sets the access list of that folder, and three configuration files below `models\config` were rewritten.

We found no switch for this in the SDK headers. A build without DLSS contains none of it. In a build with DLSS it happens when DLSS
is probed or used; a GPU of another vendor is refused before that. The rule of the renderer (decision D14 of plan F9): it probes DLSS
only when `r.Upscaler.Mode` is `DLSS` or `Auto`, or when the host calls `Renderer::upscalers(true)`. Otherwise, so with the default
`None`, NGX is never touched, and `upscalers()` lists DLSS as "not checked", unless the vendor, the feature level or a missing DLL
already rules it out. A Vulkan device for DLSS is made from a fixed list of extensions, without asking NGX. The answer is kept for
the life of the device: one probe, whatever the number of questions.

## FSR on Vulkan: checked on NVIDIA only

The Vulkan shaders of FSR SDK 2.4.0 declare 32-bit formats for storage images that have 16-bit formats, most of them images that
the SDK makes itself. By the Vulkan specification the values read and written there are undefined. On an NVIDIA RTX 3070 Ti the
images are as right as on D3D12; no other GPU or driver was tested, so the status text of FSR on Vulkan ends with
"checked on NVIDIA only".

With the validation layer on, this gives the warning `Undefined-Value-StorageImage-FormatMismatch-ImageView`. On a device that
was created for FSR the RHI logs it once, counts it apart and goes on. Every other message still fails the frame, and so does
this one on any other device.

With a validation or debug layer on, the SDK also checks its inputs and writes to the log, each message once per context. The
message "cameraNear value is very low" is normal for a small glTF scene: the near plane follows the size of the scene.

## XeSS: versions and GPUs

The DLL of the XeSS SDK 3.0.2 calls itself 2.0.2, and so does our status text. On a GPU of another vendor than Intel the SDK runs
its shaders with DP4a; that path was tested on an NVIDIA RTX 3070 Ti with D3D12 and Vulkan. On an Intel GPU it loads Intel's own
library, which was not tested. `libxess.dll` needs the Microsoft Visual C++ runtime 14.40.33810 or newer. On Vulkan the GPU must
have `VK_EXT_mutable_descriptor_type`.

## Fetch

```
python scripts/fetch_upscaler_sdks.py --list                    # versions, licences, sizes, state
python scripts/fetch_upscaler_sdks.py --sdk dlss                # prints the licence address and the size, downloads nothing
python scripts/fetch_upscaler_sdks.py --sdk dlss --accept-license nvidia-rtx-sdks-2024-03-14
python scripts/fetch_upscaler_sdks.py --verify [--sdk dlss]     # hashes the installed files, no network
```

| SDK | Download |
|---|---|
| FSR | about 94 MB |
| DLSS | about 68 MB; `--with-dev-dll` adds 59 MB: the development DLL, which draws a watermark and must not be distributed |
| XeSS | 77 MB (a zip; only the XeSS-SR headers, `libxess.dll` and the licence are extracted) |

The files go to `third_party/tools/upscalers/{fsr,dlss,xess}/`, which git ignores, with the licence text of each SDK. The script
checks every file against `scripts/upscaler_sdks.lock.json`. `--verify` without `--sdk` wants all three SDKs and fails when one
is missing.

**First fetch of a version.** A lock file entry without `sha256` is refused by a normal fetch. The person or agent that adds the
version runs `--pin --sdk <name> --accept-license <id>` once, after the licence is accepted. That downloads the files from the
pinned commit, checks size and git blob id and writes the `sha256` values, which are then committed. All three SDKs are pinned, except
NVIDIA's DLL for development, which only `--with-dev-dll` asks for.

## Build

| Option | `AUTO` | `ON` | `OFF` (default) |
|---|---|---|---|
| `ENG_UPSCALE_FSR`, `ENG_UPSCALE_DLSS`, `ENG_UPSCALE_XESS` | on when the verified files exist | the configure fails without them | not used, even when fetched |

All three are `OFF` unless something sets them, so a fetched SDK does not change the normal build. Only the preset `win-msvc-sdk`
uses `AUTO`; it has its own directory `build/win-msvc-sdk`. The preset `win-msvc` sets `OFF` again: a build directory that was
configured while the default was `AUTO` (before 2026-12-28) keeps that value in its cache until `cmake --preset win-msvc` runs
there once. The configure prints one line, for example
`upscalers: fsr not fetched, dlss ON, xess OFF`; `not verified` means that files are there but are incomplete or changed. After
a fetch, configure again. The DLLs are copied next to each program whose target calls
`eng_copy_upscaler_dlls`. The SDKs are for Windows only.

`cmake --install` is refused in a build with an SDK, because `engine.lib` would contain NVIDIA's library: make the package from the
preset `win-msvc`.
