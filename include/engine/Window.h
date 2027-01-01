#pragma once
// Native window (spec §5.2 platform/): Win32 on Windows, X11 or Wayland on Linux, Cocoa on macOS, the app's window on Android. A
// host may bring its own window instead: the renderer needs only its native handle (RendererDesc::window), Renderer::beginUi only
// InputEvents.
//
// Thread: the thread that created a Window makes every call on it and destroys it (the operating system delivers its messages
// there); with a Renderer on it, that is the render thread. Destroy the Renderer (or call its finish()) before the Window.
// macOS: that is the main thread; create is Error{2} on another one.
// Errors: only create can fail. The host uses the class, it does not derive from it: new pure virtual functions are additions.
//
// The window owns DPI awareness (per-monitor v2 on Windows): sizes are physical pixels, dpiScale() is
// the monitor scale (1.0 = 96 DPI; macOS: pixels per point). Input is queued as platform-neutral events for the UI layer.
#include <engine/rhi/Types.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace eng::platform {

struct WindowDesc {
    std::string title = "eng"; // UTF-8
    uint32_t width = 1280;     // client area, physical pixels
    uint32_t height = 720;
    // Outer top-left corner in screen pixels (Window::position()); the OS chooses the place unless both are set. Wayland:
    // ignored (logged once). macOS: pixels of the screen with the menu bar, on every screen.
    std::optional<int32_t> x, y;
    // For UI tests (plan F16, appended): the window ignores every mouse message without kMarkedMouse in its wParam, so the
    // real cursor over the window does not disturb the messages that a test posts. Win32 only: Error{2} elsewhere.
    bool markedMouseOnly = false;
    // The window system to use. Unset (or Default): the environment variable ENG_WINDOW_SYSTEM (x11 | wayland), else the
    // platform's choice. Windows has only Win32 and macOS only MetalLayer; they do not read the variable, and any other value
    // is Error{2}. Linux takes Wayland when WAYLAND_DISPLAY is set and the compositor draws title bars, else X11 when DISPLAY
    // is set; the log says why.
    // A chosen Wayland window has no title bar on a compositor that draws none (GNOME).
    std::optional<rhi::WindowSystem> system;
    // Android: the android_app* of the NDK's native_app_glue, whose thread makes every call on the window; the other members
    // have no meaning there. create waits until the system has given the app its window; the system can take it away again:
    // size() is 0 x 0 and nativeHandle() null then (Renderer::setWindow). Null on every other system.
    void* nativeApp = nullptr;
    // Android: called inside pollEvents / waitEvents just before the system takes the window. Let go of it there
    // (Renderer::setWindow with a null handle): the system waits for the end of the call, not longer.
    std::function<void()> onWindowLost;
    // The canvas of a web page: a CSS selector, also what nativeHandle() points to. Ignored by the other platforms. The page
    // decides the size and the title: width, height, title, x and y are not used, setClientSize, minimize and restore do
    // nothing, and a hidden page counts as minimised.
    std::string canvas = "#canvas";
};

inline constexpr uint64_t kMarkedMouse = uint64_t{1} << 32; // Win32 uses the low 32 bits of a mouse message's wParam only

enum class Key : uint8_t {
    None, Tab, Left, Right, Up, Down, PageUp, PageDown, Home, End, Insert, Delete, Backspace, Space, Enter, Escape,
    A, C, V, X, Y, Z, F12, Ctrl, Shift, Alt,
    F, F1, // new keys are appended: the earlier values keep their numbers
};

struct InputEvent {
    // MouseLeave (plan F16 Task 7, appended): the pointer left the client area; the next MouseMove brings it back. Not sent
    // while a button is held: the moves go on then, with positions outside the client area.
    enum class Type : uint8_t { MouseMove, MouseButton, MouseWheel, Key, Char, Focus, MouseLeave };
    Type type = Type::MouseMove;
    float x = 0.0f, y = 0.0f; // MouseMove: client pixels; MouseWheel: x = horizontal, y = vertical notches
    int button = 0;           // MouseButton: 0 left, 1 right, 2 middle
    bool down = false;        // MouseButton / Key: pressed; Focus: gained
    Key key = Key::None;
    uint32_t ch = 0;          // Char: Unicode code point
};

class Window {
public:
    struct Size {
        uint32_t width = 0, height = 0;
        friend bool operator==(Size, Size) = default;
    };
    struct Position {
        int32_t x = 0, y = 0;
        friend bool operator==(Position, Position) = default;
    };

    // Shows the window. Error{2, ...} if it cannot be created. Wayland: it appears with the first presented frame.
    static rhi::Result<std::unique_ptr<Window>> create(const WindowDesc& desc);
    virtual ~Window() = default;

    // HWND, xcb_window_t, wl_surface*, CAMetalLayer*, ANativeWindow* (rhi::WindowSystem); null while Android has none.
    virtual void* nativeHandle() const = 0;
    virtual void pollEvents() = 0;          // handles every pending message, never blocks
    // Blocks until a message arrives or timeoutMs passes, then handles every pending message (for a
    // minimised window: no busy spin while nothing is drawn).
    virtual void waitEvents(uint32_t timeoutMs) = 0;
    virtual Size size() const = 0;          // client area in physical pixels; 0 x 0 while minimised
    virtual Position position() const = 0;  // outer top-left corner in screen pixels (WindowDesc::x, y); Wayland: always {0, 0}
    // Wayland: a compositor does not tell a client that it is minimised; true while it says that nothing of the window is
    // visible (xdg_toplevel `suspended`), which not every compositor does.
    virtual bool minimized() const = 0;
    virtual bool shouldClose() const = 0;   // the user asked to close it; it stays open until the host destroys it
    // Wayland: fractional-scale-v1, else the scale of the output. The compositor tells it when the window appears, not before.
    virtual float dpiScale() const = 0;
    virtual std::vector<InputEvent> takeEvents() = 0; // input since the last call
    // Files dropped onto the window since the last call (UTF-8 paths; Win32 WM_DROPFILES, X11 XDND, Wayland
    // wl_data_device, macOS NSPasteboardTypeFileURL; the window accepts drops from creation).
    virtual std::vector<std::string> takeDroppedFiles() = 0;

    // Programmatic control; pending messages are handled as in pollEvents. The OS may clamp the size: size() tells the result.
    // setClientSize restores a minimised window. X11: minimize and restore need a window manager, without one they do nothing.
    // Wayland: restore has no effect (there is no such request; logged once), also in setClientSize, whose size is that of the
    // next presented frame; a maximised, tiled or full-screen window keeps the compositor's size.
    virtual void setClientSize(uint32_t width, uint32_t height) = 0;
    virtual void minimize() = 0;
    virtual void restore() = 0;

    // With nativeHandle(), the members of eng::NativeWindow (nativeWindowOf, engine/Renderer.h).
    virtual rhi::WindowSystem windowSystem() const = 0;
    virtual void* nativeDisplay() const = 0; // null on Windows and macOS
};

} // namespace eng::platform
