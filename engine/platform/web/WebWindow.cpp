// The canvas of a web page as a Window (plan F10 Task 16). The page owns the canvas and decides its size.
//
// The listeners of the page only queue what they hear, in JavaScript; pollEvents() fetches it. So no event enters the module
// while a call of it is suspended (JSPI).
//
//   mouse      as on the desktop. The wheel: 100 pixels or 3 lines are one notch
//   touch, pen fingers become the mouse events of TouchInput; a pen counts as a finger
//   keyboard   of the canvas while it has the focus. Tab stays with the browser, so that a user can leave the canvas
//   position   client pixels x scale; the scale is devicePixelRatio, at most 2
#include "platform/Window.h"
#include "platform/android/TouchInput.h"

#include <emscripten/em_js.h>

#include <cmath>
#include <utility>

namespace eng::platform {

namespace {

// The queue: numbers, one event after the other. The first one is the kind:
//   0 x y            move           4 code point         character
//   1 button down    mouse button   5 gained             focus
//   2 x y            wheel          6                    the pointer left
//   3 key down       key            7 ms n (id x y) * n  the touches that are down now
//                                   8                    the system took the touches away
EM_JS_DEPS(eng_window, "$UTF8ToString");
EM_JS(int, eng_window_open, (const char* selector, const int* keyCodes), {
    const canvas = document.querySelector(UTF8ToString(selector));
    if (!canvas) return 0;
    const names = ["ArrowLeft", "ArrowRight", "ArrowUp", "ArrowDown", "PageUp", "PageDown", "Home", "End", "Insert", "Delete",
                   "Backspace", " ", "Enter", "Escape", "Control", "Shift", "Alt", "F1", "a", "c", "f", "v", "x", "y", "z"];
    const codes = new Map(names.map((name, i) => [name, HEAP32[(keyCodes >> 2) + i]]));
    const events = [];
    const stop = new AbortController();
    const scale = () => Math.min(devicePixelRatio || 1, 2);
    const last = () => events[events.length - 1];
    const push = (...e) => { events.push(e); };
    const on = (type, listener, target = canvas) =>
        target.addEventListener(type, listener, { signal: stop.signal, passive: false });
    let buttons = 0; // of the mouse, as in PointerEvent.buttons
    const touches = new Map();
    const at = (e) => {
        const box = canvas.getBoundingClientRect();
        return [(e.clientX - box.left) * scale(), (e.clientY - box.top) * scale()];
    };
    // A long frame can hear many moves: only the newest one counts.
    const move = (e) => { last()?.[0] === 0 ? events.splice(-1, 1, [0, ...at(e)]) : push(0, ...at(e)); };
    const changeButtons = (now) => {
        for (let i = 0; i < 3; ++i) {
            if ((now ^ buttons) & (1 << i)) push(1, i, (now >> i) & 1);
        }
        buttons = now & 7;
    };
    const pushTouches = (e) => {
        const now = [7, e.timeStamp, touches.size];
        for (const [id, p] of touches) now.push(id, ...p);
        const old = last();
        const same = e.type === "pointermove" && old?.[0] === 7 && old.moved && old.length === now.length;
        now.moved = e.type === "pointermove";
        same ? events.splice(-1, 1, now) : events.push(now);
    };
    const pointer = (e) => {
        if (e.pointerType === "mouse") {
            move(e);
            changeButtons(e.buttons);
        } else {
            if (e.type === "pointerup") touches.delete(e.pointerId);
            else if (e.type === "pointerdown" || touches.has(e.pointerId)) touches.set(e.pointerId, at(e));
            else return; // a pen above the screen
            pushTouches(e);
        }
    };
    on("pointerdown", (e) => {
        canvas.focus({ preventScroll: true });
        try { canvas.setPointerCapture(e.pointerId); } catch { /* the pointer is gone already */ }
        pointer(e);
        e.preventDefault();
    });
    on("pointermove", pointer);
    on("pointerup", pointer);
    on("pointercancel", (e) => {
        if (e.pointerType === "mouse") return changeButtons(0);
        touches.clear();
        push(8);
    });
    on("pointerleave", (e) => { if (e.pointerType === "mouse" && !buttons) push(6); });
    on("contextmenu", (e) => e.preventDefault());
    on("wheel", (e) => {
        const perNotch = e.deltaMode === 1 ? 3 : e.deltaMode === 2 ? 1 : e.ctrlKey ? 10 : 100; // ctrlKey: a pinch on a touch pad
        move(e);
        push(2, -e.deltaX / perNotch, -e.deltaY / perNotch);
        e.preventDefault();
    });
    const key = (e) => {
        const code = codes.get(e.key.length === 1 ? e.key.toLowerCase() : e.key);
        const command = (e.ctrlKey || e.metaKey) && !e.getModifierState("AltGraph");
        const down = e.type === "keydown";
        if (code !== undefined) push(3, code, down ? 1 : 0);
        if (down && !command && [...e.key].length === 1) push(4, e.key.codePointAt(0));
        if (code !== undefined && !command && !e.altKey && !["Control", "Shift", "Alt"].includes(e.key)) e.preventDefault();
    };
    on("keydown", key);
    on("keyup", key);
    on("focus", () => push(5, 1));
    on("blur", () => push(5, 0));
    Module["engWindow"] = { canvas, events, scale, stop };
    return 1;
});
EM_JS(void, eng_window_close, (), {
    Module["engWindow"].stop.abort();
    delete Module["engWindow"];
});
// The queued events as numbers; the count is what `out` needs. Nothing is taken when it is more than `capacity`.
EM_JS(int, eng_window_take, (double* out, int capacity), {
    const { events } = Module["engWindow"];
    const count = events.reduce((n, e) => n + e.length, 0);
    if (count <= capacity) {
        HEAPF64.set(events.flat(), out >> 3);
        events.length = 0;
    }
    return count;
});
EM_JS(double, eng_window_scale, (), { return Module["engWindow"].scale(); });
EM_JS(int, eng_window_size, (int axis), {
    const { canvas, scale } = Module["engWindow"];
    return Math.round((axis ? canvas.clientHeight : canvas.clientWidth) * scale());
});
EM_JS(int, eng_window_hidden, (), { return document.hidden ? 1 : 0; });

// In the order of `names` above.
constexpr Key kKeys[] = {Key::Left, Key::Right, Key::Up, Key::Down, Key::PageUp, Key::PageDown, Key::Home, Key::End, Key::Insert,
                         Key::Delete, Key::Backspace, Key::Space, Key::Enter, Key::Escape, Key::Ctrl, Key::Shift, Key::Alt, Key::F1,
                         Key::A, Key::C, Key::F, Key::V, Key::X, Key::Y, Key::Z};

class WebWindow final : public Window {
public:
    explicit WebWindow(std::string canvas) : canvas_(std::move(canvas)) {}
    ~WebWindow() override {
        if (open_) {
            eng_window_close();
        }
    }

    Result<void> init() {
        int codes[std::size(kKeys)];
        for (size_t i = 0; i < std::size(kKeys); ++i) {
            codes[i] = static_cast<int>(i);
        }
        open_ = eng_window_open(canvas_.c_str(), codes) != 0;
        if (!open_) {
            return std::unexpected(Error{2, "window: the page has no canvas '" + canvas_ + "'"});
        }
        touch_ = TouchInput(8.0f * dpiScale());
        return {};
    }

    void* nativeHandle() const override { return const_cast<char*>(canvas_.c_str()); }
    void* nativeDisplay() const override { return nullptr; }
    rhi::WindowSystem windowSystem() const override { return rhi::WindowSystem::Default; }

    void pollEvents() override {
        std::vector<double> in(static_cast<size_t>(eng_window_take(nullptr, 0)));
        if (in.empty()) {
            return;
        }
        eng_window_take(in.data(), static_cast<int>(in.size()));
        const auto add = [this](const std::vector<InputEvent>& more) { events_.insert(events_.end(), more.begin(), more.end()); };
        for (size_t i = 0; i < in.size();) {
            const auto next = [&] { return in[i++]; };
            InputEvent e;
            using T = InputEvent::Type;
            switch (static_cast<int>(next())) {
            case 0:
            case 2:
                e.type = in[i - 1] == 0 ? T::MouseMove : T::MouseWheel;
                e.x = static_cast<float>(next());
                e.y = static_cast<float>(next());
                break;
            case 1:
                e.type = T::MouseButton;
                e.button = static_cast<int>(next());
                e.down = next() != 0;
                break;
            case 3:
                e.type = T::Key;
                e.key = kKeys[static_cast<size_t>(next())];
                e.down = next() != 0;
                break;
            case 4:
                e.type = T::Char;
                e.ch = static_cast<uint32_t>(next());
                break;
            case 5:
                e.type = T::Focus;
                e.down = next() != 0;
                break;
            case 6: e.type = T::MouseLeave; break;
            case 7: {
                const double seconds = next() / 1000.0;
                std::vector<Touch> touches(static_cast<size_t>(next()));
                for (Touch& t : touches) {
                    t.id = static_cast<int32_t>(next());
                    t.x = static_cast<float>(next());
                    t.y = static_cast<float>(next());
                }
                add(touch_.feed(touches, seconds));
                continue;
            }
            default: add(touch_.cancel()); continue;
            }
            events_.push_back(e);
        }
    }
    void waitEvents(uint32_t) override { pollEvents(); } // a page must not block: its frames come from requestAnimationFrame

    Size size() const override {
        if (minimized()) {
            return {};
        }
        return {static_cast<uint32_t>(eng_window_size(0)), static_cast<uint32_t>(eng_window_size(1))};
    }
    Position position() const override { return {}; }
    bool minimized() const override { return eng_window_hidden() != 0; }
    bool shouldClose() const override { return false; }
    float dpiScale() const override { return static_cast<float>(eng_window_scale()); }
    std::vector<InputEvent> takeEvents() override { return std::exchange(events_, {}); }
    std::vector<std::string> takeDroppedFiles() override { return {}; } // the page takes them (apps/web/app.js)

    // The page decides these.
    void setClientSize(uint32_t, uint32_t) override {}
    void minimize() override {}
    void restore() override {}

private:
    std::string canvas_;
    bool open_ = false;
    TouchInput touch_;
    std::vector<InputEvent> events_;
};

} // namespace

rhi::Result<std::unique_ptr<Window>> Window::create(const WindowDesc& desc) {
    if (desc.system && *desc.system != rhi::WindowSystem::Default) {
        return std::unexpected(rhi::Error{2, "window: a web page has no window system"});
    }
    auto w = std::make_unique<WebWindow>(desc.canvas);
    if (auto r = w->init(); !r) {
        return std::unexpected(r.error());
    }
    return w;
}

} // namespace eng::platform
