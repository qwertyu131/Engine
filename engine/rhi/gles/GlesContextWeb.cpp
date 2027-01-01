// OpenGL ES in a browser: a WebGL2 context, version 300 (plan F10 Task 7). A context belongs to one canvas for its whole life:
// SwapchainDesc::nativeWindow is a CSS selector, and without one a canvas is made that is not in the page.
#include "GlesContext.h"

#include <emscripten/em_js.h>
#include <emscripten/html5.h>
#include <emscripten/html5_webgl.h>

#include <format>
#include <string>

namespace eng::rhi {

namespace {

// A canvas that is not in the page, found by emscripten through specialHTMLTargets. Its name needs no selector syntax.
EM_JS_DEPS(eng_gles_context, "$specialHTMLTargets,$GL");
EM_JS(void, eng_gles_make_canvas, (), {
    if (!specialHTMLTargets["!engine-gles"]) {
        const canvas = typeof OffscreenCanvas != "undefined" ? new OffscreenCanvas(16, 16) : document.createElement("canvas");
        specialHTMLTargets["!engine-gles"] = canvas;
    }
});
// The browser links in its GPU process, and a question about the program stops the thread of the page until that is done: 3 to
// 15 s for the large ones. A fence behind the link says when the answer is there, and the page lives meanwhile (JSPI). Not in a
// hidden page: nobody waits for an answer of it, and the browser slows its timers down to one per second and less.
EM_ASYNC_JS(void, eng_gles_link_done, (), {
    if (document.hidden) return;
    const gl = GLctx;
    const fence = gl.fenceSync(gl.SYNC_GPU_COMMANDS_COMPLETE, 0);
    if (!fence) return; // the context is lost
    gl.flush();
    const start = performance.now();
    let hide;
    const hidden = new Promise((resolve) => { hide = resolve; });
    document.addEventListener("visibilitychange", hide);
    do {
        await Promise.race([hidden, new Promise((resolve) => { setTimeout(resolve, 1); })]); // the state of a fence changes between two tasks only
    } while (!document.hidden && gl.clientWaitSync(fence, 0, 0) === gl.TIMEOUT_EXPIRED && !gl.isContextLost() && performance.now() - start < 120000);
    document.removeEventListener("visibilitychange", hide);
    gl.deleteSync(fence);
});
EM_JS(void, eng_gles_drop_canvas, (), { delete specialHTMLTargets["!engine-gles"]; });

class WebContext final : public GlesContext {
public:
    ~WebContext() override {
        if (context_ > 0) {
            emscripten_webgl_destroy_context(context_);
        }
    }

    Result<void> init(const GlesContextDesc& desc) {
        if (desc.versionCap != 0 && desc.versionCap != 300) {
            return std::unexpected(Error{kExitNoBackend, "gles: a browser has WebGL2 = OpenGL ES 3.0 only"});
        }
        if (desc.nativeWindow) {
            canvas_ = static_cast<const char*>(desc.nativeWindow);
        } else {
            eng_gles_make_canvas(); // a new one for each device
        }
        EmscriptenWebGLContextAttributes a;
        emscripten_webgl_init_context_attributes(&a);
        a.majorVersion = 2;
        a.minorVersion = 0;
        a.alpha = a.depth = a.stencil = a.antialias = false; // the engine draws into its own targets
        a.powerPreference = EM_WEBGL_POWER_PREFERENCE_HIGH_PERFORMANCE;
        a.enableExtensionsByDefault = true;
        context_ = emscripten_webgl_create_context(canvas_.empty() ? "!engine-gles" : canvas_.c_str(), &a);
        if (canvas_.empty()) {
            eng_gles_drop_canvas(); // the context keeps it
        }
        if (context_ <= 0) {
            return std::unexpected(Error{kExitNoBackend, std::format("gles: no WebGL2 context ({})", context_)});
        }
        return makeCurrent(desc.nativeWindow);
    }

    int version() const override { return 300; }
    void* proc(const char* name) const override { return emscripten_webgl_get_proc_address(name); }

    Result<void> checkWindow(const SwapchainDesc& desc) const override {
        if (desc.windowSystem == WindowSystem::Default) {
            return {};
        }
        return std::unexpected(
            Error{kExitUsage, std::format("gles: createSwapchain needs a canvas, got {}", toString(desc.windowSystem))});
    }

    Result<void> makeCurrent(void* nativeWindow) override {
        if (nativeWindow && nativeWindow != window_) {
            const auto* selector = static_cast<const char*>(nativeWindow);
            if (canvas_ != selector) {
                return std::unexpected(Error{kExitUsage, std::format(
                                                       "gles: the WebGL2 context belongs to {}, not to the canvas '{}' "
                                                       "(DeviceDesc::nativeWindow)",
                                                       canvas_.empty() ? "no canvas of the page" : "'" + canvas_ + "'", selector)});
            }
            window_ = nativeWindow; // the same pointer is not read again: the text may be gone after createSwapchain
        }
        if (emscripten_is_webgl_context_lost(context_)) {
            return std::unexpected(Error{kExitDeviceLost, "gles: the WebGL2 context is lost"});
        }
        if (emscripten_webgl_get_current_context() != context_ &&
            emscripten_webgl_make_context_current(context_) != EMSCRIPTEN_RESULT_SUCCESS) {
            return std::unexpected(Error{kExitDeviceLost, "gles: the WebGL2 context cannot be made current"});
        }
        return {};
    }

    std::pair<uint32_t, uint32_t> fitWindow(uint32_t width, uint32_t height) override {
        int w = 0, h = 0;
        emscripten_get_canvas_element_size(canvas_.c_str(), &w, &h);
        if (w != int(width) || h != int(height)) { // setting the size also clears the canvas
            emscripten_set_canvas_element_size(canvas_.c_str(), int(width), int(height));
        }
        return {width, height};
    }

    Result<void> swap(bool) override { return {}; } // the browser shows the canvas when the task ends
    void waitForLink() override { eng_gles_link_done(); }

private:
    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context_ = 0;
    std::string canvas_; // empty: the one made here
    void* window_ = nullptr; // the last handle that named canvas_
};

} // namespace

Result<std::unique_ptr<GlesContext>> GlesContext::create(const GlesContextDesc& desc) {
    auto c = std::make_unique<WebContext>();
    if (auto r = c->init(desc); !r) {
        return std::unexpected(r.error());
    }
    return c;
}

} // namespace eng::rhi
