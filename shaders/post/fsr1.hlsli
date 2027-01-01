// Common part of fsr1_easu.hlsl and fsr1_rcas.hlsl (plan F9 Task 4): the functions that the FSR1 header needs, and the colour
// space of the two passes.
//
// third_party/fsr1/ffx_fsr1.h is included unchanged. The header it builds on, ffx_a.h, does not compile here: shaderc uses
// HLSL 2021, which has no ?: on vectors (AZolZeroPassF2 to F4). The part of it that ffx_fsr1.h uses in 32 bits follows, from
//   ffx_a.h, v1.20210629
//   Copyright (c) 2021 Advanced Micro Devices, Inc. All rights reserved.
//   Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation
//   files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy,
//   modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the
//   Software is furnished to do so, subject to the following conditions:
//   The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
//   Software.
//   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
//   WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
//   COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
//   ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
// One function differs: APrxMedRcpF1 (see there).
#ifndef POST_FSR1_HLSLI
#define POST_FSR1_HLSLI

#include "color.hlsli"
#include "fullscreen.hlsli"

#define A_GPU 1
#define A_STATIC
#define AP1 bool
#define AF1 float
#define AF2 float2
#define AF3 float3
#define AF4 float4
#define AU1 uint
#define AU2 uint2
#define AU4 uint4
#define ASU2 int2
#define outAU4 out uint4
#define varAF2(x) float2 x
#define initAF2(x, y) float2(x, y)
#define AF1_(a) ((float)(a))
#define AF2_(a) ((float2)(a))
#define AF3_(a) ((float3)(a))
#define AF4_(a) ((float4)(a))
#define AU1_(a) ((uint)(a))
#define AF1_AU1(x) asfloat(uint(x))
#define AF2_AU2(x) asfloat(uint2(x))
#define AU1_AF1(x) asuint(float(x))
#define AU1_AH2_AF2(a) (f32tof16((a).x) | (f32tof16((a).y) << 16))

AF1 AExp2F1(AF1 x) { return exp2(x); }
AF1 AFractF1(AF1 x) { return x - floor(x); }
AF1 ARcpF1(AF1 x) { return 1.0 / x; }
AF1 ASatF1(AF1 x) { return saturate(x); }
AF3 ASatF3(AF3 x) { return saturate(x); }
AF1 AMax3F1(AF1 x, AF1 y, AF1 z) { return max(x, max(y, z)); }
AF3 AMax3F3(AF3 x, AF3 y, AF3 z) { return max(x, max(y, z)); }
AF1 AMin3F1(AF1 x, AF1 y, AF1 z) { return min(x, min(y, z)); }
AF3 AMin3F3(AF3 x, AF3 y, AF3 z) { return min(x, min(y, z)); }
AF3 AGtZeroF3(AF3 m) { return saturate(m * asfloat(0x7f800000u)); }
AF1 APrxLoRcpF1(AF1 a) { return AF1_AU1(AU1_(0x7ef07ebb) - AU1_AF1(a)); }
AF1 APrxLoRsqF1(AF1 a) { return AF1_AU1(AU1_(0x5f347d74) - (AU1_AF1(a) >> AU1_(1))); }
// Exact here. The original is up to 0.3 % too small, and RCAS multiplies its result with it. In the space below that is a large
// error for a bright pixel: a constant 100 became 98 at sharpness 0.2 and 61 at 1.
AF1 APrxMedRcpF1(AF1 a) { return 1.0 / a; }
AF3 APrxMedRcpF3(AF3 a) { return 1.0 / a; }

cbuffer Fsr1 : register(b0, space0)
{
    uint4 fsr1Sizes;   // render width, height, output width, height
    float4 fsr1Params; // x: exposure, y: sharpness 0 .. 1
};

void FsrSrtmF(inout AF3 c); // of ffx_fsr1.h
void FsrSrtmInvF(inout AF3 c);

// FSR1 wants 0 .. 1 with a curve like that of a display: exposure, the reversible tonemapper, a square root. NaN and negative
// components become 0.
float3 encode(float3 linearColor)
{
    float3 c = clamp(float3(finite(linearColor.r), finite(linearColor.g), finite(linearColor.b)) * fsr1Params.x, 0.0, 65504.0);
    FsrSrtmF(c);
    return sqrt(c);
}

// The largest result is 32768 / exposure (FsrSrtmInvF), within a half float.
float3 decode(float3 c)
{
    c *= c;
    FsrSrtmInvF(c);
    return min(c / fsr1Params.x, 65504.0);
}

#endif // POST_FSR1_HLSLI
