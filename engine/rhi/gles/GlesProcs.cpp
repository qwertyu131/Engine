// OpenGL ES functions of the backend (plan F10 Task 7).
#include "GlesProcs.h"

#include <string>
#include <string_view>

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
    const GlesDebugProcs debug = debugProcs(context);
    p.DebugMessageCallback = reinterpret_cast<PFNGLDEBUGMESSAGECALLBACKKHRPROC>(debug.messageCallback);
    p.ObjectLabel = reinterpret_cast<PFNGLOBJECTLABELKHRPROC>(debug.objectLabel);
    if (extensions.find(" GL_KHR_robustness ") != std::string::npos) {
        p.GetGraphicsResetStatus =
            reinterpret_cast<PFNGLGETGRAPHICSRESETSTATUSKHRPROC>(context.proc("glGetGraphicsResetStatusKHR"));
    }
    if (extensions.find(" GL_EXT_disjoint_timer_query ") != std::string::npos ||
        extensions.find(" GL_EXT_disjoint_timer_query_webgl2 ") != std::string::npos) {
        p.GetQueryObjectui64v =
            reinterpret_cast<PFNGLGETQUERYOBJECTUI64VEXTPROC>(context.proc("glGetQueryObjectui64vEXT"));
    }
    if (extensions.find(" GL_EXT_multisampled_render_to_texture ") != std::string::npos) {
        p.RenderbufferStorageMultisampleEXT = reinterpret_cast<PFNGLRENDERBUFFERSTORAGEMULTISAMPLEEXTPROC>(
            context.proc("glRenderbufferStorageMultisampleEXT"));
        p.FramebufferTexture2DMultisampleEXT = reinterpret_cast<PFNGLFRAMEBUFFERTEXTURE2DMULTISAMPLEEXTPROC>(
            context.proc("glFramebufferTexture2DMultisampleEXT"));
    }
    return p;
}

} // namespace eng::rhi::gles

namespace eng::rhi {

GlesDebugProcs debugProcs(const GlesContext& context) {
    const auto getInteger = reinterpret_cast<PFNGLGETINTEGERVPROC>(context.proc("glGetIntegerv"));
    const auto getName = reinterpret_cast<PFNGLGETSTRINGIPROC>(context.proc("glGetStringi"));
    if (!getInteger || !getName) {
        return {};
    }
    // An extension is there when its string is there, a core function when the version has it: some drivers return a function
    // for any name.
    GLint count = 0, major = 0, minor = 0;
    getInteger(GL_NUM_EXTENSIONS, &count);
    for (GLint i = 0; i < count; ++i) {
        const auto* name = reinterpret_cast<const char*>(getName(GL_EXTENSIONS, GLuint(i)));
        if (name && std::string_view(name) == "GL_KHR_debug") {
            if (void* callback = context.proc("glDebugMessageCallbackKHR")) {
                return {callback, context.proc("glObjectLabelKHR")};
            }
        }
    }
    getInteger(GL_MAJOR_VERSION, &major); // of the context, which may be newer than GlesContext::version()
    getInteger(GL_MINOR_VERSION, &minor);
    if (major * 100 + minor * 10 >= 320) {
        return {context.proc("glDebugMessageCallback"), context.proc("glObjectLabel")};
    }
    return {};
}

Error noDebugOutput() {
    return Error{kExitValidation, "validation layer not available: neither GL_KHR_debug nor the debug output of OpenGL ES 3.2"};
}

} // namespace eng::rhi
