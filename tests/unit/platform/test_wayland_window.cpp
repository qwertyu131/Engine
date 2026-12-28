// The Wayland window (plan F12 Task 6). Suite platform.wayland: on the compositor at WAYLAND_DISPLAY (CI: weston's headless
// backend) with an X server at DISPLAY. Suite platform.wayland_protocol: on TestCompositor.h, which needs no display and sends
// what weston without input devices cannot: input, scales, sizes, drops.
#include "TestCompositor.h"

#include "core/Log.h"
#include "platform/Window.h"

#include <doctest/doctest.h>

#include <xkbcommon/xkbcommon.h>

#include <chrono>
#include <cstring>
#include <initializer_list>
#include <memory>

#include <linux/input-event-codes.h>
#include <sys/mman.h>

using namespace eng::platform;
using eng::platform::test::ScopedVariable;
using eng::platform::test::TestCompositor;
using eng::rhi::WindowSystem;
using Clock = std::chrono::steady_clock;
using Strings = std::vector<std::string>;
using Type = InputEvent::Type;
using std::chrono::milliseconds;

namespace {

WindowDesc desc320x240() {
    WindowDesc d;
    d.title = "eng test";
    d.width = 320;
    d.height = 240;
    d.system = WindowSystem::Wayland;
    return d;
}

std::unique_ptr<Window> open(const WindowDesc& desc = desc320x240()) {
    auto w = Window::create(desc);
    REQUIRE_MESSAGE(w.has_value(), (w ? std::string() : w.error().message));
    return std::move(*w);
}

std::string errorOf(const WindowDesc& desc) { // of a create that must fail
    auto w = Window::create(desc);
    REQUIRE_FALSE(w.has_value());
    CHECK(w.error().exitCode == 2);
    return w.error().message;
}

bool contains(const std::string& text, std::string_view part) { return text.find(part) != std::string::npos; }

bool contains(const Strings& all, std::string_view one) { return std::find(all.begin(), all.end(), one) != all.end(); }

std::string joined(const Strings& all) {
    std::string out;
    for (const std::string& s : all) {
        out += s + "\n";
    }
    return out;
}

class ScopedLog { // what the engine logs in the meantime
public:
    ScopedLog() {
        eng::log::setSink([this](eng::log::Level, std::string_view line) { text += std::string(line) + "\n"; });
    }
    ~ScopedLog() { eng::log::setSink({}); }
    ScopedLog(const ScopedLog&) = delete;
    ScopedLog& operator=(const ScopedLog&) = delete;
    std::string text;
};

} // namespace

TEST_SUITE("platform.wayland") {

TEST_CASE("create: size and handles after the first configure") {
    const auto w = open();
    CHECK(w->size() == Window::Size{320, 240});
    CHECK((w->windowSystem() == WindowSystem::Wayland));
    CHECK(w->nativeDisplay() != nullptr);
    CHECK(w->nativeHandle() != nullptr);
    CHECK(w->position() == Window::Position{0, 0});
    CHECK(w->dpiScale() == 1.0f);
    CHECK_FALSE(w->minimized());
    CHECK_FALSE(w->shouldClose());
    w->setClientSize(400, 300);
    CHECK(w->size() == Window::Size{400, 300});
    w->pollEvents();
    CHECK(w->size() == Window::Size{400, 300});
    CHECK_FALSE(w->shouldClose()); // the compositor accepted everything
}

TEST_CASE("waitEvents: until the timeout") {
    const auto w = open();
    w->waitEvents(20); // what the compositor still had to say
    w->pollEvents();
    const auto start = Clock::now();
    w->waitEvents(50);
    const auto took = Clock::now() - start;
    CHECK(took >= milliseconds(40));
    CHECK(took <= milliseconds(1000));
}

TEST_CASE("a compositor that is not there") {
    const ScopedVariable wayland("WAYLAND_DISPLAY", "does-not-exist");
    WindowDesc d = desc320x240();
    CHECK(contains(errorOf(d), "window: wl_display_connect failed (WAYLAND_DISPLAY=does-not-exist"));

    d.system.reset(); // automatic: X11
    const ScopedVariable chosen("ENG_WINDOW_SYSTEM", nullptr);
    const ScopedLog log;
    const auto w = open(d);
    CHECK((w->windowSystem() == WindowSystem::Xcb));
    CHECK_MESSAGE(contains(log.text, "window: wayland unavailable (wl_display_connect failed"), log.text);
    CHECK_MESSAGE(contains(log.text, "), using x11"), log.text);
}

TEST_CASE("automatic, with both: X11 only when the compositor draws no title bars") {
    WindowDesc d = desc320x240();
    d.system.reset();
    const ScopedVariable chosen("ENG_WINDOW_SYSTEM", nullptr);
    const ScopedLog log;
    const auto w = open(d);
    CHECK((w->windowSystem() == WindowSystem::Xcb) == contains(log.text, "no title bar"));
    MESSAGE("automatic choice on this compositor: ", std::string(toString(w->windowSystem())));
}

} // TEST_SUITE

TEST_SUITE("platform.wayland_protocol") {

TEST_CASE("the first commit: a toplevel without a buffer, then ack_configure") {
    TestCompositor server;
    const auto w = open();
    CHECK(w->size() == Window::Size{320, 240});
    CHECK(w->dpiScale() == 1.0f);
    const Strings r = server.requests();
    CAPTURE(joined(r));
    CHECK(contains(r, "xdg_toplevel.set_title(eng test)"));
    CHECK(contains(r, "xdg_toplevel.set_app_id(eng)"));
    CHECK(contains(r, "zxdg_toplevel_decoration_v1.set_mode(2)")); // server side
    const auto at = [&](std::string_view one) { return std::find(r.begin(), r.end(), one) - r.begin(); };
    CHECK(at("zxdg_toplevel_decoration_v1.set_mode(2)") < at("wl_surface.commit()"));
    CHECK(at("wl_surface.commit()") < at("xdg_surface.ack_configure(101)"));
    CHECK(contains(r, "xdg_surface.ack_configure(101)"));
    CHECK_FALSE(contains(joined(r), "wl_surface.attach"));
    server.run([&] { xdg_wm_base_send_ping(server.object("xdg_wm_base"), 7); });
    w->pollEvents();
    CHECK(contains(server.requests(), "xdg_wm_base.pong(7)"));
}

TEST_CASE("a long title is cut at a character") { // a message holds 4096 bytes at most, a longer one ends the connection
    TestCompositor server;
    WindowDesc d = desc320x240();
    d.title.clear();
    for (int i = 0; i < 3000; ++i) {
        d.title += "\xC3\xA7";
    }
    const auto w = open(d);
    CHECK_FALSE(w->shouldClose());
    for (const std::string& r : server.requests()) {
        if (r.starts_with("xdg_toplevel.set_title(")) {
            CHECK(r.size() > 1000);
            CHECK(r.ends_with("\xC3\xA7)"));
        }
    }
}

TEST_CASE("size: the compositor's, else the window's own") {
    TestCompositor::Options options;
    options.width = 500;
    options.height = 400;
    TestCompositor server(options);
    const auto w = open();
    CHECK(w->size() == Window::Size{500, 400}); // the first configure already
    auto configure = [&](int32_t width, int32_t height, std::vector<uint32_t> states = {}) {
        server.requests();
        server.run([&] { server.configure(width, height, states); });
        w->pollEvents();
        const Strings r = server.requests();
        CHECK(contains(r, "xdg_surface.ack_configure(" + std::to_string(server.serial) + ")"));
        return w->size();
    };
    CHECK(configure(0, 0) == Window::Size{500, 400});
    CHECK(configure(600, 450) == Window::Size{600, 450});

    server.requests();
    w->setClientSize(400, 300);
    CHECK(w->size() == Window::Size{400, 300});
    CHECK(contains(server.requests(), "wp_viewport.set_destination(400,300)"));
    // Only the focus changed; the compositor repeats a size from before the request.
    CHECK(configure(600, 450, {XDG_TOPLEVEL_STATE_ACTIVATED}) == Window::Size{400, 300});

    CHECK(configure(1920, 1080, {XDG_TOPLEVEL_STATE_MAXIMIZED}) == Window::Size{1920, 1080});
    w->setClientSize(10, 10); // no say while maximised
    CHECK(w->size() == Window::Size{1920, 1080});
    CHECK(configure(0, 0) == Window::Size{400, 300}); // as before
    w->setClientSize(0, 0);
    CHECK(w->size() == Window::Size{1, 1});
}

TEST_CASE("shouldClose, minimize, suspended, and what does not exist") {
    TestCompositor server;
    const ScopedLog log;
    WindowDesc d = desc320x240();
    d.x = 30;
    d.y = 40;
    const auto w = open(d);
    CHECK(open(d)->position() == Window::Position{0, 0});
    server.requests();
    w->minimize();
    CHECK(contains(server.requests(), "xdg_toplevel.set_minimized()"));
    CHECK_FALSE(w->minimized()); // the compositor does not say so
    server.run([&] { server.configure(320, 240, {XDG_TOPLEVEL_STATE_SUSPENDED}); });
    w->pollEvents();
    CHECK(w->minimized());
    CHECK(w->size() == Window::Size{0, 0});
    server.run([&] { server.configure(320, 240); });
    w->pollEvents();
    CHECK_FALSE(w->minimized());
    CHECK(w->size() == Window::Size{320, 240});
    w->restore();
    w->restore();
    CHECK_FALSE(w->shouldClose());
    server.run([&] { xdg_toplevel_send_close(server.object("xdg_toplevel")); });
    w->pollEvents();
    CHECK(w->shouldClose());
    for (const std::string_view once : {"the position", "restore"}) { // logged once each
        CAPTURE(once);
        const size_t first = log.text.find(once);
        CHECK(first != std::string::npos);
        CHECK(log.text.find(once, first + 1) == std::string::npos);
    }
}

TEST_CASE("scale: fractional-scale-v1") {
    TestCompositor server;
    const auto w = open();
    server.requests();
    auto scale = [&](uint32_t in120) {
        server.run([&] { wp_fractional_scale_v1_send_preferred_scale(server.object("wp_fractional_scale_v1"), in120); });
        w->pollEvents();
        return server.requests();
    };
    CHECK(contains(scale(180), "wp_viewport.set_destination(213,160)")); // the first: the desc's size is in pixels
    CHECK(w->dpiScale() == 1.5f);
    CHECK(w->size() == Window::Size{320, 240});
    CHECK_FALSE(contains(joined(scale(240)), "set_buffer_scale")); // later: the same size on the desktop
    CHECK(w->dpiScale() == 2.0f);
    CHECK(w->size() == Window::Size{426, 320});
    w->setClientSize(400, 300);
    CHECK(w->size() == Window::Size{400, 300});
    CHECK(contains(server.requests(), "wp_viewport.set_destination(200,150)"));

    server.run([&] { // pointer positions are pixels
        wl_pointer_send_enter(server.object("wl_pointer"), ++server.serial, server.object("wl_surface"),
                              wl_fixed_from_double(10.5), wl_fixed_from_int(20));
    });
    w->pollEvents();
    const auto e = w->takeEvents();
    REQUIRE(e.size() == 1);
    CHECK(e[0].x == 21.0f);
    CHECK(e[0].y == 40.0f);
}

TEST_CASE("scale: that of the output, with and without wp_viewporter") {
    TestCompositor::Options options;
    options.fractionalScale = false;
    options.outputScale = 2;
    SUBCASE("viewporter") { options.viewporter = true; }
    SUBCASE("no viewporter") { options.viewporter = false; }
    TestCompositor server(options);
    const auto w = open();
    CHECK(w->size() == Window::Size{320, 240});
    server.requests();
    server.run([&] { wl_surface_send_enter(server.object("wl_surface"), server.object("wl_output")); });
    w->pollEvents();
    CHECK(w->dpiScale() == 2.0f);
    CHECK(w->size() == Window::Size{320, 240});
    const Strings r = server.requests();
    CAPTURE(joined(r));
    CHECK(contains(r, options.viewporter ? "wp_viewport.set_destination(160,120)" : "wl_surface.set_buffer_scale(2)"));
}

TEST_CASE("mouse: moves, buttons, wheel, leave, cursor") {
    TestCompositor server;
    const auto w = open();
    auto events = [&](auto send) {
        server.run([&] { send(server.object("wl_pointer")); });
        w->pollEvents();
        return w->takeEvents();
    };
    server.requests();
    auto e = events([&](wl_resource* p) {
        wl_pointer_send_enter(p, 77, server.object("wl_surface"), wl_fixed_from_int(3), wl_fixed_from_int(4));
        wl_pointer_send_frame(p);
        wl_pointer_send_motion(p, 0, wl_fixed_from_int(10), wl_fixed_from_int(20));
        wl_pointer_send_frame(p);
        for (const uint32_t button : {BTN_LEFT, BTN_RIGHT, BTN_MIDDLE, BTN_SIDE}) {
            wl_pointer_send_button(p, 1, 0, button, WL_POINTER_BUTTON_STATE_PRESSED);
            wl_pointer_send_button(p, 2, 0, button, WL_POINTER_BUTTON_STATE_RELEASED);
            wl_pointer_send_frame(p);
        }
    });
    CHECK(contains(joined(server.requests()), "wl_pointer.set_cursor(77,object,")); // else the pointer has no defined image
    REQUIRE(e.size() == 8); // in this order
    CHECK(e[0].type == Type::MouseMove);
    CHECK(e[0].x == 3.0f);
    CHECK(e[1].type == Type::MouseMove);
    CHECK(e[1].x == 10.0f);
    CHECK(e[1].y == 20.0f);
    for (size_t i = 0; i < 6; ++i) {
        CAPTURE(i);
        CHECK(e[2 + i].type == Type::MouseButton);
        CHECK(e[2 + i].button == static_cast<int>(i / 2)); // left, right, middle
        CHECK(e[2 + i].down == (i % 2 == 0));
    }

    e = events([&](wl_resource* p) { // a drag in one batch: press, move, release
        wl_pointer_send_button(p, 3, 0, BTN_LEFT, WL_POINTER_BUTTON_STATE_PRESSED);
        wl_pointer_send_motion(p, 0, wl_fixed_from_int(30), wl_fixed_from_int(40));
        wl_pointer_send_button(p, 4, 0, BTN_LEFT, WL_POINTER_BUTTON_STATE_RELEASED);
        wl_pointer_send_frame(p);
    });
    REQUIRE(e.size() == 3);
    CHECK((e[0].type == Type::MouseButton && e[0].down));
    CHECK(e[1].type == Type::MouseMove);
    CHECK(e[1].x == 30.0f);
    CHECK((e[2].type == Type::MouseButton && !e[2].down));

    const struct {
        uint32_t axis;
        int32_t value120; // 0: a touchpad, which sends distances only
        double distance;  // positive: down, right
        float x, y;
    } wheel[] = {{0, -120, -15, 0, 1}, {0, 120, 15, 0, -1}, {1, -120, -15, 1, 0}, {1, 120, 15, -1, 0},
                 {0, -60, -7.5, 0, 0.5f}, {0, 0, -5, 0, 0.5f}};
    for (const auto& [axis, value120, distance, x, y] : wheel) {
        CAPTURE(axis);
        CAPTURE(distance);
        e = events([&](wl_resource* p) {
            if (value120 != 0) {
                wl_pointer_send_axis_value120(p, axis, value120);
            }
            wl_pointer_send_axis(p, 3, axis, wl_fixed_from_double(distance));
            wl_pointer_send_frame(p);
        });
        REQUIRE(e.size() == 1);
        CHECK(e[0].type == Type::MouseWheel);
        CHECK(e[0].x == x);
        CHECK(e[0].y == y);
    }

    // The compositor takes the pointer away while a button is down (a drag): its release would never come.
    e = events([&](wl_resource* p) {
        wl_pointer_send_button(p, 4, 0, BTN_LEFT, WL_POINTER_BUTTON_STATE_PRESSED);
        wl_pointer_send_leave(p, 5, server.object("wl_surface"));
    });
    REQUIRE(e.size() == 3);
    CHECK(e[1].type == Type::MouseButton);
    CHECK_FALSE(e[1].down);
    CHECK(e[2].type == Type::MouseLeave);
}

void sendKeymap(wl_resource* keyboard) { // the US layout, as a compositor sends it
    xkb_context* context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    const xkb_rule_names names{"evdev", "pc105", "us", nullptr, nullptr};
    xkb_keymap* keymap = xkb_keymap_new_from_names(context, &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
    char* text = xkb_keymap_get_as_string(keymap, XKB_KEYMAP_FORMAT_TEXT_V1);
    const size_t size = std::strlen(text) + 1;
    const int fd = memfd_create("keymap", MFD_CLOEXEC);
    if (write(fd, text, size) == static_cast<ssize_t>(size)) {
        wl_keyboard_send_keymap(keyboard, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fd, static_cast<uint32_t>(size));
    }
    close(fd);
    std::free(text);
    xkb_keymap_unref(keymap);
    xkb_context_unref(context);
}

TEST_CASE("keyboard: focus, keys, characters, modifiers, repeat") {
    TestCompositor server;
    const auto w = open();
    auto events = [&](auto send) {
        server.run([&] { send(server.object("wl_keyboard")); });
        w->pollEvents();
        return w->takeEvents();
    };
    auto key = [&](uint32_t code, bool down) {
        return [=, &server](wl_resource* k) {
            wl_keyboard_send_key(k, ++server.serial, 0, code,
                                 down ? WL_KEYBOARD_KEY_STATE_PRESSED : WL_KEYBOARD_KEY_STATE_RELEASED);
        };
    };
    CHECK(events(key(KEY_A, true)).empty()); // no keymap yet
    auto e = events([&](wl_resource* k) {
        sendKeymap(k);
        wl_keyboard_send_repeat_info(k, 0, 0); // off
        wl_array none{};
        wl_keyboard_send_enter(k, ++server.serial, server.object("wl_surface"), &none);
    });
    REQUIRE(e.size() == 1);
    CHECK(e[0].type == Type::Focus);
    CHECK(e[0].down);

    e = events(key(KEY_A, true));
    REQUIRE(e.size() == 2);
    CHECK(e[0].type == Type::Key);
    CHECK(e[0].key == Key::A);
    CHECK(e[0].down);
    CHECK(e[1].type == Type::Char);
    CHECK(e[1].ch == 'a');
    e = events(key(KEY_A, false));
    REQUIRE(e.size() == 1);
    CHECK(e[0].key == Key::A);
    CHECK_FALSE(e[0].down);

    constexpr uint32_t kShift = 1, kCtrl = 4;
    events([&](wl_resource* k) { wl_keyboard_send_modifiers(k, ++server.serial, kShift, 0, 0, 0); });
    e = events(key(KEY_A, true));
    REQUIRE(e.size() == 2);
    CHECK(e[1].ch == 'A');
    events([&](wl_resource* k) { wl_keyboard_send_modifiers(k, ++server.serial, kCtrl, 0, 0, 0); });
    e = events(key(KEY_A, true));
    REQUIRE(e.size() == 1); // no text
    CHECK(e[0].key == Key::A);
    events([&](wl_resource* k) { wl_keyboard_send_modifiers(k, ++server.serial, 0, 0, 0, 0); });

    // A held key repeats as presses without releases, as on Win32. The client does it, also without any message.
    events([&](wl_resource* k) { wl_keyboard_send_repeat_info(k, 50, 250); }); // per second; first after 250 ms
    CHECK(events(key(KEY_Z, true)).size() == 2);
    const auto start = Clock::now();
    w->waitEvents(5000);
    CHECK(Clock::now() - start < milliseconds(2500));
    e = w->takeEvents();
    REQUIRE(e.size() == 2);
    CHECK(e[0].key == Key::Z);
    CHECK(e[0].down);
    CHECK(e[1].ch == 'z');
    std::this_thread::sleep_for(milliseconds(300)); // a frame that took long: no burst
    CHECK(events([](wl_resource*) {}).size() == 2);
    events(key(KEY_LEFTSHIFT, true)); // does not repeat itself, and does not stop the other
    std::this_thread::sleep_for(milliseconds(40));
    CHECK(events([](wl_resource*) {}).size() == 2);
    std::this_thread::sleep_for(milliseconds(40));
    e = events(key(KEY_Z, false)); // the release that waited in the socket wins over the repeat
    REQUIRE(e.size() == 1);
    CHECK_FALSE(e[0].down);
    std::this_thread::sleep_for(milliseconds(80));
    CHECK(events([](wl_resource*) {}).empty());

    events(key(KEY_Z, true));
    e = events([&](wl_resource* k) { wl_keyboard_send_leave(k, ++server.serial, server.object("wl_surface")); });
    REQUIRE(e.size() == 1);
    CHECK(e[0].type == Type::Focus);
    CHECK_FALSE(e[0].down);
    std::this_thread::sleep_for(milliseconds(300));
    CHECK(events([](wl_resource*) {}).empty()); // no repeat without the focus
}

TEST_CASE("drag and drop of files") {
    TestCompositor::Options options;
    options.dropText = "file:///tmp/a%20b.glb\r\nfile:///tmp/c.gltf\r\n";
    TestCompositor server(options);
    const auto w = open();
    server.requests();
    auto enter = [&](std::vector<const char*> types, uint32_t action) {
        server.run([&] {
            wl_resource* offer = server.offer(types);
            wl_data_device_send_enter(server.object("wl_data_device"), 55, server.object("wl_surface"), wl_fixed_from_int(1),
                                      wl_fixed_from_int(1), offer);
            wl_data_offer_send_action(offer, action);
        });
        w->pollEvents();
        return server.requests();
    };
    auto drop = [&] {
        server.run([&] { wl_data_device_send_drop(server.object("wl_data_device")); });
        w->pollEvents(); // asks for the data
        Strings r = server.requests();
        w->waitEvents(1000); // reads it
        for (const std::string& s : server.requests()) {
            r.push_back(s);
        }
        return r;
    };
    SUBCASE("two files") {
        Strings r = enter({"text/plain", "text/uri-list"}, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
        CHECK(contains(r, "wl_data_offer.accept(55,text/uri-list)"));
        CHECK(contains(r, "wl_data_offer.set_actions(1,1)"));
        r = drop();
        CAPTURE(joined(r));
        CHECK(contains(r, "wl_data_offer.receive(text/uri-list,fd)"));
        CHECK(contains(r, "wl_data_offer.finish()"));
        CHECK(contains(r, "wl_data_offer.destroy()"));
        CHECK(w->takeDroppedFiles() == Strings{"/tmp/a b.glb", "/tmp/c.gltf"});
        CHECK(w->takeDroppedFiles().empty());
    }
    SUBCASE("something else than files is refused") {
        Strings r = enter({"text/plain"}, WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE);
        CHECK(contains(r, "wl_data_offer.accept(55,nil)"));
        CHECK(contains(r, "wl_data_offer.set_actions(0,0)"));
        server.run([&] { wl_data_device_send_leave(server.object("wl_data_device")); });
        w->pollEvents();
        CHECK(contains(server.requests(), "wl_data_offer.destroy()"));
        CHECK(w->takeDroppedFiles().empty());
    }
    SUBCASE("the clipboard is no drop") {
        server.run([&] { wl_data_device_send_selection(server.object("wl_data_device"), server.offer({"text/uri-list"})); });
        w->pollEvents();
        CHECK(contains(server.requests(), "wl_data_offer.destroy()"));
        CHECK(w->takeDroppedFiles().empty());
    }
    CHECK_FALSE(w->shouldClose());
}

TEST_CASE("title bars (plan F12, D5): automatic takes X11 when the compositor draws none") {
    // The X server of DISPLAY is not there: a try shows as its error.
    TestCompositor::Options options;
    WindowDesc d = desc320x240();
    d.system.reset();
    const ScopedVariable chosen("ENG_WINDOW_SYSTEM", nullptr);
    const ScopedLog log;
    SUBCASE("it draws them") {
        TestCompositor server(options);
        const ScopedVariable display("DISPLAY", ":4711");
        CHECK((open(d)->windowSystem() == WindowSystem::Wayland));
    }
    SUBCASE("no xdg-decoration, or it refuses") {
        SUBCASE("none") { options.decorations = false; }
        SUBCASE("refused") { options.decorationMode = ZXDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE; }
        TestCompositor server(options);
        {
            const ScopedVariable display("DISPLAY", ":4711");
            CHECK(contains(errorOf(d), "xcb_connect"));
            CHECK_MESSAGE(contains(log.text, "window: wayland unavailable (the compositor draws no title bar"), log.text);
            CHECK_MESSAGE(contains(log.text, "), using x11"), log.text);
            d.system = WindowSystem::Wayland; // a choice is kept
            CHECK((open(d)->windowSystem() == WindowSystem::Wayland));
        }
        d.system.reset();
        const ScopedVariable display("DISPLAY", nullptr);
        CHECK((open(d)->windowSystem() == WindowSystem::Wayland)); // better than no window
        CHECK_MESSAGE(contains(log.text, "the window has no title bar"), log.text);
    }
}

TEST_CASE("a lost compositor closes the window and blocks nothing") {
    TestCompositor server;
    const auto w = open();
    server.stop();
    const auto start = Clock::now();
    w->waitEvents(1000);
    CHECK(w->shouldClose());
    w->waitEvents(1000);
    w->setClientSize(10, 10);
    w->minimize();
    w->restore();
    w->pollEvents();
    CHECK(Clock::now() - start < std::chrono::seconds(1));
}

} // TEST_SUITE
