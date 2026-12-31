// The viewer on Windows (Host.h): wmain, the frame counter as a window property, and the --compare window painted by GDI.
#include "Host.h"

#include "Utf8.h"

#include <algorithm>
#include <exception>
#include <filesystem>
#include <iostream>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace eng::viewer {

namespace {

int lineHeight(const platform::Window& window) { return static_cast<int>(24.0f * window.dpiScale()); }

void textLine(HDC dc, const RECT& where, const std::string& utf8) {
    const std::wstring text = golden::fromUtf8(utf8).wstring();
    ExtTextOutW(dc, where.left + 8, where.top + (where.bottom - where.top) / 4, ETO_OPAQUE | ETO_CLIPPED, &where, text.c_str(),
                static_cast<UINT>(text.size()), nullptr);
}

} // namespace

std::tm localTime(std::time_t t) {
    std::tm tm{};
    localtime_s(&tm, &t);
    return tm;
}

void publishFrameCount(const platform::Window& window, uint64_t rendered) {
    SetPropW(static_cast<HWND>(window.nativeHandle()), L"eng.Viewer.Frames", reinterpret_cast<HANDLE>(static_cast<intptr_t>(rendered)));
}

void paintPanes(const platform::Window& window, const std::vector<Pane>& panes, const std::string& wide) {
    const HWND hwnd = static_cast<HWND>(window.nativeHandle());
    const int width = static_cast<int>(window.size().width), height = static_cast<int>(window.size().height);
    const bool notes = std::any_of(panes.begin(), panes.end(), [](const Pane& p) { return !p.note.empty(); });
    const int line = lineHeight(window), titles = notes ? 2 * line : line, caption = titles + (wide.empty() ? 0 : line);
    const int count = static_cast<int>(panes.size());
    const HDC dc = GetDC(hwnd);
    SetStretchBltMode(dc, HALFTONE);
    SetBrushOrgEx(dc, 0, 0, nullptr);
    SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
    SetTextColor(dc, RGB(230, 230, 230));
    SetBkColor(dc, RGB(30, 30, 30));
    if (!wide.empty()) {
        textLine(dc, {0, titles, width, caption}, wide);
    }
    for (int i = 0; i < count; ++i) {
        const Pane& p = panes[static_cast<size_t>(i)];
        const RECT column{width * i / count, 0, width * (i + 1) / count, height};
        textLine(dc, {column.left, 0, column.right, line}, p.title);
        if (notes) {
            textLine(dc, {column.left, line, column.right, titles}, p.note);
        }
        RECT rest{column.left, caption, column.right, height};
        const int w = rest.right - rest.left, h = rest.bottom - rest.top;
        const int savedClip = SaveDC(dc);
        if (p.image && !p.image->rgba8.empty() && w > 0 && h > 0) {
            const double scale = std::min(double(w) / p.image->width, double(h) / p.image->height);
            const int iw = std::max(1, int(p.image->width * scale)), ih = std::max(1, int(p.image->height * scale));
            const int x = rest.left + (w - iw) / 2, y = rest.top + (h - ih) / 2;
            struct {
                BITMAPINFOHEADER header;
                DWORD masks[3];
            } info{{sizeof(BITMAPINFOHEADER), p.image->width, -p.image->height, 1, 32, BI_BITFIELDS, 0, 0, 0, 0, 0},
                   {0x000000FF, 0x0000FF00, 0x00FF0000}}; // RGBA in memory, rows top-down
            StretchDIBits(dc, x, y, iw, ih, 0, 0, p.image->width, p.image->height, p.image->rgba8.data(),
                          reinterpret_cast<const BITMAPINFO*>(&info), DIB_RGB_COLORS, SRCCOPY);
            ExcludeClipRect(dc, x, y, x + iw, y + ih); // only the border below: no flicker
        }
        FillRect(dc, &rest, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        RestoreDC(dc, savedClip);
    }
    ReleaseDC(hwnd, dc);
}

platform::Window::Size workArea() {
    RECT work{0, 0, 1280, 720};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    return {static_cast<uint32_t>(work.right - work.left), static_cast<uint32_t>(work.bottom - work.top)};
}

} // namespace eng::viewer

int wmain(int argc, wchar_t** argv) {
    std::vector<std::string> args;
    try {
        for (int i = 0; i < argc; ++i) {
            args.push_back(eng::golden::toUtf8(std::filesystem::path(argv[i])));
        }
    } catch (const std::exception& e) {
        std::cerr << "viewer: cannot decode command line: " << e.what() << "\n";
        return 2;
    }
    return eng::viewer::runViewer(args);
}
