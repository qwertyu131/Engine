#ifndef ENG_EXACT_HLSLI
#define ENG_EXACT_HLSLI
// EXACT(v): the value v of one float operation in `precise` code whose result has to be bit for bit the C++ one.
//
// WGSL has no `precise`: the compiler behind the browser may fuse a * b + c and reorder a sum, and it does (Firefox 162,
// tests/unit/rhi/test_compute.cpp "compute probe": 50,782 of 100,000 keys changed). A plain asfloat(asuint(v)) is removed by
// the compiler (measured: no effect). So for wgsl (NO_PRECISE, the "targetDefines" of the permutation file) each result goes
// through an XOR with a zero that the compiler cannot know: the highest bit of EXACT_COUNT, which the shader defines as a
// number of elements in a constant buffer (below 2^31). glsl-es320 does the same: the ANGLE of Android 15 on Mesa's llvmpipe
// crashes on the shaders with `precise` (plan F11 Task 9). For the other targets EXACT(v) is v, and PRECISE does the work.
#if defined(NO_PRECISE)
#define PRECISE
#define EXACT(v) asfloat(asuint(v) ^ (EXACT_COUNT >> 31u))
#else
#define PRECISE precise
#define EXACT(v) v
#endif
#endif
