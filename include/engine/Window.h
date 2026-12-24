#pragma once
// Native window (plan F2 Task 6; spec §5.2 platform/). Win32 for now (engine/platform/win32); X11 / Wayland,
// Cocoa / UIKit, Android and the Emscripten canvas come with their phases.
//
// The window owns DPI awareness (per-monitor v2 on Windows): sizes are physical pixels, dpiScale() is
// the monitor scale (1.0 = 96 DPI). Input is queued as platform-neutral events for the UI layer.
#include <engine/rhi/Types.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace eng::platform {

struct WindowDesc {
    std::string title = "eng"; // UTF-8
    uint32_t width = 1280;     // client area, physical pixels
    uint32_t height = 720;
    // For UI tests (plan F16, appended): the window ignores every mouse message without kMarkedMouse in its wParam, so the
    // real cursor over the window does not disturb the messages that a test posts. Win32 only.
    bool markedMouseOnly = false;
};

inline constexpr uint64_t kMarkedMouse = uint64_t{1} << 32; // Win32 uses the low 32 bits of a mouse message's wParam only

enum class Key : uint8_t {
    None, Tab, Left, Right, Up, Down, PageUp, PageDown, Home, End, Insert, Delete, Backspace, Space, Enter, Escape,
    A, C, V, X, Y, Z, F12, Ctrl, Shift, Alt,
    F, // plan F3 Task 8: the viewer's fit-camera key (appended: the earlier values keep their numbers)
    F1, // plan F5 Task 7: the viewer's console focus key (appended)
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

    // Error{2, ...} if the window cannot be created.
    static rhi::Result<std::unique_ptr<Window>> create(const WindowDesc& desc);
    virtual ~Window() = default;

    virtual void* nativeHandle() const = 0; // HWND on Windows
    virtual void pollEvents() = 0;          // handles every pending message, never blocks
    // Blocks until a message arrives or timeoutMs passes, then handles every pending message (the viewer's
    // minimised loop, plan F3 Task 1: no busy spin while nothing is drawn).
    virtual void waitEvents(uint32_t timeoutMs) = 0;
    virtual Size size() const = 0;          // client area in physical pixels; 0 x 0 while minimised
    virtual bool minimized() const = 0;
    virtual bool shouldClose() const = 0;   // the user closed the window
    virtual float dpiScale() const = 0;
    virtual std::vector<InputEvent> takeEvents() = 0; // input since the last call
    // Files dropped onto the window since the last call (UTF-8 paths, plan F3 Task 8: the viewer's drag-and-drop;
    // Win32 WM_DROPFILES, the window accepts drops from creation).
    virtual std::vector<std::string> takeDroppedFiles() = 0;

    // Programmatic control (viewer --script resize). The OS may clamp the size; size() tells the result.
    virtual void setClientSize(uint32_t width, uint32_t height) = 0;
    virtual void minimize() = 0;
    virtual void restore() = 0;
};

} // namespace eng::platform
