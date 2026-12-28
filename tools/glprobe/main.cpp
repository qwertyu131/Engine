// glprobe [--out <file.json>]
//
// Asks the OpenGL driver (WGL_EXT_create_context_es2_profile) for OpenGL ES 3.2, 3.1 and 3.0 debug contexts. For each it
// prints GL_VERSION, the limits of plan F10 1.3 and the extensions, draws a triangle with the shader version of the
// context, and checks that the driver reports a wrong call through KHR_debug.
// It loads opengl32.dll like every OpenGL program: a Mesa opengl32.dll beside the exe replaces the driver.
//
// Exit 0 = an ES 3.2 context works, 1 = it does not (the reason is printed), 2 = no WGL at all or a usage error.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <GL/gl.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

// --- What GL/gl.h (OpenGL 1.1) does not declare ---

constexpr int WGL_CONTEXT_MAJOR_VERSION = 0x2091, WGL_CONTEXT_MINOR_VERSION = 0x2092, WGL_CONTEXT_FLAGS = 0x2094,
              WGL_CONTEXT_PROFILE_MASK = 0x9126, WGL_CONTEXT_DEBUG_BIT = 0x1, WGL_CONTEXT_ES2_PROFILE_BIT = 0x4;
constexpr GLenum SHADING_LANGUAGE_VERSION = 0x8B8C, NUM_EXTENSIONS = 0x821D, FRAGMENT_SHADER = 0x8B30, VERTEX_SHADER = 0x8B31,
                 COMPILE_STATUS = 0x8B81, LINK_STATUS = 0x8B82, FRAMEBUFFER = 0x8D40, RENDERBUFFER = 0x8D41,
                 COLOR_ATTACHMENT0 = 0x8CE0, FRAMEBUFFER_COMPLETE = 0x8CD5, DEBUG_OUTPUT = 0x92E0,
                 DEBUG_OUTPUT_SYNCHRONOUS = 0x8242, DEBUG_TYPE_ERROR = 0x824C;

using CreateContextAttribs = HGLRC(WINAPI*)(HDC, HGLRC, const int*);
using GetExtensionsString = const char*(WINAPI*)(HDC);
using DebugCallback = void(APIENTRY*)(GLenum source, GLenum type, GLuint id, GLenum severity, GLsizei length, const char* message, const void* user);

struct Limit {
    const char* name;
    GLenum value;
    int since; // first ES version with it; 0 = GL_EXT_texture_filter_anisotropic
    int minimum; // a smaller value cannot be right in any of the versions; 0 = the versions differ or it is no maximum
};
constexpr Limit kLimits[] = {
    {"GL_MAX_TEXTURE_IMAGE_UNITS", 0x8872, 30, 16},
    {"GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS", 0x8B4C, 30, 16},
    {"GL_MAX_COMPUTE_TEXTURE_IMAGE_UNITS", 0x91BC, 31, 16},
    {"GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS", 0x8B4D, 30, 0},
    {"GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS", 0x90D6, 31, 0},
    {"GL_MAX_FRAGMENT_SHADER_STORAGE_BLOCKS", 0x90DA, 31, 0},
    {"GL_MAX_COMPUTE_SHADER_STORAGE_BLOCKS", 0x90DB, 31, 4},
    {"GL_MAX_COMBINED_SHADER_STORAGE_BLOCKS", 0x90DC, 31, 4},
    {"GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS", 0x90DD, 31, 4},
    {"GL_MAX_SHADER_STORAGE_BLOCK_SIZE", 0x90DE, 31, 0},
    {"GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT", 0x90DF, 31, 0},
    {"GL_MAX_UNIFORM_BLOCK_SIZE", 0x8A30, 30, 16384},
    {"GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT", 0x8A34, 30, 0},
    {"GL_MAX_UNIFORM_BUFFER_BINDINGS", 0x8A2F, 30, 0},
    {"GL_MAX_VERTEX_UNIFORM_BLOCKS", 0x8A2B, 30, 12},
    {"GL_MAX_FRAGMENT_UNIFORM_BLOCKS", 0x8A2D, 30, 12},
    {"GL_MAX_COMPUTE_UNIFORM_BLOCKS", 0x91BB, 31, 12},
    {"GL_MAX_COMBINED_UNIFORM_BLOCKS", 0x8A2E, 30, 24},
    {"GL_MAX_VARYING_VECTORS", 0x8DFC, 30, 15},
    {"GL_MAX_VERTEX_ATTRIBS", 0x8869, 30, 16},
    {"GL_MAX_DRAW_BUFFERS", 0x8824, 30, 4},
    {"GL_MAX_COLOR_ATTACHMENTS", 0x8CDF, 30, 4},
    {"GL_MAX_SAMPLES", 0x8D57, 30, 4},
    {"GL_MAX_TEXTURE_SIZE", GL_MAX_TEXTURE_SIZE, 30, 2048},
    {"GL_MAX_CUBE_MAP_TEXTURE_SIZE", 0x851C, 30, 2048},
    {"GL_MAX_IMAGE_UNITS", 0x8F38, 31, 4},
    {"GL_MAX_COMPUTE_WORK_GROUP_INVOCATIONS", 0x90EB, 31, 128},
    {"GL_MAX_COMPUTE_SHARED_MEMORY_SIZE", 0x8262, 31, 16384},
    {"GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT", 0x84FF, 0, 2},
};

struct LimitResult {
    const Limit* limit;
    std::optional<int64_t> value; // none = the driver answered with a GL error
};

struct Result {
    int major = 0, minor = 0;
    std::string error; // empty = PASS
    std::string version, glsl, vendor, renderer;
    std::vector<LimitResult> limits;
    std::vector<std::string> extensions;
    std::string debugMessage;
};

template <class F>
F proc(const char* name) {
    const PROC p = wglGetProcAddress(name);
    const auto v = reinterpret_cast<intptr_t>(p);
    if (v >= -1 && v <= 3) return nullptr; // some drivers return 1, 2, 3 or -1 for "not found"
    return reinterpret_cast<F>(p);
}

std::string text(GLenum name) {
    const auto* s = reinterpret_cast<const char*>(glGetString(name));
    return s ? s : "";
}

std::string lastError(const char* what) {
    char buffer[96];
    std::snprintf(buffer, sizeof buffer, "%s failed (GetLastError 0x%08lX)", what, GetLastError());
    return buffer;
}

bool clearErrors() {
    bool any = false;
    for (int i = 0; i < 16 && glGetError() != GL_NO_ERROR; ++i) any = true;
    return any;
}

void APIENTRY onDebug(GLenum, GLenum type, GLuint, GLenum, GLsizei, const char* message, const void* user) {
    if (type == DEBUG_TYPE_ERROR) *static_cast<std::string*>(const_cast<void*>(user)) = message;
}

// The image of tools/webtest/probe.html: clear (1, 0.5, 0.25, 1), a green triangle in the middle. Returns the reason of a failure.
std::string draw(int version) {
    const auto createShader = proc<GLuint(APIENTRY*)(GLenum)>("glCreateShader");
    const auto shaderSource = proc<void(APIENTRY*)(GLuint, GLsizei, const char* const*, const GLint*)>("glShaderSource");
    const auto compileShader = proc<void(APIENTRY*)(GLuint)>("glCompileShader");
    const auto getShaderiv = proc<void(APIENTRY*)(GLuint, GLenum, GLint*)>("glGetShaderiv");
    const auto shaderLog = proc<void(APIENTRY*)(GLuint, GLsizei, GLsizei*, char*)>("glGetShaderInfoLog");
    const auto createProgram = proc<GLuint(APIENTRY*)()>("glCreateProgram");
    const auto attachShader = proc<void(APIENTRY*)(GLuint, GLuint)>("glAttachShader");
    const auto linkProgram = proc<void(APIENTRY*)(GLuint)>("glLinkProgram");
    const auto getProgramiv = proc<void(APIENTRY*)(GLuint, GLenum, GLint*)>("glGetProgramiv");
    const auto programLog = proc<void(APIENTRY*)(GLuint, GLsizei, GLsizei*, char*)>("glGetProgramInfoLog");
    const auto useProgram = proc<void(APIENTRY*)(GLuint)>("glUseProgram");
    const auto genFramebuffers = proc<void(APIENTRY*)(GLsizei, GLuint*)>("glGenFramebuffers");
    const auto bindFramebuffer = proc<void(APIENTRY*)(GLenum, GLuint)>("glBindFramebuffer");
    const auto genRenderbuffers = proc<void(APIENTRY*)(GLsizei, GLuint*)>("glGenRenderbuffers");
    const auto bindRenderbuffer = proc<void(APIENTRY*)(GLenum, GLuint)>("glBindRenderbuffer");
    const auto renderbufferStorage = proc<void(APIENTRY*)(GLenum, GLenum, GLsizei, GLsizei)>("glRenderbufferStorage");
    const auto framebufferRenderbuffer = proc<void(APIENTRY*)(GLenum, GLenum, GLenum, GLuint)>("glFramebufferRenderbuffer");
    const auto checkFramebuffer = proc<GLenum(APIENTRY*)(GLenum)>("glCheckFramebufferStatus");
    if (!createShader || !shaderSource || !compileShader || !getShaderiv || !shaderLog || !createProgram || !attachShader || !linkProgram ||
        !getProgramiv || !programLog || !useProgram || !genFramebuffers || !bindFramebuffer || !genRenderbuffers || !bindRenderbuffer ||
        !renderbufferStorage || !framebufferRenderbuffer || !checkFramebuffer)
        return "draw: an ES 3.0 function is missing";

    const std::string header = "#version " + std::to_string(version) + "0 es\nprecision highp float;\n";
    const GLuint program = createProgram();
    char log[1024] = "";
    GLint ok = 0;
    const auto attach = [&](GLenum type, const char* body) {
        const std::string source = header + body;
        const char* s = source.c_str();
        const GLuint shader = createShader(type);
        shaderSource(shader, 1, &s, nullptr);
        compileShader(shader);
        getShaderiv(shader, COMPILE_STATUS, &ok);
        if (!ok) shaderLog(shader, sizeof log, nullptr, log);
        attachShader(program, shader);
        return ok != 0;
    };
    if (!attach(VERTEX_SHADER, "const vec2 p[3] = vec2[3](vec2(0.0, 0.6), vec2(-0.6, -0.6), vec2(0.6, -0.6));\n"
                               "void main() { gl_Position = vec4(p[gl_VertexID], 0.0, 1.0); }\n") ||
        !attach(FRAGMENT_SHADER, "out vec4 color;\nvoid main() { color = vec4(0.0, 1.0, 0.0, 1.0); }\n"))
        return std::string("draw: compile: ") + log;
    linkProgram(program);
    getProgramiv(program, LINK_STATUS, &ok);
    if (!ok) {
        programLog(program, sizeof log, nullptr, log);
        return std::string("draw: link: ") + log;
    }

    constexpr int kSize = 64;
    GLuint framebuffer = 0, color = 0;
    genFramebuffers(1, &framebuffer);
    bindFramebuffer(FRAMEBUFFER, framebuffer);
    genRenderbuffers(1, &color);
    bindRenderbuffer(RENDERBUFFER, color);
    renderbufferStorage(RENDERBUFFER, GL_RGBA8, kSize, kSize);
    framebufferRenderbuffer(FRAMEBUFFER, COLOR_ATTACHMENT0, RENDERBUFFER, color);
    if (checkFramebuffer(FRAMEBUFFER) != FRAMEBUFFER_COMPLETE) return "draw: framebuffer incomplete";
    glViewport(0, 0, kSize, kSize);
    glClearColor(1.0f, 0.5f, 0.25f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    useProgram(program);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    std::vector<uint8_t> pixels(kSize * kSize * 4);
    glReadPixels(0, 0, kSize, kSize, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    if (const GLenum e = glGetError(); e != GL_NO_ERROR) return "draw: GL error " + std::to_string(e);

    const auto expect = [&](const char* what, size_t at, const int (&want)[4]) -> std::string {
        for (size_t i = 0; i < 4; ++i)
            if (std::abs(pixels[at + i] - want[i]) > 1)
                return std::string("draw: wrong ") + what + " pixel, channel " + std::to_string(i) + " = " + std::to_string(pixels[at + i]);
        return "";
    };
    if (std::string e = expect("clear", 0, {255, 128, 64, 255}); !e.empty()) return e;
    return expect("triangle", (32 * kSize + 32) * 4, {0, 255, 0, 255});
}

// The current context has the debug flag: a wrong call has to reach the callback.
std::string checkDebugOutput(int version, std::string& message) {
    using SetCallback = void(APIENTRY*)(DebugCallback, const void*);
    const auto setCallback = proc<SetCallback>(version >= 32 ? "glDebugMessageCallback" : "glDebugMessageCallbackKHR");
    if (!setCallback) return "KHR_debug: glDebugMessageCallback is missing";
    glEnable(DEBUG_OUTPUT);
    glEnable(DEBUG_OUTPUT_SYNCHRONOUS);
    setCallback(onDebug, &message);
    glEnable(0xFFFF); // GL_INVALID_ENUM on purpose
    setCallback(nullptr, nullptr);
    clearErrors();
    return message.empty() ? "KHR_debug: a wrong call gave no message" : "";
}

void query(Result& r) {
    const int version = r.major * 10 + r.minor;
    r.version = text(GL_VERSION);
    r.glsl = text(SHADING_LANGUAGE_VERSION);
    r.vendor = text(GL_VENDOR);
    r.renderer = text(GL_RENDERER);
    clearErrors();

    GLint count = 0;
    glGetIntegerv(NUM_EXTENSIONS, &count);
    const auto getStringi = proc<const GLubyte*(APIENTRY*)(GLenum, GLuint)>("glGetStringi");
    bool anisotropic = false;
    for (GLint i = 0; getStringi && i < count; ++i) {
        const auto* e = reinterpret_cast<const char*>(getStringi(GL_EXTENSIONS, static_cast<GLuint>(i)));
        if (!e) continue;
        r.extensions.emplace_back(e);
        anisotropic = anisotropic || std::strcmp(e, "GL_EXT_texture_filter_anisotropic") == 0;
    }
    clearErrors();

    const auto getInteger64 = proc<void(APIENTRY*)(GLenum, int64_t*)>("glGetInteger64v");
    for (const Limit& limit : kLimits) {
        if (limit.since == 0 ? !anisotropic : limit.since > version) continue;
        int64_t value = 0;
        if (getInteger64) getInteger64(limit.value, &value);
        const bool failed = clearErrors() || !getInteger64;
        r.limits.push_back({&limit, failed ? std::nullopt : std::optional<int64_t>(value)});
    }

    int major = 0, minor = 0;
    if (sscanf_s(r.version.c_str(), "OpenGL ES %d.%d", &major, &minor) != 2 || major * 10 + minor < version)
        r.error = "asked for OpenGL ES " + std::to_string(r.major) + "." + std::to_string(r.minor) + ", got \"" + r.version + "\"";
    else if (r.vendor.starts_with("Microsoft"))
        r.error = "Microsoft's software OpenGL, not a driver";
    for (const LimitResult& l : r.limits) {
        if (!r.error.empty()) break;
        if (!l.value) r.error = std::string(l.limit->name) + ": GL error";
        else if (*l.value < l.limit->minimum) r.error = std::string(l.limit->name) + " is below the minimum of the specification";
    }
    if (r.error.empty()) r.error = draw(version);
    if (r.error.empty()) r.error = checkDebugOutput(version, r.debugMessage);
}

std::string quoted(std::string_view s) {
    std::string out = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        if (static_cast<unsigned char>(c) < 0x20) out += ' ';
        else out += c;
    }
    return out + "\"";
}

std::string json(const std::vector<Result>& results, const std::string& driver) {
    std::string o = "{\n  \"api\": \"gles\",\n  \"context\": \"WGL_EXT_create_context_es2_profile\",\n  \"desktopVersion\": " + quoted(driver) +
                    ",\n  \"contexts\": [";
    for (size_t i = 0; i < results.size(); ++i) {
        const Result& r = results[i];
        o += std::string(i ? "," : "") + "\n    {\n      \"requested\": \"" + std::to_string(r.major) + "." + std::to_string(r.minor) + "\",\n";
        o += std::string("      \"result\": \"") + (r.error.empty() ? "PASS" : "FAIL") + "\",\n";
        o += "      \"error\": " + (r.error.empty() ? "null" : quoted(r.error)) + ",\n";
        o += "      \"version\": " + quoted(r.version) + ",\n      \"glsl\": " + quoted(r.glsl) + ",\n";
        o += "      \"vendor\": " + quoted(r.vendor) + ",\n      \"renderer\": " + quoted(r.renderer) + ",\n";
        o += "      \"debugMessage\": " + quoted(r.debugMessage) + ",\n      \"limits\": {";
        for (size_t k = 0; k < r.limits.size(); ++k)
            o += std::string(k ? "," : "") + "\n        " + quoted(r.limits[k].limit->name) + ": " +
                 (r.limits[k].value ? std::to_string(*r.limits[k].value) : "null");
        o += "\n      },\n      \"extensions\": [";
        for (size_t k = 0; k < r.extensions.size(); ++k) o += std::string(k ? "," : "") + "\n        " + quoted(r.extensions[k]);
        o += "\n      ]\n    }";
    }
    return o + "\n  ]\n}\n";
}

int fail(const std::string& message) {
    std::fprintf(stderr, "glprobe: %s\n", message.c_str());
    return 2;
}

} // namespace

int main(int argc, char** argv) {
    const char* out = nullptr;
    if (argc == 3 && std::strcmp(argv[1], "--out") == 0) out = argv[2];
    else if (argc != 1) return fail("usage: glprobe [--out <file.json>]");

    // A window that is never shown: WGL needs one for its device context.
    const HWND window = CreateWindowExW(0, L"STATIC", L"glprobe", WS_POPUP, 0, 0, 16, 16, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    const HDC dc = window ? GetDC(window) : nullptr;
    if (!dc) return fail(lastError("CreateWindow"));
    PIXELFORMATDESCRIPTOR format{};
    format.nSize = sizeof format;
    format.nVersion = 1;
    format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    format.iPixelType = PFD_TYPE_RGBA;
    format.cColorBits = 32;
    if (!SetPixelFormat(dc, ChoosePixelFormat(dc, &format), &format)) return fail(lastError("SetPixelFormat"));
    const HGLRC desktop = wglCreateContext(dc);
    if (!desktop || !wglMakeCurrent(dc, desktop)) return fail(lastError("wglCreateContext"));

    const std::string driver = text(GL_VENDOR) + " | " + text(GL_RENDERER) + " | " + text(GL_VERSION);
    std::printf("driver: %s\n", driver.c_str());
    const auto extensionsOf = proc<GetExtensionsString>("wglGetExtensionsStringARB");
    const std::string wglExtensions = extensionsOf ? extensionsOf(dc) : "";
    std::printf("WGL extensions: %s\n", wglExtensions.c_str());
    const auto createContext = proc<CreateContextAttribs>("wglCreateContextAttribsARB");
    const bool es2Profile = (" " + wglExtensions + " ").find(" WGL_EXT_create_context_es2_profile ") != std::string::npos;

    std::vector<Result> results;
    for (const int minor : {2, 1, 0}) {
        Result r;
        r.major = 3;
        r.minor = minor;
        if (!createContext || !es2Profile) {
            r.error = "the driver has no WGL_EXT_create_context_es2_profile";
        } else {
            const int attributes[] = {WGL_CONTEXT_MAJOR_VERSION, 3, WGL_CONTEXT_MINOR_VERSION, minor, WGL_CONTEXT_PROFILE_MASK,
                                      WGL_CONTEXT_ES2_PROFILE_BIT, WGL_CONTEXT_FLAGS, WGL_CONTEXT_DEBUG_BIT, 0};
            const HGLRC context = createContext(dc, nullptr, attributes);
            if (!context) {
                r.error = lastError("wglCreateContextAttribsARB");
            } else {
                if (wglMakeCurrent(dc, context)) query(r);
                else r.error = lastError("wglMakeCurrent");
                wglMakeCurrent(dc, desktop);
                wglDeleteContext(context);
            }
        }
        std::printf("\nES 3.%d: %s%s\n", minor, r.error.empty() ? "PASS" : "FAIL ", r.error.c_str());
        std::printf("  GL_VERSION  %s\n  GLSL        %s\n  GL_VENDOR   %s\n  GL_RENDERER %s\n  KHR_debug   %s\n", r.version.c_str(),
                    r.glsl.c_str(), r.vendor.c_str(), r.renderer.c_str(), r.debugMessage.c_str());
        for (const LimitResult& l : r.limits)
            std::printf("  %-42s %s\n", l.limit->name, l.value ? std::to_string(*l.value).c_str() : "GL ERROR");
        std::printf("  GL_EXTENSIONS (%zu)", r.extensions.size());
        for (const std::string& e : r.extensions) std::printf(" %s", e.c_str());
        std::printf("\n");
        results.push_back(std::move(r));
    }

    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(desktop);
    ReleaseDC(window, dc);
    DestroyWindow(window);

    if (out) {
        std::FILE* file = nullptr;
        if (fopen_s(&file, out, "wb") != 0 || !file) return fail(std::string("cannot write ") + out);
        const std::string s = json(results, driver);
        const bool written = std::fwrite(s.data(), 1, s.size(), file) == s.size();
        if (std::fclose(file) != 0 || !written) return fail(std::string("cannot write ") + out);
    }
    return results.front().error.empty() ? 0 : 1;
}
