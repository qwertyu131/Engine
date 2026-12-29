#pragma once
// A second X11 client for the window tests (plan F12 Task 5): reads what the server holds and sends events to the window.
#include <xcb/xcb.h>
#include <xkbcommon/xkbcommon.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace eng::platform::test {

struct FreeReply {
    void operator()(void* p) const { std::free(p); }
};
template <class T>
using Reply = std::unique_ptr<T, FreeReply>;

class X11TestClient {
public:
    X11TestClient() : conn(xcb_connect(nullptr, nullptr)) {
        if (!xcb_connection_has_error(conn)) {
            root = xcb_setup_roots_iterator(xcb_get_setup(conn)).data->root;
        }
    }
    ~X11TestClient() { xcb_disconnect(conn); }
    X11TestClient(const X11TestClient&) = delete;
    X11TestClient& operator=(const X11TestClient&) = delete;

    void sync() { // the server has handled every request of this client
        const Reply<xcb_get_input_focus_reply_t> done{xcb_get_input_focus_reply(conn, xcb_get_input_focus(conn), nullptr)};
    }

    xcb_atom_t atom(std::string_view name) {
        const Reply<xcb_intern_atom_reply_t> r{xcb_intern_atom_reply(
            conn, xcb_intern_atom(conn, 0, static_cast<uint16_t>(name.size()), name.data()), nullptr)};
        return r ? r->atom : xcb_atom_t{XCB_ATOM_NONE};
    }

    std::string property(xcb_window_t window, std::string_view name) {
        const Reply<xcb_get_property_reply_t> r{
            xcb_get_property_reply(conn, xcb_get_property(conn, 0, window, atom(name), XCB_ATOM_ANY, 0, 1 << 16), nullptr)};
        return r ? std::string(static_cast<const char*>(xcb_get_property_value(r.get())),
                               static_cast<size_t>(xcb_get_property_value_length(r.get())))
                 : std::string();
    }

    bool hasWindowManager() { return !xcb_connection_has_error(conn) && !property(root, "_NET_SUPPORTING_WM_CHECK").empty(); }

    template <class Event>
    void send(xcb_window_t window, uint8_t type, Event event) {
        event.response_type = type;
        char bytes[32] = {};
        std::memcpy(bytes, &event, std::min(sizeof(event), sizeof(bytes)));
        xcb_send_event(conn, 0, window, XCB_EVENT_MASK_NO_EVENT, bytes); // no mask: to the client that made the window
        sync();
    }

    void message(xcb_window_t to, xcb_window_t about, std::string_view type, std::array<uint32_t, 5> data) {
        xcb_client_message_event_t e{};
        e.format = 32;
        e.window = about;
        e.type = atom(type);
        std::copy(data.begin(), data.end(), e.data.data32);
        send(to, XCB_CLIENT_MESSAGE, e);
    }

    void key(xcb_window_t window, xcb_keycode_t code, bool down, uint16_t state = 0) {
        xcb_key_press_event_t e{};
        e.detail = code;
        e.root = root;
        e.event = window;
        e.state = state;
        e.same_screen = 1;
        send(window, down ? XCB_KEY_PRESS : XCB_KEY_RELEASE, e);
    }

    void button(xcb_window_t window, uint8_t detail, bool down) {
        xcb_button_press_event_t e{};
        e.detail = detail;
        e.root = root;
        e.event = window;
        e.same_screen = 1;
        send(window, down ? XCB_BUTTON_PRESS : XCB_BUTTON_RELEASE, e);
    }

    void motion(xcb_window_t window, int16_t x, int16_t y) {
        xcb_motion_notify_event_t e{};
        e.root = root;
        e.event = window;
        e.event_x = x;
        e.event_y = y;
        e.same_screen = 1;
        send(window, XCB_MOTION_NOTIFY, e);
    }

    // The key that types `sym` without Shift in the server's keymap; 0 when there is none.
    xcb_keycode_t keycodeOf(xkb_keysym_t sym) {
        const xcb_setup_t* setup = xcb_get_setup(conn);
        const auto count = static_cast<uint8_t>(setup->max_keycode - setup->min_keycode + 1);
        const Reply<xcb_get_keyboard_mapping_reply_t> r{
            xcb_get_keyboard_mapping_reply(conn, xcb_get_keyboard_mapping(conn, setup->min_keycode, count), nullptr)};
        for (int i = 0; r && i < count; ++i) {
            if (xcb_get_keyboard_mapping_keysyms(r.get())[i * r->keysyms_per_keycode] == sym) {
                return static_cast<xcb_keycode_t>(setup->min_keycode + i);
            }
        }
        return 0;
    }

    xcb_connection_t* conn;
    xcb_window_t root = 0;
};

} // namespace eng::platform::test
