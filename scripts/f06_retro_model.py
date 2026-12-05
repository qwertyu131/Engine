"""Analytic model of KHR_materials_retroreflection for the plan F6 Task 6 probe test (tests/assets/f06/retroreflection.gltf).

glTF-Sample-Viewer 1.1.0 has no retroreflection code, so the expected pixel values come from this model, written only
from the registry README at KhronosGroup/glTF da88a3b (extensions/2.0/Khronos/KHR_materials_retroreflection/README.md,
copy in build/f6_t2/registry/, sha256 306004de71d90728c331dc662d8978b2fb08ba4b7b68aa7195ed9cf5f38b7855) and the glTF 2.0 Appendix B BRDF as glTF-Sample-Renderer v1.1.0 implements it (the
punctual loop of pbrShader, brdfShader F_Schlick / V_GGX / D_GGX / BRDF_lambertian, tonemappingShader linearTosRGB).
Every term names the README section it comes from:

  [Extending Materials]  w = retroreflectionFactor * retroreflectionTexture.r (the texture is present).
  [Retroreflection]      metal_brdf_blended = mix(metal_brdf, metal_brdf_retro, w),
                         dielectric_brdf_blended = mix(dielectric_brdf, dielectric_brdf_retro, w),
                         material = mix(dielectric_brdf_blended, metal_brdf_blended, metallic).
  [Implementation]       the retroreflective variant is f(L, V_retro) with V_retro = reflect(-V, N) = 2 N (V.N) - V;
                         "All intermediate quantities derived from V, including the half vector H and Fresnel terms,
                         are evaluated using V_retro".

The scene (the fixture's values, checked against the file by tests/unit/scripts/test_f06_retro_model.py): a quad in
z = 0 with normal +Z, base colour BASE_COLOR, metallic 0, roughness ROUGHNESS, retroreflectionFactor W (white texture),
one directional light of intensity LIGHT_INTENSITY whose direction towards the light is L = (sin 45 deg, 0, cos 45 deg),
r.IBL.Intensity = 0 (no image-based term), r.Tonemap = None, r.Exposure = 1, shadows off. A camera looking at the quad
centre from the light direction (VIEW_ANGLES_DEG[0] = 45 deg from +Z, towards +X) and one 60 deg off it (-15 deg): the
centre pixel's V is the camera direction. Output: pow(color, 1 / 2.2), clamped, round(255 x) (UNORM write).

Usage:
    python scripts/f06_retro_model.py          # prints the probe values of both views (with and without the extension)
"""
from __future__ import annotations

import math

BASE_COLOR = (0.8, 0.8, 0.8)
ROUGHNESS = 0.35
W = 0.75
LIGHT_INTENSITY = 2.0
LIGHT_ANGLE_DEG = 45.0                # angle of L from +Z towards +X
VIEW_ANGLES_DEG = (45.0, -15.0)       # the light direction, and 60 deg off it
F0_DIELECTRIC = 0.04                  # ior 1.5, no KHR_materials_specular: specularWeight 1, f90 1

Vec = tuple[float, float, float]


def dot(a: Vec, b: Vec) -> float:
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def normalize(a: Vec) -> Vec:
    n = math.sqrt(dot(a, a))
    return (a[0] / n, a[1] / n, a[2] / n)


def clamped_dot(a: Vec, b: Vec) -> float:
    return min(max(dot(a, b), 0.0), 1.0)


def direction(angle_deg: float) -> Vec:
    """The unit vector at angle_deg from +Z towards +X (in the xz plane)."""
    a = math.radians(angle_deg)
    return (math.sin(a), 0.0, math.cos(a))


# brdf.glsl (glTF 2.0 Appendix B as Sample-Renderer writes it)
def f_schlick(f0: float, f90: float, v_dot_h: float) -> float:
    return f0 + (f90 - f0) * math.pow(min(max(1.0 - v_dot_h, 0.0), 1.0), 5.0)


def v_ggx(n_dot_l: float, n_dot_v: float, alpha: float) -> float:
    a2 = alpha * alpha
    ggxv = n_dot_l * math.sqrt(n_dot_v * n_dot_v * (1.0 - a2) + a2)
    ggxl = n_dot_v * math.sqrt(n_dot_l * n_dot_l * (1.0 - a2) + a2)
    s = ggxv + ggxl
    return 0.5 / s if s > 0.0 else 0.0


def d_ggx(n_dot_h: float, alpha: float) -> float:
    a2 = alpha * alpha
    f = (n_dot_h * n_dot_h) * (a2 - 1.0) + 1.0
    return a2 / (math.pi * f * f)


def reflect_view(v: Vec, n: Vec) -> Vec:
    """[Implementation] V_retro = reflect(-V, N) = 2 N (V.N) - V."""
    d = dot(v, n)
    return (2.0 * n[0] * d - v[0], 2.0 * n[1] * d - v[1], 2.0 * n[2] * d - v[2])


def dielectric_brdf(l: Vec, v: Vec, n: Vec, base: float, alpha: float, intensity: float) -> float:
    """One channel of the punctual dielectric term (pbrShader USE_PUNCTUAL loop): l_dielectric_brdf =
    mix(l_diffuse, l_specular_dielectric, dielectric_fresnel), the light intensity and N.L included."""
    h = normalize((l[0] + v[0], l[1] + v[1], l[2] + v[2]))
    n_dot_l, n_dot_v, n_dot_h, v_dot_h = clamped_dot(n, l), clamped_dot(n, v), clamped_dot(n, h), clamped_dot(v, h)
    fresnel = f_schlick(F0_DIELECTRIC, 1.0, abs(v_dot_h))
    diffuse = intensity * n_dot_l * base / math.pi
    specular = intensity * n_dot_l * v_ggx(n_dot_l, n_dot_v, alpha) * d_ggx(n_dot_h, alpha)
    return diffuse + (specular - diffuse) * fresnel


def shade(l: Vec, v: Vec, n: Vec, base: float, roughness: float, w: float, intensity: float) -> float:
    """[Retroreflection] dielectric_brdf_blended = mix(dielectric_brdf(L, V), dielectric_brdf(L, V_retro), w);
    metallic 0, so material = dielectric_brdf_blended. w = 0: the regular BRDF."""
    alpha = roughness * roughness
    regular = dielectric_brdf(l, v, n, base, alpha, intensity)
    retro = dielectric_brdf(l, reflect_view(v, n), n, base, alpha, intensity)
    return regular + (retro - regular) * w


def encode(c: float) -> int:
    """tonemappingShader with r.Tonemap = None, r.Exposure = 1: linearTosRGB = pow(c, 1 / 2.2); UNORM: round(255 x)."""
    c = min(max(c, 0.0), 1.0)
    return int(math.floor(math.pow(c, 1.0 / 2.2) * 255.0 + 0.5))


def probes(w: float = W) -> list[tuple[int, int, int]]:
    """The centre pixel (R, G, B) for each of VIEW_ANGLES_DEG."""
    n = (0.0, 0.0, 1.0)
    l = direction(LIGHT_ANGLE_DEG)
    out = []
    for angle in VIEW_ANGLES_DEG:
        v = direction(angle)
        out.append(tuple(encode(shade(l, v, n, b, ROUGHNESS, w, LIGHT_INTENSITY)) for b in BASE_COLOR))
    return out


def main() -> int:
    for angle, with_ext, without in zip(VIEW_ANGLES_DEG, probes(W), probes(0.0)):
        print(f"view {angle:+.0f} deg: retroreflection {with_ext}, without the extension {without}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
