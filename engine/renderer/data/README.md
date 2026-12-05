# engine/renderer/data

Binary data the renderer embeds at build time (engine/renderer/CMakeLists.txt generates a byte array from each file,
as engine/settings embeds Config/DefaultScalability.ini). Nothing here is read from disk at run time.

| File | Source | sha256 | Licence |
|---|---|---|---|
| `lut_sheen_E.png` | <https://raw.githubusercontent.com/KhronosGroup/glTF-Sample-Renderer/d59d1d612ab6a6c242ff561b753fd4623a0ee4bd/assets/images/lut_sheen_E.png> (glTF-Sample-Renderer v1.1.0, the `@khronosgroup/gltf-viewer` 1.1.0 reference of spec K-B) | `7f21d7754dd3a2a972d9d1298ee3e67e20c5b2f21969095d322a1bc20f8b2f04` | Apache-2.0 |

`lut_sheen_E.png` is the directional albedo of the Charlie sheen BRDF, Sample-Renderer's `u_SheenELUT`
(`albedoSheenScalingLUT(NdotV, sheenRoughness)` reads `.r`). 1024 x 1024, 16-bit RGB. Plan F6 Task 5 uses it unchanged
for the sheen albedo scaling (`engine/renderer/Ibl.h` `sheenELut` documents the decode).

Apache-2.0 notice: glTF-Sample-Renderer is Copyright The Khronos Group Inc. and its contributors, licensed under the
Apache License, Version 2.0 (<https://www.apache.org/licenses/LICENSE-2.0>). The file is redistributed unmodified.
