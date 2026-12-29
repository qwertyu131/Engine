// X11 window (plan F12 Task 5): xcb, the server's keymap through xkbcommon-x11, input as InputEvents, files through XDND.
// What needs a window manager (minimize, restore, the frame) has no effect without one.
#include "platform/linux/X11Window.h"

#include "core/Log.h"
#include "platform/linux/XkbKeys.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <poll.h>
#include <unistd.h>

#include <xcb/xcb.h>
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wkeyword-macro"
#endif
#define explicit explicit_ // the name of a field in xcb/xkb.h
#include <xcb/xkb.h>
#undef explicit
#if defined(__clang__)
#pragma clang diagnostic pop
#endif
#include <xkbcommon/xkbcommon-x11.h>

namespace eng::platform {

namespace {

struct Free {
    void operator()(void* p) const { std::free(p); }
};
template <class T>
using Reply = std::unique_ptr<T, Free>; // xcb gives malloc memory

// Every atom the window uses. The order is that of kAtomNames.
enum AtomIndex {
    WmProtocols, WmDeleteWindow, WmState, WmChangeState, NetWmName, NetWmPid, NetActiveWindow, NetFrameExtents,
    NetSupportingWmCheck, Utf8String, XdndAware, XdndEnter, XdndPosition, XdndStatus, XdndLeave, XdndDrop, XdndFinished,
    XdndSelection, XdndTypeList, XdndActionCopy, TextUriList, Incr, AtomCount
};
constexpr std::array<std::string_view, AtomCount> kAtomNames = {
    "WM_PROTOCOLS", "WM_DELETE_WINDOW", "WM_STATE", "WM_CHANGE_STATE", "_NET_WM_NAME", "_NET_WM_PID", "_NET_ACTIVE_WINDOW",
    "_NET_FRAME_EXTENTS", "_NET_SUPPORTING_WM_CHECK", "UTF8_STRING", "XdndAware", "XdndEnter", "XdndPosition", "XdndStatus",
    "XdndLeave", "XdndDrop", "XdndFinished", "XdndSelection", "XdndTypeList", "XdndActionCopy", "text/uri-list", "INCR"};

constexpr uint32_t kXdndVersion = 5;
constexpr uint32_t kXdndLowest = 3;     // the protocol's own rule: earlier versions are not compatible
constexpr uint32_t kIconicState = 3;    // ICCCM 4.1.3.1
constexpr uint32_t kAnswerMs = 1000;    // how long a call waits for the window manager before it returns
constexpr uint32_t kMaxExtent = 32767;  // coordinates are 16 bits, signed

uint32_t clampExtent(uint32_t v) { return std::clamp(v, 1u, kMaxExtent); } // a window of 0 is a protocol error

class X11Window final : public Window {
public:
    ~X11Window() override {
        if (window_) {
            xcb_destroy_window(conn_, window_);
        }
        xcb_disconnect(conn_); // also for a connection that failed; null is allowed
    }

    rhi::Result<void> init(const WindowDesc& desc) {
        int screenIndex = 0;
        conn_ = xcb_connect(nullptr, &screenIndex);
        if (xcb_connection_has_error(conn_)) {
            const char* display = std::getenv("DISPLAY");
            return fail(std::string("xcb_connect failed (") +
                        (display && *display ? "DISPLAY=" + std::string(display) : std::string("DISPLAY is not set")) + ")");
        }
        xcb_screen_iterator_t screens = xcb_setup_roots_iterator(xcb_get_setup(conn_));
        for (; screenIndex > 0 && screens.rem > 1; --screenIndex) {
            xcb_screen_next(&screens);
        }
        const xcb_screen_t& screen = *screens.data;
        root_ = screen.root;
        internAtoms();
        const bool haveKeyboard = initKeyboard(); // before the window: the keymap events are asked for first
        dpiScale_ = dpiScaleFromResources(property(root_, XCB_ATOM_RESOURCE_MANAGER));

        clientSize_ = {clampExtent(desc.width), clampExtent(desc.height)};
        const bool placed = desc.x && desc.y;
        const auto x = static_cast<int16_t>(std::clamp(placed ? *desc.x : 0, -32768, 32767));
        const auto y = static_cast<int16_t>(std::clamp(placed ? *desc.y : 0, -32768, 32767));
        const uint32_t events = XCB_EVENT_MASK_STRUCTURE_NOTIFY | XCB_EVENT_MASK_PROPERTY_CHANGE |
                                XCB_EVENT_MASK_FOCUS_CHANGE | XCB_EVENT_MASK_KEY_PRESS | XCB_EVENT_MASK_KEY_RELEASE |
                                XCB_EVENT_MASK_BUTTON_PRESS | XCB_EVENT_MASK_BUTTON_RELEASE | XCB_EVENT_MASK_POINTER_MOTION |
                                XCB_EVENT_MASK_ENTER_WINDOW | XCB_EVENT_MASK_LEAVE_WINDOW;
        const xcb_window_t window = xcb_generate_id(conn_);
        const xcb_void_cookie_t created = xcb_create_window_checked(
            conn_, XCB_COPY_FROM_PARENT, window, root_, x, y, static_cast<uint16_t>(clientSize_.width),
            static_cast<uint16_t>(clientSize_.height), 0, XCB_WINDOW_CLASS_INPUT_OUTPUT, screen.root_visual, XCB_CW_EVENT_MASK,
            &events);
        if (const Reply<xcb_generic_error_t> error{xcb_request_check(conn_, created)}) {
            return fail("xcb_create_window failed (error " + std::to_string(error->error_code) + ")");
        }
        window_ = window;

        setText(XCB_ATOM_WM_NAME, desc.title);
        setText(atoms_[NetWmName], desc.title);
        constexpr std::string_view kClass("eng\0eng\0", 8);
        xcb_change_property(conn_, XCB_PROP_MODE_REPLACE, window_, XCB_ATOM_WM_CLASS, XCB_ATOM_STRING, 8,
                            static_cast<uint32_t>(kClass.size()), kClass.data());
        // The process, and the machine that its number belongs to (the property is only valid together with it).
        if (char host[256] = {}; gethostname(host, sizeof(host) - 1) == 0) {
            setValues(atoms_[NetWmPid], XCB_ATOM_CARDINAL, std::array{static_cast<uint32_t>(getpid())});
            xcb_change_property(conn_, XCB_PROP_MODE_REPLACE, window_, XCB_ATOM_WM_CLIENT_MACHINE, XCB_ATOM_STRING, 8,
                                static_cast<uint32_t>(std::strlen(host)), host);
        }
        setValues(atoms_[WmProtocols], XCB_ATOM_ATOM, std::array{atoms_[WmDeleteWindow]});
        setValues(atoms_[XdndAware], XCB_ATOM_ATOM, std::array{xcb_atom_t{kXdndVersion}});
        // XWMHints: flags = InputHint, input = true: the window manager gives this window the keyboard focus.
        setValues(XCB_ATOM_WM_HINTS, XCB_ATOM_WM_HINTS, std::array<uint32_t, 9>{1, 1});
        if (placed) { // XSizeHints: flags = USPosition | PPosition; without them the window manager chooses the place
            setValues(XCB_ATOM_WM_NORMAL_HINTS, XCB_ATOM_WM_SIZE_HINTS,
                      std::array<uint32_t, 18>{1 | 4, static_cast<uint32_t>(int32_t{x}), static_cast<uint32_t>(int32_t{y})});
        }
        xcb_map_window(conn_, window_);
        waitFor([this] { return mapped_; });
        if (broken_) {
            return fail("the X server closed the connection");
        }
        if (!haveKeyboard) {
            ENG_LOG_WARN("window: the X server has no XKB extension, there is no keyboard input");
        }
        return {};
    }

    void* nativeHandle() const override { return reinterpret_cast<void*>(uintptr_t{window_}); }
    rhi::WindowSystem windowSystem() const override { return rhi::WindowSystem::Xcb; }
    void* nativeDisplay() const override { return conn_; }

    void pollEvents() override {
        while (const Reply<xcb_generic_event_t> event{xcb_poll_for_event(conn_)}) {
            handle(*event);
        }
        xcb_flush(conn_);
        if (!broken_ && xcb_connection_has_error(conn_)) {
            broken_ = close_ = true;
            ENG_LOG_ERROR("window: the X server closed the connection");
        }
    }

    void waitEvents(uint32_t timeoutMs) override {
        xcb_flush(conn_);
        // An event may be in xcb's queue already (read together with a reply): the socket says nothing about those.
        if (const Reply<xcb_generic_event_t> event{xcb_poll_for_event(conn_)}) {
            handle(*event);
        } else if (!xcb_connection_has_error(conn_)) {
            pollfd fd{xcb_get_file_descriptor(conn_), POLLIN, 0};
            ::poll(&fd, 1, static_cast<int>(std::min(timeoutMs, 0x7FFFFFFFu)));
        }
        pollEvents();
    }

    Size size() const override { return minimized_ ? Size{0, 0} : clientSize_; }

    Position position() const override {
        const Reply<xcb_translate_coordinates_reply_t> at{
            xcb_translate_coordinates_reply(conn_, xcb_translate_coordinates(conn_, window_, root_, 0, 0), nullptr)};
        if (!at) {
            return {};
        }
        const std::vector<uint32_t> frame = values(window_, atoms_[NetFrameExtents]); // left, right, top, bottom
        const bool framed = frame.size() >= 4;
        return {at->dst_x - (framed ? static_cast<int32_t>(frame[0]) : 0),
                at->dst_y - (framed ? static_cast<int32_t>(frame[2]) : 0)};
    }

    bool minimized() const override { return minimized_; }
    bool shouldClose() const override { return close_; }
    // Read once: a desktop that changes Xft.dpi while the program runs is not followed.
    float dpiScale() const override { return dpiScale_; }
    std::vector<InputEvent> takeEvents() override { return std::exchange(events_, {}); }
    std::vector<std::string> takeDroppedFiles() override { return std::exchange(dropped_, {}); }

    void setClientSize(uint32_t width, uint32_t height) override {
        pollEvents();
        if (minimized_) {
            restore();
        }
        const std::array<uint32_t, 2> size{clampExtent(width), clampExtent(height)};
        if (clientSize_ == Size{size[0], size[1]}) {
            return;
        }
        // The answer is a new size, or a synthetic ConfigureNotify when the window manager refuses (ICCCM 4.1.5). A real one
        // with the old size is something else, for example a move.
        resizeAnswered_ = false;
        resizeRequest_ = xcb_configure_window(conn_, window_, XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT, size.data())
                             .sequence;
        waitFor([this] { return resizeAnswered_; });
    }

    void minimize() override {
        if (!hasWindowManager()) {
            pollEvents();
            return;
        }
        sendToRoot(atoms_[WmChangeState], {kIconicState});
        waitFor([this] { return minimized_; });
    }

    void restore() override {
        if (!hasWindowManager()) {
            pollEvents();
            return;
        }
        xcb_map_window(conn_, window_);
        sendToRoot(atoms_[NetActiveWindow], {1 /* from an application */, XCB_CURRENT_TIME});
        waitFor([this] { return !minimized_; });
    }

private:
    using MessageData = std::array<uint32_t, 5>;

    static std::unexpected<rhi::Error> fail(const std::string& text) {
        return std::unexpected(rhi::Error{rhi::kExitUsage, "window: " + text});
    }

    void internAtoms() {
        std::array<xcb_intern_atom_cookie_t, AtomCount> cookies;
        for (size_t i = 0; i < AtomCount; ++i) {
            cookies[i] = xcb_intern_atom(conn_, 0, static_cast<uint16_t>(kAtomNames[i].size()), kAtomNames[i].data());
        }
        for (size_t i = 0; i < AtomCount; ++i) {
            const Reply<xcb_intern_atom_reply_t> reply{xcb_intern_atom_reply(conn_, cookies[i], nullptr)};
            atoms_[i] = reply ? reply->atom : xcb_atom_t{XCB_ATOM_NONE};
        }
    }

    // --- properties ---

    std::string property(xcb_window_t window, xcb_atom_t name, xcb_atom_t* type = nullptr) const {
        constexpr uint32_t kMaxWords = 1u << 24;
        const Reply<xcb_get_property_reply_t> reply{xcb_get_property_reply(
            conn_, xcb_get_property(conn_, 0, window, name, XCB_ATOM_ANY, 0, kMaxWords), nullptr)};
        if (type) {
            *type = reply ? reply->type : xcb_atom_t{XCB_ATOM_NONE};
        }
        return reply ? std::string(static_cast<const char*>(xcb_get_property_value(reply.get())),
                                   static_cast<size_t>(xcb_get_property_value_length(reply.get())))
                     : std::string();
    }

    std::vector<uint32_t> values(xcb_window_t window, xcb_atom_t name) const { // of a property with 32-bit items
        const std::string bytes = property(window, name);
        std::vector<uint32_t> out(bytes.size() / sizeof(uint32_t));
        std::memcpy(out.data(), bytes.data(), out.size() * sizeof(uint32_t));
        return out;
    }

    template <size_t N>
    void setValues(xcb_atom_t name, xcb_atom_t type, const std::array<uint32_t, N>& items) {
        xcb_change_property(conn_, XCB_PROP_MODE_REPLACE, window_, name, type, 32, N, items.data());
    }

    void setText(xcb_atom_t name, const std::string& utf8) {
        xcb_change_property(conn_, XCB_PROP_MODE_REPLACE, window_, name, atoms_[Utf8String], 8,
                            static_cast<uint32_t>(utf8.size()), utf8.data());
    }

    // --- messages ---

    void sendMessage(xcb_window_t to, xcb_window_t about, xcb_atom_t type, const MessageData& data, uint32_t mask) {
        xcb_client_message_event_t event{};
        event.response_type = XCB_CLIENT_MESSAGE;
        event.format = 32;
        event.window = about;
        event.type = type;
        std::copy(data.begin(), data.end(), event.data.data32);
        static_assert(sizeof(event) == 32);
        xcb_send_event(conn_, 0, to, mask, reinterpret_cast<const char*>(&event));
    }

    void sendToRoot(xcb_atom_t type, const MessageData& data) { // a request to the window manager
        sendMessage(root_, window_, type, data, XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY | XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT);
    }

    bool hasWindowManager() const { return !values(root_, atoms_[NetSupportingWmCheck]).empty(); }

    // Handles events until `done()`, for at most kAnswerMs.
    template <class Done>
    void waitFor(Done done) {
        using Clock = std::chrono::steady_clock;
        const auto end = Clock::now() + std::chrono::milliseconds(kAnswerMs);
        pollEvents();
        while (!done() && !broken_) {
            const auto left = std::chrono::ceil<std::chrono::milliseconds>(end - Clock::now()).count();
            if (left <= 0) {
                return;
            }
            waitEvents(static_cast<uint32_t>(left));
        }
    }

    // --- keyboard ---

    bool initKeyboard() {
        if (!xkb_x11_setup_xkb_extension(conn_, XKB_X11_MIN_MAJOR_XKB_VERSION, XKB_X11_MIN_MINOR_XKB_VERSION,
                                         XKB_X11_SETUP_XKB_EXTENSION_NO_FLAGS, nullptr, nullptr, &xkbEvent_, nullptr)) {
            return false;
        }
        const int32_t keyboard = xkb_x11_get_core_keyboard_device_id(conn_);
        if (keyboard < 0) {
            return false;
        }
        const auto device = static_cast<xcb_xkb_device_spec_t>(keyboard);
        constexpr uint16_t kEvents = XCB_XKB_EVENT_TYPE_NEW_KEYBOARD_NOTIFY | XCB_XKB_EVENT_TYPE_MAP_NOTIFY;
        constexpr uint16_t kMapParts = XCB_XKB_MAP_PART_KEY_TYPES | XCB_XKB_MAP_PART_KEY_SYMS | XCB_XKB_MAP_PART_MODIFIER_MAP |
                                       XCB_XKB_MAP_PART_EXPLICIT_COMPONENTS | XCB_XKB_MAP_PART_KEY_ACTIONS |
                                       XCB_XKB_MAP_PART_VIRTUAL_MODS | XCB_XKB_MAP_PART_VIRTUAL_MOD_MAP;
        xcb_xkb_select_events(conn_, device, kEvents, 0, kEvents, kMapParts, kMapParts, nullptr);
        // A held key repeats as presses without releases, as on Win32.
        constexpr uint32_t kRepeat = XCB_XKB_PER_CLIENT_FLAG_DETECTABLE_AUTO_REPEAT;
        xcb_discard_reply(conn_, xcb_xkb_per_client_flags(conn_, device, kRepeat, kRepeat, 0, 0, 0).sequence);
        loadKeymap();
        return true;
    }

    void loadKeymap() {
        const int32_t device = xkb_x11_get_core_keyboard_device_id(conn_);
        xkb_keymap* keymap = device < 0 ? nullptr
                                        : xkb_x11_keymap_new_from_device(keyboard_.context(), conn_, device,
                                                                         XKB_KEYMAP_COMPILE_NO_FLAGS);
        if (!keymap) {
            ENG_LOG_WARN("window: cannot read the keymap of the X server, there is no keyboard input");
        }
        keyboard_.setKeymap(keymap);
    }

    void onKey(const xcb_key_press_event_t& e, bool down) {
        // The modifiers and the layout from before this key: bits 0 to 7 and 13 to 14 (XKB protocol 2.2.2).
        keyboard_.setModifiers(e.state & 0xFFu, 0, 0, (e.state >> 13) & 3u);
        if (const Key key = keyboard_.key(e.detail); key != Key::None) {
            InputEvent out;
            out.type = InputEvent::Type::Key;
            out.key = key;
            out.down = down;
            events_.push_back(out);
        }
        if (const uint32_t ch = down ? keyboard_.character(e.detail) : 0) {
            InputEvent out;
            out.type = InputEvent::Type::Char;
            out.ch = ch;
            events_.push_back(out);
        }
    }

    // --- pointer ---

    void onMove(int16_t x, int16_t y) {
        InputEvent out;
        out.type = InputEvent::Type::MouseMove;
        out.x = x;
        out.y = y;
        events_.push_back(out);
        outside_ = x < 0 || y < 0 || static_cast<uint32_t>(x) >= clientSize_.width ||
                   static_cast<uint32_t>(y) >= clientSize_.height;
        left_ = false;
    }

    void onLeave() {
        if (!left_) {
            left_ = true;
            InputEvent out;
            out.type = InputEvent::Type::MouseLeave;
            events_.push_back(out);
        }
    }

    void onButton(uint8_t detail, bool down) {
        InputEvent out;
        if (detail >= 1 && detail <= 3) {
            constexpr std::array<int, 3> kButtons{0, 2, 1}; // X11: left, middle, right
            out.type = InputEvent::Type::MouseButton;
            out.button = kButtons[detail - 1u];
            out.down = down;
            events_.push_back(out);
            const uint32_t bit = 1u << detail;
            held_ = down ? held_ | bit : held_ & ~bit;
            if (held_ == 0 && outside_) {
                onLeave(); // held back while the button was down
            }
        } else if (detail >= 4 && detail <= 7 && down) { // up, down, left, right: a notch is a press and a release
            out.type = InputEvent::Type::MouseWheel;
            (detail <= 5 ? out.y : out.x) = detail % 2 == 0 ? 1.0f : -1.0f;
            events_.push_back(out);
        }
    }

    // --- files (XDND version 5, https://www.freedesktop.org/wiki/Specifications/XDND/) ---

    void onDropMessage(const xcb_client_message_event_t& e) {
        const uint32_t* data = e.data.data32;
        if (e.type == atoms_[XdndEnter]) {
            const uint32_t version = data[1] >> 24; // the source takes the lower one of its own and XdndAware's
            dropSource_ = version >= kXdndLowest && version <= kXdndVersion ? data[0] : xcb_window_t{XCB_NONE};
            if (dropSource_ == XCB_NONE) {
                ENG_LOG_WARN("window: a drag with XDND version {} is ignored", version);
                return;
            }
            std::vector<uint32_t> types(data + 2, data + 5);
            if (data[1] & 1u) { // more than three
                types = values(dropSource_, atoms_[XdndTypeList]);
            }
            dropHasFiles_ = std::find(types.begin(), types.end(), atoms_[TextUriList]) != types.end();
        } else if (dropSource_ == XCB_NONE || data[0] != dropSource_) {
            return;
        } else if (e.type == atoms_[XdndPosition]) {
            answerDrop(XdndStatus, {window_, dropHasFiles_, 0, 0, dropHasFiles_ ? atoms_[XdndActionCopy] : 0});
        } else if (e.type == atoms_[XdndLeave]) {
            dropSource_ = XCB_NONE;
        } else if (e.type == atoms_[XdndDrop]) {
            if (dropHasFiles_) {
                xcb_convert_selection(conn_, window_, atoms_[XdndSelection], atoms_[TextUriList], atoms_[XdndSelection], data[2]);
            } else {
                finishDrop(false);
            }
        }
    }

    void onSelection(const xcb_selection_notify_event_t& e) { // the dropped data
        if (e.selection != atoms_[XdndSelection] || dropSource_ == XCB_NONE) {
            return;
        }
        std::vector<std::string> paths;
        if (e.property != XCB_ATOM_NONE) {
            xcb_atom_t type = XCB_ATOM_NONE;
            const std::string text = property(window_, e.property, &type);
            // Only for lists larger than one request, 256 KB at least. To delete the property would start the transfer.
            if (type == atoms_[Incr]) {
                ENG_LOG_WARN("window: the list of dropped files is too long");
            } else {
                xcb_delete_property(conn_, window_, e.property);
                paths = pathsFromUriList(text);
            }
        }
        finishDrop(!paths.empty());
        dropped_.insert(dropped_.end(), std::make_move_iterator(paths.begin()), std::make_move_iterator(paths.end()));
    }

    void finishDrop(bool accepted) {
        answerDrop(XdndFinished, {window_, accepted, accepted ? atoms_[XdndActionCopy] : 0});
        dropSource_ = XCB_NONE;
    }

    void answerDrop(AtomIndex type, const MessageData& data) { sendMessage(dropSource_, dropSource_, atoms_[type], data, 0); }

    // --- events ---

    void handle(const xcb_generic_event_t& event) {
        const uint8_t type = event.response_type & 0x7Fu; // the high bit: sent by another client
        if (xkbEvent_ != 0 && type == xkbEvent_) {
            loadKeymap(); // only the events that change it are asked for (initKeyboard)
            return;
        }
        switch (type) {
        case 0: { // a request failed. Expected for the windows of other clients (a drag source that is gone)
            const auto& e = reinterpret_cast<const xcb_generic_error_t&>(event);
            ENG_LOG_DEBUG("window: X error {} for request {}", int{e.error_code}, int{e.major_code});
            break;
        }
        case XCB_MAP_NOTIFY: mapped_ = true; break;
        case XCB_CONFIGURE_NOTIFY: {
            const auto& e = reinterpret_cast<const xcb_configure_notify_event_t&>(event);
            const Size size{e.width, e.height};
            const bool synthetic = (event.response_type & 0x80u) != 0;
            resizeAnswered_ |= static_cast<int32_t>(event.full_sequence - resizeRequest_) >= 0 &&
                               (synthetic || size != clientSize_);
            clientSize_ = size;
            break;
        }
        case XCB_PROPERTY_NOTIFY:
            if (reinterpret_cast<const xcb_property_notify_event_t&>(event).atom == atoms_[WmState]) {
                const std::vector<uint32_t> state = values(window_, atoms_[WmState]);
                minimized_ = !state.empty() && state[0] == kIconicState;
            }
            break;
        case XCB_CLIENT_MESSAGE: {
            const auto& e = reinterpret_cast<const xcb_client_message_event_t&>(event);
            if (e.format != 32) {
                break;
            }
            if (e.type == atoms_[WmProtocols]) {
                close_ |= e.data.data32[0] == atoms_[WmDeleteWindow];
            } else {
                onDropMessage(e);
            }
            break;
        }
        case XCB_SELECTION_NOTIFY: onSelection(reinterpret_cast<const xcb_selection_notify_event_t&>(event)); break;
        case XCB_KEY_PRESS:
        case XCB_KEY_RELEASE: onKey(reinterpret_cast<const xcb_key_press_event_t&>(event), type == XCB_KEY_PRESS); break;
        case XCB_BUTTON_PRESS:
        case XCB_BUTTON_RELEASE:
            onButton(reinterpret_cast<const xcb_button_press_event_t&>(event).detail, type == XCB_BUTTON_PRESS);
            break;
        case XCB_MOTION_NOTIFY: {
            const auto& e = reinterpret_cast<const xcb_motion_notify_event_t&>(event);
            onMove(e.event_x, e.event_y);
            break;
        }
        case XCB_ENTER_NOTIFY: {
            const auto& e = reinterpret_cast<const xcb_enter_notify_event_t&>(event);
            onMove(e.event_x, e.event_y);
            break;
        }
        case XCB_LEAVE_NOTIFY:
            if (held_ == 0) {
                onLeave();
            }
            break;
        case XCB_FOCUS_IN:
        case XCB_FOCUS_OUT: {
            const auto& e = reinterpret_cast<const xcb_focus_in_event_t&>(event);
            // A keyboard grab (a shortcut of the window manager) and the pointer over a window without focus are no change.
            if (e.mode != XCB_NOTIFY_MODE_GRAB && e.mode != XCB_NOTIFY_MODE_UNGRAB && e.detail != XCB_NOTIFY_DETAIL_POINTER) {
                InputEvent out;
                out.type = InputEvent::Type::Focus;
                out.down = type == XCB_FOCUS_IN;
                events_.push_back(out);
            }
            break;
        }
        default: break;
        }
    }

    xcb_connection_t* conn_ = nullptr;
    xcb_window_t root_ = XCB_NONE;
    xcb_window_t window_ = XCB_NONE;
    std::array<xcb_atom_t, AtomCount> atoms_{};
    XkbKeyboard keyboard_;
    uint8_t xkbEvent_ = 0; // the event code of the XKB extension
    float dpiScale_ = 1.0f;

    Size clientSize_; // also while minimised
    uint32_t resizeRequest_ = 0;
    bool resizeAnswered_ = true;
    bool mapped_ = false;
    bool minimized_ = false;
    bool close_ = false;
    bool broken_ = false; // the connection is lost: every call returns at once

    uint32_t held_ = 0;    // mouse buttons
    bool outside_ = false; // the last move was outside the client area (only possible with a held button)
    bool left_ = true;     // MouseLeave was sent, or the pointer was never here
    std::vector<InputEvent> events_;

    xcb_window_t dropSource_ = XCB_NONE; // between XdndEnter and XdndLeave / XdndFinished
    bool dropHasFiles_ = false;
    std::vector<std::string> dropped_;
};

} // namespace

rhi::Result<std::unique_ptr<Window>> createX11Window(const WindowDesc& desc) {
    auto window = std::make_unique<X11Window>();
    if (auto r = window->init(desc); !r) {
        return std::unexpected(r.error());
    }
    return std::unique_ptr<Window>(std::move(window));
}

float dpiScaleFromResources(std::string_view resources) {
    constexpr std::string_view kName = "Xft.dpi:";
    while (!resources.empty()) {
        const size_t end = resources.find('\n');
        std::string_view line = resources.substr(0, end);
        resources.remove_prefix(end == std::string_view::npos ? resources.size() : end + 1);
        if (!line.starts_with(kName)) {
            continue;
        }
        line.remove_prefix(std::min(line.find_first_not_of(" \t", kName.size()), line.size()));
        float dpi = 0.0f;
        std::from_chars(line.data(), line.data() + line.size(), dpi);
        return dpi > 0.0f ? dpi / 96.0f : 1.0f;
    }
    return 1.0f;
}

} // namespace eng::platform
