#pragma once
// ANGLE on D3D11 (WebGL2 on Windows) and loops (plan F10 Task 6, docs/spikes/2026-12-f10-browser.md). In a loop with a
// `break`, `continue`, `return` or `discard`, ANGLE reads every texture with an implicit level at level 0. SPIRV-Cross
// writes an early return of main as a loop of one round around the whole shader, so this hits every texture of it, and FXC
// then needs minutes for the shader.
//
// Both functions read the text of SPIRV-Cross (the version is pinned): one statement or one brace per line.
#include <string>
#include <vector>

namespace eng::sc {

// Replaces the loop around main by returns: `do { ... break; ... } while(false); <out = x;>...` becomes
// `... <out = x;>... return; ... <out = x;>...`. Only when nothing but assignments to `outputs` follows the loop.
std::string returnInsteadOfMainLoop(const std::string& glsl, const std::vector<std::string>& outputs);

// Without each `continue` that ends the body of its loop: SPIRV-Cross writes some, and they do nothing.
std::string withoutFinalContinues(const std::string& glsl);

// The first texture that is read with an implicit level in such a loop; empty = none. It reads one function body at a time:
// DXC inlines every function into main, so a call from a loop does not occur.
std::string implicitLevelInBrokenLoop(const std::string& glsl);

} // namespace eng::sc
