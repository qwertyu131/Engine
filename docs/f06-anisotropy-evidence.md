# F6 Task 2: anisotropic filtering, render changes (evidence)

Plan F6 Task 2 / Global Constraints "Byte identity at default settings": `r.Texture.MaxAnisotropy` takes effect
(default 8; reference mode forces 16 = refgen's recorded `maxAnisotropy`). Every changed f02..f05 render, with the
sha256 of its committed `render_hashes.txt` line before (prefix) and the new render (prefix), and its mean FLIP vs its
reference before (Task 1 run, build/f6_t1/golden_<phase>/results.json) and after (build/f6_t2/afon_<phase>/results.json),
Debug, RTX 3070 Ti. "own golden" rows compare with this renderer's own goldens (rendered without AF), which were
regenerated where the threshold was exceeded (f04 smoke_AnimatedCube@0.25, every f05 golden; worklist f06.t02).

Staging proof: the same Task 2 build with the anisotropy forced to 1 (a temporary probe, never committed) rendered
f02..f05 with every render hash identical (7 + 192 + 150 + 19 compared, build/f6_t2/afoff_*.log), so only the
anisotropy changes pixels. f02: 0 of 7 renders changed; f03: 112 of 192; f04: 43 of 150; f05: 19 of 19.

Plan rule "each f03 / f04 reference-mode case must not worsen by more than 0.002 mean FLIP": met on D3D11 (f03 worst
+0.00010 Avocado, f04 every D3D11 / FL10_0 reference case equal or better) and NOT met on Vulkan for six cases:
f03 Cube.glTF, AnimatedCube.glTF, Box_With_Spaces.glTF (+0.0047), NormalTangentMirrorTest.glTF (+0.0022); f04
anim.AnimatedCube.t0.600 (+0.0026), anim.AnimatedCube.t1.400 (+0.0027). All still pass their 0.05 gate. Cause
measured (build/f6_t2/afexp): Cube (a frontal, minified face) at AF 1 renders within 1/255 on both backends; at AF 16
the NVIDIA Vulkan driver changes it by 0.92 mean / 27 max per channel, NVIDIA D3D11 by 0.24 / 9 and D3D11 WARP by 0
(an isotropic footprint: AF should equal trilinear). Refgen's Sample-Viewer runs on ANGLE (D3D11), which is why D3D11
moves toward the references and Vulkan away. Left as measured (no Vulkan-only anisotropy cap or LOD bias: that would
not be the Sample-Viewer rule); accepted by the plan owner (answer 1, below).

Review round 2 (build/f6_t2r/): two checks for an engine cause, both clean.
- Mip data: both backends upload the same CPU-built mip chain (GpuModel `prepareTexture` -> `createTexture`, no GPU mip
  generation for glTF images), and at AF 1 Vulkan and D3D11 agree within 1/255 (mean 0.0027 per channel).
- Vulkan sampler: a temporary probe (never committed) set `anisotropyEnable = VK_TRUE` with `maxAnisotropy = 1.0`;
  Cube.gltf (512 x 512, vulkan) rendered sha256 7ebbf205... = the AF-off render (build/f6_t2r/probe/). So the change
  comes only from the driver's anisotropic path at N > 1.
- Sharpness of the cube face (mean absolute neighbour gradient of the luminance, pixels 62..449, build/f6_t2/afexp):
  Vulkan 12.38 / 10.90 / 9.69 at AF 1 / 2 / 16; D3D11 12.38 / 12.76 / 13.21; WARP 12.35 / 12.35. The NVIDIA Vulkan
  driver blurs the isotropic footprint as AF rises, NVIDIA D3D11 sharpens it slightly, WARP leaves it unchanged.
  Sample-Viewer's references come from ANGLE on D3D11.
The request to the plan owner is in the plan ("Plan owner decision requested (f06.t02 review, 2026-12-04): ANSWERED").

**Plan owner answer 1 (2026-12-04): accepted.** On Vulkan only, the six cases have a per-case bound of +0.005 mean FLIP
versus their pre-AF value (cause: the NVIDIA Vulkan driver anisotropic footprint, measured above; the Sample-Viewer
references come from Firefox WebGL on ANGLE D3D11, and D3D11 meets the 0.002 rule). The 0.002 rule stays for every
other case and for D3D11. No Vulkan-only anisotropy cap or LOD bias. Check at the answer commit (gate run
build/f6_t2r6/gate_f03 and gate_f04 results.json vs the pre-AF Task 1 run build/f6_t1/golden_f03 / golden_f04):

| phase | case (vulkan) | mean FLIP pre-AF | now | delta | bound | result |
|---|---|---|---|---|---|---|
| f03 | Cube.glTF | 0.01643 | 0.02109 | +0.00466 | +0.005 | within, PASS (0.05 gate) |
| f03 | AnimatedCube.glTF | 0.01643 | 0.02110 | +0.00467 | +0.005 | within, PASS |
| f03 | Box_With_Spaces.glTF | 0.01782 | 0.02249 | +0.00467 | +0.005 | within, PASS |
| f03 | NormalTangentMirrorTest.glTF | 0.02773 | 0.02991 | +0.00218 | +0.005 | within, PASS |
| f04 | anim.AnimatedCube.t0.600 | 0.01803 | 0.02062 | +0.00259 | +0.005 | within, PASS |
| f04 | anim.AnimatedCube.t1.400 | 0.01828 | 0.02094 | +0.00267 | +0.005 | within, PASS |

Every other f03 / f04 Sample-Viewer reference case in the same run stays within 0.002 of its pre-AF value (worst f03
TextureCoordinateTest.vulkan +0.00123; f04 worst +0.00000). **Answer 2: accepted**: the ten F5 `sg.all.0..4.vulkan` /
`.vulkan_vs_d3d11` gates keep threshold 0.02, each `thresholdReason` in tests/golden/f05/sg_cases.json cites the answer
and the measured 0.0113..0.0148; the Vulkan own goldens and render hashes stay exact.

| phase | case | sha256 before | sha256 after | mean FLIP before | after | delta | status |
|---|---|---|---|---|---|---|---|
| f03 | AlphaBlendModeTest.d3d11 | fc787faa86fc | aecf6d085595 | 0.02322 | 0.02197 | -0.00125 | vs Sample-Viewer |
| f03 | AlphaBlendModeTest.glTF.d3d11 | fc787faa86fc | aecf6d085595 | 0.02322 | 0.02197 | -0.00125 | vs Sample-Viewer |
| f03 | AlphaBlendModeTest.glTF.vulkan | c9188a5b40c2 | 31f05d4a3627 | 0.02335 | 0.02404 | +0.00069 | vs Sample-Viewer |
| f03 | AlphaBlendModeTest.vulkan | c9188a5b40c2 | 31f05d4a3627 | 0.02335 | 0.02404 | +0.00069 | vs Sample-Viewer |
| f03 | AnimatedCube.glTF.d3d11 | f606e9ec81e6 | 63fb6fa61f4f | 0.01634 | 0.01618 | -0.00016 | vs Sample-Viewer |
| f03 | AnimatedCube.glTF.vulkan | 4dd1ca7851dc | 72ec70914b19 | 0.01643 | 0.02110 | +0.00467 | vs Sample-Viewer |
| f03 | AntiqueCamera.glTF.d3d11 | 2e807fb8da03 | 4ddf7989d7b6 | 0.02157 | 0.02138 | -0.00019 | vs Sample-Viewer |
| f03 | AntiqueCamera.glTF.vulkan | a823be6803a4 | fe0ec1338d13 | 0.02173 | 0.02160 | -0.00013 | vs Sample-Viewer |
| f03 | Avocado.glTF-Draco.d3d11 | 41c1404d382c | da0a78269e1b | 0.02485 | 0.02490 | +0.00005 | vs Sample-Viewer |
| f03 | Avocado.glTF-Draco.vulkan | 93d7e38163c7 | fdb4c792e6d4 | 0.02497 | 0.02530 | +0.00034 | vs Sample-Viewer |
| f03 | Avocado.glTF.d3d11 | d4f16e0716bf | 51d2515f353d | 0.02051 | 0.02061 | +0.00010 | vs Sample-Viewer |
| f03 | Avocado.glTF.vulkan | 1a79340b75ef | 03cc835c0423 | 0.02063 | 0.02107 | +0.00045 | vs Sample-Viewer |
| f03 | BarramundiFish.glTF-Draco.d3d11 | 3d4e9a153261 | 57e643167886 | 0.01657 | 0.01603 | -0.00054 | vs Sample-Viewer |
| f03 | BarramundiFish.glTF-Draco.vulkan | 6a0ee3e4f5a6 | 7d22e6796a56 | 0.01674 | 0.01628 | -0.00047 | vs Sample-Viewer |
| f03 | BarramundiFish.glTF.d3d11 | c67771e1a1e3 | 36c10dd67346 | 0.01634 | 0.01562 | -0.00072 | vs Sample-Viewer |
| f03 | BarramundiFish.glTF.vulkan | 2b89d76feb9c | cf56566e7578 | 0.01651 | 0.01599 | -0.00052 | vs Sample-Viewer |
| f03 | BoomBox.glTF-Draco.d3d11 | 3f6f1b1002b4 | ba12ad0440e0 | 0.02673 | 0.02311 | -0.00362 | vs Sample-Viewer |
| f03 | BoomBox.glTF-Draco.vulkan | 94b05db388bf | 51c3307b6c13 | 0.02686 | 0.02359 | -0.00327 | vs Sample-Viewer |
| f03 | BoomBox.glTF.d3d11 | 3d2dd0902c13 | b80fdb1a6868 | 0.02242 | 0.01601 | -0.00641 | vs Sample-Viewer |
| f03 | BoomBox.glTF.vulkan | 889379d1ea07 | c10c569ed68a | 0.02255 | 0.01743 | -0.00512 | vs Sample-Viewer |
| f03 | BoomBoxWithAxes.glTF.d3d11 | 18c09eb5c7a0 | 1dc0d1e5c3ea | 0.02353 | 0.01840 | -0.00513 | vs Sample-Viewer |
| f03 | BoomBoxWithAxes.glTF.vulkan | 12f0554931dc | 63339065657e | 0.02367 | 0.02199 | -0.00168 | vs Sample-Viewer |
| f03 | Box_With_Spaces.glTF.d3d11 | 1d3c6772d433 | fb191e447145 | 0.01774 | 0.01634 | -0.00140 | vs Sample-Viewer |
| f03 | Box_With_Spaces.glTF.vulkan | 89bc70665f2e | 32c47fab35cb | 0.01782 | 0.02249 | +0.00467 | vs Sample-Viewer |
| f03 | CesiumMan.glTF-Draco.d3d11 | 432a80e8f725 | 88067e2fa054 | 0.01969 | 0.01833 | -0.00136 | vs Sample-Viewer |
| f03 | CesiumMan.glTF-Draco.vulkan | 25855e0f5dd2 | 02d816efaa95 | 0.01985 | 0.01853 | -0.00132 | vs Sample-Viewer; round 2 linear min (Task 2 commit: c543a027d021, 0.01900) |
| f03 | CesiumMan.glTF.d3d11 | b9b4e1d2631a | ca8cb294eb9e | 0.01858 | 0.01609 | -0.00249 | vs Sample-Viewer |
| f03 | CesiumMan.glTF.vulkan | 261606fc773b | b1b8fa17b206 | 0.01874 | 0.01637 | -0.00237 | vs Sample-Viewer; round 2 linear min (Task 2 commit: b4fd31af636a, 0.01757) |
| f03 | CesiumMilkTruck.glTF-Draco.d3d11 | 70df431ea795 | c763ad0a198e | 0.02719 | 0.02675 | -0.00044 | vs Sample-Viewer |
| f03 | CesiumMilkTruck.glTF-Draco.vulkan | a7d8a3e1e3c4 | 82f961269ab1 | 0.02732 | 0.02691 | -0.00041 | vs Sample-Viewer |
| f03 | CesiumMilkTruck.glTF.d3d11 | 9835e0f0dc9e | ebc24db15879 | 0.02134 | 0.01982 | -0.00152 | vs Sample-Viewer |
| f03 | CesiumMilkTruck.glTF.vulkan | c45f80b66a38 | fae6003dcadf | 0.02147 | 0.02007 | -0.00140 | vs Sample-Viewer |
| f03 | CompareAlphaCoverage.glTF.d3d11 | 0261e5443d51 | 524b9d531061 | 0.02040 | 0.01741 | -0.00299 | vs Sample-Viewer |
| f03 | CompareAlphaCoverage.glTF.vulkan | 75c6ba642a17 | c108eeceab20 | 0.02054 | 0.01797 | -0.00257 | vs Sample-Viewer |
| f03 | CompareAmbientOcclusion.glTF.d3d11 | a1e7484c4a39 | 2f3e0f0874ec | 0.02722 | 0.02700 | -0.00022 | vs Sample-Viewer |
| f03 | CompareAmbientOcclusion.glTF.vulkan | 2446f2e011fd | 4c520bac993c | 0.02735 | 0.02709 | -0.00026 | vs Sample-Viewer |
| f03 | CompareMetallic.glTF.d3d11 | 5fb314481a98 | 2cb5faa5dd7c | 0.01623 | 0.01599 | -0.00024 | vs Sample-Viewer |
| f03 | CompareMetallic.glTF.vulkan | 05f8f04f540c | 9706b85c5ef8 | 0.01637 | 0.01641 | +0.00004 | vs Sample-Viewer |
| f03 | CompareNormal.glTF.d3d11 | 6988c731e876 | f411abe442e9 | 0.01691 | 0.01603 | -0.00088 | vs Sample-Viewer |
| f03 | CompareNormal.glTF.vulkan | 1423810f667d | 2214a5a7fd4e | 0.01705 | 0.01621 | -0.00085 | vs Sample-Viewer |
| f03 | CompareRoughness.glTF.d3d11 | 3c929e76336c | 385d018cb0ac | 0.01521 | 0.01477 | -0.00044 | vs Sample-Viewer |
| f03 | CompareRoughness.glTF.vulkan | cacbea5fdfaa | 016c764da807 | 0.01536 | 0.01539 | +0.00003 | vs Sample-Viewer |
| f03 | Corset.glTF-Draco.d3d11 | 8d2e22cdb714 | e1e208581d8d | 0.02032 | 0.01989 | -0.00043 | vs Sample-Viewer |
| f03 | Corset.glTF-Draco.vulkan | ee75d9abb9c0 | 721c9dca8406 | 0.02045 | 0.02016 | -0.00029 | vs Sample-Viewer |
| f03 | Corset.glTF.d3d11 | 4df2046442ce | fce7cf191150 | 0.01815 | 0.01724 | -0.00091 | vs Sample-Viewer |
| f03 | Corset.glTF.vulkan | 5bab004629ba | fb5e83065a6d | 0.01829 | 0.01786 | -0.00043 | vs Sample-Viewer |
| f03 | Cube.glTF.d3d11 | 20ed0f025448 | fa6f8f71dbd4 | 0.01634 | 0.01618 | -0.00016 | vs Sample-Viewer |
| f03 | Cube.glTF.vulkan | 7ebbf2051054 | 382f2f096149 | 0.01643 | 0.02109 | +0.00466 | vs Sample-Viewer |
| f03 | DamagedHelmet.d3d11 | 98e043b3cdae | e45a1c443361 | 0.02345 | 0.02133 | -0.00211 | vs Sample-Viewer |
| f03 | DamagedHelmet.glTF.d3d11 | 98e043b3cdae | e45a1c443361 | 0.02345 | 0.02133 | -0.00211 | vs Sample-Viewer |
| f03 | DamagedHelmet.glTF.vulkan | 40737eb97252 | dd9e9fe0727f | 0.02358 | 0.02168 | -0.00189 | vs Sample-Viewer |
| f03 | DamagedHelmet.vulkan | 40737eb97252 | dd9e9fe0727f | 0.02358 | 0.02168 | -0.00189 | vs Sample-Viewer |
| f03 | Duck.glTF-Draco.d3d11 | 4391aac20f4d | 3cacd1103675 | 0.02034 | 0.02021 | -0.00012 | vs Sample-Viewer |
| f03 | Duck.glTF-Draco.vulkan | 5e01da99c1be | 64696c592ae2 | 0.02046 | 0.02035 | -0.00011 | vs Sample-Viewer; round 2 linear min (Task 2 commit: 0d4a621e0ade, 0.02041) |
| f03 | Duck.glTF.d3d11 | b65430e0a3ab | 0b7855c877d8 | 0.01837 | 0.01820 | -0.00017 | vs Sample-Viewer |
| f03 | Duck.glTF.vulkan | 4766f3b3d04a | 3a3f01d43e40 | 0.01850 | 0.01835 | -0.00015 | vs Sample-Viewer; round 2 linear min (Task 2 commit: 00625644e2ca, 0.01842) |
| f03 | EnvironmentTest.glTF.d3d11 | 0d2a862f4884 | 8349a564b5cb | 0.01652 | 0.01652 | +0.00001 | vs Sample-Viewer |
| f03 | EnvironmentTest.glTF.vulkan | 98366eb44758 | f35df552d98b | 0.01668 | 0.01669 | +0.00001 | vs Sample-Viewer |
| f03 | Fox.glTF.d3d11 | 0abeaf029778 | 8e6bee505708 | 0.01690 | 0.01670 | -0.00020 | vs Sample-Viewer |
| f03 | Fox.glTF.vulkan | 51dae0dcd753 | 7c2c296250f2 | 0.01707 | 0.01692 | -0.00014 | vs Sample-Viewer |
| f03 | InterpolationTest.glTF.d3d11 | 0130b93f7313 | d96455f2391b | 0.02110 | 0.02109 | -0.00000 | vs Sample-Viewer |
| f03 | InterpolationTest.glTF.vulkan | faa0f265d12c | cb3fbe5496ee | 0.02125 | 0.02125 | -0.00000 | vs Sample-Viewer |
| f03 | Lantern.glTF-Draco.d3d11 | 06d0fe64bf3c | fa45eee6e25b | 0.02135 | 0.02035 | -0.00100 | vs Sample-Viewer |
| f03 | Lantern.glTF-Draco.vulkan | 733d39a995c8 | 898ee477aaf8 | 0.02152 | 0.02065 | -0.00086 | vs Sample-Viewer |
| f03 | Lantern.glTF.d3d11 | 4c3b83a09884 | 49bbc01b3466 | 0.01934 | 0.01815 | -0.00119 | vs Sample-Viewer |
| f03 | Lantern.glTF.vulkan | 16f8e4057c55 | cbed1dcb80e1 | 0.01950 | 0.01851 | -0.00100 | vs Sample-Viewer |
| f03 | MetalRoughSpheres.d3d11 | 0e4424a41ac0 | 390d62f5c92a | 0.02181 | 0.02135 | -0.00047 | vs Sample-Viewer |
| f03 | MetalRoughSpheres.glTF.d3d11 | 0e4424a41ac0 | 390d62f5c92a | 0.02181 | 0.02135 | -0.00047 | vs Sample-Viewer |
| f03 | MetalRoughSpheres.glTF.vulkan | 205f0f923952 | c73c3c4779e2 | 0.02194 | 0.02154 | -0.00040 | vs Sample-Viewer; round 2 linear min (Task 2 commit: ee4c36244ba0, 0.02195) |
| f03 | MetalRoughSpheres.vulkan | 205f0f923952 | c73c3c4779e2 | 0.02194 | 0.02154 | -0.00040 | vs Sample-Viewer; round 2 linear min (Task 2 commit: ee4c36244ba0, 0.02195) |
| f03 | MorphStressTest.glTF.d3d11 | bae3b0b1cf4e | 18f3272f4ad3 | 0.01734 | 0.01730 | -0.00004 | vs Sample-Viewer |
| f03 | MorphStressTest.glTF.vulkan | 979db342d511 | b9e4cad178c6 | 0.01749 | 0.01746 | -0.00004 | vs Sample-Viewer |
| f03 | NegativeScaleTest.glTF.d3d11 | 576174947d51 | 262cafb7cab7 | 0.03022 | 0.03019 | -0.00004 | vs Sample-Viewer |
| f03 | NegativeScaleTest.glTF.vulkan | 78c207218175 | aa798fe70627 | 0.03032 | 0.03070 | +0.00038 | vs Sample-Viewer |
| f03 | NodePerformanceTest.glTF.d3d11 | 098691228a91 | f10a74f6ec0e | 0.03247 | 0.03246 | -0.00001 | vs Sample-Viewer |
| f03 | NodePerformanceTest.glTF.vulkan | 346911e36ff9 | aacc1b4f0798 | 0.03262 | 0.03260 | -0.00001 | vs Sample-Viewer |
| f03 | NormalTangentMirrorTest.glTF.d3d11 | 0c7ad53a825f | 398d9bf0353c | 0.02761 | 0.02688 | -0.00072 | vs Sample-Viewer |
| f03 | NormalTangentMirrorTest.glTF.vulkan | 90f27966e2b3 | 5eb79304ffd8 | 0.02773 | 0.02991 | +0.00218 | vs Sample-Viewer |
| f03 | NormalTangentTest.d3d11 | 65fbe7da6522 | 0e62dae323c6 | 0.02802 | 0.02646 | -0.00156 | vs Sample-Viewer |
| f03 | NormalTangentTest.glTF.d3d11 | 65fbe7da6522 | 0e62dae323c6 | 0.02802 | 0.02646 | -0.00156 | vs Sample-Viewer |
| f03 | NormalTangentTest.glTF.vulkan | 13f32fefcab4 | e91e1a95e29a | 0.02813 | 0.02806 | -0.00007 | vs Sample-Viewer; round 2 linear min (Task 2 commit: caa2e7360d6b, 0.02818) |
| f03 | NormalTangentTest.vulkan | 13f32fefcab4 | e91e1a95e29a | 0.02813 | 0.02806 | -0.00007 | vs Sample-Viewer; round 2 linear min (Task 2 commit: caa2e7360d6b, 0.02818) |
| f03 | PrimitiveModeNormalsTest.glTF.d3d11 | a1ab5944f1a0 | 7e0dfa54ce8c | 0.02364 | 0.01876 | -0.00488 | vs Sample-Viewer |
| f03 | PrimitiveModeNormalsTest.glTF.vulkan | 430aad670ea3 | 345b10e7fddc | 0.02357 | 0.02306 | -0.00050 | vs Sample-Viewer |
| f03 | SciFiHelmet.glTF.d3d11 | 5bb69bf94754 | 1673863d9b0f | 0.01911 | 0.01716 | -0.00195 | vs Sample-Viewer |
| f03 | SciFiHelmet.glTF.vulkan | ebb4bb9eb252 | 2586174a0865 | 0.01924 | 0.01812 | -0.00113 | vs Sample-Viewer |
| f03 | Sponza.glTF.d3d11 | 8864596abf6b | 19ef7912c183 | 0.01941 | 0.01922 | -0.00020 | vs Sample-Viewer |
| f03 | Sponza.glTF.vulkan | e40c5233d942 | df7c8c061ed6 | 0.01952 | 0.02012 | +0.00060 | vs Sample-Viewer |
| f03 | Suzanne.glTF.d3d11 | 322dc06556a9 | 9b57450fc0a3 | 0.01573 | 0.01558 | -0.00015 | vs Sample-Viewer |
| f03 | Suzanne.glTF.vulkan | bc3974f82d4e | 6e83901a1505 | 0.01587 | 0.01578 | -0.00009 | vs Sample-Viewer |
| f03 | TextureCoordinateTest.d3d11 | 571db86bf00d | dd9b6599d118 | 0.02013 | 0.01844 | -0.00169 | vs Sample-Viewer |
| f03 | TextureCoordinateTest.glTF.d3d11 | 571db86bf00d | dd9b6599d118 | 0.02013 | 0.01844 | -0.00169 | vs Sample-Viewer |
| f03 | TextureCoordinateTest.glTF.vulkan | 48b783a43656 | 4c47ca578628 | 0.02018 | 0.02140 | +0.00123 | vs Sample-Viewer |
| f03 | TextureCoordinateTest.vulkan | 48b783a43656 | 4c47ca578628 | 0.02018 | 0.02140 | +0.00123 | vs Sample-Viewer |
| f03 | TextureEncodingTest.glTF.d3d11 | 80cd821d249f | ee6371191242 | 0.01775 | 0.01674 | -0.00101 | vs Sample-Viewer |
| f03 | TextureEncodingTest.glTF.vulkan | 618cbf75553c | 145f655ab5f9 | 0.01789 | 0.01688 | -0.00101 | vs Sample-Viewer |
| f03 | TextureLinearInterpolationTest.glTF.d3d11 | 38f62a144f5b | d1165006cd0d | 0.01392 | 0.01332 | -0.00059 | vs Sample-Viewer |
| f03 | TextureLinearInterpolationTest.glTF.vulkan | b19de6194f5a | 839785de96f0 | 0.01404 | 0.01498 | +0.00094 | vs Sample-Viewer |
| f03 | TextureSettingsTest.glTF.d3d11 | 6e0325bd7bb6 | 089fb228805f | 0.04346 | 0.03560 | -0.00786 | vs Sample-Viewer |
| f03 | TextureSettingsTest.glTF.vulkan | 2212bad617e3 | 96c799b1ed25 | 0.04356 | 0.03807 | -0.00549 | vs Sample-Viewer; round 2 linear min (Task 2 commit: d9afdb2c2df5, 0.04375) |
| f03 | VertexColorTest.glTF.d3d11 | 66e49a7def3b | fbb6ea17ce3a | 0.01641 | 0.01543 | -0.00098 | vs Sample-Viewer |
| f03 | VertexColorTest.glTF.vulkan | 5081e2667027 | 977e14fb3a51 | 0.01649 | 0.01741 | +0.00092 | vs Sample-Viewer |
| f03 | VirtualCity.glTF-Draco.d3d11 | 0813cf463dee | 186f9fcbafd6 | 0.11513 | 0.11513 | +0.00000 | vs Sample-Viewer |
| f03 | VirtualCity.glTF-Draco.vulkan | ecdf9c6d191c | ff6a805eca62 | 0.11526 | 0.11548 | +0.00022 | vs Sample-Viewer; round 2 linear min (Task 2 commit: ee76fb4f4a0a, 0.11496) |
| f03 | VirtualCity.glTF.d3d11 | 7874a535a64b | 955267c0c05d | 0.11489 | 0.11497 | +0.00008 | vs Sample-Viewer |
| f03 | VirtualCity.glTF.vulkan | 19114aabb082 | f89a6545c767 | 0.11502 | 0.11530 | +0.00029 | vs Sample-Viewer; round 2 linear min (Task 2 commit: d654d39410d1, 0.11494) |
| f03 | WaterBottle.glTF-Draco.d3d11 | c75d6028a302 | baa082ff1467 | 0.02229 | 0.02122 | -0.00107 | vs Sample-Viewer |
| f03 | WaterBottle.glTF-Draco.vulkan | 257cc59bcbb3 | 07363493b876 | 0.02243 | 0.02199 | -0.00044 | vs Sample-Viewer |
| f03 | WaterBottle.glTF.d3d11 | 210962929c95 | 8b9dee4c8639 | 0.02156 | 0.02019 | -0.00137 | vs Sample-Viewer |
| f03 | WaterBottle.glTF.vulkan | c440445a949e | 9b32b48e8d8a | 0.02169 | 0.02111 | -0.00058 | vs Sample-Viewer |
| f03 | lights.LightsPunctualLamp.punctual.d3d11 | 59ed09f7f7b7 | 295551bdc4b3 | 0.03756 | 0.03137 | -0.00619 | vs Sample-Viewer |
| f03 | lights.LightsPunctualLamp.punctual.vulkan | 64102372b4ea | e1e985e3f1cc | 0.03772 | 0.03247 | -0.00524 | vs Sample-Viewer |
| f04 | anim.AnimatedCube.t0.600.d3d11 | 71a4ebb6f69f | a76557951b7b | 0.01794 | 0.01636 | -0.00158 | vs Sample-Viewer |
| f04 | anim.AnimatedCube.t0.600.d3d11-fl10_0 | f9daa340cc5a | a3cfcafac534 | 0.01812 | 0.01656 | -0.00157 | vs Sample-Viewer |
| f04 | anim.AnimatedCube.t0.600.vulkan | 9b86b4ba8faa | 7daff2b1936e | 0.01803 | 0.02062 | +0.00259 | vs Sample-Viewer |
| f04 | anim.AnimatedCube.t1.400.d3d11 | 26ca23ed9dc4 | bbef652df862 | 0.01819 | 0.01656 | -0.00162 | vs Sample-Viewer |
| f04 | anim.AnimatedCube.t1.400.d3d11-fl10_0 | c22a632b9061 | 15f495360363 | 0.01836 | 0.01675 | -0.00162 | vs Sample-Viewer |
| f04 | anim.AnimatedCube.t1.400.vulkan | d14126b852c8 | f01d6bef1aaa | 0.01828 | 0.02094 | +0.00267 | vs Sample-Viewer |
| f04 | anim.CesiumMan.t0.600.d3d11 | 81135486753a | f4d102174e68 | 0.01889 | 0.01640 | -0.00248 | vs Sample-Viewer |
| f04 | anim.CesiumMan.t0.600.d3d11-fl10_0 | 938e574fe879 | 3c547463b151 | 0.01924 | 0.01676 | -0.00248 | vs Sample-Viewer |
| f04 | anim.CesiumMan.t0.600.vulkan | 081a1f6804c1 | 82cc857da7a4 | 0.01905 | 0.01673 | -0.00232 | vs Sample-Viewer; round 2 linear min (Task 2 commit: 2128423c40da, 0.01775) |
| f04 | anim.CesiumMan.t1.400.d3d11 | 69e1dfaf477d | 60de4d9d4b1d | 0.01908 | 0.01626 | -0.00282 | vs Sample-Viewer |
| f04 | anim.CesiumMan.t1.400.d3d11-fl10_0 | 76460686baf6 | d004ba7fe489 | 0.01943 | 0.01661 | -0.00282 | vs Sample-Viewer |
| f04 | anim.CesiumMan.t1.400.vulkan | 6ef68b60e97e | 301e84cbcb4e | 0.01924 | 0.01656 | -0.00268 | vs Sample-Viewer; round 2 linear min (Task 2 commit: b0db79365e8b, 0.01802) |
| f04 | anim.CesiumMilkTruck.t0.375.d3d11 | 00b122af19a3 | 9abc3b3b71f4 | 0.02131 | 0.01982 | -0.00149 | vs Sample-Viewer |
| f04 | anim.CesiumMilkTruck.t0.375.vulkan | 00df6b185a99 | 126aedf4d1f1 | 0.02144 | 0.02006 | -0.00139 | vs Sample-Viewer |
| f04 | anim.CesiumMilkTruck.t0.875.d3d11 | 089e5cda348d | 139474d654f3 | 0.02120 | 0.01980 | -0.00140 | vs Sample-Viewer |
| f04 | anim.CesiumMilkTruck.t0.875.vulkan | 04fc43b9dcd4 | 0e198c89b285 | 0.02133 | 0.02002 | -0.00131 | vs Sample-Viewer |
| f04 | anim.Fox.t1.025.d3d11 | ecd423ef8169 | d272858a76f9 | 0.01691 | 0.01668 | -0.00022 | vs Sample-Viewer |
| f04 | anim.Fox.t1.025.d3d11-fl10_0 | d7ea5f4e8389 | 9d8d2a0093f6 | 0.01727 | 0.01705 | -0.00022 | vs Sample-Viewer |
| f04 | anim.Fox.t1.025.vulkan | f55494d29d84 | 618ab4f39f62 | 0.01707 | 0.01690 | -0.00018 | vs Sample-Viewer |
| f04 | anim.Fox.t2.392.d3d11 | 28ae59ba1f5c | b67cf6d6523d | 0.01722 | 0.01685 | -0.00037 | vs Sample-Viewer |
| f04 | anim.Fox.t2.392.d3d11-fl10_0 | 19f79ba8dc56 | e1b0cddc4a92 | 0.01759 | 0.01722 | -0.00037 | vs Sample-Viewer |
| f04 | anim.Fox.t2.392.vulkan | 5febe3338a3a | 15e28ab868d0 | 0.01739 | 0.01707 | -0.00032 | vs Sample-Viewer |
| f04 | anim.InterpolationTest.t0.600.d3d11 | 3cfb0efce997 | a42469faa573 | 0.01832 | 0.01831 | -0.00000 | vs Sample-Viewer |
| f04 | anim.InterpolationTest.t0.600.vulkan | cb137c4579ad | d568a4dbed5a | 0.01849 | 0.01848 | -0.00000 | vs Sample-Viewer |
| f04 | anim.InterpolationTest.t1.400.d3d11 | 7cbf9fc9257a | c76804a217ef | 0.01888 | 0.01888 | -0.00000 | vs Sample-Viewer |
| f04 | anim.InterpolationTest.t1.400.vulkan | 2c6e84cb46b5 | 10fe1bfde386 | 0.01904 | 0.01904 | -0.00000 | vs Sample-Viewer |
| f04 | anim.MorphStressTest.t2.810.d3d11 | f605c9f569e3 | 5c911f0ca85c | 0.01760 | 0.01757 | -0.00004 | vs Sample-Viewer |
| f04 | anim.MorphStressTest.t2.810.d3d11-fl10_0 | 8f572d1aba33 | 84165bf4b786 | 0.01794 | 0.01791 | -0.00004 | vs Sample-Viewer |
| f04 | anim.MorphStressTest.t2.810.vulkan | b098d49d839f | 43e5284aa5a2 | 0.01776 | 0.01772 | -0.00004 | vs Sample-Viewer |
| f04 | anim.MorphStressTest.t6.557.d3d11 | 2579084e5a85 | 55dd34cbe529 | 0.01762 | 0.01759 | -0.00004 | vs Sample-Viewer |
| f04 | anim.MorphStressTest.t6.557.d3d11-fl10_0 | 8480ba022c2d | 18796d487e1c | 0.01797 | 0.01793 | -0.00004 | vs Sample-Viewer |
| f04 | anim.MorphStressTest.t6.557.vulkan | 1ca75625fd6e | 44d1c834d54f | 0.01778 | 0.01775 | -0.00004 | vs Sample-Viewer |
| f04 | deform.MorphStressTest.d3d11 | d6fbdd8885ac | 8455049f65d2 | 0.00000 | 0.00051 | +0.00051 | own golden |
| f04 | deform.MorphStressTest.d3d11-fl10_0 | bd02fa808897 | 231d89d6d755 | 0.00166 | 0.00212 | +0.00046 | own golden |
| f04 | deform.MorphStressTest.d3d11.cpu | d6fbdd8885ac | 8455049f65d2 | 0.00000 | 0.00051 | +0.00051 | own golden |
| f04 | deform.MorphStressTest.vulkan | c3fbfe2ab1e8 | 01ef7f2676ca | 0.00104 | 0.00184 | +0.00079 | own golden |
| f04 | deform.MorphStressTest.vulkan.cpu | c3fbfe2ab1e8 | 01ef7f2676ca | 0.00104 | 0.00184 | +0.00079 | own golden |
| f04 | smoke.AnimatedCube.t0.25.d3d11 | 5120e3038551 | 4647024a7d54 | 0.00000 | 0.01482 | +0.01482 | own golden |
| f04 | smoke.AnimatedCube.t0.25.vulkan | 8d2d61e3a276 | 0ea8f08e734f | 0.00091 | 0.01220 | +0.01129 | own golden |
| f04 | smoke.AnimatedCube.t0.5.d3d11 | 0e3ab7b7a9e0 | 485231dcf0a2 | 0.00000 | 0.00605 | +0.00605 | own golden |
| f04 | smoke.AnimatedCube.t0.5.vulkan | 2522522bec59 | ba51683a7252 | 0.00081 | 0.01134 | +0.01053 | own golden |
| f04 | smoke.Fox.layers.d3d11 | 8f5d6b5d71d9 | 52dc82d384be | 0.00000 | 0.00149 | +0.00149 | own golden |
| f04 | smoke.Fox.layers.vulkan | b4d48ebe8056 | cf378a029348 | 0.00104 | 0.00218 | +0.00114 | own golden |
| f05 | ini.shadow_low.d3d11 | 3be18ba17981 | 09480daa8685 | 0.00000 | 0.03282 | +0.03282 | own golden |
| f05 | sg.AntiAliasingQuality0.d3d11 | 36297d54d8e1 | 89aa92e2f05d | 0.00000 | 0.03206 | +0.03206 | own golden |
| f05 | sg.EffectsQuality0.d3d11 | 36297d54d8e1 | 89aa92e2f05d | 0.00000 | 0.03206 | +0.03206 | own golden |
| f05 | sg.LightingQuality0.d3d11 | 64262edc0cf2 | 2207a96e1c7f | 0.00000 | 0.02604 | +0.02604 | own golden |
| f05 | sg.PostProcessQuality0.d3d11 | 36297d54d8e1 | 89aa92e2f05d | 0.00000 | 0.03206 | +0.03206 | own golden |
| f05 | sg.ResolutionQuality0.d3d11 | 36297d54d8e1 | 89aa92e2f05d | 0.00000 | 0.03206 | +0.03206 | own golden |
| f05 | sg.ShadowQuality0.d3d11 | 3be18ba17981 | 09480daa8685 | 0.00000 | 0.03282 | +0.03282 | own golden |
| f05 | sg.TextureQuality0.d3d11 | 36297d54d8e1 | 4c463b2d3279 | 0.00000 | 0.02877 | +0.02877 | own golden |
| f05 | sg.all.0.d3d11 | 252ba8ea3814 | 13e68ade1f2e | 0.00000 | 0.02603 | +0.02603 | own golden |
| f05 | sg.all.0.vulkan | fcf806916a3e | f25d13911d51 | 0.00015 | 0.02317 | +0.02302 | own golden |
| f05 | sg.all.1.d3d11 | a5031011445f | b44c6c2d28aa | 0.00000 | 0.02642 | +0.02642 | own golden |
| f05 | sg.all.1.vulkan | b9512947c83c | 55931f34af96 | 0.00016 | 0.02373 | +0.02357 | own golden |
| f05 | sg.all.2.d3d11 | e69dea5c88bf | 9773f4c56c8a | 0.00000 | 0.02995 | +0.02995 | own golden |
| f05 | sg.all.2.vulkan | ea25f7f02a55 | 0b898b15e5fc | 0.00014 | 0.02628 | +0.02613 | own golden |
| f05 | sg.all.3.d3d11 | 36297d54d8e1 | 89aa92e2f05d | 0.00000 | 0.03206 | +0.03206 | own golden |
| f05 | sg.all.3.vulkan | 18fe4c16485a | b7082115612a | 0.00013 | 0.02817 | +0.02803 | own golden |
| f05 | sg.all.4.d3d11 | 2f182aad6112 | 530dc43c9342 | 0.00000 | 0.03213 | +0.03213 | own golden |
| f05 | sg.all.4.vulkan | c16d79e50c72 | e7756247a5d2 | 0.00014 | 0.02826 | +0.02813 | own golden |
| f05 | t0.sg.all.1.d3d11_fl10_0 | b1f0a1cdbb5f | dabb1fcd3d28 | 0.00000 | 0.02642 | +0.02642 | own golden |

## Review round 2: anisotropic samplers are linear in min on Vulkan too

Plan F6 Task 2 review (minor finding): D3D11_FILTER_ANISOTROPIC is linear in min / mag / mip, while Vulkan kept
`minFilter = NEAREST` with anisotropy on. Vulkan now forces LINEAR / LINEAR / LINEAR with `anisotropyEnable`
(`SamplerDesc::maxAnisotropy` comment). This changes the Vulkan renders of assets whose glTF samplers are LINEAR mag +
NEAREST_MIPMAP_LINEAR min (the Sample-Viewer rule gives them anisotropy). 13 renders changed: f03 11 of 192, f04 2 of 150,
and f02 / f05 / f06 none (build/f6_t2r/gate_*.log). Every changed render is Vulkan. Before = the Task 2 commit
(build/f6_t2/final_*), after = build/f6_t2r/gate_* (Debug, RTX 3070 Ti). 11 of 13 move toward the reference. VirtualCity
(an expectedFail, 0.115) moves +0.0004 / +0.0005, within the 0.002 rule. Vulkan now agrees better with D3D11
(mean / max abs per channel, before -> after):
- Duck 0.0088 / 83 -> 0.0053 / 30;
- CesiumMan 0.152 / 105 -> 0.034 / 45;
- TextureSettingsTest 1.04 / 152 -> 0.56 / 73;
- MetalRoughSpheres 0.105 / 102 -> 0.034 / 27;
- anim.CesiumMan.t0.600 0.149 / 110 -> 0.042 / 62.

The six blocker cases use default LINEAR / LINEAR samplers and do not change. The 13 rows of the first table show the current hashes and FLIP (pre-AF before -> round 2 after); the Task 2 commit's values are in their status cell. Against the pre-AF baseline (build/f6_t1/golden_*), every one of the 13 is within the 0.002 rule: VirtualCity +0.00029 / +0.00022, all the others better (-0.00007 .. -0.00549).

| phase | case | sha256 before | sha256 after | mean FLIP before | after | delta | note |
|---|---|---|---|---|---|---|---|
| f03 | MetalRoughSpheres.vulkan | ee4c36244ba0 | c73c3c4779e2 | 0.02195 | 0.02154 | -0.00041 | linear min; PASS (hash change only) |
| f03 | NormalTangentTest.vulkan | caa2e7360d6b | e91e1a95e29a | 0.02818 | 0.02806 | -0.00012 | linear min; PASS (hash change only) |
| f03 | CesiumMan.glTF.vulkan | b4fd31af636a | b1b8fa17b206 | 0.01757 | 0.01637 | -0.00120 | linear min; PASS (hash change only) |
| f03 | CesiumMan.glTF-Draco.vulkan | c543a027d021 | 02d816efaa95 | 0.01900 | 0.01853 | -0.00047 | linear min; PASS (hash change only) |
| f03 | Duck.glTF.vulkan | 00625644e2ca | 3a3f01d43e40 | 0.01842 | 0.01835 | -0.00006 | linear min; PASS (hash change only) |
| f03 | Duck.glTF-Draco.vulkan | 0d4a621e0ade | 64696c592ae2 | 0.02041 | 0.02035 | -0.00007 | linear min; PASS (hash change only) |
| f03 | MetalRoughSpheres.glTF.vulkan | ee4c36244ba0 | c73c3c4779e2 | 0.02195 | 0.02154 | -0.00041 | linear min; PASS (hash change only) |
| f03 | NormalTangentTest.glTF.vulkan | caa2e7360d6b | e91e1a95e29a | 0.02818 | 0.02806 | -0.00012 | linear min; PASS (hash change only) |
| f03 | TextureSettingsTest.glTF.vulkan | d9afdb2c2df5 | 96c799b1ed25 | 0.04375 | 0.03807 | -0.00568 | linear min; PASS (hash change only) |
| f03 | VirtualCity.glTF.vulkan | d654d39410d1 | f89a6545c767 | 0.11494 | 0.11530 | +0.00037 | linear min; expectedFail (over 0.05, unchanged status) |
| f03 | VirtualCity.glTF-Draco.vulkan | ee76fb4f4a0a | ff6a805eca62 | 0.11496 | 0.11548 | +0.00052 | linear min; expectedFail (over 0.05, unchanged status) |
| f04 | anim.CesiumMan.t0.600.vulkan | 2128423c40da | 82cc857da7a4 | 0.01775 | 0.01673 | -0.00102 | linear min; PASS (hash change only) |
| f04 | anim.CesiumMan.t1.400.vulkan | b0db79365e8b | 301e84cbcb4e | 0.01802 | 0.01656 | -0.00147 | linear min; PASS (hash change only) |
