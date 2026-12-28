// Wayland window (plan F12 Task 6): xdg-shell with the compositor's title bar (xdg-decoration), scales through viewporter and
// fractional-scale-v1, keys through xkbcommon, files through wl_data_device.
//
// Sizes: Wayland counts in units of the desktop, a frame is units x scale pixels. The compositor may choose the units
// (configure); 0 x 0 leaves the choice to the window. The Vulkan driver gives the surface its frames on the same connection
// with an event queue of its own, so nothing here may block in a dispatch or a read: pump() is the only place that waits.
#include "platform/linux/WaylandWindow.h"

#include "core/Log.h"
#include "platform/linux/XkbKeys.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <poll.h>
#include <sys/mman.h>
#include <unistd.h>

#include <wayland-client.h>
#include <wayland-cursor.h>

#include <fractional-scale-v1-client.h>
#include <viewporter-client.h>
#include <xdg-decoration-unstable-v1-client.h>
#include <xdg-shell-client.h>

namespace eng::platform {

namespace {

using Clock = std::chrono::steady_clock;
using std::chrono::milliseconds;

constexpr uint32_t kAnswerMs = 5000;        // how long create waits for the compositor
constexpr uint32_t kMaxExtent = 32767;      // as for X11
constexpr uint32_t kScaleOne = 120;         // fractional-scale-v1 counts in 1/120
constexpr size_t kMaxTitle = 1024;          // bytes; a message holds 4096, and a longer one ends the connection
constexpr size_t kMaxDropBytes = 16u << 20; // of a list of files
constexpr char kUriList[] = "text/uri-list";

template <auto Destroy>
struct Destroyer {
    void operator()(auto* p) const { Destroy(p); }
};
template <class T, auto Destroy>
using Owned = std::unique_ptr<T, Destroyer<Destroy>>;

class FileDescriptor {
public:
    FileDescriptor() = default;
    explicit FileDescriptor(int fd) : fd_(fd) {}
    FileDescriptor(FileDescriptor&& other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
    FileDescriptor& operator=(FileDescriptor&& other) noexcept {
        std::swap(fd_, other.fd_);
        return *this;
    }
    ~FileDescriptor() {
        if (fd_ >= 0) {
            close(fd_);
        }
    }
    int get() const { return fd_; } // -1: none

private:
    int fd_ = -1;
};

template <class... Args>
void ignored(Args...) {} // for the events without a meaning here

// The first `limit` bytes at most, without a part of a UTF-8 character at the end.
std::string cut(const std::string& utf8, size_t limit) {
    if (utf8.size() <= limit) {
        return utf8;
    }
    while (limit > 0 && (static_cast<unsigned char>(utf8[limit]) & 0xC0u) == 0x80u) {
        --limit;
    }
    return utf8.substr(0, limit);
}

class WaylandWindow final : public Window {
public:
    rhi::Result<void> init(const WindowDesc& desc, bool needTitleBar) {
        display_.reset(wl_display_connect(nullptr));
        if (!display_) {
            const std::string reason = std::strerror(errno);
            const char* name = std::getenv("WAYLAND_DISPLAY");
            return fail(std::string("wl_display_connect failed (") +
                        (name && *name ? "WAYLAND_DISPLAY=" + std::string(name) : std::string("WAYLAND_DISPLAY is not set")) +
                        ": " + reason + ")");
        }
        registry_.reset(wl_display_get_registry(display_.get()));
        static const wl_registry_listener kRegistry = {.global = to<&WaylandWindow::onGlobal>,
                                                       .global_remove = to<&WaylandWindow::onGlobalRemove>};
        wl_registry_add_listener(registry_.get(), &kRegistry, this);
        if (!everythingAnswered()) {
            return fail(noAnswer());
        }
        if (!compositor_ || !shell_) {
            return fail(std::string("the compositor has no ") + (compositor_ ? "xdg_wm_base" : "wl_compositor of version 4"));
        }

        createSurface(desc);
        waitFor([this] { return configured_; });
        if (!configured_) {
            return fail(noAnswer());
        }
        if (!titleBar_) {
            if (needTitleBar) {
                return fail("the compositor draws no title bar (xdg-decoration)");
            }
            ENG_LOG_INFO("window: the compositor draws no title bar (xdg-decoration), the window has no title bar");
        }
        if (desc.x || desc.y) {
            static bool logged = false;
            if (!std::exchange(logged, true)) {
                ENG_LOG_INFO("window: the position of the window is ignored, Wayland has no request for it");
            }
        }
        if (!seat_) {
            ENG_LOG_WARN("window: the compositor has no wl_seat of version 5, there is no input");
        }
        return {};
    }

    void* nativeHandle() const override { return surface_.get(); }
    rhi::WindowSystem windowSystem() const override { return rhi::WindowSystem::Wayland; }
    void* nativeDisplay() const override { return display_.get(); }

    void pollEvents() override {
        while (pump(0)) {
        }
        repeatKey();
    }

    void waitEvents(uint32_t timeoutMs) override {
        int64_t timeout = timeoutMs;
        if (repeatCode_ != 0) { // the next one is an event as well
            timeout = std::clamp<int64_t>(std::chrono::ceil<milliseconds>(repeatAt_ - Clock::now()).count(), 0, timeout);
        }
        pump(timeout);
        pollEvents();
    }

    Size size() const override { return suspended_ ? Size{0, 0} : Size{toPixels(units_.width), toPixels(units_.height)}; }
    Position position() const override { return {}; } // no client knows it
    bool minimized() const override { return suspended_; }
    bool shouldClose() const override { return close_; }
    float dpiScale() const override { return static_cast<float>(scale_) / static_cast<float>(kScaleOne); }
    std::vector<InputEvent> takeEvents() override { return std::exchange(events_, {}); }
    std::vector<std::string> takeDroppedFiles() override { return std::exchange(dropped_, {}); }

    void setClientSize(uint32_t width, uint32_t height) override {
        pollEvents();
        if (now_.fixed || broken_) {
            return;
        }
        asked_ = {std::clamp(width, 1u, kMaxExtent), std::clamp(height, 1u, kMaxExtent)};
        askedIsNewest_ = true;
        units_ = floating_ = toUnits(asked_);
        applySize();
        wl_display_flush(display_.get());
    }

    void minimize() override {
        if (!broken_) {
            xdg_toplevel_set_minimized(toplevel_.get());
        }
        pollEvents();
    }

    void restore() override {
        static bool logged = false;
        if (!std::exchange(logged, true)) {
            ENG_LOG_INFO("window: restore has no effect, Wayland has no request for it");
        }
        pollEvents();
    }

private:
    // A listener entry that calls a member function with the arguments of the event.
    template <auto Method, class... Args>
    static void to(void* self, Args... args) {
        (static_cast<WaylandWindow*>(self)->*Method)(args...);
    }

    static std::unexpected<rhi::Error> fail(const std::string& text) {
        return std::unexpected(rhi::Error{rhi::kExitUsage, "window: " + text});
    }
    std::string noAnswer() const {
        return broken_ ? "the compositor closed the connection"
                       : "the compositor did not answer in " + std::to_string(kAnswerMs) + " ms";
    }

    // --- the connection ---

    // Handles the events that are here. When there are none, waits for the next message, for at most timeoutMs. True when it
    // read messages: there may be more.
    bool pump(int64_t timeoutMs) {
        if (broken_) {
            return false;
        }
        wl_display* const display = display_.get();
        while (wl_display_prepare_read(display) != 0) { // events that the driver's read put into our queue
            timeoutMs = 0;
            if (wl_display_dispatch_pending(display) < 0) {
                lost();
                return false;
            }
        }
        // From here on every path reads or cancels: the driver's threads wait for this one otherwise.
        short wanted = POLLIN;
        if (wl_display_flush(display) < 0 && errno == EAGAIN) {
            wanted |= POLLOUT;
        }
        std::array<pollfd, 2> fds{{{wl_display_get_fd(display), wanted, 0}, {dropPipe_.get(), POLLIN, 0}}}; // -1 is skipped
        const int ready = ::poll(fds.data(), fds.size(), static_cast<int>(std::min<int64_t>(timeoutMs, 0x7FFFFFFF)));
        const bool read = ready > 0 && (fds[0].revents & ~POLLOUT) != 0;
        if (!read) {
            wl_display_cancel_read(display);
        }
        if ((read && wl_display_read_events(display) < 0) || wl_display_dispatch_pending(display) < 0) {
            lost();
            return false;
        }
        if (ready > 0 && fds[1].revents != 0) {
            readDrop();
        }
        wl_display_flush(display); // the answers
        return read;
    }

    // Handles events until `done()`, for at most kAnswerMs.
    template <class Done>
    void waitFor(Done done) {
        const auto end = Clock::now() + milliseconds(kAnswerMs);
        while (!done() && !broken_) {
            const auto left = std::chrono::ceil<milliseconds>(end - Clock::now()).count();
            if (left <= 0) {
                return;
            }
            pump(left);
        }
    }

    // The compositor has handled every request, and its events are here.
    bool everythingAnswered() {
        bool done = false;
        const Owned<wl_callback, wl_callback_destroy> callback(wl_display_sync(display_.get()));
        static const wl_callback_listener kSync = {
            .done = [](void* flag, wl_callback*, uint32_t) { *static_cast<bool*>(flag) = true; }};
        wl_callback_add_listener(callback.get(), &kSync, &done);
        waitFor([&] { return done; });
        return done;
    }

    void lost() {
        const int error = wl_display_get_error(display_.get());
        std::string reason = std::strerror(error);
        if (error == EPROTO) {
            const wl_interface* interface = nullptr;
            uint32_t id = 0;
            const uint32_t code = wl_display_get_protocol_error(display_.get(), &interface, &id);
            reason = "error " + std::to_string(code) + " of " + (interface ? interface->name : "an unknown object");
        }
        broken_ = close_ = true;
        repeatCode_ = 0;
        ENG_LOG_ERROR("window: the compositor closed the connection ({})", reason);
    }

    // --- what the compositor offers ---

    void onGlobal(wl_registry* registry, uint32_t name, const char* interface, uint32_t version) {
        auto bind = [&](auto& slot, const wl_interface& type, uint32_t lowest, uint32_t highest) {
            if (slot || version < lowest || std::strcmp(interface, type.name) != 0) {
                return false;
            }
            using T = typename std::remove_reference_t<decltype(slot)>::element_type;
            slot.reset(static_cast<T*>(wl_registry_bind(registry, name, &type, std::min(version, highest))));
            return true;
        };
        // The highest version is the one whose events the listeners below know.
        bind(compositor_, wl_compositor_interface, 4, 4);
        bind(shm_, wl_shm_interface, 1, 1);
        bind(decorations_, zxdg_decoration_manager_v1_interface, 1, 1);
        bind(viewporter_, wp_viewporter_interface, 1, 1);
        bind(scales_, wp_fractional_scale_manager_v1_interface, 1, 1);
        bind(dataDevices_, wl_data_device_manager_interface, 3, 3);
        if (bind(shell_, xdg_wm_base_interface, 1, 6)) {
            static const xdg_wm_base_listener kShell = {
                .ping = [](void*, xdg_wm_base* shell, uint32_t serial) { xdg_wm_base_pong(shell, serial); }};
            xdg_wm_base_add_listener(shell_.get(), &kShell, nullptr);
        }
        if (bind(seat_, wl_seat_interface, 5, 8)) {
            seatName_ = name;
            static const wl_seat_listener kSeat = {.capabilities = to<&WaylandWindow::onCapabilities>, .name = ignored};
            wl_seat_add_listener(seat_.get(), &kSeat, this);
        }
        auto output = std::make_unique<Output>();
        if (bind(output->proxy, wl_output_interface, 2, 2)) {
            output->name = name;
            static const wl_output_listener kOutput = {.geometry = ignored,
                                                       .mode = ignored,
                                                       .done = ignored,
                                                       .scale = to<&WaylandWindow::onOutputScale>,
                                                       .name = ignored,
                                                       .description = ignored};
            wl_output_add_listener(output->proxy.get(), &kOutput, this);
            outputs_.push_back(std::move(output));
        }
        if (seat_ && dataDevices_ && !dataDevice_) {
            dataDevice_.reset(wl_data_device_manager_get_data_device(dataDevices_.get(), seat_.get()));
            static const wl_data_device_listener kData = {.data_offer = to<&WaylandWindow::onOffer>,
                                                          .enter = to<&WaylandWindow::onDragEnter>,
                                                          .leave = to<&WaylandWindow::onDragLeave>,
                                                          .motion = ignored,
                                                          .drop = to<&WaylandWindow::onDrop>,
                                                          .selection = to<&WaylandWindow::onSelection>};
            wl_data_device_add_listener(dataDevice_.get(), &kData, this);
        }
    }

    void onGlobalRemove(wl_registry*, uint32_t name) {
        std::erase_if(outputs_, [&](const auto& output) { return output->name == name; });
        if (seat_ && name == seatName_) {
            onCapabilities(seat_.get(), 0);
            dataDevice_.reset();
            seat_.reset();
        }
    }

    // --- the surface ---

    void createSurface(const WindowDesc& desc) {
        surface_.reset(wl_compositor_create_surface(compositor_.get()));
        static const wl_surface_listener kSurface = {.enter = to<&WaylandWindow::onOutputEnter>,
                                                     .leave = to<&WaylandWindow::onOutputLeave>,
                                                     .preferred_buffer_scale = ignored,
                                                     .preferred_buffer_transform = ignored};
        wl_surface_add_listener(surface_.get(), &kSurface, this);
        if (viewporter_) {
            viewport_.reset(wp_viewporter_get_viewport(viewporter_.get(), surface_.get()));
        }
        if (viewport_ && scales_) {
            fractionalScale_.reset(wp_fractional_scale_manager_v1_get_fractional_scale(scales_.get(), surface_.get()));
            static const wp_fractional_scale_v1_listener kScale = {.preferred_scale = to<&WaylandWindow::onPreferredScale>};
            wp_fractional_scale_v1_add_listener(fractionalScale_.get(), &kScale, this);
        }

        shellSurface_.reset(xdg_wm_base_get_xdg_surface(shell_.get(), surface_.get()));
        static const xdg_surface_listener kShellSurface = {.configure = to<&WaylandWindow::onConfigure>};
        xdg_surface_add_listener(shellSurface_.get(), &kShellSurface, this);
        toplevel_.reset(xdg_surface_get_toplevel(shellSurface_.get()));
        static const xdg_toplevel_listener kToplevel = {.configure = to<&WaylandWindow::onToplevelConfigure>,
                                                        .close = to<&WaylandWindow::onClose>,
                                                        .configure_bounds = ignored,
                                                        .wm_capabilities = ignored};
        xdg_toplevel_add_listener(toplevel_.get(), &kToplevel, this);
        xdg_toplevel_set_title(toplevel_.get(), cut(desc.title, kMaxTitle).c_str());
        xdg_toplevel_set_app_id(toplevel_.get(), "eng");
        if (decorations_) {
            decoration_.reset(zxdg_decoration_manager_v1_get_toplevel_decoration(decorations_.get(), toplevel_.get()));
            static const zxdg_toplevel_decoration_v1_listener kDecoration = {.configure = to<&WaylandWindow::onDecoration>};
            zxdg_toplevel_decoration_v1_add_listener(decoration_.get(), &kDecoration, this);
            zxdg_toplevel_decoration_v1_set_mode(decoration_.get(), ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
        }

        asked_ = {std::clamp(desc.width, 1u, kMaxExtent), std::clamp(desc.height, 1u, kMaxExtent)};
        units_ = floating_ = toUnits(asked_);
        applySize();
        wl_surface_commit(surface_.get()); // without a buffer: asks for the first configure
    }

    uint32_t toPixels(uint32_t units) const { return (units * scale_ + kScaleOne / 2) / kScaleOne; }
    Size toUnits(Size pixels) const {
        auto units = [this](uint32_t v) { return std::max(1u, (v * kScaleOne + scale_ / 2) / scale_); };
        return {units(pixels.width), units(pixels.height)};
    }

    void applySize() { // part of the next commit, which is the driver's with the next frame
        if (viewport_) {
            wp_viewport_set_destination(viewport_.get(), static_cast<int32_t>(units_.width),
                                        static_cast<int32_t>(units_.height));
        } else {
            wl_surface_set_buffer_scale(surface_.get(), static_cast<int32_t>(scale_ / kScaleOne));
        }
    }

    void onToplevelConfigure(xdg_toplevel*, int32_t width, int32_t height, wl_array* states) {
        next_ = {};
        next_.width = static_cast<uint32_t>(std::max(width, 0));
        next_.height = static_cast<uint32_t>(std::max(height, 0));
        for (const uint32_t state : std::span(static_cast<const uint32_t*>(states->data), states->size / sizeof(uint32_t))) {
            switch (state) {
            case XDG_TOPLEVEL_STATE_MAXIMIZED:
            case XDG_TOPLEVEL_STATE_FULLSCREEN:
            case XDG_TOPLEVEL_STATE_TILED_LEFT:
            case XDG_TOPLEVEL_STATE_TILED_RIGHT:
            case XDG_TOPLEVEL_STATE_TILED_TOP:
            case XDG_TOPLEVEL_STATE_TILED_BOTTOM: next_.fixed = true; break;
            case XDG_TOPLEVEL_STATE_RESIZING: next_.resizing = true; break;
            case XDG_TOPLEVEL_STATE_SUSPENDED: next_.suspended = true; break;
            default: break;
            }
        }
    }

    void onConfigure(xdg_surface* surface, uint32_t serial) { // the end of a group of configure events
        xdg_surface_ack_configure(surface, serial);           // before the frame with the new size
        const Configure last = std::exchange(now_, next_);
        // A change of the focus, for example, repeats the last size, which may be older than one from setClientSize.
        const bool repeated = now_.width == last.width && now_.height == last.height && !now_.fixed && !last.fixed &&
                              !now_.resizing;
        if (!repeated) {
            units_ = {now_.width ? now_.width : floating_.width, now_.height ? now_.height : floating_.height};
            if (!now_.fixed && (now_.width || now_.height)) {
                floating_ = units_;
                askedIsNewest_ = false;
            }
            applySize();
        }
        suspended_ = now_.suspended;
        configured_ = true;
    }

    void onDecoration(zxdg_toplevel_decoration_v1*, uint32_t mode) {
        titleBar_ = mode == ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE;
    }

    void onClose(xdg_toplevel*) { close_ = true; }

    // --- the scale ---

    void setScale(uint32_t scale) {
        if (scale == 0 || (scale == scale_ && scaleKnown_)) {
            return;
        }
        scale_ = scale;
        // A size that the program asked for is in pixels, and until now nobody knew how many units that is. Later the window
        // keeps its units, as a window on Windows does that moves to another monitor.
        if (!std::exchange(scaleKnown_, true) && askedIsNewest_) {
            floating_ = toUnits(asked_);
            units_ = now_.fixed ? units_ : floating_;
        }
        applySize();
    }

    void onPreferredScale(wp_fractional_scale_v1*, uint32_t scale) { setScale(scale); }

    void onOutputScale(wl_output* proxy, int32_t scale) {
        for (const auto& output : outputs_) {
            if (output->proxy.get() == proxy) {
                output->scale = static_cast<uint32_t>(std::max(scale, 1));
            }
        }
        useOutputScale();
    }
    void onOutputEnter(wl_surface*, wl_output* proxy) { setOnOutput(proxy, true); }
    void onOutputLeave(wl_surface*, wl_output* proxy) { setOnOutput(proxy, false); }
    void setOnOutput(wl_output* proxy, bool on) {
        for (const auto& output : outputs_) {
            if (output->proxy.get() == proxy) {
                output->on = on;
            }
        }
        useOutputScale();
    }
    void useOutputScale() { // the largest of the outputs that show the window
        if (fractionalScale_) {
            return;
        }
        uint32_t scale = 0;
        for (const auto& output : outputs_) {
            scale = output->on ? std::max(scale, output->scale) : scale;
        }
        setScale(scale * kScaleOne);
    }

    // --- input ---

    void push(const InputEvent& e) { events_.push_back(e); }

    void onCapabilities(wl_seat* seat, uint32_t capabilities) {
        if (!(capabilities & WL_SEAT_CAPABILITY_POINTER)) {
            onPointerLeave(nullptr, 0, nullptr);
            pointer_.reset();
        } else if (!pointer_) {
            pointer_.reset(wl_seat_get_pointer(seat));
            static const wl_pointer_listener kPointer = {.enter = to<&WaylandWindow::onPointerEnter>,
                                                         .leave = to<&WaylandWindow::onPointerLeave>,
                                                         .motion = to<&WaylandWindow::onPointerMotion>,
                                                         .button = to<&WaylandWindow::onPointerButton>,
                                                         .axis = to<&WaylandWindow::onAxis>,
                                                         .frame = to<&WaylandWindow::onPointerFrame>,
                                                         .axis_source = ignored,
                                                         .axis_stop = ignored,
                                                         .axis_discrete = to<&WaylandWindow::onAxisDiscrete>,
                                                         .axis_value120 = to<&WaylandWindow::onAxisValue120>,
                                                         .axis_relative_direction = ignored};
            wl_pointer_add_listener(pointer_.get(), &kPointer, this);
        }
        if (!(capabilities & WL_SEAT_CAPABILITY_KEYBOARD)) {
            onKeyboardLeave(nullptr, 0, nullptr);
            keyboardProxy_.reset();
        } else if (!keyboardProxy_) {
            keyboardProxy_.reset(wl_seat_get_keyboard(seat));
            static const wl_keyboard_listener kKeyboard = {.keymap = to<&WaylandWindow::onKeymap>,
                                                           .enter = to<&WaylandWindow::onKeyboardEnter>,
                                                           .leave = to<&WaylandWindow::onKeyboardLeave>,
                                                           .key = to<&WaylandWindow::onKey>,
                                                           .modifiers = to<&WaylandWindow::onModifiers>,
                                                           .repeat_info = to<&WaylandWindow::onRepeatInfo>};
            wl_keyboard_add_listener(keyboardProxy_.get(), &kKeyboard, this);
        }
    }

    void onPointerEnter(wl_pointer*, uint32_t serial, wl_surface*, wl_fixed_t x, wl_fixed_t y) {
        inside_ = true;
        setCursor(serial);
        onPointerMotion(nullptr, 0, x, y);
    }

    void onPointerMotion(wl_pointer*, uint32_t, wl_fixed_t x, wl_fixed_t y) { // units; outside of the window with a held button
        push({.type = InputEvent::Type::MouseMove,
              .x = static_cast<float>(wl_fixed_to_double(x)) * dpiScale(),
              .y = static_cast<float>(wl_fixed_to_double(y)) * dpiScale()});
    }

    void onPointerButton(wl_pointer*, uint32_t, uint32_t, uint32_t code, uint32_t state) {
        static_assert(BTN_RIGHT == BTN_LEFT + 1 && BTN_MIDDLE == BTN_LEFT + 2); // the numbers of InputEvent::button
        if (code < BTN_LEFT || code > BTN_MIDDLE) {
            return;
        }
        const uint32_t button = code - BTN_LEFT;
        const bool down = state == WL_POINTER_BUTTON_STATE_PRESSED;
        held_ = down ? held_ | 1u << button : held_ & ~(1u << button);
        push({.type = InputEvent::Type::MouseButton, .button = static_cast<int>(button), .down = down});
    }

    void onPointerLeave(wl_pointer*, uint32_t, wl_surface*) {
        // While a button is down this comes only when the compositor takes the pointer over, and the release does not follow.
        for (uint32_t button = 0; button < 3; ++button) {
            if (held_ & 1u << button) {
                push({.type = InputEvent::Type::MouseButton, .button = static_cast<int>(button), .down = false});
            }
        }
        held_ = 0;
        wheel_ = {};
        if (std::exchange(inside_, false)) {
            push({.type = InputEvent::Type::MouseLeave});
        }
    }

    // A wheel sends steps (in 1/120 since version 8) and a distance, a touchpad distances only. An event with both axes is one
    // InputEvent: the frame ends it.
    void onAxis(wl_pointer*, uint32_t, uint32_t axis, wl_fixed_t distance) {
        if (axis < 2) {
            wheel_[axis].distance += static_cast<float>(wl_fixed_to_double(distance));
        }
    }
    void onAxisDiscrete(wl_pointer* pointer, uint32_t axis, int32_t steps) { onAxisValue120(pointer, axis, steps * 120); }
    void onAxisValue120(wl_pointer*, uint32_t axis, int32_t value) {
        if (axis < 2) {
            wheel_[axis].steps += static_cast<float>(value) / 120.0f;
        }
    }
    void onPointerFrame(wl_pointer*) {
        constexpr float kDistance = 10.0f; // of one notch, for a device without notches
        auto notches = [](const Axis& a) { return a.steps != 0.0f ? a.steps : a.distance / kDistance; };
        const float down = notches(wheel_[WL_POINTER_AXIS_VERTICAL_SCROLL]);
        const float right = notches(wheel_[WL_POINTER_AXIS_HORIZONTAL_SCROLL]);
        wheel_ = {};
        if (down != 0.0f || right != 0.0f) { // InputEvent: up and left are positive
            push({.type = InputEvent::Type::MouseWheel, .x = 0.0f - right, .y = 0.0f - down});
        }
    }

    // The arrow of the user's theme; a client that sets none gets whatever the pointer showed before.
    void setCursor(uint32_t serial) {
        if (!shm_ || !pointer_) {
            return;
        }
        if (const uint32_t scale = (scale_ + kScaleOne - 1) / kScaleOne; !cursorSurface_ || scale != cursorScale_) {
            int size = 24;
            if (const char* text = std::getenv("XCURSOR_SIZE")) {
                std::from_chars(text, text + std::strlen(text), size);
            }
            size = std::clamp(size, 1, 256) * static_cast<int>(scale);
            CursorTheme theme(wl_cursor_theme_load(std::getenv("XCURSOR_THEME"), size, shm_.get()));
            wl_cursor* cursor = theme ? wl_cursor_theme_get_cursor(theme.get(), "default") : nullptr;
            if (theme && !cursor) {
                cursor = wl_cursor_theme_get_cursor(theme.get(), "left_ptr");
            }
            if (!cursor) {
                return;
            }
            wl_cursor_image* image = cursor->images[0];
            // A theme gives the nearest size it has; a size that the scale does not divide is a protocol error.
            const bool fits = image->width % scale == 0 && image->height % scale == 0;
            const auto imageScale = static_cast<int32_t>(fits ? scale : 1);
            if (!cursorSurface_) {
                cursorSurface_.reset(wl_compositor_create_surface(compositor_.get()));
            }
            wl_surface_set_buffer_scale(cursorSurface_.get(), imageScale);
            wl_surface_attach(cursorSurface_.get(), wl_cursor_image_get_buffer(image), 0, 0);
            wl_surface_damage_buffer(cursorSurface_.get(), 0, 0, static_cast<int32_t>(image->width),
                                     static_cast<int32_t>(image->height));
            wl_surface_commit(cursorSurface_.get());
            hotspotX_ = static_cast<int32_t>(image->hotspot_x) / imageScale;
            hotspotY_ = static_cast<int32_t>(image->hotspot_y) / imageScale;
            cursorTheme_ = std::move(theme); // it owns the buffer
            cursorScale_ = scale;
        }
        wl_pointer_set_cursor(pointer_.get(), serial, cursorSurface_.get(), hotspotX_, hotspotY_);
    }

    void onKeymap(wl_keyboard*, uint32_t format, int32_t file, uint32_t size) {
        const FileDescriptor fd(file);
        xkb_keymap* keymap = nullptr;
        if (format == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 && size > 0) {
            void* text = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd.get(), 0);
            if (text != MAP_FAILED) {
                const char* chars = static_cast<const char*>(text);
                keymap = xkb_keymap_new_from_buffer(keyboard_.context(), chars, strnlen(chars, size), XKB_KEYMAP_FORMAT_TEXT_V1,
                                                    XKB_KEYMAP_COMPILE_NO_FLAGS);
                munmap(text, size);
            }
        }
        if (!keymap) {
            ENG_LOG_WARN("window: cannot read the keymap of the compositor, there is no keyboard input");
        }
        repeatCode_ = 0;
        keyboard_.setKeymap(keymap);
    }

    void onKeyboardEnter(wl_keyboard*, uint32_t, wl_surface*, wl_array*) { // the held keys: no events for them, as on Win32
        focus_ = true;
        push({.type = InputEvent::Type::Focus, .down = true});
    }

    void onKeyboardLeave(wl_keyboard*, uint32_t, wl_surface*) {
        repeatCode_ = 0;
        if (std::exchange(focus_, false)) {
            push({.type = InputEvent::Type::Focus, .down = false});
        }
    }

    void onModifiers(wl_keyboard*, uint32_t, uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group) {
        keyboard_.setModifiers(depressed, latched, locked, group);
    }

    void onKey(wl_keyboard*, uint32_t, uint32_t, uint32_t evdev, uint32_t state) {
        const xkb_keycode_t code = evdev + 8; // as xkbcommon counts
        const bool down = state == WL_KEYBOARD_KEY_STATE_PRESSED;
        pushKey(code, down);
        if (down && repeatEvery_.count() > 0 && keyboard_.repeats(code)) {
            repeatCode_ = code;
            repeatAt_ = Clock::now() + repeatDelay_;
        } else if (!down && code == repeatCode_) {
            repeatCode_ = 0;
        }
    }

    void pushKey(xkb_keycode_t code, bool down) {
        if (const Key key = keyboard_.key(code); key != Key::None) {
            push({.type = InputEvent::Type::Key, .down = down, .key = key});
        }
        if (const uint32_t ch = down ? keyboard_.character(code) : 0) {
            push({.type = InputEvent::Type::Char, .ch = ch});
        }
    }

    void onRepeatInfo(wl_keyboard*, int32_t perSecond, int32_t delayMs) { // 0 per second: no repeat
        repeatEvery_ = std::chrono::microseconds(perSecond > 0 ? 1'000'000 / perSecond : 0);
        repeatDelay_ = milliseconds(std::max(delayMs, 0));
        repeatCode_ = perSecond > 0 ? repeatCode_ : 0;
    }

    // The compositor sends one press for a held key. After the events of the socket, where its release may be; at most one
    // repeat per call, so that a long frame gives no burst.
    void repeatKey() {
        const auto now = Clock::now();
        if (repeatCode_ != 0 && now >= repeatAt_) {
            pushKey(repeatCode_, true);
            repeatAt_ = std::max(repeatAt_ + repeatEvery_, now);
        }
    }

    // --- files ---

    using DataOffer = Owned<wl_data_offer, wl_data_offer_destroy>;
    struct Offer {
        DataOffer proxy;
        bool files = false;
        uint32_t action = WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE;
    };

    void onOffer(wl_data_device*, wl_data_offer* proxy) { // for a drag or the clipboard: the next event tells
        newOffer_ = std::make_unique<Offer>();
        newOffer_->proxy.reset(proxy);
        static const wl_data_offer_listener kOffer = {
            .offer = [](void* offer, wl_data_offer*, const char* type) {
                static_cast<Offer*>(offer)->files |= std::string_view(type) == kUriList;
            },
            .source_actions = ignored,
            .action = [](void* offer, wl_data_offer*, uint32_t action) { static_cast<Offer*>(offer)->action = action; }};
        wl_data_offer_add_listener(proxy, &kOffer, newOffer_.get());
    }

    void onSelection(wl_data_device*, wl_data_offer*) { newOffer_.reset(); } // the clipboard

    void onDragEnter(wl_data_device*, uint32_t serial, wl_surface*, wl_fixed_t, wl_fixed_t, wl_data_offer*) {
        drag_ = std::move(newOffer_);
        if (drag_) {
            const uint32_t action =
                drag_->files ? WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY : WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE;
            wl_data_offer_accept(drag_->proxy.get(), serial, drag_->files ? kUriList : nullptr);
            wl_data_offer_set_actions(drag_->proxy.get(), action, action);
        }
    }

    void onDragLeave(wl_data_device*) { drag_.reset(); }

    void onDrop(wl_data_device*) {
        drop_ = std::move(drag_); // an older drop whose data has not come is given up
        dropPipe_ = FileDescriptor();
        dropText_.clear();
        int ends[2];
        if (!drop_ || !drop_->files || pipe2(ends, O_CLOEXEC) != 0) {
            drop_.reset();
            return;
        }
        dropPipe_ = FileDescriptor(ends[0]);
        const FileDescriptor write(ends[1]);
        fcntl(ends[0], F_SETFL, O_NONBLOCK); // our end only
        wl_data_offer_receive(drop_->proxy.get(), kUriList, write.get());
    }

    void readDrop() { // what the source has written so far
        std::array<char, 4096> bytes;
        ssize_t count = 0;
        while ((count = read(dropPipe_.get(), bytes.data(), bytes.size())) > 0 && dropText_.size() < kMaxDropBytes) {
            dropText_.append(bytes.data(), static_cast<size_t>(count));
        }
        if (count < 0 && (errno == EAGAIN || errno == EINTR)) {
            return;
        }
        std::vector<std::string> paths;
        if (count == 0) {
            paths = pathsFromUriList(dropText_);
        } else {
            ENG_LOG_WARN("window: cannot read the list of dropped files");
        }
        // Without finish the source learns that the drop failed. It is an error unless an action was chosen.
        if (!paths.empty() && drop_->action == WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY) {
            wl_data_offer_finish(drop_->proxy.get());
        }
        dropped_.insert(dropped_.end(), std::make_move_iterator(paths.begin()), std::make_move_iterator(paths.end()));
        drop_.reset();
        dropPipe_ = FileDescriptor();
        dropText_.clear();
    }

    struct Configure { // of the toplevel, in units; 0: the window chooses
        uint32_t width = 0, height = 0;
        bool fixed = false; // maximised, tiled or full screen: the size is not the window's to choose
        bool resizing = false;
        bool suspended = false;
    };
    struct Output {
        Owned<wl_output, wl_output_destroy> proxy;
        uint32_t name = 0; // in the registry
        uint32_t scale = 1;
        bool on = false; // shows a part of the window
    };
    struct Axis {
        float steps = 0.0f, distance = 0.0f;
    };
    using CursorTheme = Owned<wl_cursor_theme, wl_cursor_theme_destroy>;

    // Destroyed from the last to the first: every object before the one that made it.
    Owned<wl_display, wl_display_disconnect> display_;
    Owned<wl_registry, wl_registry_destroy> registry_;
    Owned<wl_compositor, wl_compositor_destroy> compositor_;
    Owned<wl_shm, wl_shm_destroy> shm_;
    Owned<xdg_wm_base, xdg_wm_base_destroy> shell_;
    Owned<zxdg_decoration_manager_v1, zxdg_decoration_manager_v1_destroy> decorations_;
    Owned<wp_viewporter, wp_viewporter_destroy> viewporter_;
    Owned<wp_fractional_scale_manager_v1, wp_fractional_scale_manager_v1_destroy> scales_;
    Owned<wl_data_device_manager, wl_data_device_manager_destroy> dataDevices_;
    Owned<wl_seat, wl_seat_release> seat_;
    std::vector<std::unique_ptr<Output>> outputs_;
    Owned<wl_surface, wl_surface_destroy> surface_;
    Owned<wp_viewport, wp_viewport_destroy> viewport_;
    Owned<wp_fractional_scale_v1, wp_fractional_scale_v1_destroy> fractionalScale_;
    Owned<xdg_surface, xdg_surface_destroy> shellSurface_;
    Owned<xdg_toplevel, xdg_toplevel_destroy> toplevel_;
    Owned<zxdg_toplevel_decoration_v1, zxdg_toplevel_decoration_v1_destroy> decoration_;
    CursorTheme cursorTheme_;
    Owned<wl_surface, wl_surface_destroy> cursorSurface_;
    Owned<wl_pointer, wl_pointer_release> pointer_;
    Owned<wl_keyboard, wl_keyboard_release> keyboardProxy_;
    Owned<wl_data_device, wl_data_device_release> dataDevice_;

    uint32_t seatName_ = 0;
    bool broken_ = false; // the connection is lost: every call returns at once
    bool close_ = false;

    Configure next_, now_; // until and since the last xdg_surface.configure
    bool configured_ = false;
    bool suspended_ = false;
    bool titleBar_ = false;
    Size units_;                // the window's size
    Size floating_;             // the size it has when it is not `fixed`
    Size asked_;                // the last size that the program asked for, in pixels
    bool askedIsNewest_ = true; // floating_ comes from it, not from the compositor
    uint32_t scale_ = kScaleOne;
    bool scaleKnown_ = false;

    std::vector<InputEvent> events_;
    bool inside_ = false; // the pointer
    uint32_t held_ = 0;   // mouse buttons
    std::array<Axis, 2> wheel_{};
    uint32_t cursorScale_ = 0;
    int32_t hotspotX_ = 0, hotspotY_ = 0;

    XkbKeyboard keyboard_;
    bool focus_ = false;
    std::chrono::microseconds repeatEvery_{0};
    milliseconds repeatDelay_{0};
    xkb_keycode_t repeatCode_ = 0; // the held key that repeats
    Clock::time_point repeatAt_;

    std::unique_ptr<Offer> newOffer_, drag_, drop_;
    FileDescriptor dropPipe_;
    std::string dropText_;
    std::vector<std::string> dropped_;
};

} // namespace

rhi::Result<std::unique_ptr<Window>> createWaylandWindow(const WindowDesc& desc, bool needTitleBar) {
    auto window = std::make_unique<WaylandWindow>();
    if (auto r = window->init(desc, needTitleBar); !r) {
        return std::unexpected(r.error());
    }
    return std::unique_ptr<Window>(std::move(window));
}

} // namespace eng::platform
