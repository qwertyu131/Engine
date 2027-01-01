// The viewer on Linux (Host.h): main, the frame counter as an X11 property, and the --compare window painted on X11.
#include "Host.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string_view>
#include <utility>

#include <xcb/xcb.h>

namespace eng::viewer {

namespace {

struct Free {
    void operator()(void* p) const { std::free(p); }
};
template <class T>
using Reply = std::unique_ptr<T, Free>; // xcb gives malloc memory

xcb_connection_t* connectionOf(const platform::Window& window) { return static_cast<xcb_connection_t*>(window.nativeDisplay()); }
xcb_window_t idOf(const platform::Window& window) {
    return static_cast<xcb_window_t>(reinterpret_cast<uintptr_t>(window.nativeHandle()));
}

xcb_atom_t internAtom(xcb_connection_t* c, std::string_view name) {
    const Reply<xcb_intern_atom_reply_t> reply{
        xcb_intern_atom_reply(c, xcb_intern_atom(c, 0, static_cast<uint16_t>(name.size()), name.data()), nullptr)};
    return reply ? reply->atom : xcb_atom_t{XCB_ATOM_NONE};
}

// --- the --compare window ---

// A picture in the pixel format of nearly every X server: 0x00RRGGBB in 32 bits, rows top-down.
struct Picture {
    int width, height;
    std::vector<uint32_t> pixels;
};

constexpr uint32_t kTitleColour = 0x1E1E1E, kTextColour = 0xE6E6E6;
constexpr int kTitleHeight = 24;

uint8_t depthOf(xcb_connection_t* c, xcb_window_t window) { // 0: the server does not take a Picture for this window
    const Reply<xcb_get_window_attributes_reply_t> attributes{
        xcb_get_window_attributes_reply(c, xcb_get_window_attributes(c, window), nullptr)};
    const xcb_setup_t* const setup = xcb_get_setup(c);
    if (!attributes || setup->image_byte_order != XCB_IMAGE_ORDER_LSB_FIRST) {
        return 0;
    }
    const auto has32Bits = [setup](uint8_t depth) {
        const xcb_format_t* const formats = xcb_setup_pixmap_formats(setup);
        return std::any_of(formats, formats + xcb_setup_pixmap_formats_length(setup),
                           [depth](const xcb_format_t& f) { return f.depth == depth && f.bits_per_pixel == 32; });
    };
    for (auto screen = xcb_setup_roots_iterator(setup); screen.rem; xcb_screen_next(&screen)) {
        for (auto depth = xcb_screen_allowed_depths_iterator(screen.data); depth.rem; xcb_depth_next(&depth)) {
            const xcb_visualtype_t* const visuals = xcb_depth_visuals(depth.data);
            for (int i = 0; i < xcb_depth_visuals_length(depth.data); ++i) {
                const xcb_visualtype_t& v = visuals[i];
                if (v.visual_id == attributes->visual) {
                    const bool rgb = v.red_mask == 0xFF0000 && v.green_mask == 0x00FF00 && v.blue_mask == 0x0000FF;
                    return rgb && has32Bits(depth.data->depth) ? depth.data->depth : uint8_t{0};
                }
            }
        }
    }
    return 0;
}

// `image` into the rectangle (x, y, w, h) of `out`: each pixel is the mean of the image pixels that it covers.
void drawScaled(Picture& out, const golden::Image& image, int x, int y, int w, int h) {
    const auto range = [](int i, int to, int from) { // the pixels [first, last) of `from` under pixel i of `to`
        const int first = static_cast<int>(int64_t{i} * from / to);
        return std::pair{first, std::max(first + 1, static_cast<int>((int64_t{i} + 1) * from / to))};
    };
    for (int j = 0; j < h; ++j) {
        const auto [top, bottom] = range(j, h, image.height);
        for (int i = 0; i < w; ++i) {
            const auto [left, right] = range(i, w, image.width);
            uint32_t sum[3] = {};
            for (int v = top; v < bottom; ++v) {
                const uint8_t* p = image.rgba8.data() + (static_cast<size_t>(v) * image.width + left) * 4;
                for (int u = left; u < right; ++u, p += 4) {
                    sum[0] += p[0];
                    sum[1] += p[1];
                    sum[2] += p[2];
                }
            }
            const uint32_t n = static_cast<uint32_t>(bottom - top) * static_cast<uint32_t>(right - left);
            out.pixels[static_cast<size_t>(y + j) * out.width + (x + i)] = (sum[0] / n) << 16 | (sum[1] / n) << 8 | sum[2] / n;
        }
    }
}

} // namespace

std::tm localTime(std::time_t t) {
    std::tm tm{};
    localtime_r(&t, &tm);
    return tm;
}

void publishFrameCount(const platform::Window& window, uint64_t rendered) {
    if (window.windowSystem() != rhi::WindowSystem::Xcb) {
        return; // no Wayland client can read a property of another one's window
    }
    xcb_connection_t* const c = connectionOf(window);
    static const xcb_atom_t atom = internAtom(c, "_ENG_VIEWER_FRAMES"); // the same one for every connection to the server
    if (atom != XCB_ATOM_NONE) {
        const auto count = static_cast<uint32_t>(rendered);
        xcb_change_property(c, XCB_PROP_MODE_REPLACE, idOf(window), atom, XCB_ATOM_CARDINAL, 32, 1, &count);
        xcb_flush(c);
    }
}

void paintPanes(const platform::Window& window, const std::vector<Pane>& panes, const std::string& wide) {
    xcb_connection_t* const c = connectionOf(window);
    const uint8_t depth = depthOf(c, idOf(window));
    const auto [width, height] = window.size();
    if (depth == 0 || width == 0 || height == 0 || xcb_connection_has_error(c)) {
        static bool logged = false;
        if (depth == 0 && !std::exchange(logged, true)) {
            std::cerr << "[warn] viewer: the compare window stays empty: the X server has no 32-bit RGB pixels\n";
        }
        return;
    }
    Picture out{static_cast<int>(width), static_cast<int>(height), std::vector<uint32_t>(size_t{width} * height)};
    const bool notes = std::any_of(panes.begin(), panes.end(), [](const Pane& p) { return !p.note.empty(); });
    const int titles = notes ? 2 * kTitleHeight : kTitleHeight; // the line `wide` is below them
    const int caption = std::min(titles + (wide.empty() ? 0 : kTitleHeight), out.height), count = static_cast<int>(panes.size());
    std::fill_n(out.pixels.begin(), size_t{width} * static_cast<size_t>(caption), kTitleColour);
    for (int i = 0; i < count; ++i) {
        const golden::Image* const image = panes[static_cast<size_t>(i)].image;
        const int left = out.width * i / count, w = out.width * (i + 1) / count - left, h = out.height - caption;
        if (image && !image->rgba8.empty() && w > 0 && h > 0) {
            const double scale = std::min(double(w) / image->width, double(h) / image->height);
            const int iw = std::clamp(int(image->width * scale), 1, w), ih = std::clamp(int(image->height * scale), 1, h);
            drawScaled(out, *image, left + (w - iw) / 2, caption + (h - ih) / 2, iw, ih);
        }
    }

    // First into a pixmap, so that the window never shows a part of it.
    const xcb_pixmap_t pixmap = xcb_generate_id(c);
    xcb_create_pixmap(c, depth, pixmap, idOf(window), static_cast<uint16_t>(width), static_cast<uint16_t>(height));
    const xcb_gcontext_t gc = xcb_generate_id(c);
    const uint32_t colours[] = {kTextColour, kTitleColour}; // in the order of the mask's bits
    xcb_create_gc(c, gc, pixmap, XCB_GC_FOREGROUND | XCB_GC_BACKGROUND, colours);
    const size_t rowBytes = size_t{width} * 4;
    const auto rows = static_cast<uint32_t>( // in one request; its header has 24 bytes
        std::clamp<size_t>((size_t{xcb_get_maximum_request_length(c)} * 4 - 32) / rowBytes, 1, height));
    for (uint32_t y = 0; y < height; y += rows) {
        const uint32_t n = std::min(rows, height - y);
        xcb_put_image(c, XCB_IMAGE_FORMAT_Z_PIXMAP, pixmap, gc, static_cast<uint16_t>(width), static_cast<uint16_t>(n), 0,
                      static_cast<int16_t>(y), 0, depth, static_cast<uint32_t>(rowBytes * n),
                      reinterpret_cast<const uint8_t*>(out.pixels.data() + size_t{y} * width));
    }
    constexpr std::string_view kFont = "fixed"; // every X server has it
    const xcb_font_t font = xcb_generate_id(c);
    const xcb_void_cookie_t opened = xcb_open_font_checked(c, font, static_cast<uint16_t>(kFont.size()), kFont.data());
    if (const Reply<xcb_generic_error_t> noFont{xcb_request_check(c, opened)}; !noFont) {
        xcb_change_gc(c, gc, XCB_GC_FONT, &font);
        const auto textLine = [&](const std::string& text, int left, int top) { // ASCII: names, numbers and reasons
            xcb_image_text_8(c, static_cast<uint8_t>(std::min<size_t>(text.size(), 255)), pixmap, gc,
                             static_cast<int16_t>(left + 8), static_cast<int16_t>(top + 16), text.data());
        };
        for (int i = 0; i < count; ++i) {
            const Pane& pane = panes[static_cast<size_t>(i)];
            const int left = out.width * i / count;
            const xcb_rectangle_t column{static_cast<int16_t>(left), 0, static_cast<uint16_t>(out.width * (i + 1) / count - left),
                                         static_cast<uint16_t>(caption)};
            xcb_set_clip_rectangles(c, XCB_CLIP_ORDERING_UNSORTED, gc, 0, 0, 1, &column);
            textLine(pane.title, left, 0);
            if (notes) {
                textLine(pane.note, left, kTitleHeight);
            }
        }
        if (!wide.empty()) {
            const xcb_rectangle_t row{0, 0, static_cast<uint16_t>(width), static_cast<uint16_t>(caption)};
            xcb_set_clip_rectangles(c, XCB_CLIP_ORDERING_UNSORTED, gc, 0, 0, 1, &row);
            textLine(wide, 0, titles);
        }
        xcb_close_font(c, font);
        xcb_change_gc(c, gc, XCB_GC_CLIP_MASK, std::array<uint32_t, 1>{XCB_PIXMAP_NONE}.data());
    }
    xcb_copy_area(c, pixmap, idOf(window), gc, 0, 0, 0, 0, static_cast<uint16_t>(width), static_cast<uint16_t>(height));
    xcb_free_gc(c, gc);
    xcb_free_pixmap(c, pixmap);
    xcb_flush(c);
}

platform::Window::Size workArea() {
    platform::Window::Size area{1280, 720}; // without an answer
    int index = 0;
    const std::unique_ptr<xcb_connection_t, decltype(&xcb_disconnect)> connection(xcb_connect(nullptr, &index), &xcb_disconnect);
    xcb_connection_t* const c = connection.get();
    if (xcb_connection_has_error(c)) {
        return area;
    }
    auto screen = xcb_setup_roots_iterator(xcb_get_setup(c));
    for (; index > 0 && screen.rem > 1; --index) {
        xcb_screen_next(&screen);
    }
    area = {screen.data->width_in_pixels, screen.data->height_in_pixels};
    // x, y, width, height per desktop, without the panels; only a window manager sets it.
    const Reply<xcb_get_property_reply_t> reply{xcb_get_property_reply(
        c, xcb_get_property(c, 0, screen.data->root, internAtom(c, "_NET_WORKAREA"), XCB_ATOM_CARDINAL, 0, 4), nullptr)};
    if (reply && reply->format == 32 && xcb_get_property_value_length(reply.get()) >= 16) {
        const auto* const v = static_cast<const uint32_t*>(xcb_get_property_value(reply.get()));
        if (v[2] > 0 && v[3] > 0) {
            area = {v[2], v[3]};
        }
    }
    return area;
}

} // namespace eng::viewer

int main(int argc, char** argv) {
    return eng::viewer::runViewer(std::vector<std::string>(argv, argv + argc));
}
