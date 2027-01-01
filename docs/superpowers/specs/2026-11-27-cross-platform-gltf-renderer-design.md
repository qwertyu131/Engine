# Cross-Platform glTF Renderer — Tasarım Dokümanı

- Tarih: 2026-11-27
- Durum: TASLAK (kullanıcı onayı bekliyor)
- Uygulayıcı model: Opus 5.5 · Kontrol/review modeli: Fable 5.2

---

## 1. Amaç ve neden

`.glb` / `.gltf` modellerini glTF 2.0 standardının **tamamıyla** (core + Khronos ratified extension'lar + seçili EXT extension'lar) render eden, **native grafik API'leri** üzerinde çalışan, **platform bağımsız** bir renderer.

Kullanıcının öncelikleri:
1. **Native**: her platformda o platformun kendi API'si; çeviri katmanı (wgpu/Dawn native, MoltenVK, ANGLE) yok.
2. **Tam glTF kapsamı**: standarttaki her özellik doğru render edilir.
3. **Aç/kapat sistemi**: ek glTF özellikleri ve render özellikleri; (a) API/donanım desteğine göre otomatik, (b) Unreal benzeri settings sistemiyle elle açılıp kapanır.
4. **Upscaler'lar**: DLSS, FSR, XeSS (ve Apple'da MetalFX) desteklendiği her yerde native entegrasyon.

Bu bir **renderer**dır, oyun motoru değil (fizik, oyun mantığı, editör kapsam dışı — bkz. §2.2; ses ayrı ve isteğe bağlı bir kütüphanedir, renderer ona bağlı değildir — F17).

## 2. Hedefler

### 2.1 Hedefler
- Platformlar: Windows, Linux, macOS, iOS, Android, Web (tarayıcı).
- Backend'ler (hepsi native, kendi kodumuz):

| Backend | Platformlar | Not |
|---|---|---|
| D3D12 | Windows | birincil Windows backend |
| D3D11 | Windows | Feature Level 11_0 / 11_1 **ve** 10_0 / 10_1 ("DX10" ihtiyacı burada karşılanır — ayrı D3D10 backend YAZILMAZ, bkz. §4) |
| Vulkan 1.1+ (1.3 tercih; dynamic rendering olmayan cihazda VkRenderPass, F11) | Windows, Linux, Android | Android birincil |
| Metal 3 | macOS, iOS | Mac yok → bkz. §3 kısıt K2 |
| OpenGL ES 3.0 / 3.2 | Android (eski cihaz yedek) | yedek backend |
| WebGPU | Web (Emscripten + `webgpu.h`, emdawnwebgpu) | web birincil; tarayıcının kendi WebGPU'sunu doğrudan çağırır |
| WebGL2 | Web yedek | GLES3 backend'i ile kodun çoğunu paylaşır |

- glTF 2.0 tam kapsam (bkz. §7) + Khronos glTF-Validator temiz yükleme.
- Kapasite çözümleme sistemi (asset × backend caps × setting) → shader permutation (bkz. §5, §6).
- Unreal tarzı settings: CVar'lar (`r.*`), scalability grupları (`sg.*`), preset'ler, ini katmanları, runtime değişim (bkz. §8).
- Upscaler entegrasyonu (bkz. §9).
- Headless, otomatik doğrulanabilir render (golden-image testleri) — her fazın kalite kapısı (bkz. §10).

### 2.2 Non-goals (kapsam dışı)
- Oyun motoru alt sistemleri: fizik, input-tabanlı oyun mantığı, scripting, networking. Ses: 2026-12-27'de kullanıcı isteğiyle kapsama alındı (F17), ayrı hedef engine::audio. glTF ses eklentileri (KHR_audio_graph: Proposal) ratified olana kadar kapsam dışı.
- Editör / level editor. (Sadece bir **viewer** örnek uygulaması + debug UI: Dear ImGui.)
- glTF **export**/yazma.
- Konsol platformları (Xbox/PlayStation/Switch) — NDA SDK'ları gerektirir.
- Ayrı bir D3D10 API backend'i (D3D11 FL10 ile karşılanır).

### 2.3 Anti-goals (teknik olarak çalışsa bile başarısızlık sayılır)
- Bir backend'i başka bir API'ye çeviri katmanıyla "desteklemek" (ör. Metal yerine MoltenVK, Web'de WebGPU yerine wgpu-native üstünden ikinci katman).
- Bir glTF özelliğinin bir backend'de **sessizce** yanlış render edilmesi. Desteklenmeyen özellik ya belgelenmiş bir fallback'e düşer ya da log + debug UI'da "OFF (neden)" görünür.
- Doğrulanmamış "tamamlandı" iddiası: her faz reviewer'ın **kendi çalıştırdığı** build + render + image-diff ile kapanır.
- Mac'te hiç çalıştırılmamış Metal kodunu "çalışıyor" diye raporlamak.

## 3. Kısıtlar (bu makinede doğrulandı, 2026-11-27)

| # | Kısıt | Etki |
|---|---|---|
| K1 | Geliştirme makinesi: Windows 11 Pro, **NVIDIA RTX 3070 Ti** (driver 32.0.16.2140), VS 2026 Enterprise + BuildTools, Windows SDK 10.0.22621/26100/28000, CMake, Ninja, Git, Python 3.14, Vulkan SDK 1.4.341.1 (DXC dahil) | D3D11, D3D12, Vulkan bu makinede **derlenip çalıştırılabilir**. DLSS çalıştırılabilir (RTX). FSR analitik + XeSS-SR (SM6.4 DP4a) çalıştırılabilir. FSR 4 ML (AMD-only) **çalıştırılamaz**. |
| K2 | **Mac / iOS cihaz yok** | Metal backend'i GitHub Actions macOS runner'ının **Apple Paravirtual device**'ında, iOS uygulaması simülatörde çalıştırılır (F13, karar D1 = A, 2026-12-27; önceki kural: sadece derleme + shader doğrulama). Bu, gerçek donanım kanıtı DEĞİL: Apple donanımı **DOĞRULANMADI**. GitHub bu GPU'yu garanti etmez; runner yoksa sonuç yalnızca derlemedir. Kelimeler: `COMPILED`, `PASS (paravirtual, CI)`, `PASS (simulator, CI)`, `NOT VERIFIED (hardware)` (`docs/metal.md`). Her faz raporunda bu tekrar yazılır. İleride gerçek Mac (kiralık: AWS EC2 Mac / MacinCloud) ile doğrulama ayrı bir faz. |
| K3 | Emscripten yok, Android SDK/NDK yok | İlgili fazın başında kurulur (emsdk; Android Studio cmdline-tools + NDK + emulator). Android runtime testi **emülatörde** (Vulkan: host-GPU gfxstream; GLES). Fiziksel cihaz yok → gerçek cihaz davranışı doğrulanmamış sayılır. |
| K4 | Klasör git repo değil | Faz 0'da `git init` (kullanıcı onayı ile). |
| K5 | DLSS/XeSS SDK'ları kapalı kaynak, lisanslı | SDK'lar repoya **commit edilmez**; `third_party/` altına kullanıcının indirdiği yerden CMake option ile bağlanır. Yoksa özellik derleme dışı kalır (capability = OFF, neden: "SDK yok"). |

## 4. Yaklaşımlar (değerlendirilen ve seçilen)

| Yaklaşım | Artı | Eksi | Karar |
|---|---|---|---|
| **A. Tüm RHI'yi kendimiz yazmak** (her backend native, kendi kodumuz) | Tam kontrol; "native" önceliğiyle birebir; upscaler native handle erişimi en temiz | En büyük iş yükü; 6+ backend'in senkronizasyon/bellek/shader hattı | **SEÇİLDİ** (kullanıcı: "native öncelikli") |
| B. Diligent Engine'i RHI olarak kullanmak | En hızlı ilk görüntü; tüm backend'ler hazır | Dış bağımlılık; alt seviye kontrol az | Reddedildi (native-sahiplik önceliği) |
| C. WebGPU'yu ortak katman yapmak (Dawn/wgpu native) | Tek API | Native değil (DX12/VK/Metal üstünde çeviri); D3D11 yok; DLSS/XeSS native erişimi zayıf | Reddedildi |
| D3D10 ayrı backend | "DX10" listesi birebir | D3D10 API'si ölü; D3D11 FL10_0/10_1 aynı donanımı kapsar | Reddedildi → D3D11 FL10 |

**Web notu (kullanıcı sorusu):** wgpu tarayıcıda kendisi render etmez; wasm'a derlenip tarayıcının WebGPU'sunu çağırır (Chrome/Edge=Dawn, Firefox=wgpu, Safari=WebKit). C++ + Emscripten + `webgpu.h` aynı API'yi doğrudan çağırır → aynı performans, ekstra katman yok.

## 5. Mimari

### 5.1 Dil / build
- C++20, CMake (≥3.28) + Ninja; MSVC (Windows), Clang (Android NDK, Apple, Emscripten, Linux).
- CMake preset'leri: `win-d3d12`, `win-d3d11`, `win-vulkan`, `linux-vulkan`, `android-vulkan`, `android-gles`, `macos-metal`, `ios-metal`, `web-webgpu`, `web-webgl2`, ayrıca `win-all` (tüm Windows backend'leri tek binary'de, runtime seçim).
- Bağımlılık yönetimi: CMake `FetchContent` (sürüm pinli). (Builder'a bırakıldı: vcpkg'ye geçiş.)

### 5.2 Modüller (dizin yapısı)
```
engine/
  core/        # log, assert, bellek, job system, math (kendi veya glm — builder kararı), cvar sistemi
  platform/    # pencere/surface: Win32, X11/Wayland, Cocoa/UIKit, Android NativeActivity, Emscripten canvas
  rhi/         # backend-bağımsız arayüz (Device, Queue, CommandList, Buffer, Texture, Sampler,
               #  PipelineState, BindGroup/DescriptorSet, Fence, Swapchain, QueryPool) + DeviceCaps
    d3d12/ d3d11/ vulkan/ metal/ gles/ webgpu/   # gles/ hem GLES3 hem WebGL2'yi kapsar
  shader/      # offline shader derleyici aracı + runtime permutation cache
  asset/       # glTF yükleyici (fastgltf), decoder'lar (Draco, meshoptimizer, Basis/KTX2, WebP/AVIF), GPU upload
  scene/       # node hiyerarşisi, transform, kamera, ışık, skin, morph, animasyon, variants
  renderer/    # frame graph (docs/frame-graph.md), pass'ler (shadow, opaque, transmission, transparent,
               #  post: SSAO/TAA/upscale/bloom/tonemap/FXAA), IBL, capability resolver.
               #  Genel bir depth prepass yok: yalnız SSAO açıkken opaque / MASK için bir depth pass'i var (F8 Task 10)
  upscale/     # IUpscaler arayüzü + dlss/ fsr/ xess/ (her biri koşullu derleme; metalfx/ F13'te). FSR1 bir pass: renderer/
  settings/    # scalability grupları, preset'ler, ini katmanları
  audio/       # isteğe bağlı ses kütüphanesi: aygıt, mikser, 3B ses, mikrofon (F17); renderer'dan bağımsız
apps/
  viewer/      # örnek glTF viewer + ImGui debug UI (capability tablosu, cvar konsolu)
  headless/    # offscreen render → PNG (test kapısı)
tools/
  shaderc/     # HLSL → DXIL / SPIR-V / MSL / WGSL / GLSL ES
  golden/      # image-diff (FLIP veya PSNR/SSIM) + rapor
tests/
  unit/  golden/  assets/ (glTF-Sample-Assets, submodule/fetch)
```

### 5.3 RHI tasarım ilkeleri
- **Explicit API modeli** (D3D12/Vulkan/Metal benzeri): command list, pipeline state object, explicit barrier/state geçişi. D3D11, GLES ve WebGPU backend'leri bu modeli içeride emüle eder (barrier → no-op ya da implicit).
- Bind modeli: "bind group" soyutlaması (WebGPU'nun en kısıtlı modeli taban alınır), üst tier'larda bindless opsiyonel extension.
- **Overfit önleme:** RHI arayüzü **ilk günden iki farklı karakterde backend'e** karşı yazılır: Vulkan (explicit) + D3D11 (implicit). D3D12 üçüncü gelir.
- `DeviceCaps` yapısı: her backend kendi gerçek kapasitesini sorgulayıp doldurur (texture formatları, BC/ASTC/ETC2 desteği, max bind, compute, storage buffer, MSAA, float16, wave ops, ray tracing, bindless, vb.). **Plan F8:** `msaaSampleCounts` is reported, but the RHI has no MSAA yet: no `sampleCount` on textures and pipelines, no resolve. It comes with F11, where tile-based GPUs need it (plan F8 D4).
- Native handle erişimi: `IDevice::getNativeHandle()` — upscaler'lar ve ileride üçüncü parti entegrasyonlar için.

### 5.4 Shader hattı (**ADLANDIRILMIŞ RİSK — Faz 1 spike**)
- Tek kaynak dil: **HLSL** (SM 6.x).
- Derleme:
  - D3D12: DXC → DXIL
  - D3D11: DXC → SPIR-V → SPIRV-Cross → HLSL SM5 → FXC → DXBC. **F1 kararı (2026-11-27): bu yol (`--dxbc-path cross`) varsayılan**; pixel shader SPIR-V'si `-fspv-preserve-interface` ile derlenir (yoksa D3D11 VS→PS linkage hatası). Doğrudan FXC yolu (`--dxbc-path direct`) yedek olarak kalır. Kanıt: `docs/spikes/f01-shader-pipeline.md`
  - Vulkan: DXC → SPIR-V
  - Metal: DXC → SPIR-V → SPIRV-Cross → MSL (+ `xcrun metal` doğrulama CI'da; F1 sonucu: **PENDING-CI**, GitHub billing kilidi f00.t08, "geçti" sayılmaz)
  - GLES3 / WebGL2: DXC → SPIR-V → SPIRV-Cross → GLSL ES 3.00 / 3.20
  - WebGPU: DXC → SPIR-V → **Tint** → WGSL
- Offline derleme; çıktı `.shaderpack` (permutation key → backend blob). Runtime'da derleme yok (Web/GLES hariç driver-level link).
- **`.shaderpack` v1 (plan F5 Task 4):** runtime hedefi başına bir dosya (`<shaderDir>/spirv.shaderpack`, `dxbc.shaderpack`, `dxil.shaderpack`), `scripts/pack_shaders.py` gevşek kütüphaneden (`compile_shaders.py --library` çıktısı + `summary.json`) üretir, `shaders` build adımı yazar; girdiler (shader, entry, key) sırasıyla dizilir (byte-tekrarlanabilir). Little-endian: 32 baytlık başlık (`ENGSPACK`, `u32 version = 1`, `u32 entryCount ≤ 4096`, `u32 target` 0 spirv / 1 dxbc / 2 dxil (F7), `u32 stringTableOffset = 32 + 48·n`, `u64 fileSize`), 48 baytlık girdiler (`u32 shaderName / entryName / keyName` string tablosu başından ofset, `u32 stage`, `u64 blobOffset`, `u64 blobSize`, `u64 reflOffset = blobOffset + blobSize`, `u32 reflSize`, `u32 reserved = 0`), NUL ile biten ≤ 255 baytlık adlar (ilk girdinin verisine kadar), sonra her girdi için 8 bayta hizalı blob + reflection JSON + blob ve reflection üzerinde `u64` FNV-1a 64. Okuyucu (`engine/rhi/ShaderPack.h`) her ihlali (kesik dosya, magic / sürüm / hedef, sınır dışı ofset / boyut, çakışan bölgeler, sayı > 4096, NUL'suz / uzun ad, tekrar, checksum, reserved ≠ 0) Error{2} verir; `ShaderLibrary::load` paket varsa onu kullanır, geçersiz pakette gevşek dosyaya düşmez. Bütçe (K-A): shader başına hedef başına ≤ 64 permutation key (`pack_shaders.py` exit 1).
- **pbr permütasyon anahtarı (plan F6 Task 4, 2026-12-04):** `T<t>_SKIN<s>_MORPH<m>_UNLIT<u>_LAYER<l>_TRANS<x>` (`FG_CLEARCOAT_SHEEN_SPEC` → `LAYER`, `FG_TRANSMISSION_VOLUME` → `TRANS`; `permutations.json` `"exclusive"`: UNLIT1 lit grupları dışlar); tier başına 4 deform × (1 unlit + 4 lit) = 20 anahtar: spirv 20, dxbc 40 (T0 + T1), ≤ 64 (K-A). Aşağıdaki F1 / F2 kayıtlarındaki `T2_SKIN0_MORPH0_UNLIT0` gibi anahtarlar o fazların biçimidir; bugünkü karşılığı sonuna `_LAYER0_TRANS0` eklenmiş hâlidir. shadow anahtarı değişmedi (`T<t>_SKIN<s>_MORPH<m>`).
- **Spike kabul kriteri:** tek bir tam glTF PBR shader'ı (metal-roughness + normal + emissive + occlusion + skin + morph) tüm 6 hedefe derlenir; Windows'ta çalışan 3 backend'de (D3D11, D3D12, Vulkan) aynı görüntüyü verir (FLIP < eşik). Başarısızsa plan revize edilir — sonraki fazlar bu spike'a bağlıdır.
- **Parite bölünmesi (F2 Task 5, 2026-11-28):** yukarıdaki runtime "aynı görüntü" maddesinin **D3D11 ↔ Vulkan** ayağı F2'de kapandı: `builtin:pbr-spheres` (F1 `pbr.hlsl`; Vulkan `spirv T2_SKIN0_MORPH0_UNLIT0`, D3D11 `dxbc T1_SKIN0_MORPH0_UNLIT0` + UNLIT1 satırı, CPU'da üretilen IBL) iki backend'de render edilir; `tests/golden/f02/cases.json` her backend'i commit edilmiş D3D11 referansına **ve** Vulkan'ı doğrudan D3D11'e karşılaştırır (eşik mean FLIP 0.03, gerekçesi dosyada) ve bağımsız bir Python modelinden (`scripts/f02_pbr_model.py`) gelen mutlak piksel probe'larını kontrol eder. **D3D12 ayağı F7 kapısına taşındı** (D3D12 backend'i F7'de yazılır).
  **D3D12 leg closed (plan F7 Task 5, 2026-12-22):** `builtin:pbr-spheres` and every other f02..f06 golden case that has a Vulkan and a D3D11 twin renders on D3D12 (`dxil` `T2_*` keys, the full-hardware-tier permutations) and is compared with the case's reference, with the D3D11 render and with the Vulkan render (`run_golden.py --mirror d3d12`, rule in §10).

## 6. Kapasite çözümleme sistemi (merkez artefakt)

Her **özellik** için nihai durum:

```
effective(feature) = asset_uses(feature)
                   ∧ backend_supports(feature, DeviceCaps)
                   ∧ setting_enabled(feature, cvar/scalability)
```

Sonuç her zaman şu üçünden biri: **ON**, **FALLBACK(<belgelenmiş yöntem>)**, **OFF(<neden>)**. Neden metni log'a ve debug UI'daki capability tablosuna yazılır. Shader permutation key bu sonuçtan üretilir (bitmask) — key asset'in kullanmadığı özellikleri hiç içermez → permutation patlaması asset başına sınırlı kalır.

### 6.1 Backend tier'ları
| Tier | Backend'ler | Özet kapasite |
|---|---|---|
| **T0** | D3D11 FL10_0/10_1, GLES 3.0, WebGL2 | compute yok/sınırlı (FL10: CS4.x opsiyonel; GLES3.0/WebGL2: yok), storage buffer yok, sınırlı texture formatları, vertex texture fetch sınırlı |
| **T1** | D3D11 FL11, GLES 3.2, WebGPU | compute var, storage buffer var, BC (desktop) / ASTC-ETC2 (mobil) |
| **T2** | D3D12, Vulkan 1.1+, Metal 3 | explicit API, bindless opsiyonel, async compute, wave ops, upscaler'lar |
| **T2+RT** | D3D12 DXR 1.1, Vulkan RT, Metal RT | ray tracing extra'ları (opsiyonel, glTF dışı) |

### 6.2 Özellik × tier tablosu (ilk sürüm — Faz 0'da tamamlanır, her faz günceller)
| Özellik | T0 | T1 | T2 | T0 ölçümü F2 (D3D11 FL10_0; GLES 3.0 / WebGL2 hâlâ varsayım, F10/F11) |
|---|---|---|---|---|
| Core PBR metal-roughness, normal/occlusion/emissive | ON | ON | ON | **ölçüldü, ON:** `pbr` dxbc `T0_SKIN0_MORPH0_UNLIT0` (+`UNLIT1`, SM 4.0) FL10_0'da render edildi (GPU + WARP), mutlak prob'lar geçti, validation 0; aynı adaptörün FL11 (T1) görüntüsüne göre mean FLIP 0 (GPU) / 1.6e-6 (WARP), kapı ≤ 0.05 |
| Alpha mask / blend, double-sided | ON | ON | ON | F2'de sahne yok, render ölçülmedi; caps: RGBA8 / RGBA16_FLOAT `blend` = true |
| Skinning | FALLBACK: CPU skinning veya uniform-dizi kemik limiti (≤ N joint) | ON (GPU, storage buffer) | ON | caps: `storageBuffers` = `vertexStorageBuffers` = false (FL10_0; **D3D11 feature-level kuralı** `FL ≥ 11_0`, cihaz sorgusu değil — plan F3 Task 1) → storage-buffer skinning T0'da yok, FALLBACK doğrulandı; cbuffer-dizi permütasyonu (`T0_SKIN1_*`, SM 4.0) derlendi + doğrulandı; **F4 Task 4 ölçüldü (render edildi):** FL10_0'da ≤ `r.Skin.T0MaxJoints` (64) joint → uniform dizi (8 etki, morph varsa 4), fazlası → CPU skinning (FALLBACK, `SceneInfo::features`); `tests/golden/f04/deform_cases.json`: FL10_0 vs FL11 mean FLIP ≤ 0.0018 (skin8 0.0005, skin100 CPU 0.0005, BrainStem 0.0016, SimpleSkin 0.0017, RecursiveSkeletons 0.0018; kapı ≤ 0.01), GPU vs `r.Deform.ForceCpu=1` 0.0 (Vulkan, D3D11), BrainStem `r.Skin.T0MaxJoints=16` (CPU) vs uniform 0.0, validation 0 |
| Morph targets | FALLBACK: CPU blend veya ≤ 8 aktif target vertex-attrib | ON (storage buffer, sınırsız) | ON | caps: `maxVertexAttributes` = 16 (FL10_0) → 6 temel + 2 skin + 8 morph = 16 sığar; `T0_*_MORPH1_*` (SM 4.0) derlendi + doğrulandı; **F4 Task 4 ölçüldü (render edildi):** FL10_0'da ≤ `r.Morph.T0MaxTargets` (8) yalnız-POSITION target → vertex attribute, fazlası veya NORMAL / TANGENT / TEXCOORD / COLOR_0 delta → CPU morph (FALLBACK); T1/T2 storage buffer, stride 5 ile TEXCOORD_0/1 + COLOR_0 delta; FL10_0 vs FL11 mean FLIP ≤ 0.0017 (morph12 CPU 0.0017, morph_uv_color CPU 0.0013, MorphStressTest 0.0017; kapı ≤ 0.01), GPU vs CPU 0.0, validation 0 |
| KHR_materials_transmission / volume / dispersion | FALLBACK: tek-katman ekran kopyası, mip'siz blur yaklaşık | ON (transmission pass, mip chain) | ON | F2'de ölçülmedi. **F6 measured (plan F6 Tasks 7 / 9, D3D11 FL10_0):** the single-level 1024² copy with the approximate 4-tap blur (FALLBACK "single-level screen copy, approximate blur (no mips)"), validation 0; own FL10_0 goldens (≤ 0.01) and sanity vs Sample-Viewer 1.1.0 (≤ 0.10, the 0.20 transmission allowance not needed): TransmissionTest 0.0201, AttenuationTest 0.0258, DispersionTest 0.0263, DiffuseTransmissionTeacup 0.0166, CarConcept 0.0192; animated ScatterAnemone (skinned, transmission + volume) FL10_0 vs Sample-Viewer 0.0191 / 0.0191, vs its FL11 render 0.0060 / 0.0057 (≤ 0.01) |
| KHR_materials_clearcoat / sheen / specular / ior / iridescence / anisotropy / emissive_strength / diffuse_transmission / unlit | ON (shader-only; texture sayısı limitine göre FALLBACK) | ON | ON | unlit ölçüldü (pbr-spheres unlit satırı, T0); diğerleri F2'de ölçülmedi; caps: stage başına 128 texture / 16 sampler / 14 cbuffer. **F6 measured (plan F6 Tasks 3-9, D3D11 FL10_0, ON):** the LAYER / TRANS groups in SM 4.0 (`T0_*_LAYER1_TRANS1` reflects exactly 16 samplers, the D3D11 limit; `test_binding_budget`), validation 0; own FL10_0 goldens (≤ 0.01) plus sanity vs Sample-Viewer 1.1.0 (≤ 0.10): UnlitTest 0.0149, EmissiveStrengthTest 0.0225, ClearCoatTest 0.0311, SheenChair 0.0199 (CPU Charlie cube / LUT), SpecularTest 0.0279, IridescenceMetallicSpheres 0.0253, AnisotropyStrengthTest 0.0208, AnimationPointerUVs at t = 1.8 (one material per extension, every extension animated; Review Focus 4) 0.0393; synthetic caps with 12 samplers drop the group (FALLBACK "base PBR: <group> dropped") |
| LAYER / TRANS material groups on OpenGL ES (GLSL ES; LAYER = clearcoat / sheen / specular / iridescence / anisotropy / retroreflection, TRANS = transmission / volume / dispersion / diffuse_transmission) | GLES 3.0 / WebGL2 (GLSL ES 3.00): FALLBACK base PBR allowed (the group is not built for GLSL ES; D3D11 FL10_x stays ON per the row above) | GLES 3.2: must provide the LAYER / TRANS groups by its F10 / F11 gate (K-C: full coverage on T1), by texture arrays or a packed binding scheme that F10 / F11 designs; until then not built for GLSL ES (D3D11 FL11 / WebGPU ON) | ON (GLES not a T2 backend) | **plan F6 Task 5, plan owner decision 2026-12-05 (f06.t05 / f06.t06 answer 3), F6 only:** `permutations.json` `targetAxisOff` builds no LAYER1 (Task 7: no TRANS1) key for `glsl-es300` / `glsl-es320`. A LAYER1 pixel stage reads 23 textures (reflection count), more than the 16 fragment texture units OpenGL ES 3.0 / 3.2 guarantee, and GLSL has no separate samplers, so no renumbering of the F2 space * 16 + index rule fits. Open item for F10 / F11 (worklist f06) |
| KHR_texture_basisu (KTX2) | ON: transcode hedefi caps'e göre (BC / ETC2 / ASTC / RGBA8) | ON | ON | caps: BC1–BC5 = true, BC6H/BC7 = false, ETC2/ASTC yok (DXGI) → T0 D3D11 hedefi BC1–BC5 veya RGBA8; **F3 Task 3 ölçüldü:** FL10_0 (GPU + WARP) KTX2 → BC1/BC3 (sRGB DFD → `*_SRGB`), validation 0 (`unit.rhi.d3d11-fl10_0` / `-warp-fl10_0`, suite `rhi.t0`); FL11 / Vulkan → BC7 |
| KHR_draco / EXT/KHR_meshopt / KHR_mesh_quantization | ON (CPU decode) | ON | ON | CPU decode, backend'den bağımsız: F3 Task 3 `unit.asset.decoders` (Sample-Assets Draco / Meshopt / Quantized varyantları) |
| EXT_mesh_gpu_instancing | FALLBACK: instance başına bir draw ("per-instance draws: no vertex storage buffers") | ON ("instanced draws (storage buffer)") | ON (aynı) | **plan F8 Task 7 (2026-12-26):** T1 / T2'de aynı mesh, malzeme, ışık listesi ve front face'e sahip komşu OPAQUE / MASK draw'lar tek instanced draw olur (`FG_INSTANCED`, matrisler storage buffer'da; ana pass ve iki gölge atlası); skinned, BLEND, transmissive ve diffuse-transmission draw'ları tek tek kalır; `r.Instancing.Enable = 0` FALLBACK. **plan F6 Task 3 (2026-12-04):** her tier'da instance başına bir draw item (world = node world × instance TRS; gölge ve bounds dahil), plan owner kararı 2026-12-04: donanım instancing'i (instance buffer, mesh başına tek draw) K-E yüksek-fps hedefiyle F8'e ait; `r.Asset.MaxInstances` üstü ilk N + uyarı; SimpleInstancing (125 instance) own golden, Vulkan + D3D11 |
| KHR_gaussian_splatting | FALLBACK: CPU sort, at most `r.Splat.T0MaxSplats` (65,536) splats, the most important ones | ON (GPU radix sort in compute; over the `r.Splat.MaxSplats` budget FALLBACK "<n> of <total> splats") | ON (same) | **F6b measured (D3D11 FL10_0, RTX 3070 Ti, 65,536 of the 1,000,000 splats of `bench_1m.glb`, 2560 × 1440, Release, validation off):** 0.58 ms per frame with a still camera (the sorted buffer is kept, so no sort is in this number), 24.4 ms (16.6 ms of it on the CPU) when every frame sorts again (turning node; 30.2 ms in the final review on a partly loaded machine, budget 33.3 ms, so the margin is small); medians of five gate runs, `docs/scalability.md`. Own FL10_0 goldens (≤ 0.01), validation 0 |
| KHR_lights_punctual | ON (forward, obje başına ≤ 8 ışık) | ON (clustered) | ON (clustered) | F2'de ölçülmedi (direct-light BRDF F3'e kadar test edilmiyor). **Plan F8 Task 8:** clustered = 16 x 9 x 24 cells, ≤ 1024 lights in a scene, `r.Lighting.Clustered`, on from LightingQuality 2; below it and in reference mode forward with at most 64 lights per object. T0: FALLBACK "forward, 8 lights: no storage buffers" (row "clustered lighting") |
| IBL (image based lighting) | ON (önceden hesaplanmış, CPU/offline prefilter) | ON (GPU prefilter compute) | ON | **ölçüldü, ON:** CPU-prefilter RGBA16_FLOAT cube + irradiance + BRDF LUT FL10_0'da örneklendi (pbr-spheres T0); caps: RGBA16_FLOAT `filter` = true |
| EXT_lights_image_based | ON (the scene's light: specular cube with its own mips, 9 irradiance coefficients) | ON (same) | ON (same) | **plan F8 Task 9 (2026-12-27):** no GPU prefilter, so the same on every tier; `ibl.asset.EnvironmentTest` on vulkan, d3d11, d3d12 and D3D11 FL10_0 against probes of `scripts/f08_ibl_model.py`. OFF with `r.IBL.AssetLight` = 0, in reference mode and when the scene has no usable light |
| Shadow map (CSM / spot / point) | ON (azaltılmış cascade) | ON | ON | caps: D32_FLOAT `depth` = true; shadow render F2'de ölçülmedi |
| TAA | FALLBACK "FXAA: T0 budget, no motion vector pass" | ON | ON | **Plan F8 Task 5:** TAA is a pixel pass and needs no compute; T0 goes without it by choice, because the motion vectors draw the moving geometry a second time (budget K-E). FXAA is one pixel pass over the output; goldens `fxaa.*` on D3D11 FL10_0 |
| Bloom (`r.Bloom.Quality`) | ON, at most quality 1 (3 levels) | ON (3, 5 or 6 levels) | ON | **Plan F8 Task 6:** pixel passes; goldens `bloom.*`, FL10_0 included |
| Screen percentage (`r.ScreenPercentage`, 25..200) | ON, bilinear | ON, Catmull-Rom (`r.Upscale.Filter`) | ON | **Plan F8 Task 3:** goldens `sp.*`, FL10_0 included |
| Ambient occlusion from depth (`r.AO.Mode` = SSAO) | FALLBACK "glTF occlusion only: T0 budget, no depth prepass" | ON | ON | **Plan F8 Task 10:** pixel passes; left out at T0 because the depth pass draws the scene a second time; goldens `ssao.*` |
| Diffuse environment light from SH (`r.IBL.DiffuseMode` = SH) | ON | ON | ON | **Plan F8 Task 9:** nine coefficients in the frame constants; goldens `ibl.sh.*`, FL10_0 included |
| Upscaler'lar | FSR1 (spatial, sadece pixel shader) | FSR1; DLSS / FSR / XeSS, SDK and device permitting (§9) | DLSS / FSR / XeSS / MetalFX (bkz. §9) | **Plan F9:** `docs/upscalers.md` says what runs where and the reason elsewhere; goldens `fsr1.*`, FL10_0 included. FSR2 / FSR 3 has no official D3D11 version |
| Ray tracing extras (yansıma/gölge) | OFF | OFF | ON (T2+RT) | caps: `rayTracing` = false (D3D11) |

**Yürütülebilir biçim (plan F5 Task 3):** bu tablonun çalışan hâli `engine/renderer/CapabilityTable.cpp`'deki `constexpr kRows[]` dizisidir (her satır bir row id ile başlar, satır başına bir id; tier başına durum + detay, gereken caps, anahtar cvar ve kapalı değerinin metni, asset kullanım yüklemi, hesaplanan detay). Resolver (`resolveCapabilities`, `Renderer::capabilityTable`, `SceneInfo::features`) her satırı ON / FALLBACK(yöntem) / OFF(neden) olarak, cvar'ı ve asset'in onu kullanıp kullanmadığıyla verir; `tests/unit/renderer/test_capabilities.cpp` her (satır, tier) için beklentiyi kontrol eder. Tablo ile kod ayrışırsa kod (ve testi) geçerlidir; bu tablo her faz güncellenir.

**D3D12 measured as T2 (plan F7 Task 5, 2026-12-22):** on D3D12 (RTX 3070 Ti FL 12_2, `docs/caps/d3d12-hw.json`; WARP) every row has the state of the Vulkan T2 row (`test_capabilities`), and the f02..f06 goldens rendered with it pass; the T2+RT rows stay unmeasured.

Not: T0 tablosunun **gerçek** değerleri Faz 2'de D3D11 FL10_0 üzerinde ölçülerek doğrulanır; tablo varsayım değil, test sonucu olur.

**F2 ölçümü (plan F2 Task 7, 2026-11-28):** son sütun D3D11 FL10_0'da ölçülen değerlerdir: `docs/caps/d3d11-fl10_0-hw.json` (RTX 3070 Ti), `docs/caps/d3d11-fl10_0-warp.json` (WARP), karşılaştırma için `d3d11-fl11_1-hw.json` ve `vulkan-hw.json` (`headless --dump-caps`); testler `unit.rhi.d3d11-fl10_0` / `unit.rhi.d3d11-warp-fl10_0` (suite `rhi.t0`). **Önemli:** bu FL10_0 değerleri bir RTX 3070 Ti ve WARP üzerinde feature level'ı 10_0'a kısıtlanmış (`D3D11CreateDevice`) cihazın API limitleri ve sürücünün o seviyede raporladığı format/özellik desteğidir, **gerçek FL10 donanımı değildir** (gerçek FL10 GPU'su bu makinede yok). Limitler: 2D/cube 8192, 8 render target, 16 vertex attribute, 64 KiB cbuffer, stage başına 14 cbuffer / 128 texture / 16 sampler, storage (UAV) 0. "F2'de ölçülmedi" yazan satırlar varsayım olarak kalır; GLES 3.0 ve WebGL2 sütunları F10/F11'e kadar varsayımdır.

## 7. glTF kapsamı

### 7.1 Core glTF 2.0 (hepsi zorunlu)
`.glb` + `.gltf` (embedded/external/data-URI buffer), tüm accessor tipleri + normalized + sparse accessor, tüm primitive mode'ları (POINTS, LINES, LINE_LOOP, LINE_STRIP, TRIANGLES, TRIANGLE_STRIP, TRIANGLE_FAN — desteklemeyen API'de index'e dönüştürme), çoklu UV set, vertex color, tangent üretimi (MikkTSpace, yoksa), sampler (wrap/filter/mipmap), PNG/JPEG, node hiyerarşisi (TRS + matrix), çoklu scene, perspektif + ortografik kamera, skin (inverse bind matrices, çoklu skin), morph targets (POSITION/NORMAL/TANGENT + ek attribute'lar), animasyon (translation/rotation/scale/weights; LINEAR/STEP/CUBICSPLINE), material: metal-roughness, normal/occlusion/emissive, alphaMode (OPAQUE/MASK/BLEND) + alphaCutoff, doubleSided, default material, sınırsız-boyut uyarıları.

### 7.2 Extension'lar (F0'da registry'den doğrulandı: `docs/gltf-extensions.md`, KhronosGroup/glTF @ `da88a3b`; kapsam kararı 2026-11-27)
Kural: **registry'de Ratified olan her KHR extension kapsamdadır** ("glTF standartlarının hepsi"). Release Candidate olanlar da uygulanır, statüsü değişirse güncellenir.

Render / yükleme (F3–F6):
`KHR_draco_mesh_compression`, `KHR_lights_punctual`, `KHR_materials_anisotropy`, `KHR_materials_clearcoat`, `KHR_materials_diffuse_transmission` (RC), `KHR_materials_dispersion`, `KHR_materials_emissive_strength`, `KHR_materials_ior`, `KHR_materials_iridescence`, `KHR_materials_retroreflection`, `KHR_materials_sheen`, `KHR_materials_specular`, `KHR_materials_transmission`, `KHR_materials_unlit`, `KHR_materials_variants`, `KHR_materials_volume`, `KHR_mesh_quantization`, `KHR_texture_basisu`, `KHR_texture_transform`, `KHR_animation_pointer`, `KHR_node_visibility`, `KHR_xmp_json_ld` (metadata, render etkisi yok).

Ayrı render yolu (yeni faz **F6b**): `KHR_gaussian_splatting` — splat sıralama + blend pass; T0'da FALLBACK (CPU sıralama, azaltılmış splat sayısı), T1/T2'de compute sıralama.
**F6b (checked 2026-12-22, registry @ `da88a3b`):** the splat compression extensions are not ratified and stay out of scope: `KHR_gaussian_splatting_compression_spz_2` (PR #2531), L-GSC (#2551) and EGSC (#2605) are open pull requests. A file that requires one is refused with exit 2, one that uses it gives a warning; a splat primitive whose data exists only in compressed form is skipped with a warning.

Etkileşim / runtime (yeni faz **F16**, render çekirdeğinden sonra): `KHR_interactivity` (behavior graph yürütücüsü), `KHR_node_hoverability`, `KHR_node_selectability`. Renderer bunları facade üzerinden host uygulamaya açar (picking/hover olayları, graph tick); F16'ya kadar yükleyici bunları parse edip saklar, `extensionsRequired` içindeyse "F16'da desteklenecek" hatası verir.

EXT / multi-vendor: `EXT_meshopt_compression` (+ registry'ye girdiğinde `KHR_meshopt_compression`, aynı decoder), `EXT_mesh_gpu_instancing`, `EXT_texture_webp`, `EXT_lights_image_based` (opsiyonel). `EXT_texture_avif` registry'de yok → kapsamdan çıkarıldı.

**Re-phased by plan F6 (plan owner decisions 2026-12-04):** `EXT_mesh_gpu_instancing` renders in F6 as per-instance draws at every tier (one draw item per instance, a documented FALLBACK "per-instance draws: instanced draw from F8", §6.2); hardware instancing belongs to F8 with the K-E high-fps work (done in plan F8 Task 7: ON at T1 / T2, §6.2). `EXT_lights_image_based` (optional, only `EnvironmentTest` uses it) moves to F8 with the IBL work (done in plan F8 Task 9: ON at every tier, `r.IBL.AssetLight`; how its texels and coefficients are read, and the known limit of the sample, is in `docs/gltf-extensions.md`). Every other extension of the F3–F6 list renders from F6 on.

**Re-phased by plan F16:** `KHR_interactivity`, `KHR_node_hoverability`, `KHR_node_selectability`: Ratified, implemented in F16; files that list them in `extensionsRequired` load.

Registry'de olmayan / taslak extension: `extensionsRequired` içindeyse anlamlı hata, `extensionsUsed` içindeyse uyarı + yok sayma.

### 7.3 Kabul kriteri ("tam kapsam" tanımı)
1. **Khronos glTF-Validator**: her test asset'i sıfır error ile valid → yükleyici bunları hatasız yükler; validator'ın reddettiği asset'leri yükleyici de anlamlı hatayla reddeder.
2. **Khronos glTF-Sample-Assets** setinin tamamı render edilir; her asset için **Khronos glTF-Sample-Viewer** (referans renderer) ile üretilen referans görüntüye karşı FLIP diff < eşik (eşik asset başına ayarlanabilir, gerekçeli).
3. Her extension için en az bir hedefli sample asset golden testi (ör. `ClearCoatTest`, `TransmissionTest`, `IridescenceLamp`, `AnimationPointerUVs` …).
4. Desteklenmeyen kombinasyon → OFF(neden) veya FALLBACK, asla sessiz yanlış render.

## 8. Settings sistemi (Unreal benzeri)

- **CVar** kayıt sistemi: `r.Shadow.Quality`, `r.Transmission.Enable`, `r.Upscaler.Mode`, `r.Upscaler.Quality`, `r.TAA.Enable`, `r.IBL.Resolution`, `r.Material.Clearcoat` … (her opsiyonel glTF extension + her render özelliği bir cvar).
  **Per-extension cvars (plan F6, implemented):** `r.Material.Clearcoat`, `.Sheen`, `.Specular`, `.Iridescence`, `.Anisotropy`, `.Retroreflection`, `.Ior`, `.EmissiveStrength`, `.Unlit`, `.Volume`, `.Dispersion`, `.DiffuseTransmission` and `r.Transmission.Enable`: bool, default 1, `RequiresPipelineRebuild`, no scalability group. 0 clears the extension's bit (Sample-Viewer's `enabledExtensions`); the resolver row is then OFF "<cvar> = 0"; a feature group whose bits are all off is dropped from the permutation key; reference mode never forces them. An animation pointer to a disabled extension's property still evaluates, its pixels are those of the extension off. `r.IBL.SheenAlbedoLut` (default 1, `RequiresPipelineRebuild`, forced to 0 by reference mode: Sample-Viewer 1.1.0 never uploads `lut_sheen_E.png`; plan owner decision 2026-12-05). The viewer's Material tab edits them (Console source).
- CVar özellikleri: tip (bool/int/float/string/enum), varsayılan, min/max, açıklama, flag'ler (`ReadOnly`, `RequiresRestart`, `RequiresPipelineRebuild`, `Cheat`), değiştirilme kaynağı (öncelik sırası: Default < Scalability < Project ini (`Config/Default*.ini`) < Platform ini (`Config/<Platform>/`) < User ini < CommandLine < Code < Console). Console en yüksek, Unreal'daki gibi (kullanıcının runtime'da yazdığı değeri kod ezemez; karar 2026-11-27; Project/Platform sırası 2026-12-02'de Unreal'daki gibi düzeltildi: platform ini proje varsayılanını ezer).
- **Scalability grupları** (F5 Task 2: yedi grup) `sg.ShadowQuality`, `sg.LightingQuality` (K-F), `sg.PostProcessQuality`, `sg.TextureQuality`, `sg.EffectsQuality`, `sg.AntiAliasingQuality`, `sg.ResolutionQuality` — her grup 0..4 (Low/Medium/High/Epic/Cinematic); her seviye bir cvar seti (`Config/DefaultScalability.ini` `[<Group>@<N>]` satırları, build'de gömülü; `CVarSource::Scalability` ile uygulanır, tek bir cvar'ın daha yüksek kaynaktan değeri kazanır). Seviye 3 = her cvar'ın kayıtlı varsayılanı. **Plan F8 (D1):** F8's effects are on at level 3 and by default, so a default render differs from one before F8. The older goldens and tests keep their bytes with the six pins of `tests/golden/f08/pins.json`; reference mode forces the same values. The levels: `docs/scalability.md`. Durum tablosu (henüz uygulanmamış cvar'lar son adlarıyla kayıtlı, görüntüyü değiştirmez; resolver OFF(neden) / FALLBACK(yöntem) gösterir):

  | Grup | Cvar'lar | Durum |
  |---|---|---|
  | ShadowQuality | `r.Shadow.Enable`, `CascadeCount`, `MapResolution`, `Filter` (Hard / PCF), `PointLights`, `Distance` | uygulandı (F3) |
  | ShadowQuality | `r.Shadow.MaxPointLights` (varsayılan 10), `r.Shadow.Cache` | uygulandı (F5 Task 5) |
  | LightingQuality | `r.Lighting.MaxLights`, `r.Lighting.Specular`, `r.IBL.Resolution`, `r.IBL.SpecularSamples` | uygulandı (F3) |
  | LightingQuality | `r.Lighting.Clustered` | F8 Task 8'den beri etkili: T1 / T2 ON "16 x 9 x 24 clusters, <= 1024 lights", T0 FALLBACK "forward, 8 lights: no storage buffers"; `r.Lighting.MaxLights` o zaman cluster başına sınırdır; seviye 2..4'te ve varsayılan olarak açık |
  | LightingQuality | `r.IBL.DiffuseMode` (IrradianceMap \| SH) | uygulandı (SH: F8 Task 9, tüm tier'larda ON "spherical harmonics, 9 coefficients"; seviye 0 ve 1) |
  | LightingQuality | `r.AO.Mode` (Material \| SSAO) | Material (glTF occlusion) uygulandı; SSAO uygulandı (F8 Task 10, T1 / T2; T0 = FALLBACK "glTF occlusion only: T0 budget, no depth prepass"); seviye 3 ve 4'te ve varsayılan olarak açık |
  | EffectsQuality | `r.Transmission.Quality` (0..3) | uygulandı (F6 Task 7; table below) |
  | EffectsQuality | `r.Splat.MaxSplats` (1..4194304), `r.Splat.SHDegree` (0..3) | uygulandı (F6b Task 4; table below) |
  | PostProcessQuality | `r.Bloom.Quality` (0..3) | uygulandı (F8 Task 6; T0: en çok 1) |
  | AntiAliasingQuality | `r.TAA.Enable` | uygulandı (F8 Task 5; T0 = FXAA) |
  | ResolutionQuality | `r.ScreenPercentage` (25..200, varsayılan 100) | uygulandı (F8 Task 3; with an upscaler it has no effect, F9) |
  | TextureQuality | `r.Texture.MaxAnisotropy` (1..16) | uygulandı (F6 Task 2): sampler anisotropy for glTF samplers with a `*_MIPMAP_LINEAR` minification and a non-NEAREST magnification filter (Sample-Viewer rule), capped by `DeviceCaps::maxSamplerAnisotropy`; read when a scene is instantiated (a pending value shows in the resolver detail); reference mode forces 16 |

  `r.Transmission.Quality` (plan F6 Task 7; rows 0..4 of `[EffectsQuality@N]` are 0, 1, 2, 3, 3; read every frame, so a scalability change never rebuilds a scene):

  | Level | Transmission target |
  |---|---|
  | 0 | 512² RGBA8, mip 0 only, approximate 4-tap blur in the shader (the T0 method) |
  | 1 | 512² RGBA8 + mips, environment + opaque draws |
  | 2 | 1024² RGBA8 + mips, environment + opaque draws |
  | 3 (default) | 1024² RGBA8 + mips, environment + opaque + blend draws (= Sample-Viewer 1.1.0) |

  Reference mode forces 3. T0 always uses the single-level 1024² copy with the approximate blur (FALLBACK, §6.2). A scene without a transmissive draw allocates no target.

  Gaussian splatting cvars (plan F6b; the viewer's Splats tab edits the first three at the Console source):

  | Cvar | Default | Meaning |
  |---|---|---|
  | `r.Splat.Enable` | 1 | 0 = the extension's point-cloud fallback (`RequiresPipelineRebuild`, no group) |
  | `r.Splat.MaxSplats` | 4194304 | splats drawn per scene, read every frame; `[EffectsQuality@0..4]` 262144 / 524288 / 1048576 / 4194304 / 4194304; reference mode forces 4194304 |
  | `r.Splat.SHDegree` | 3 | highest evaluated SH degree, read every frame; `[EffectsQuality@0..4]` 1 / 2 / 3 / 3 / 3; reference mode forces 3 |
  | `r.Splat.T0MaxSplats` | 65536 | the T0 budget (the smaller of this and `r.Splat.MaxSplats`), no group |
  | `r.Splat.ForceCpu` | 0 | 1 = the CPU sort on T1 / T2 (tests, diagnosis), no group |
  | `r.Transmission.Splats` | 1 | splats are visible through transmissive surfaces (F8 Task 11), read every frame, no group; reference mode forces 0 |
  | `r.Asset.MaxSplats` | 4194304 | loader cap per splat primitive: the first N, with a warning |

  `r.Shadow.Filter=PCSS` F3 uyarısı + PCF olarak kalır (hiçbir satır kullanmaz; hiçbir faza atanmadı: `docs/worklist.md`, "Standing notes"). `r.Upscaler.Mode` / `r.Upscaler.Quality` grupsuz, etkili (F9). `RequiresRestart`: `r.RHI.PreferredBackend`; `RequiresPipelineRebuild`: `r.Deform.ForceCpu`, `r.Skin.T0MaxJoints`, `r.Morph.T0MaxTargets`, the 13 per-extension cvars above (`r.Material.*`, `r.Transmission.Enable`), `r.IBL.SheenAlbedoLut`, `r.Splat.Enable`.
- **ini katmanları** (F5 Task 2, `Settings::loadConfig`): `Config/Default*.ini` = ProjectIni (`DefaultEngine.ini`, `DefaultScalability.ini`), `Config/<Platform>/<Platform>*.ini` = PlatformIni (bu makinede `Config/Windows/WindowsEngine.ini`; bir `WindowsScalability.ini` scalability satırlarını anahtar anahtar ezer), kullanıcı `<userDir>/Engine.ini` = UserIni (viewer'da `Saved/Config/Engine.ini`; `Settings::saveUserConfig` yazar). `[SystemSettings]` altındaki `name=value` satırları cvar set'leridir; henüz kayıtlı olmayan bir cvar ertelenir ve kaydolunca uygulanır (`CVarRegistry::setOrDefer`). Headless ve testler ini'yi yalnız açık yol ile yükler (`--config-dir` / `--user-dir` / `--ini`); varsayılan olarak `Config/` ve `Saved/Config/` yükleyen tek host etkileşimli viewer'dır.
- **Runtime değişim**: cvar değişince capability resolver tekrar çalışır; gereken permutation'lar yüklenir/derlenir (Web/GLES) veya pack'ten alınır; `RequiresRestart` olanlar bir sonraki açılışta.
- **Otomatik preset**: ilk açılışta DeviceCaps + basit GPU benchmark → önerilen scalability seviyesi (Unreal'ın "auto detect" karşılığı).
- Debug UI (ImGui): cvar konsolu, scalability slider'ları, capability tablosu (özellik × durum × neden).

## 9. Upscaler'lar

Ortak arayüz: `IUpscaler` (girdi: renk, depth, motion vector, exposure, jitter, reactive mask; çıktı: hedef çözünürlük). Renderer zaten TAA için jitter + motion vector üretir → tüm temporal upscaler'lar aynı girdiyi kullanır. Seçim: `r.Upscaler.Mode = None|FSR1|FSR|DLSS|XeSS|MetalFX|Auto`.

**Destek matrisi (web araştırması 2026-11-27; her upscaler fazının başında resmi SDK dokümanından tekrar doğrulanır).** Corrected by F9 with FSR SDK 2.4.0, DLSS 310.9.16 and XeSS SDK 3.0.2; what each cell says at run time: `docs/upscalers.md`.

| Upscaler | D3D12 | D3D11 | Vulkan | Metal | GLES/WebGL2 | WebGPU | Donanım | Bu makinede çalışır mı |
|---|---|---|---|---|---|---|---|---|
| **DLSS** (NGX, without Streamline) | ✔ | ✔ | ✔ (NGX, F9'da doğrulandı) | ✘ | ✘ | ✘ | NVIDIA RTX 20+; MFG sadece RTX 50 | ✔ SR (RTX 3070 Ti); FG/MFG ✘ |
| **FSR** (AMD FSR SDK 2.4.0; analytic FSR 3.1.6 by default, FSR 4 ML) | ✔ | ✘ (resmi SDK'da yok) | ✔ (SDK 2.4 ile; checked on NVIDIA only, with the analytic version) | ✘ | ✘ | ✘ | ML upscale: AMD RX 6000+/Ryzen APU; analitik FSR 3.x: tüm vendor'lar | analitik ✔; ML ✘ |
| **FSR 1 / FSR 2 açık kaynak shader portu** (MIT) | — | ✔ | — | ✔ | FSR1 ✔ | ✔ (FSR1; FSR2 compute port) | tüm vendor'lar | ✔ |
| **XeSS-SR** (XeSS SDK 3.0.2) | ✔ | ✘ here: the SDK has it only for Intel Arc GPUs, not implemented (plan F9) | ✔ (SR only) | ✘ | ✘ | ✘ | Intel Arc (XMX) veya SM6.4 DP4a GPU | ✔ SR (DP4a) |
| **XeSS-FG / XeLL** | ✔ | ✘ (doğrulanacak) | ✘ | ✘ | ✘ | ✘ | SM6.4+ | ✔ (D3D12) |
| **MetalFX** (spatial + temporal) | — | — | — | ✔ | — | — | Apple Silicon / A-serisi | ✘ (Mac yok, K2). CI (F13): spatial PASS (paravirtual, CI); temporal COMPILED, runtime NOT VERIFIED |

**Ratios (F9):** `r.Upscaler.Quality` sets output / render size per axis: UltraPerformance 3.0, Performance 2.0, Balanced 1.7, Quality 1.5, UltraQuality 1.3, Native 1.0. The names of XeSS are one step off; the ratio counts. FSR1 has neither 3.0 nor 1.0, DLSS no 1.3.

Kurallar:
- SDK yoksa / donanım desteklemiyorsa → capability OFF(neden), `Auto` modu sıradaki uygun upscaler'a düşer (öncelik: DLSS > XeSS(XMX) > FSR-ML > FSR analitik > XeSS(DP4a) > FSR1 > None; builder ayarlayabilir).
- Frame generation (DLSS-FG, FSR-FG, XeSS-FG): upscaling'den **sonraki** opsiyonel faz (swapchain entegrasyonu ayrı iş).

## 10. Doğrulama altyapısı (her fazın kalite kapısı)

- `apps/headless`: pencere olmadan, belirtilen backend'de, belirtilen asset + kamera + cvar setiyle render → PNG.
- `tools/golden`: referans görüntüyle **NVIDIA FLIP** (veya PSNR/SSIM) diff; HTML/MD rapor; eşik aşılırsa non-zero exit.
- Referanslar: (a) Khronos glTF-Sample-Viewer çıktısı (doğruluk referansı), (b) bizim D3D12 çıktımız (backend'ler arası tutarlılık referansı).
- **Consistency rule (plan F7 Task 5, `run_golden.py --mirror d3d12`):** each f02..f06 case with a Vulkan and a D3D11 twin also renders on D3D12: mean FLIP against the case's reference at most the larger twin threshold, against our D3D11 render ≤ 0.01, against our Vulkan render ≤ 0.02 (Vulkan's texture filtering differs from D3D's on this GPU), and the sha256 of each D3D12 render equals `tests/golden/f07/render_hashes.<phase>.txt`. A pair may have a larger bound only in `tests/golden/f07/mirror.json` `overrides`, only when the case's own Vulkan-vs-D3D11 mean FLIP is over it too (at most that value + 0.002), with the measured cause as `thresholdReason`. T0 cases (feature level 10_0) have no D3D12 twin.
- Backend validation layer'ları test modunda zorunlu açık: D3D12 debug layer + GPU-based validation, D3D11 debug, Vulkan validation layers (sync validation dahil), WebGPU error scope'ları. **Validation hatası = test başarısız.**
- CI: GitHub Actions (repo push'u kullanıcı onayıyla): Windows (build + D3D11 WARP / D3D12 WARP headless — GPU'suz runner'da), Linux (Vulkan lavapipe/SwiftShader), macOS (Metal: build, unit testler ve golden'lar paravirtual cihazda; iOS: build + simülatör; K2), Android (build), Web (build + opsiyonel headless Chrome WebGPU). Gerçek GPU testleri bu makinede yerel çalışır.

## 11. Fazlar

Her faz: **hedef → çıktılar → kapı (gate)**. Kapı geçilmeden sonraki faza geçilmez.

| Faz | Hedef | Kapı (reviewer kendisi çalıştırır) |
|---|---|---|
| **F0 — İskelet & doğrulama altyapısı** | git init, CMake preset'leri, core (log/assert/cvar çekirdeği), `headless` + `golden` araçları, glTF-Sample-Assets + Sample-Viewer referans görüntüleri, extension listesinin registry'den kesinleşmesi, worklist dosyası | build green; golden aracı bilinen iki PNG'yi doğru karşılaştırıyor; extension listesi registry linkiyle commit |
| **F1 — Shader hattı spike** (§5.4) | HLSL → 6 hedef; tek PBR shader | 6 hedefe derleme başarılı; MSL `xcrun metal` CI'da (K2 notu ile) |
| **F2 — RHI çekirdek: Vulkan + D3D11 + pencereli viewer** | RHI arayüzü, iki backend, swapchain, `apps/viewer` penceresi (K-G), buffer/texture/pipeline/bind group, üçgen → textured mesh; DeviceCaps; D3D11 FL10_0 ölçümü | headless üçgen + textured cube iki backend'de FLIP < eşik; validation temiz; T0 kapasite tablosu ölçülmüş |
| **F3 — glTF yükleyici + core PBR** | fastgltf, core glTF tam (§7.1), MikkTSpace, KTX2/Basis, Draco, meshopt, quantization; metal-roughness PBR + IBL + punctual lights + shadow | glTF-Sample-Assets core alt kümesi Vulkan+D3D11'de referansa karşı geçer |
| **F4 — Animasyon** | skin, morph, animasyon (3 interpolasyon), KHR_animation_pointer, T0 fallback'leri | animasyonlu sample asset'ler belirli zaman damgalarında golden geçer |
| **F5 — Capability resolver + permutation sistemi + settings** | §6 resolver, permutation key, `.shaderpack`, CVar/scalability/ini (§8), ImGui debug UI | resolver unit testleri; cvar değişimi → doğru permutation (test); tablo debug UI'da |
| **F6 — Material extension'ları** | §7.2'deki tüm KHR_materials_*, texture_transform, variants, transmission pass | her extension golden testi geçer (Vulkan + D3D11) |
| **F7 — D3D12 backend** | D3D12 (birincil Windows) | tüm golden setin D3D12'de geçmesi; D3D12 = backend-tutarlılık referansı |
| **F8 — Frame graph + TAA + post** | frame graph, TAA (jitter + motion vector), tonemap, bloom; also hardware instancing, clustered lighting, SSAO, SH irradiance, `EXT_lights_image_based`, splats through transmission, `viewer --compare` (plan F8) | TAA golden (deterministik jitter) |
| **F9 — Upscaler'lar (Windows)** | IUpscaler, FSR1 portu, FSR SDK (D3D12/Vulkan), DLSS (D3D11/12/VK), XeSS (D3D12/VK; D3D11 = OFF(neden)) | her biri bu makinede çalışır + görüntü sanity (eşik gevşek); desteklenmeyen combo OFF(neden) |
| **F10 — Web: WebGPU + WebGL2** | emsdk kurulumu, WebGPU backend, GLES/WebGL2 backend, browser viewer | headless Chrome WebGPU golden; WebGL2 T0 golden |
| **F11 — Android: Vulkan + GLES3** | NDK, NativeActivity, ASTC/ETC2, emulator; MSAA in the RHI (`sampleCount`, resolve), first user: the transmission target (Sample-Viewer renders it with 4x; plan F8 D4) | emülatörde golden (K3 notu) |
| **F12 — Linux** | X11/Wayland surface | Vulkan golden (lavapipe CI + yerel WSL opsiyonel) |
| **F13 — Metal (macOS + iOS)** | Metal backend, MetalFX | derleme + MSL doğrulama; unit testler ve golden'lar runner'ın paravirtual cihazında (K2, D1 = A). Apple donanımı = DOĞRULANMADI |
| **F14 — Frame generation + RT extras (opsiyonel)** | DLSS-FG / FSR-FG / XeSS-FG, DXR/VK RT yansıma-gölge | bu makinede çalışan alt küme |
| **F6b — Gaussian splatting** | `KHR_gaussian_splatting` (§7.2) | splat sample asset golden (Vulkan + D3D11) |
| **F16 — Etkileşim** | `KHR_interactivity`, `KHR_node_hoverability`, `KHR_node_selectability` + facade olay API'si | Khronos interactivity test asset'leri; picking/hover unit testleri |
| **F17 — Ses (isteğe bağlı kütüphane)** | aygıtlar, çalma, mikser, efektler, 3B ses, offline render, mikrofon; Windows çekirdeği, sonra Linux / Apple / Web / Android | hesaplanmış referans sinyallere karşı offline testler; null aygıt; gerçek donanım kullanıcı listesiyle |
| **F15 — Gerçek Mac doğrulaması (ertelenmiş)** | kiralık Mac / kullanıcı Mac edinirse | Metal golden seti |

Fazlar arası bağımlılık: F0 → F1 → F2 → F3 → {F4, F5} → F6 → F7 → F8 → F9; F10/F11/F12 F6 sonrasında paralel yürüyebilir; F13 F7 sonrası herhangi bir zaman. F17 çekirdeği hemen başlayabilir; platform kısımları F10–F13'ü bekler.

## 12. İş akışı (Opus 5.5 uygular, Fable 5.2 kontrol eder)

- Her faz `superpowers:writing-plans` ile ayrı bir **uygulama planına** (task listesi) dönüşür: `docs/superpowers/plans/YYYY-MM-DD-fNN-<konu>.md`.
- Her faz bir **Workflow** (veya Agent zinciri) olarak koşar, ~10 agent sınırı içinde:
  1. **Implementer** (Agent, `model: opus`) — plan task'larını uygular, testleri yazar, build'i yeşile getirir, commit eder.
  2. **Reviewer** (Agent, `model: fable`) — implementer'ın özetini **değil**, kodu (diff) ve artefaktları alır; kapıyı **kendisi çalıştırır**: build, headless render, golden diff, validation log. Çıktı: PASS / FAIL + bulgu listesi (dosya:satır).
  3. FAIL → bulgular implementer'a geri (en fazla N tur; sonra kullanıcıya eskalasyon).
  4. PASS → faz raporu + worklist güncellemesi + kullanıcıya özet.
- **Worklist** (`docs/worklist.md`): her task satırı: `fNN.tMM | durum (TODO/WIP/DONE/BLOCKED) | kanıt (commit, test adı, golden rapor yolu) | not`. BLOCKED satırı somut kanıt içerir (ör. "Mac yok, K2").
- Her faz başlamadan önce kullanıcıya tahmini maliyet/agent sayısı söylenir ve onay alınır.
- Reviewer "doğrulanmadı" ile "geçti"yi ayırır; Metal/iOS ve fiziksel Android için her raporda K2/K3 notu tekrar edilir.

## 13. Riskler

| Risk | Etki | Azaltma |
|---|---|---|
| Shader çapraz derleme (HLSL→MSL/WGSL/GLSL ES) özellik kayıpları | Fazları bloklar | F1 spike; sorunlu yapılar için shader yazım kuralları dokümanı |
| T0 kısıtları (compute yok, storage buffer yok) birçok özelliği zorlar | Fallback işi büyür | F2'de ölçüm; §6.2 fallback'leri belgelenmiş |
| Metal hiç çalıştırılamıyor | Apple'da hatalar geç bulunur | Erken CI derlemesi; F15 ertelenmiş doğrulama |
| Upscaler SDK lisans / API değişimi | Entegrasyon kırılır | SDK'lar opsiyonel CMake bağımlılığı; faz başında doküman tekrar doğrulanır |
| Permutation patlaması | Derleme süresi / boyut | Asset-güdümlü key; offline pack; cache |
| Kapsam büyüklüğü (6+ backend × tam glTF) | Süre | Faz kapıları; her faz bağımsız değer üretir |

## 14. Builder check sonrası kararlar (tasarımcının kararı — kullanıcı itiraz edebilir)

- **K-A Permutation modeli (§5.4/§6 çelişkisinin çözümü):** Runtime'da cross-compiler YOK. Tier başına **uber-shader** + kaba **feature-group** permutation'ları (ör. `base`, `+clearcoat/sheen/specular grubu`, `+transmission/volume grubu`, `+skin`, `+morph` … hedef ≤ 64 varyant/backend). Grup içindeki ince özellikler: Vulkan'da specialization constant, Metal'de function constant, D3D/GLES/WebGPU'da uniform-tabanlı dinamik branch. Tamamı offline `.shaderpack` içinde → herhangi bir runtime asset karşılanır. §8'deki "Web/GLES'te derlenir" ifadesi = sadece driver-level program link/pipeline oluşturma.
- **K-B Referans görüntüler:** "Reference mode" (`r.ReferenceMode=1`): Khronos glTF-Sample-Viewer ile aynı BRDF, IBL prefilter + LUT, Khronos PBR Neutral tonemap, aynı environment map, kamera ve exposure; shadow/TAA/bloom kapalı. Sample-Viewer referansları F0'da headless Chrome ile bir kez üretilip `tests/golden/ref/` altına commit edilir. Normal mod (shadow, post, upscaler) serbesttir; kendi D3D12 golden'larına karşı test edilir.
- **K-C Fallback kabulü:** T2 ve T1: reference mode'da Sample-Viewer'a karşı sıkı eşik. T0 FALLBACK: (a) kendi golden'ına karşı sıkı eşik (regresyon) + (b) Sample-Viewer'a karşı gevşek, gerekçeli eşik (sanity). "Tam glTF kapsamı" T1 ve T2'nin tamamında zorunlu; T0'da her özellik ON veya belgelenmiş FALLBACK olmalı, OFF sadece §6.2'de listelenenler.

- **K-D Kütüphane şekli (kullanıcı: "ileride başka bir uygulamayla birleşecek, önce stabil olmalı"):** Renderer bir kütüphanedir (`engine` static/shared lib); `apps/viewer` ve `apps/headless` onu sadece **public facade** üzerinden kullanır (`include/engine/*.h`: `Renderer`, `Scene`, `AssetHandle`, `Settings`, `Camera`). İç modüller serbestçe değişir; facade F7'de 1.0.0 olarak donduruldu (`include/engine/Version.h`; semver yalnızca kaynak uyumluluğunu kapsar, ABI'yi değil: satır silinir / değişirse MAJOR, yalnızca eklenirse MINOR; host bilinmeyen enumerator'ları ele almak zorundadır; değişiklik = changelog + `docs/facade-api.txt` snapshot'ı, `scripts/facade_api.py --check`). RHI pipeline / bind-group / komut tipleri public değildir (`engine/rhi/RhiTypes.h`). Threading kontratı: tek "render thread" sahibi; asset yükleme job system'de asenkron, sonuç handle ile. Facade'a host-uygulama entegrasyonu için harici surface/native window handle verme ve harici device paylaşımı (opsiyonel) eklenir.
- **K-E Performans hedefleri (kullanıcı: "tüm cihazlarda yüksek fps"; sayılar tasarımcının önerisi):**
  - Masaüstü: orta sınıf GPU (RTX 3060 / RX 6600 sınıfı) 1440p `High` preset'te ≥ 60 fps, bu makinede (RTX 3070 Ti) ≥ 120 fps hedef; `Low` preset entegre GPU'da 1080p ≥ 60 fps.
  - Mobil: orta sınıf Android (Vulkan 1.1, Adreno 6xx / Mali-G7x sınıfı) `Medium` preset'te ≥ 60 fps; T0 (GLES 3.0) `Low` preset ≥ 30 fps.
  - Web: WebGPU `Medium` ≥ 60 fps (masaüstü tarayıcı).
  - Referans sahne: Sponza + 10 karakter (skin) + 64 punctual light + 1 directional (CSM). Her fazdan sonra headless frame-time ölçümü (`apps/headless --bench`) worklist'e yazılır; %10'dan büyük regresyon = kapı FAIL. The published `High` numbers (F5, F6) were measured at 100 % of the pixels and before the F8 effects; `ResolutionQuality` 2 is 87 % and works since F8. The gate value is measured with `r.ScreenPercentage` = 100, 87 % is recorded next to it (plan F8 D3).
  - Varsayılan limitler (değiştirilebilir cvar): T0 ≤ 64 joint/skin, ≤ 8 aktif morph target, ≤ 8 ışık/obje (forward); T1/T2 clustered ≤ 1024 ışık.
- **K-F Işık kalite seviyeleri (kullanıcı: "kesinlikle olsun"):** Ayrı scalability grubu `sg.LightingQuality` (0..4) + mevcut `sg.ShadowQuality`. Kapsadığı cvar'lar: `r.Lighting.MaxLights`, `r.Lighting.Clustered`, `r.Lighting.Specular` (punctual specular aç/kapa), `r.IBL.Resolution`, `r.IBL.SpecularSamples`, `r.IBL.DiffuseMode` (SH / irradiance map), `r.Shadow.CascadeCount`, `r.Shadow.MapResolution`, `r.Shadow.Filter` (Hard/PCF; PCSS is a value that warns and draws PCF, no phase owns it), `r.Shadow.PointLights`, `r.Shadow.Distance`, `r.Transmission.Quality`, `r.AO.Mode` (glTF occlusion only / +SSAO). Low→Cinematic tablosu F5'te yazılır, her seviyenin frame-time'ı referans sahnede ölçülür. (F5 Task 6: tablo ve ölçümler `docs/scalability.md`; `tests/unit/scripts/test_scalability_doc.py` tabloyu `Config/DefaultScalability.ini` ile karşılaştırır.)
- **Repo:** GitHub repo `qwertyu131/Engine`, şimdilik **public** (kullanıcı kararı, 2026-11-27: standart runner dakikaları public repoda ücretsiz); ileride private yapılabilir — o zaman macOS dakikaları kotalı/ücretli olur. Kapalı kaynak SDK dosyaları (DLSS/XeSS) asla commit edilmez (K5).

- **K-G Görsel test (kullanıcı, 2026-11-27: "test için görüntüde alacağımız şekilde tasarlaman gerekiyor"):** Test sonuçları kullanıcının **gözüyle görebileceği** şekilde üretilir:
  - **F2'den itibaren pencereli viewer** (`apps/viewer`): backend seçimi (`--backend=d3d11|d3d12|vulkan…`), `.glb` sürükle-bırak / dosya argümanı, orbit kamera, ImGui panelleri (capability tablosu, cvar/scalability, ışık seviyesi, upscaler seçimi, FPS/frame-time grafiği), backend'i runtime'da değiştirme (F7 sonrası).
  - **İlk görünür kilometre taşı:** F2 sonunda pencerede dönen textured cube (D3D11 + Vulkan); F3 sonunda pencerede gerçek bir `.glb` (ör. `DamagedHelmet.glb`).
  - **Her faz kapısı bir görsel rapor üretir:** `tests/golden/out/<faz>/report.html` — her test için yan yana *bizim render / referans / FLIP diff haritası* + PASS/FAIL + frame-time. Reviewer raporu üretir, kullanıcı tarayıcıda açıp kontrol eder.
  - Viewer'da `F12` = ekran görüntüsü (`Saved/Screenshots/`), `--compare` modu = aynı sahneyi iki backend'de yan yana.
  - Headless golden testleri otomatik kapı olarak kalır; görsel rapor ve viewer bunun üstüne kullanıcı kontrolü içindir.

## 15. Builder'a bırakılanlar
- Math kütüphanesi (kendi vs. glm/DirectXMath), job system tasarımı, bellek allocator'ları (VMA / D3D12MA kullanımı önerilir).
- Frame graph iç tasarımı.
- Golden diff eşik değerleri (asset başına, gerekçeli).
- `Auto` upscaler öncelik sırasının ince ayarı.
- FetchContent vs vcpkg.
- D3D11 shader yolu (DXC→SPIRV-Cross→FXC vs. doğrudan FXC alt kümesi) — F1 spike karar verir.
