// OpenGL ES functions of the backend (plan F10 Task 7).
#include "GlesProcs.h"

#include <string>

namespace eng::rhi::gles {

Result<GlesProcs> loadProcs(const GlesContext& context) {
    GlesProcs p;
    const char* missing = nullptr;
#define ENG_GLES_LOAD(name, type)                                                                                            \
    p.name = reinterpret_cast<PFNGL##type##PROC>(context.proc("gl" #name));                                                  \
    if (!p.name && !missing) {                                                                                               \
        missing = "gl" #name;                                                                                                \
    }
    ENG_GLES_PROCS(ENG_GLES_LOAD)
#undef ENG_GLES_LOAD
    if (context.version() >= 320) {
        p.DispatchCompute = reinterpret_cast<PFNGLDISPATCHCOMPUTEPROC>(context.proc("glDispatchCompute"));
        p.MemoryBarrier = reinterpret_cast<PFNGLMEMORYBARRIERPROC>(context.proc("glMemoryBarrier"));
        missing = missing              ? missing
                  : !p.DispatchCompute ? "glDispatchCompute"
                  : !p.MemoryBarrier   ? "glMemoryBarrier"
                                       : nullptr;
    }
    if (missing) {
        return std::unexpected(Error{kExitNoBackend, std::string("gles: the driver has no ") + missing});
    }
    // An extension is there when its string is there: some drivers return a function for any name.
    std::string extensions = " ";
    GLint count = 0;
    p.GetIntegerv(GL_NUM_EXTENSIONS, &count);
    for (GLint i = 0; i < count; ++i) {
        const auto* name = reinterpret_cast<const char*>(p.GetStringi(GL_EXTENSIONS, GLuint(i)));
        extensions += (name ? std::string(name) : std::string()) + " ";
    }
    if (extensions.find(" GL_KHR_debug ") != std::string::npos) {
        p.DebugMessageCallback = reinterpret_cast<PFNGLDEBUGMESSAGECALLBACKKHRPROC>(context.proc("glDebugMessageCallbackKHR"));
        p.ObjectLabel = reinterpret_cast<PFNGLOBJECTLABELKHRPROC>(context.proc("glObjectLabelKHR"));
    }
    if (extensions.find(" GL_KHR_robustness ") != std::string::npos) {
        p.GetGraphicsResetStatus =
            reinterpret_cast<PFNGLGETGRAPHICSRESETSTATUSKHRPROC>(context.proc("glGetGraphicsResetStatusKHR"));
    }
    if (extensions.find(" GL_EXT_disjoint_timer_query ") != std::string::npos ||
        extensions.find(" GL_EXT_disjoint_timer_query_webgl2 ") != std::string::npos) {
        p.GetQueryObjectui64v =
            reinterpret_cast<PFNGLGETQUERYOBJECTUI64VEXTPROC>(context.proc("glGetQueryObjectui64vEXT"));
    }
    return p;
}

} // namespace eng::rhi::gles
