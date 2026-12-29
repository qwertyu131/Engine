// The X11 window (plan F12 Task 5) on a real X server (CI: Xvfb). A second client (X11TestClient.h) sends the events and
// reads what the server holds. Suite platform.x11_wm needs a window manager as well.
#include "ScopedVariable.h"
#include "X11TestClient.h"

#include "core/Log.h"
#include "platform/linux/X11Window.h"

#include <doctest/doctest.h>

#include <xkbcommon/xkbcommon-keysyms.h>

#include <chrono>
#include <optional>
#include <thread>

#include <unistd.h>

using namespace eng::platform;
using eng::platform::test::Reply;
using eng::platform::test::ScopedVariable;
using eng::platform::test::X11TestClient;
using eng::rhi::WindowSystem;
using Type = InputEvent::Type;

namespace {

WindowDesc desc320x240() {
    WindowDesc d;
    d.title = "eng test \xC3\xA7\xC4\xB1kt\xC4\xB1";
    d.width = 320;
    d.height = 240;
    d.system = WindowSystem::Xcb;
    return d;
}

// Handles every event of the requests that the other client made before. position() is a round trip on the window's own
// connection: its answer comes after those events.
void settle(Window& w) {
    static_cast<void>(w.position());
    w.pollEvents();
}

std::unique_ptr<Window> open(const WindowDesc& desc = desc320x240()) {
    auto w = Window::create(desc);
    REQUIRE_MESSAGE(w.has_value(), (w ? std::string() : w.error().message));
    settle(**w);
    (*w)->takeEvents(); // the pointer may be over the new window
    return std::move(*w);
}

xcb_window_t idOf(const Window& w) { return static_cast<xcb_window_t>(reinterpret_cast<uintptr_t>(w.nativeHandle())); }

std::vector<InputEvent> events(Window& w) {
    settle(w);
    return w.takeEvents();
}

std::string errorOf(const WindowDesc& desc) { // of a create that must fail
    auto w = Window::create(desc);
    REQUIRE_FALSE(w.has_value());
    CHECK(w.error().exitCode == 2);
    return w.error().message;
}

bool contains(const std::string& text, std::string_view part) { return text.find(part) != std::string::npos; }

} // namespace

TEST_SUITE("platform.x11") {

TEST_CASE("create: size, handles and title") {
    X11TestClient client;
    const auto w = open();
    CHECK(w->size() == Window::Size{320, 240});
    CHECK((w->windowSystem() == WindowSystem::Xcb));
    CHECK(w->nativeDisplay() != nullptr);
    CHECK_FALSE(w->minimized());
    CHECK_FALSE(w->shouldClose());
    REQUIRE(idOf(*w) != 0);
    const Reply<xcb_get_geometry_reply_t> g{xcb_get_geometry_reply(client.conn, xcb_get_geometry(client.conn, idOf(*w)), nullptr)};
    REQUIRE(g);
    CHECK(g->width == 320);
    CHECK(g->height == 240);
    CHECK(client.property(idOf(*w), "_NET_WM_NAME") == desc320x240().title);
    // How another program finds the window of a process (tests/viewer/drive_x11.py).
    const std::string pid = client.property(idOf(*w), "_NET_WM_PID");
    REQUIRE(pid.size() == 4);
    uint32_t value = 0;
    std::memcpy(&value, pid.data(), 4);
    CHECK(value == static_cast<uint32_t>(getpid()));
    char host[256] = {};
    REQUIRE(gethostname(host, sizeof(host) - 1) == 0);
    CHECK(client.property(idOf(*w), "WM_CLIENT_MACHINE") == host);
    const Reply<xcb_get_window_attributes_reply_t> a{
        xcb_get_window_attributes_reply(client.conn, xcb_get_window_attributes(client.conn, idOf(*w)), nullptr)};
    REQUIRE(a);
    CHECK(a->map_state == XCB_MAP_STATE_VIEWABLE);
}

TEST_CASE("setClientSize: the new size at once, down to 1 x 1") {
    const auto w = open();
    w->setClientSize(400, 300);
    CHECK(w->size() == Window::Size{400, 300});
    w->setClientSize(400, 300); // no change, no wait
    CHECK(w->size() == Window::Size{400, 300});
    w->setClientSize(1, 1);
    CHECK(w->size() == Window::Size{1, 1});
    w->setClientSize(0, 0); // not a size for X11
    CHECK(w->size() == Window::Size{1, 1});
}

TEST_CASE("a size that somebody else sets") {
    X11TestClient client;
    const auto w = open();
    const uint32_t size[] = {200, 100};
    xcb_configure_window(client.conn, idOf(*w), XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT, size);
    client.sync();
    settle(*w);
    CHECK(w->size() == Window::Size{200, 100});
}

TEST_CASE("setClientSize: a window manager that moves the window first") {
    X11TestClient client;
    if (client.hasWindowManager()) {
        return; // there can be only one
    }
    const auto w = open();
    const uint32_t redirect = XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT;
    xcb_change_window_attributes(client.conn, client.root, XCB_CW_EVENT_MASK, &redirect);
    client.sync();
    bool asked = false;
    std::thread manager([&] {
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (!asked && std::chrono::steady_clock::now() < end) {
            const Reply<xcb_generic_event_t> e{xcb_poll_for_event(client.conn)};
            if (e && (e->response_type & 0x7F) == XCB_CONFIGURE_REQUEST) {
                asked = true;
                const auto& r = reinterpret_cast<const xcb_configure_request_event_t&>(*e);
                const uint32_t place[] = {7, 9};
                xcb_configure_window(client.conn, r.window, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, place);
                client.sync();
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                const uint32_t size[] = {r.width, r.height};
                xcb_configure_window(client.conn, r.window, XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT, size);
                client.sync();
            } else if (!e) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }
    });
    w->setClientSize(400, 300);
    const Window::Size size = w->size();
    manager.join();
    CHECK(asked);
    CHECK(size == Window::Size{400, 300});
}

TEST_CASE("position: the desc's place") {
    if (X11TestClient().hasWindowManager()) {
        return; // suite platform.x11_wm
    }
    WindowDesc d = desc320x240();
    d.x = 30;
    d.y = 40;
    CHECK(open(d)->position() == Window::Position{30, 40});
}

TEST_CASE("keyboard: one Key event per press and release, characters for text") {
    X11TestClient client;
    const auto w = open();
    const xcb_keycode_t a = client.keycodeOf(XKB_KEY_a);
    REQUIRE(a != 0);
    client.key(idOf(*w), a, true);
    auto e = events(*w);
    REQUIRE(e.size() == 2);
    CHECK(e[0].type == Type::Key);
    CHECK(e[0].key == Key::A);
    CHECK(e[0].down);
    CHECK(e[1].type == Type::Char);
    CHECK(e[1].ch == 'a');

    client.key(idOf(*w), a, false);
    e = events(*w);
    REQUIRE(e.size() == 1);
    CHECK(e[0].type == Type::Key);
    CHECK(e[0].key == Key::A);
    CHECK_FALSE(e[0].down);

    client.key(idOf(*w), a, true, XCB_MOD_MASK_SHIFT);
    e = events(*w);
    REQUIRE(e.size() == 2);
    CHECK(e[0].key == Key::A);
    CHECK(e[1].ch == 'A');

    client.key(idOf(*w), a, true, XCB_MOD_MASK_CONTROL); // Ctrl+A is no text
    e = events(*w);
    REQUIRE(e.size() == 1);
    CHECK(e[0].key == Key::A);
}

TEST_CASE("keyboard: the server's keymap, also after a change") {
    X11TestClient client;
    const auto w = open();
    // A key without a meaning gets the symbol z.
    const xcb_keycode_t code = xcb_get_setup(client.conn)->max_keycode;
    const Reply<xcb_get_keyboard_mapping_reply_t> old{
        xcb_get_keyboard_mapping_reply(client.conn, xcb_get_keyboard_mapping(client.conn, code, 1), nullptr)};
    REQUIRE(old);
    client.key(idOf(*w), code, true);
    CHECK(events(*w).empty());
    const xcb_keysym_t z[] = {XKB_KEY_z, XKB_KEY_Z};
    xcb_change_keyboard_mapping(client.conn, 1, code, 2, z);
    client.sync();
    client.key(idOf(*w), code, true);
    const auto e = events(*w);
    xcb_change_keyboard_mapping(client.conn, 1, code, old->keysyms_per_keycode, xcb_get_keyboard_mapping_keysyms(old.get()));
    client.sync();
    REQUIRE(e.size() == 2);
    CHECK(e[0].key == Key::Z);
    CHECK(e[1].ch == 'z');
}

TEST_CASE("mouse: buttons and wheel as on Win32") {
    X11TestClient client;
    const auto w = open();
    client.motion(idOf(*w), 10, 20);
    for (const uint8_t detail : {1, 2, 3}) {
        client.button(idOf(*w), detail, true);
        client.button(idOf(*w), detail, false);
    }
    auto e = events(*w);
    REQUIRE(e.size() == 7); // move, then press and release in this order
    CHECK(e[0].type == Type::MouseMove);
    CHECK(e[0].x == 10.0f);
    CHECK(e[0].y == 20.0f);
    const int buttons[] = {0, 2, 1}; // InputEvent: left, right, middle; X11: left, middle, right
    for (size_t i = 0; i < 6; ++i) {
        CAPTURE(i);
        CHECK(e[1 + i].type == Type::MouseButton);
        CHECK(e[1 + i].button == buttons[i / 2]);
        CHECK(e[1 + i].down == (i % 2 == 0));
    }

    const struct {
        uint8_t detail;
        float x, y;
    } wheel[] = {{4, 0, 1}, {5, 0, -1}, {6, 1, 0}, {7, -1, 0}}; // up, down, left, right
    for (const auto& [detail, x, y] : wheel) {
        CAPTURE(int{detail});
        client.button(idOf(*w), detail, true);
        client.button(idOf(*w), detail, false);
        e = events(*w);
        REQUIRE(e.size() == 1); // one notch
        CHECK(e[0].type == Type::MouseWheel);
        CHECK(e[0].x == x);
        CHECK(e[0].y == y);
    }
    client.button(idOf(*w), 8, true); // "back"
    CHECK(events(*w).empty());
}

TEST_CASE("mouse: MouseLeave once, and not while a button is held") {
    X11TestClient client;
    const auto w = open();
    auto leave = [&] {
        xcb_leave_notify_event_t e{};
        e.root = client.root;
        e.event = idOf(*w);
        client.send(idOf(*w), XCB_LEAVE_NOTIFY, e);
    };
    client.motion(idOf(*w), 5, 5);
    leave();
    leave();
    auto e = events(*w);
    REQUIRE(e.size() == 2);
    CHECK(e[1].type == Type::MouseLeave);

    client.motion(idOf(*w), 5, 5);
    client.button(idOf(*w), 1, true);
    leave();
    client.motion(idOf(*w), -7, 5); // a drag goes on outside
    e = events(*w);
    REQUIRE(e.size() == 3);
    CHECK(e[2].type == Type::MouseMove);
    CHECK(e[2].x == -7.0f);
    client.button(idOf(*w), 1, false);
    leave(); // the end of the server's own grab
    e = events(*w);
    REQUIRE(e.size() == 2);
    CHECK(e[0].type == Type::MouseButton);
    CHECK(e[1].type == Type::MouseLeave);
}

TEST_CASE("focus: a keyboard grab is no change") {
    X11TestClient client;
    const auto w = open();
    xcb_focus_in_event_t f{};
    f.event = idOf(*w);
    client.send(idOf(*w), XCB_FOCUS_IN, f);
    client.send(idOf(*w), XCB_FOCUS_OUT, f);
    f.mode = XCB_NOTIFY_MODE_GRAB;
    client.send(idOf(*w), XCB_FOCUS_OUT, f);
    const auto e = events(*w);
    REQUIRE(e.size() == 2);
    CHECK(e[0].type == Type::Focus);
    CHECK(e[0].down);
    CHECK(e[1].type == Type::Focus);
    CHECK_FALSE(e[1].down);
}

TEST_CASE("shouldClose: WM_DELETE_WINDOW only") {
    X11TestClient client;
    const auto w = open();
    client.message(idOf(*w), idOf(*w), "WM_PROTOCOLS", {client.atom("WM_TAKE_FOCUS")});
    settle(*w);
    CHECK_FALSE(w->shouldClose());
    client.message(idOf(*w), idOf(*w), "WM_PROTOCOLS", {client.atom("WM_DELETE_WINDOW")});
    settle(*w);
    CHECK(w->shouldClose());
}

TEST_CASE("a lost connection closes the window and blocks nothing") {
    X11TestClient client;
    const auto w = open();
    xcb_kill_client(client.conn, idOf(*w));
    client.sync();
    const auto start = std::chrono::steady_clock::now();
    w->waitEvents(1000);
    CHECK(w->shouldClose());
    w->setClientSize(10, 10);
    w->minimize();
    w->restore();
    CHECK(w->position() == Window::Position{});
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(1));
}

TEST_CASE("waitEvents: until the timeout, or the next event") {
    X11TestClient client;
    const auto w = open();
    using Clock = std::chrono::steady_clock;
    using std::chrono::milliseconds;
    auto start = Clock::now();
    w->waitEvents(50);
    auto took = Clock::now() - start;
    CHECK(took >= milliseconds(40));
    CHECK(took <= milliseconds(1000));
    client.motion(idOf(*w), 1, 1);
    start = Clock::now();
    w->waitEvents(5000);
    CHECK(Clock::now() - start < milliseconds(2500));
    CHECK(w->takeEvents().size() == 1);
}

TEST_CASE("the window system: desc, then ENG_WINDOW_SYSTEM, then the display variables") {
    WindowDesc d = desc320x240();
    SUBCASE("only Linux systems") {
        d.system = WindowSystem::Win32;
        CHECK(errorOf(d) == "window: the window system must be xcb or wayland on Linux, got win32");
    }
    SUBCASE("the desc wins over the variable") {
        const ScopedVariable chosen("ENG_WINDOW_SYSTEM", "wayland");
        CHECK((open(d)->windowSystem() == WindowSystem::Xcb));
    }
    SUBCASE("the variable") {
        d.system.reset();
        const ScopedVariable wayland("WAYLAND_DISPLAY", "eng-does-not-exist");
        {
            const ScopedVariable chosen("ENG_WINDOW_SYSTEM", "x11");
            CHECK((open(d)->windowSystem() == WindowSystem::Xcb));
        }
        {
            const ScopedVariable chosen("ENG_WINDOW_SYSTEM", "wayland");
            CHECK(contains(errorOf(d), "wl_display_connect")); // no fallback for a choice
        }
        const ScopedVariable chosen("ENG_WINDOW_SYSTEM", "mir");
        CHECK(errorOf(d) == "window: ENG_WINDOW_SYSTEM must be x11 or wayland, got 'mir'");
    }
    SUBCASE("automatic: X11 when Wayland does not work, with the reason in the log") {
        d.system.reset();
        const ScopedVariable chosen("ENG_WINDOW_SYSTEM", nullptr);
        const ScopedVariable wayland("WAYLAND_DISPLAY", "eng-does-not-exist");
        std::string log;
        eng::log::setSink([&](eng::log::Level, std::string_view line) { log += std::string(line) + "\n"; });
        const auto w = Window::create(d);
        eng::log::setSink({});
        REQUIRE_MESSAGE(w.has_value(), (w ? std::string() : w.error().message));
        CHECK(((*w)->windowSystem() == WindowSystem::Xcb));
        CHECK_MESSAGE(contains(log, "window: wayland unavailable (wl_display_connect failed"), log);
        CHECK_MESSAGE(contains(log, "), using x11"), log);

        const ScopedVariable display("DISPLAY", nullptr);
        CHECK(contains(errorOf(d), "there is no x11: DISPLAY is not set"));
    }
    SUBCASE("no display at all") {
        const ScopedVariable display("DISPLAY", nullptr);
        const ScopedVariable wayland("WAYLAND_DISPLAY", nullptr);
        CHECK(errorOf(d) == "window: xcb_connect failed (DISPLAY is not set)");
        d.system.reset();
        CHECK(contains(errorOf(d), "xcb_connect"));
    }
    SUBCASE("a display that is not there") {
        const ScopedVariable display("DISPLAY", ":4711");
        CHECK(errorOf(d) == "window: xcb_connect failed (DISPLAY=:4711)");
    }
}

TEST_CASE("markedMouseOnly is an error") {
    WindowDesc d = desc320x240();
    d.markedMouseOnly = true;
    CHECK(errorOf(d) == "window: markedMouseOnly is Win32 only");
}

TEST_CASE("dpiScale: Xft.dpi of the resource string") {
    CHECK(dpiScaleFromResources("Xcursor.size:\t24\nXft.dpi:\t144\nXft.hinting:\t1\n") == 1.5f);
    CHECK(dpiScaleFromResources("Xft.dpi: 96") == 1.0f);
    CHECK(dpiScaleFromResources("Xft.dpi:\t\n") == 1.0f);
    CHECK(dpiScaleFromResources("Xft.dpi:\tx\n") == 1.0f);
    CHECK(dpiScaleFromResources("*Xft.dpi:\t192\n") == 1.0f);
    CHECK(dpiScaleFromResources("") == 1.0f);

    X11TestClient client;
    const std::string old = client.property(client.root, "RESOURCE_MANAGER");
    auto set = [&](std::string_view text) {
        xcb_change_property(client.conn, XCB_PROP_MODE_REPLACE, client.root, XCB_ATOM_RESOURCE_MANAGER, XCB_ATOM_STRING, 8,
                            static_cast<uint32_t>(text.size()), text.data());
        client.sync();
    };
    set("Xft.dpi:\t192\n");
    const float scale = open()->dpiScale();
    set(old);
    CHECK(scale == 2.0f);
    if (old.empty()) {
        CHECK(open()->dpiScale() == 1.0f);
    }
}

// The other side of a drag and drop: owns the selection XdndSelection and answers the window's requests.
class DragSource {
public:
    DragSource(Window& target, std::string_view type, std::string data)
        : target_(target), type_(client.atom(type)), data_(std::move(data)), id(xcb_generate_id(client.conn)) {
        xcb_create_window(client.conn, XCB_COPY_FROM_PARENT, id, client.root, 0, 0, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_ONLY,
                          XCB_COPY_FROM_PARENT, 0, nullptr);
        xcb_set_selection_owner(client.conn, id, client.atom("XdndSelection"), XCB_CURRENT_TIME);
        client.sync();
    }

    void send(std::string_view name, std::array<uint32_t, 5> data) {
        data[0] = id;
        client.message(idOf(target_), idOf(target_), name, data);
        answers();
    }

    // The next client message for the source; the window's request for the data is answered on the way.
    std::optional<xcb_client_message_event_t> answer() {
        while (const Reply<xcb_generic_event_t> e{xcb_poll_for_event(client.conn)}) {
            if ((e->response_type & 0x7F) == XCB_CLIENT_MESSAGE) {
                return reinterpret_cast<const xcb_client_message_event_t&>(*e);
            }
            if (e->response_type == XCB_SELECTION_REQUEST) {
                const auto& r = reinterpret_cast<const xcb_selection_request_event_t&>(*e);
                CHECK(r.target == type_);
                xcb_change_property(client.conn, XCB_PROP_MODE_REPLACE, r.requestor, r.property, answerType ? answerType : type_, 8,
                                    static_cast<uint32_t>(data_.size()), data_.data());
                xcb_selection_notify_event_t n{};
                n.requestor = r.requestor;
                n.selection = r.selection;
                n.target = r.target;
                n.property = r.property;
                client.send(r.requestor, XCB_SELECTION_NOTIFY, n);
                answers();
            }
        }
        return std::nullopt;
    }

    X11TestClient client;
    xcb_atom_t answerType = XCB_ATOM_NONE; // of the data, when it is not the type that was asked for

private:
    void answers() { // the window has handled the last message, and what it sent is in this client's queue
        settle(target_);
        settle(target_);
        client.sync();
    }

    Window& target_;
    xcb_atom_t type_;
    std::string data_;

public:
    const xcb_window_t id;
};

TEST_CASE("drag and drop of files (XDND 5)") {
    const auto w = open();
    const std::string aware = X11TestClient().property(idOf(*w), "XdndAware");
    REQUIRE(aware.size() == 4);
    CHECK(aware[0] == 5);

    SUBCASE("two files") {
        DragSource source(*w, "text/uri-list", "file:///tmp/a%20b.glb\r\nfile:///tmp/c.gltf\r\n");
        source.send("XdndEnter", {0, 5u << 24, source.client.atom("text/plain"), source.client.atom("text/uri-list")});
        source.send("XdndPosition", {0, 0, 0, 0, source.client.atom("XdndActionCopy")});
        const auto status = source.answer();
        REQUIRE(status);
        CHECK(status->type == source.client.atom("XdndStatus"));
        CHECK(status->data.data32[0] == idOf(*w));
        CHECK((status->data.data32[1] & 1) == 1); // accepted
        CHECK(status->data.data32[4] == source.client.atom("XdndActionCopy"));
        source.send("XdndDrop", {});
        const auto finished = source.answer();
        REQUIRE(finished);
        CHECK(finished->type == source.client.atom("XdndFinished"));
        CHECK(finished->data.data32[0] == idOf(*w));
        CHECK((finished->data.data32[1] & 1) == 1);
        CHECK(w->takeDroppedFiles() == std::vector<std::string>{"/tmp/a b.glb", "/tmp/c.gltf"});
        CHECK(w->takeDroppedFiles().empty());
    }
    SUBCASE("more than three types: the source's XdndTypeList") {
        DragSource source(*w, "text/uri-list", "file:///1\r\n");
        X11TestClient& c = source.client;
        const xcb_atom_t types[] = {c.atom("a"), c.atom("b"), c.atom("c"), c.atom("text/uri-list")};
        xcb_change_property(c.conn, XCB_PROP_MODE_REPLACE, source.id, c.atom("XdndTypeList"), XCB_ATOM_ATOM, 32, 4, types);
        source.send("XdndEnter", {0, 5u << 24 | 1, types[0], types[1], types[2]});
        source.send("XdndPosition", {});
        const auto status = source.answer();
        REQUIRE(status);
        CHECK((status->data.data32[1] & 1) == 1);
        source.send("XdndDrop", {});
        CHECK(source.answer());
        CHECK(w->takeDroppedFiles() == std::vector<std::string>{"/1"});
    }
    SUBCASE("something else than files is refused") {
        DragSource source(*w, "text/plain", "hello");
        source.send("XdndEnter", {0, 5u << 24, source.client.atom("text/plain")});
        source.send("XdndPosition", {});
        const auto status = source.answer();
        REQUIRE(status);
        CHECK((status->data.data32[1] & 1) == 0);
        source.send("XdndDrop", {});
        const auto finished = source.answer();
        REQUIRE(finished);
        CHECK(finished->type == source.client.atom("XdndFinished"));
        CHECK((finished->data.data32[1] & 1) == 0);
        CHECK(w->takeDroppedFiles().empty());
    }
    SUBCASE("data in parts (INCR) is refused, and the transfer does not start") {
        DragSource source(*w, "text/uri-list", std::string("\0\0\x10\0", 4)); // the size, at least
        source.answerType = source.client.atom("INCR");
        source.send("XdndEnter", {0, 5u << 24, source.client.atom("text/uri-list")});
        source.send("XdndDrop", {});
        const auto finished = source.answer();
        REQUIRE(finished);
        CHECK(finished->type == source.client.atom("XdndFinished"));
        CHECK((finished->data.data32[1] & 1) == 0);
        CHECK(w->takeDroppedFiles().empty());
        CHECK_FALSE(source.client.property(idOf(*w), "XdndSelection").empty()); // to delete it is the start signal
    }
    SUBCASE("a version that this window does not speak") {
        DragSource source(*w, "text/uri-list", "file:///1\r\n");
        for (const uint32_t version : {2u, 6u}) {
            CAPTURE(version);
            source.send("XdndEnter", {0, version << 24, source.client.atom("text/uri-list")});
            source.send("XdndPosition", {});
            source.send("XdndDrop", {});
            CHECK_FALSE(source.answer());
        }
        CHECK(w->takeDroppedFiles().empty());
    }
    SUBCASE("a drag that leaves again") {
        DragSource source(*w, "text/uri-list", "file:///1\r\n");
        source.send("XdndEnter", {0, 5u << 24, source.client.atom("text/uri-list")});
        source.send("XdndLeave", {});
        source.send("XdndDrop", {}); // belongs to no drag
        CHECK_FALSE(source.answer());
        CHECK(w->takeDroppedFiles().empty());
    }
}

} // TEST_SUITE

TEST_SUITE("platform.x11_wm") {

TEST_CASE("minimize and restore") {
    const auto w = open();
    w->minimize();
    CHECK(w->minimized());
    CHECK(w->size() == Window::Size{0, 0});
    w->restore();
    CHECK_FALSE(w->minimized());
    CHECK(w->size() == Window::Size{320, 240});
    w->minimize();
    w->setClientSize(400, 300); // restores
    CHECK_FALSE(w->minimized());
    CHECK(w->size() == Window::Size{400, 300});
}

TEST_CASE("position: the corner of the frame") {
    X11TestClient client;
    WindowDesc d = desc320x240();
    d.x = 30;
    d.y = 40;
    const auto w = open(d);
    const std::string extents = client.property(idOf(*w), "_NET_FRAME_EXTENTS"); // left, right, top, bottom
    REQUIRE(extents.size() == 16);
    uint32_t top = 0;
    std::memcpy(&top, extents.data() + 8, 4);
    CHECK(top > 0); // there is a title bar
    CHECK(w->position() == Window::Position{30, 40});
    CHECK(w->size() == Window::Size{320, 240});
}

} // TEST_SUITE
