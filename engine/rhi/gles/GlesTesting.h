#pragma once
// Hooks for the tests of the OpenGL ES backend only (plan F10 Task 7).
#include "rhi/Rhi.h"

namespace eng::rhi {

void injectGlError(IDevice& device); // a call with an invalid value; `device` is a GLES device

} // namespace eng::rhi
