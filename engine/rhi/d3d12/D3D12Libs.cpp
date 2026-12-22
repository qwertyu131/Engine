// Single translation unit for the D3D12 Memory Allocator implementation (third-party, warnings off).
#include <windows.h>

#if defined(_MSC_VER)
#pragma warning(push, 0)
#pragma warning(disable : 4100 4127 4189 4324 4505 4701)  // 4701 comes from code generation, /external does not cover it
#endif
#include <D3D12MemAlloc.cpp>
#if defined(_MSC_VER)
#pragma warning(pop)
#endif
