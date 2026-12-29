#pragma once
// A Wayland compositor without a screen for the window tests (plan F12 Task 6): it speaks the real protocol through
// libwayland-server on its own thread and socket, writes down every request, and sends the events that a test asks for.
// weston's headless backend has no input devices, so this is what tests them.
#include "ScopedVariable.h"

#include <wayland-server.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <format>
#include <future>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <unistd.h>

#include <fractional-scale-v1-server.h>
#include <viewporter-server.h>
#include <xdg-decoration-unstable-v1-server.h>
#include <xdg-shell-server.h>

namespace eng::platform::test {

class TestCompositor {
public:
    struct Options {
        bool decorations = true;
        bool fractionalScale = true;
        bool viewporter = true;
        uint32_t decorationMode = ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE;
        int32_t outputScale = 1;
        int32_t width = 0, height = 0; // of the first configure; 0: the window chooses
        std::string dropText;          // what the source of a drag sends
        bool releaseBuffers = true;    // at once, as a compositor that copies them
    };

    explicit TestCompositor(Options options) : options_(std::move(options)), display_(wl_display_create()) {
        wl_display_add_socket(display_, "eng-test");
        wl_display_init_shm(display_);
        global(wl_compositor_interface, 5);
        global(wl_seat_interface, 8);
        global(wl_output_interface, 3);
        global(wl_data_device_manager_interface, 3);
        global(xdg_wm_base_interface, 6);
        if (options_.decorations) {
            global(zxdg_decoration_manager_v1_interface, 1);
        }
        if (options_.viewporter) {
            global(wp_viewporter_interface, 1);
        }
        if (options_.fractionalScale) {
            global(wp_fractional_scale_manager_v1_interface, 1);
        }
        thread_ = std::thread([this] { loop(); });
    }
    TestCompositor() : TestCompositor(Options{}) {}
    ~TestCompositor() {
        stop();
        std::error_code ignored;
        std::filesystem::remove_all(directory_, ignored);
    }
    TestCompositor(const TestCompositor&) = delete;
    TestCompositor& operator=(const TestCompositor&) = delete;

    void stop() { // every client loses its connection
        if (thread_.joinable()) {
            run([this] { stop_ = true; });
            thread_.join();
            wl_display_destroy_clients(display_);
            wl_display_destroy(display_);
        }
    }

    // Calls f on the compositor's thread, after every request that a client has flushed; its events are flushed at the end.
    template <class F>
    void run(F f) {
        std::packaged_task<void()> task([&] {
            wl_event_loop_dispatch(wl_display_get_event_loop(display_), 0);
            f();
            wl_display_flush_clients(display_);
        });
        std::future<void> done = task.get_future();
        {
            const std::lock_guard lock(mutex_);
            tasks_.push_back(std::move(task));
        }
        done.get();
    }

    // The requests since the last call, as "interface.request(arguments)".
    std::vector<std::string> requests() {
        std::vector<std::string> out;
        run([&] { out = std::exchange(requests_, {}); });
        return out;
    }

    // --- for run() only ---

    // The first living object with this interface (of this client); the window's surface is older than the cursor's.
    wl_resource* object(std::string_view interface, const wl_client* client = nullptr) const {
        const auto at = std::find_if(objects_.begin(), objects_.end(), [&](wl_resource* r) {
            return interface == wl_resource_get_class(r) && (!client || client == wl_resource_get_client(r));
        });
        return at == objects_.end() ? nullptr : *at;
    }

    void configure(int32_t width, int32_t height, std::vector<uint32_t> states = {}, const wl_client* client = nullptr) {
        wl_array array{states.size() * sizeof(uint32_t), 0, states.data()};
        xdg_toplevel_send_configure(object("xdg_toplevel", client), width, height, &array);
        xdg_surface_send_configure(object("xdg_surface", client), ++serial);
    }

    // The answer to every frame so far; until then they are frames of a hidden window.
    void showFrames() {
        while (wl_resource* callback = object("wl_callback")) {
            wl_callback_send_done(callback, 0);
            wl_resource_destroy(callback);
        }
    }

    wl_resource* offer(std::vector<const char*> types) { // a new wl_data_offer
        wl_resource* device = object("wl_data_device");
        wl_resource* r = add(wl_resource_get_client(device), &wl_data_offer_interface, wl_resource_get_version(device), 0);
        wl_data_device_send_data_offer(device, r);
        for (const char* type : types) {
            wl_data_offer_send_offer(r, type);
        }
        wl_data_offer_send_source_actions(r, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
        return r;
    }

    uint32_t serial = 100;

private:
    struct Global {
        TestCompositor* self;
        const wl_interface* interface;
    };

    void global(const wl_interface& interface, int version) {
        globals_.push_back({this, &interface});
        wl_global_create(display_, &interface, version, &globals_.back(), &bind);
    }

    static void bind(wl_client* client, void* data, uint32_t version, uint32_t id) {
        const Global& g = *static_cast<const Global*>(data);
        wl_resource* r = g.self->add(client, g.interface, static_cast<int>(version), id);
        if (g.interface == &wl_seat_interface) {
            wl_seat_send_capabilities(r, WL_SEAT_CAPABILITY_POINTER | WL_SEAT_CAPABILITY_KEYBOARD);
        } else if (g.interface == &wl_output_interface) {
            wl_output_send_scale(r, g.self->options_.outputScale);
            wl_output_send_done(r);
        }
    }

    wl_resource* add(wl_client* client, const wl_interface* interface, int version, uint32_t id) {
        wl_resource* r = wl_resource_create(client, interface, version, id);
        wl_resource_set_dispatcher(r, &dispatch, nullptr, this, [](wl_resource* gone) {
            auto& self = *static_cast<TestCompositor*>(wl_resource_get_user_data(gone));
            std::erase(self.objects_, gone);
            std::erase(self.configured_, gone);
        });
        objects_.push_back(r);
        return r;
    }

    // One function for every request of every interface: libwayland gives the arguments with their types.
    static int dispatch(const void*, void* target, uint32_t, const wl_message* message, wl_argument* args) {
        auto* r = static_cast<wl_resource*>(target);
        auto& self = *static_cast<TestCompositor*>(wl_resource_get_user_data(r));
        const std::string name = std::string(wl_resource_get_class(r)) + "." + message->name;
        std::string text;
        int fd = -1;
        size_t i = 0;
        for (const char* type = message->signature; *type; ++type) {
            if (*type == '?' || (*type >= '0' && *type <= '9')) { // may be null; since version
                continue;
            }
            const wl_argument& a = args[i];
            text += text.empty() ? "" : ",";
            switch (*type) {
            case 'i': text += std::to_string(a.i); break;
            case 'u': text += std::to_string(a.u); break;
            case 'f': text += std::format("{}", wl_fixed_to_double(a.f)); break;
            case 's': text += a.s ? a.s : "nil"; break;
            case 'o': text += a.o ? "object" : "nil"; break;
            case 'n':
                text += "new";
                self.add(wl_resource_get_client(r), message->types[i], wl_resource_get_version(r), a.n);
                break;
            case 'h':
                text += "fd";
                fd = a.h;
                break;
            default: text += "?"; break;
            }
            ++i;
        }
        self.requests_.push_back(name + "(" + text + ")");
        const wl_client* client = wl_resource_get_client(r);
        wl_resource* toplevel = self.object("xdg_toplevel", client);
        if (name == "wl_surface.commit" && toplevel && std::ranges::count(self.configured_, toplevel) == 0) {
            self.configured_.push_back(toplevel);
            if (wl_resource* decoration = self.object("zxdg_toplevel_decoration_v1", client)) {
                zxdg_toplevel_decoration_v1_send_configure(decoration, self.options_.decorationMode);
            }
            self.configure(self.options_.width, self.options_.height, {}, client);
        } else if (name == "wl_surface.attach" && args[0].o && self.options_.releaseBuffers) {
            wl_buffer_send_release(reinterpret_cast<wl_resource*>(args[0].o)); // the wl_object is its first member
        } else if (name == "wl_data_offer.receive") {
            const std::string& data = self.options_.dropText;
            if (write(fd, data.data(), data.size()) != static_cast<ssize_t>(data.size())) {
                self.requests_.push_back("short write");
            }
        }
        if (fd >= 0) {
            close(fd);
        }
        if (std::string_view(message->name) == "destroy" || std::string_view(message->name) == "release") {
            wl_resource_destroy(r);
        }
        return 0;
    }

    void loop() {
        while (!stop_) {
            wl_event_loop_dispatch(wl_display_get_event_loop(display_), 1);
            wl_display_flush_clients(display_);
            std::deque<std::packaged_task<void()>> tasks;
            {
                const std::lock_guard lock(mutex_);
                tasks.swap(tasks_);
            }
            for (auto& task : tasks) {
                task();
            }
        }
    }

    static std::string newDirectory() {
        std::string path = (std::filesystem::temp_directory_path() / "eng-wayland-XXXXXX").string();
        return mkdtemp(path.data()) ? path : std::string();
    }

    const Options options_;
    const std::string directory_ = newDirectory();
    const ScopedVariable runtime_{"XDG_RUNTIME_DIR", directory_.c_str()};
    const ScopedVariable name_{"WAYLAND_DISPLAY", "eng-test"};
    wl_display* display_;
    std::deque<Global> globals_; // a deque keeps the addresses
    std::vector<wl_resource*> objects_;
    std::vector<std::string> requests_;
    std::vector<wl_resource*> configured_; // the toplevels that got their first configure
    bool stop_ = false; // the thread's
    std::mutex mutex_;
    std::deque<std::packaged_task<void()>> tasks_;
    std::thread thread_;
};

} // namespace eng::platform::test
