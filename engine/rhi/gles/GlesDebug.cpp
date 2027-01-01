// Validation of the OpenGL ES backend (plan F10 Task 7). With DeviceDesc::validation every error is logged and counted, and the
// frame ends with exit 4:
//   - GL_KHR_debug: the driver calls onDebugMessage inside the failing call. Counted: errors, undefined behaviour and
//     deprecated or not portable use. Performance hints and notifications are not errors.
//   - glGetError at the end of a pass and of a frame. This is all that WebGL2 has. An error that both report counts once.
#include "GlesCommon.h"

#include "core/Log.h"
#include "rhi/gles/GlesTesting.h"

#include <format>

namespace eng::rhi::gles {

namespace {

constexpr GLenum kContextLostWebGl = 0x9242; // CONTEXT_LOST_WEBGL

const char* errorName(GLenum e) {
    switch (e) {
    case GL_INVALID_ENUM: return "GL_INVALID_ENUM";
    case GL_INVALID_VALUE: return "GL_INVALID_VALUE";
    case GL_INVALID_OPERATION: return "GL_INVALID_OPERATION";
    case GL_INVALID_FRAMEBUFFER_OPERATION: return "GL_INVALID_FRAMEBUFFER_OPERATION";
    case GL_OUT_OF_MEMORY: return "GL_OUT_OF_MEMORY";
    }
    return "GL error";
}

const char* typeName(GLenum type) {
    switch (type) {
    case GL_DEBUG_TYPE_ERROR_KHR: return "ERROR";
    case GL_DEBUG_TYPE_DEPRECATED_BEHAVIOR_KHR: return "DEPRECATED";
    case GL_DEBUG_TYPE_UNDEFINED_BEHAVIOR_KHR: return "UNDEFINED";
    case GL_DEBUG_TYPE_PORTABILITY_KHR: return "PORTABILITY";
    }
    return nullptr; // not counted
}

void GL_APIENTRY debugCallback(GLenum source, GLenum type, GLuint id, GLenum severity, GLsizei length, const GLchar* message,
                               const void* device) {
    static_cast<GlesDevice*>(const_cast<void*>(device))
        ->onDebugMessage(source, type, id, severity, length < 0 ? std::string_view(message) : std::string_view(message, length));
}

} // namespace

void GlesDevice::startDebugOutput() {
    gl_.Enable(GL_DEBUG_OUTPUT_KHR);
    gl_.Enable(GL_DEBUG_OUTPUT_SYNCHRONOUS_KHR); // in the failing call and on this thread
    gl_.DebugMessageCallback(debugCallback, this);
}

void GlesDevice::onDebugMessage(GLenum source, GLenum type, GLuint id, GLenum severity, std::string_view text) {
    const char* name = typeName(type);
    if (!name || severity == GL_DEBUG_SEVERITY_NOTIFICATION_KHR || source == GL_DEBUG_SOURCE_SHADER_COMPILER_KHR) {
        return; // compiler errors are the result of createShader and createGraphicsPipeline
    }
    debugErrors_ += type == GL_DEBUG_TYPE_ERROR_KHR ? 1 : 0;
    count(std::format("{} id={} {}", name, id, text));
}

void GlesDevice::count(const std::string& text) {
    ++validationErrors_;
    if (firstMessage_.empty()) {
        firstMessage_ = text;
    }
    ENG_LOG_ERROR("gles validation: {}", text);
}

void GlesDevice::reportValidation(const std::string& message) {
    count("ERROR rhi " + message);
}

void GlesDevice::drainErrors(const char* where, bool sync) {
    if (!validation_ && !sync) {
        return;
    }
    // At most one of each kind is stored, on every GPU of the context: the limit only ends the loop of a lost context.
    for (int i = 0; i < 16; ++i) {
        const GLenum e = gl_.GetError();
        if (e == GL_NO_ERROR) {
            break;
        }
        if (e == GL_CONTEXT_LOST_KHR || e == kContextLostWebGl) {
            lost_ = true;
            break;
        }
        if (validation_ && debugErrors_ == 0) {
            count(std::format("{} (0x{:04x}) {}", errorName(e), e, where));
        }
    }
    debugErrors_ = 0;
}

void GlesDevice::checkReset() {
    if (gl_.GetGraphicsResetStatus && gl_.GetGraphicsResetStatus() != GL_NO_ERROR) {
        lost_ = true;
    }
}

Result<void> GlesDevice::status() const {
    if (lost_) {
        return std::unexpected(lostError());
    }
    if (validationErrors_ > 0) {
        return std::unexpected(
            Error{kExitValidation, std::format("gles: {} validation error(s); first: {}", validationErrors_, firstMessage_)});
    }
    return {};
}

} // namespace eng::rhi::gles

namespace eng::rhi {

void injectGlError(IDevice& device) {
    static_cast<gles::GlesDevice&>(device).gl().Enable(0xFFFF);
}

bool glesHasExtension(IDevice& device, const char* name) {
    return static_cast<gles::GlesDevice&>(device).hasExtension(name);
}

bool glesResolvesImplicitly(IDevice& device) {
    return static_cast<gles::GlesDevice&>(device).implicitResolve();
}

int glesInteger(IDevice& device, uint32_t name) {
    GLint v = 0;
    static_cast<gles::GlesDevice&>(device).gl().GetIntegerv(name, &v);
    return v;
}

Result<Image> windowImage(IDevice& device, SwapchainHandle swapchain) {
    return static_cast<gles::GlesDevice&>(device).windowImage(swapchain);
}

} // namespace eng::rhi
