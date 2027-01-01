// What Vulkan and OpenGL ES of an Android device or emulator can do (plan F11 Task 2). Without engine code.
//
// usage: android_probe <check>     one check per process, so that a crash stops only that check
//   vulkan.device  vulkan.formats  vulkan.layer  vulkan.surface  gles
// Prints one JSON object. Exit code: 0 = answered, 1 = the check could not run (the object has "error"), 2 = usage.
#include <EGL/egl.h>
#include <GLES3/gl32.h>
#include <media/NdkImageReader.h>
#include <vulkan/vulkan.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

struct Json { // enough for flat objects of our own names; strings are driver names without control characters
    std::string text = "{";
    void raw(const char* key, const std::string& value) {
        text += (text.size() > 1 ? ", " : "") + std::string("\"") + key + "\": " + value;
    }
    void str(const char* key, const std::string& value) {
        std::string s;
        for (const char c : value) {
            s += c == '"' || c == '\\' ? std::string("\\") + c : std::string(1, c);
        }
        raw(key, "\"" + s + "\"");
    }
    void num(const char* key, double v) {
        char b[40];
        std::snprintf(b, sizeof(b), "%.15g", v);
        raw(key, b);
    }
    void flag(const char* key, bool v) { raw(key, v ? "true" : "false"); }
    int done(int code) {
        std::printf("%s}\n", text.c_str());
        return code;
    }
    int fail(const std::string& why) {
        str("error", why);
        return done(1);
    }
};

std::string version(uint32_t v) {
    return std::to_string(VK_API_VERSION_MAJOR(v)) + "." + std::to_string(VK_API_VERSION_MINOR(v)) + "." +
           std::to_string(VK_API_VERSION_PATCH(v));
}

struct Vulkan {
    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice device = VK_NULL_HANDLE;
    std::string error;
    explicit Vulkan(std::vector<const char*> extensions = {}) {
        uint32_t v = VK_API_VERSION_1_0;
        vkEnumerateInstanceVersion(&v);
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.apiVersion = VK_API_VERSION_1_3;
        VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        ci.pApplicationInfo = &app;
        ci.enabledExtensionCount = uint32_t(extensions.size());
        ci.ppEnabledExtensionNames = extensions.data();
        if (const VkResult r = vkCreateInstance(&ci, nullptr, &instance); r != VK_SUCCESS) {
            error = "vkCreateInstance " + std::to_string(r);
            return;
        }
        uint32_t n = 1;
        const VkResult r = vkEnumeratePhysicalDevices(instance, &n, &device);
        if (n == 0 || r < 0) {
            error = "no physical device (" + std::to_string(r) + ")";
        }
    }
};

std::vector<VkExtensionProperties> deviceExtensions(VkPhysicalDevice d) {
    uint32_t n = 0;
    vkEnumerateDeviceExtensionProperties(d, nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> e(n);
    vkEnumerateDeviceExtensionProperties(d, nullptr, &n, e.data());
    return e;
}

bool has(const std::vector<VkExtensionProperties>& e, const char* name) {
    for (const auto& x : e) {
        if (std::strcmp(x.extensionName, name) == 0) {
            return true;
        }
    }
    return false;
}

std::string names(const std::vector<VkExtensionProperties>& e) {
    std::string s = "[";
    for (const auto& x : e) {
        s += (s.size() > 1 ? ", \"" : "\"") + std::string(x.extensionName) + "\"";
    }
    return s + "]";
}

int vulkanDevice(Json j) {
    uint32_t loader = VK_API_VERSION_1_0;
    vkEnumerateInstanceVersion(&loader);
    j.str("loader", version(loader));
    uint32_t n = 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> ie(n);
    vkEnumerateInstanceExtensionProperties(nullptr, &n, ie.data());
    j.raw("instanceExtensions", names(ie));
    const Vulkan vk;
    if (!vk.error.empty()) {
        return j.fail(vk.error);
    }
    VkPhysicalDeviceDriverProperties driver{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
    VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &driver};
    vkGetPhysicalDeviceProperties2(vk.device, &p2);
    const VkPhysicalDeviceProperties& p = p2.properties;
    const auto e = deviceExtensions(vk.device);
    j.str("name", p.deviceName);
    j.str("api", version(p.apiVersion));
    j.str("driver", std::string(driver.driverName) + " " + driver.driverInfo);
    j.num("type", p.deviceType);
    j.num("vendor", p.vendorID);
    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    if (p.apiVersion >= VK_API_VERSION_1_3) {
        f2.pNext = &f13;
    }
    vkGetPhysicalDeviceFeatures2(vk.device, &f2);
    j.flag("dynamicRendering", f13.dynamicRendering == VK_TRUE || has(e, VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME));
    j.flag("maintenance5", has(e, VK_KHR_MAINTENANCE_5_EXTENSION_NAME));
    j.flag("samplerAnisotropy", f2.features.samplerAnisotropy == VK_TRUE);
    const VkPhysicalDeviceLimits& l = p.limits;
    j.num("maxImageDimension2D", l.maxImageDimension2D);
    j.num("maxUniformBufferRange", l.maxUniformBufferRange);
    j.num("maxPerStageSampledImages", l.maxPerStageDescriptorSampledImages);
    j.num("maxPerStageSamplers", l.maxPerStageDescriptorSamplers);
    j.num("maxPerStageStorageBuffers", l.maxPerStageDescriptorStorageBuffers);
    j.num("maxVertexInputAttributes", l.maxVertexInputAttributes);
    j.num("framebufferColorSampleCounts", l.framebufferColorSampleCounts);
    j.raw("deviceExtensions", names(e));
    return j.done(0);
}

int vulkanFormats(Json j) {
    const Vulkan vk;
    if (!vk.error.empty()) {
        return j.fail(vk.error);
    }
    VkPhysicalDeviceFeatures f{};
    vkGetPhysicalDeviceFeatures(vk.device, &f);
    j.flag("bc", f.textureCompressionBC == VK_TRUE);
    j.flag("etc2", f.textureCompressionETC2 == VK_TRUE);
    j.flag("astc", f.textureCompressionASTC_LDR == VK_TRUE);
    const struct {
        const char* name;
        VkFormat format;
    } formats[] = {{"RGBA32_FLOAT", VK_FORMAT_R32G32B32A32_SFLOAT}, {"RGBA16_FLOAT", VK_FORMAT_R16G16B16A16_SFLOAT},
                   {"R11G11B10_FLOAT", VK_FORMAT_B10G11R11_UFLOAT_PACK32}, {"BGRA8_SRGB", VK_FORMAT_B8G8R8A8_SRGB},
                   {"RGBA8_SRGB", VK_FORMAT_R8G8B8A8_SRGB}, {"D32_FLOAT", VK_FORMAT_D32_SFLOAT},
                   {"D24_UNORM_S8_UINT", VK_FORMAT_D24_UNORM_S8_UINT}, {"BC7_SRGB", VK_FORMAT_BC7_SRGB_BLOCK},
                   {"ETC2_RGBA8_SRGB", VK_FORMAT_ETC2_R8G8B8A8_SRGB_BLOCK}, {"ASTC_4x4_SRGB", VK_FORMAT_ASTC_4x4_SRGB_BLOCK}};
    for (const auto& x : formats) {
        VkFormatProperties p{};
        vkGetPhysicalDeviceFormatProperties(vk.device, x.format, &p);
        const VkFormatFeatureFlags o = p.optimalTilingFeatures;
        std::string s;
        s += o & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT ? "sample " : "";
        s += o & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT ? "filter " : "";
        s += o & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT ? "render " : "";
        s += o & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT ? "blend " : "";
        s += o & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT ? "depth " : "";
        j.str(x.name, s.empty() ? "none" : s.substr(0, s.size() - 1));
    }
    return j.done(0);
}

int vulkanLayer(Json j) {
    uint32_t n = 0;
    vkEnumerateInstanceLayerProperties(&n, nullptr);
    std::vector<VkLayerProperties> layers(n);
    vkEnumerateInstanceLayerProperties(&n, layers.data());
    for (const VkLayerProperties& l : layers) {
        if (std::strcmp(l.layerName, "VK_LAYER_KHRONOS_validation") == 0) {
            uint32_t en = 0;
            vkEnumerateInstanceExtensionProperties(l.layerName, &en, nullptr);
            std::vector<VkExtensionProperties> e(en);
            vkEnumerateInstanceExtensionProperties(l.layerName, &en, e.data());
            j.str("version", version(l.specVersion));
            j.flag("layerSettings", has(e, "VK_EXT_layer_settings"));
            j.flag("debugUtils", has(e, VK_EXT_DEBUG_UTILS_EXTENSION_NAME));
            return j.done(0);
        }
    }
    return j.fail("VK_LAYER_KHRONOS_validation is not among " + std::to_string(n) + " layers");
}

int vulkanSurface(Json j) {
    AImageReader* reader = nullptr;
    ANativeWindow* window = nullptr;
    if (AImageReader_newWithUsage(320, 240, AIMAGE_FORMAT_RGBA_8888, AHARDWAREBUFFER_USAGE_GPU_FRAMEBUFFER, 3, &reader) != AMEDIA_OK ||
        AImageReader_getWindow(reader, &window) != AMEDIA_OK) {
        return j.fail("no AImageReader window");
    }
    const Vulkan vk({VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME});
    if (!vk.error.empty()) {
        return j.fail(vk.error);
    }
    VkAndroidSurfaceCreateInfoKHR ci{VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR};
    ci.window = window;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    if (const VkResult r = vkCreateAndroidSurfaceKHR(vk.instance, &ci, nullptr, &surface); r != VK_SUCCESS) {
        return j.fail("vkCreateAndroidSurfaceKHR " + std::to_string(r));
    }
    VkSurfaceCapabilitiesKHR c{};
    if (const VkResult r = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(vk.device, surface, &c); r != VK_SUCCESS) {
        return j.fail("vkGetPhysicalDeviceSurfaceCapabilitiesKHR " + std::to_string(r));
    }
    j.num("width", c.currentExtent.width);
    j.num("height", c.currentExtent.height);
    j.num("minImageCount", c.minImageCount);
    j.num("maxImageCount", c.maxImageCount);
    j.num("supportedCompositeAlpha", c.supportedCompositeAlpha); // 1 opaque, 2 pre-, 4 post-multiplied, 8 inherit
    j.num("supportedTransforms", c.supportedTransforms);
    j.num("currentTransform", c.currentTransform);
    j.num("supportedUsageFlags", c.supportedUsageFlags);
    uint32_t n = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(vk.device, surface, &n, nullptr);
    std::vector<VkSurfaceFormatKHR> f(n);
    vkGetPhysicalDeviceSurfaceFormatsKHR(vk.device, surface, &n, f.data());
    std::string s = "[";
    for (const auto& x : f) {
        s += (s.size() > 1 ? ", [" : "[") + std::to_string(x.format) + ", " + std::to_string(x.colorSpace) + "]";
    }
    j.raw("formats", s + "]"); // VkFormat, VkColorSpaceKHR: 37 RGBA8_UNORM, 43 RGBA8_SRGB, 44 BGRA8_UNORM, 50 BGRA8_SRGB
    vkGetPhysicalDeviceSurfacePresentModesKHR(vk.device, surface, &n, nullptr);
    std::vector<VkPresentModeKHR> m(n);
    vkGetPhysicalDeviceSurfacePresentModesKHR(vk.device, surface, &n, m.data());
    s = "[";
    for (const auto x : m) {
        s += (s.size() > 1 ? ", " : "") + std::to_string(x);
    }
    j.raw("presentModes", s + "]"); // 0 immediate, 1 mailbox, 2 fifo
    return j.done(0);
}

// The encoding of a window's framebuffer: what was asked for, and what GL says (0x2601 linear, 0x8C40 sRGB).
void glesWindow(Json& j, EGLDisplay d, EGLConfig config, EGLContext c) {
    for (const bool srgb : {false, true}) {
        AImageReader* reader = nullptr;
        ANativeWindow* window = nullptr;
        const char* const key = srgb ? "windowSrgb" : "windowLinear";
        if (AImageReader_newWithUsage(64, 32, AIMAGE_FORMAT_RGBA_8888, AHARDWAREBUFFER_USAGE_GPU_FRAMEBUFFER, 3, &reader) != AMEDIA_OK ||
            AImageReader_getWindow(reader, &window) != AMEDIA_OK) {
            j.str(key, "no AImageReader window");
            continue;
        }
        const EGLint sa[] = {0x309D /* EGL_GL_COLORSPACE_KHR */, 0x3089 /* EGL_GL_COLORSPACE_SRGB_KHR */, EGL_NONE};
        EGLSurface s = eglCreateWindowSurface(d, config, window, srgb ? sa : nullptr);
        if (s == EGL_NO_SURFACE || !eglMakeCurrent(d, s, s, c)) {
            j.str(key, "no surface, EGL error " + std::to_string(eglGetError()));
            continue;
        }
        EGLint width = 0, height = 0;
        eglQuerySurface(d, s, EGL_WIDTH, &width);
        eglQuerySurface(d, s, EGL_HEIGHT, &height);
        GLint encoding = -1;
        glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_BACK, GL_FRAMEBUFFER_ATTACHMENT_COLOR_ENCODING, &encoding);
        const GLenum error = glGetError();
        const bool swapped = eglSwapBuffers(d, s) == EGL_TRUE;
        j.str(key, std::to_string(width) + "x" + std::to_string(height) + ", encoding " + std::to_string(encoding) + ", GL error " +
                       std::to_string(error) + ", swap " + (swapped ? "ok" : "EGL error " + std::to_string(eglGetError())));
    }
}

int gles(Json j) {
    EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint major = 0, minor = 0;
    if (!eglInitialize(d, &major, &minor)) {
        return j.fail("eglInitialize " + std::to_string(eglGetError()));
    }
    j.str("egl", eglQueryString(d, EGL_VERSION));
    j.str("eglExtensions", eglQueryString(d, EGL_EXTENSIONS));
    const EGLint ca[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RED_SIZE, 8, EGL_NONE};
    EGLConfig config = nullptr;
    EGLint n = 0;
    if (!eglChooseConfig(d, ca, &config, 1, &n) || n == 0) {
        return j.fail("no EGL config for ES 3");
    }
    const EGLint pa[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
    EGLSurface surface = eglCreatePbufferSurface(d, config, pa);
    for (const int v : {32, 31, 30}) {
        const EGLint xa[] = {EGL_CONTEXT_MAJOR_VERSION, v / 10, EGL_CONTEXT_MINOR_VERSION, v % 10, EGL_NONE};
        EGLContext c = eglCreateContext(d, config, EGL_NO_CONTEXT, xa);
        if (c == EGL_NO_CONTEXT || !eglMakeCurrent(d, surface, surface, c)) {
            j.str(("es" + std::to_string(v)).c_str(), "no context, EGL error " + std::to_string(eglGetError()));
            continue;
        }
        const auto text = [](GLenum e) { return std::string(reinterpret_cast<const char*>(glGetString(e))); };
        j.str(("es" + std::to_string(v)).c_str(), text(GL_VERSION));
        j.str("renderer", text(GL_RENDERER));
        const struct {
            const char* name;
            GLenum e;
        } limits[] = {{"MAX_TEXTURE_IMAGE_UNITS", GL_MAX_TEXTURE_IMAGE_UNITS}, {"MAX_UNIFORM_BLOCK_SIZE", GL_MAX_UNIFORM_BLOCK_SIZE},
                      {"MAX_VARYING_VECTORS", GL_MAX_VARYING_VECTORS}, {"MAX_VERTEX_UNIFORM_BLOCKS", GL_MAX_VERTEX_UNIFORM_BLOCKS},
                      {"MAX_VERTEX_SHADER_STORAGE_BLOCKS", GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS},
                      {"MAX_FRAGMENT_SHADER_STORAGE_BLOCKS", GL_MAX_FRAGMENT_SHADER_STORAGE_BLOCKS},
                      {"MAX_COMPUTE_SHADER_STORAGE_BLOCKS", GL_MAX_COMPUTE_SHADER_STORAGE_BLOCKS}};
        for (const auto& l : limits) {
            GLint x = -1; // stays -1 when the version does not know the limit
            glGetIntegerv(l.e, &x);
            j.num(l.name, x);
        }
        while (glGetError() != GL_NO_ERROR) {
        }
        j.str("extensions", text(GL_EXTENSIONS));
        glesWindow(j, d, config, c);
        return j.done(0); // the highest version that works
    }
    return j.fail("no ES 3 context");
}

} // namespace

int main(int argc, char** argv) {
    const std::string check = argc == 2 ? argv[1] : "";
    const struct {
        const char* name;
        int (*run)(Json);
    } checks[] = {{"vulkan.device", vulkanDevice}, {"vulkan.formats", vulkanFormats}, {"vulkan.layer", vulkanLayer},
                  {"vulkan.surface", vulkanSurface}, {"gles", gles}};
    for (const auto& c : checks) {
        if (check == c.name) {
            return c.run(Json{});
        }
    }
    std::fprintf(stderr, "usage: android_probe vulkan.device|vulkan.formats|vulkan.layer|vulkan.surface|gles\n");
    return 2;
}
