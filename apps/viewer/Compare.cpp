// The --compare mode of the viewer (plan F8 Task 13). See Compare.h.
//
// The renderers draw offscreen and the images come back to the CPU, where FLIP needs them. The window has no swapchain: GDI
// draws the images, so no third device takes part.
#include "Compare.h"

#include "Panels.h"
#include "Session.h"

#include "Image.h"
#include "Utf8.h"

#include <Compare.h> // tools/golden: the include path, not the file beside this one

#include <engine/CVar.h>
#include <engine/Window.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <iostream>
#include <memory>
#include <utility>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace eng::viewer {

namespace {

namespace fs = std::filesystem;

constexpr int kExitOk = 0;
constexpr int kExitError = 2;
// A picture that stands still is rendered this often before it is compared, so that TAA has settled (0.9^32 = 3 %).
constexpr int kSettleFrames = 32;

struct Side {
    std::unique_ptr<Renderer> renderer;
    AssetHandle asset;
    SceneHandle scene;
    golden::Image image;
    std::string upscaler; // plan F9 Task 10: the line logged last and the title; empty while r.Upscaler.Mode is None
};
using Sides = std::array<Side, 2>;

const char* nameOf(const Side& s) { return rhi::toString(s.renderer->caps().backend); }

// Loads `path` into both renderers (at once: the workers read and decode) and shows it. After an error both keep the scene
// they had.
Result<void> loadScene(Sides& sides, const std::string& path) {
    std::printf("viewer: loading %s\n", path.c_str());
    std::fflush(stdout);
    std::array<AssetHandle, 2> assets;
    std::array<SceneHandle, 2> scenes;
    const auto load = [&]() -> Result<void> {
        for (size_t i = 0; i < 2; ++i) {
            const auto a = sides[i].renderer->loadAssetAsync(golden::fromUtf8(path));
            if (!a) {
                return std::unexpected(a.error());
            }
            assets[i] = *a;
        }
        for (size_t i = 0; i < 2; ++i) {
            if (auto r = sides[i].renderer->waitForAsset(assets[i]); !r) {
                return r;
            }
            const auto s = sides[i].renderer->instantiate(assets[i]);
            if (!s) {
                return std::unexpected(s.error());
            }
            scenes[i] = *s;
        }
        return {};
    };
    const Result<void> loaded = load();
    for (size_t i = 0; i < 2; ++i) {
        Side& s = sides[i];
        if (!loaded) {
            s.renderer->releaseAsset(assets[i]);
            s.renderer->setActiveScene(s.scene);
            continue;
        }
        s.renderer->releaseAsset(s.asset);
        s.asset = assets[i];
        s.scene = scenes[i];
    }
    if (loaded) {
        std::printf("viewer: loaded %s\n", path.c_str());
        std::fflush(stdout);
    }
    return loaded;
}

bool upscalerAsked() {
    const CVar* const mode = CVarRegistry::get().find("r.Upscaler.Mode");
    return mode != nullptr && mode->getString() != "None";
}

// Plan F9 Task 10: which upscaler drew the frame, or why none did. It asks nothing that the frame has not asked.
void noteUpscaler(Side& s) {
    if (!upscalerAsked()) {
        s.upscaler.clear();
        return;
    }
    const FeatureStatus row = upscalerRow(*s.renderer, s.scene);
    const eng::FrameStats f = s.renderer->frameStats();
    const std::string size = std::to_string(f.renderWidth) + "x" + std::to_string(f.renderHeight);
    std::string text = (row.state == FeatureState::On ? "ON, render " : "OFF, render ") + size + ", " + row.detail;
    if (text != s.upscaler) {
        std::printf("viewer: compare upscaler %s: %s\n", nameOf(s), text.c_str());
        std::fflush(stdout);
        s.upscaler = std::move(text);
    }
}

// One frame of both sides: the pose of `anim` through `camera`.
Result<void> render(Sides& sides, const Camera& camera, const AnimationState& anim) {
    for (Side& s : sides) {
        s.renderer->setCamera(camera);
        s.renderer->setTime(anim.clock);
        if (!anim.layers.empty()) {
            if (auto r = s.renderer->setAnimationLayers(s.scene, anim.layersAtClock()); !r) {
                return r;
            }
        }
        if (auto r = s.renderer->renderFrame(); !r) {
            return r;
        }
        auto image = s.renderer->readback();
        if (!image) {
            return std::unexpected(image.error());
        }
        s.image = {static_cast<int>(image->width), static_cast<int>(image->height), 4, std::move(image->rgba8)};
        noteUpscaler(s);
    }
    return {};
}

Result<golden::CompareResult> compareImages(const Sides& sides) {
    auto r = golden::compare(sides[0].image, sides[1].image);
    if (!r) {
        return std::unexpected(Error{kExitError, "compare: " + r.error()});
    }
    std::printf("viewer: compare %s %s flip %.6f psnr %.2f\n", nameOf(sides[0]), nameOf(sides[1]), r->flipMean, r->psnr);
    std::fflush(stdout);
    return std::move(*r);
}

Result<void> saveSideBySide(const fs::path& out, const golden::Image& a, const golden::Image& b) {
    golden::Image both{a.width + b.width, a.height, 4, {}};
    both.rgba8.reserve(a.rgba8.size() + b.rgba8.size());
    for (int y = 0; y < a.height; ++y) {
        for (const golden::Image* i : {&a, &b}) {
            const auto row = i->rgba8.begin() + std::ptrdiff_t{y} * i->width * 4;
            both.rgba8.insert(both.rgba8.end(), row, row + std::ptrdiff_t{i->width} * 4);
        }
    }
    std::error_code ec; // savePng reports a directory that is missing
    fs::create_directories(out.parent_path(), ec);
    if (!golden::savePng(out, both)) {
        return std::unexpected(Error{kExitError, "cannot write '" + golden::toUtf8(out) + "'"});
    }
    std::cerr << "[info] viewer: compare image " << golden::toUtf8(out) << " (" << both.width << "x" << both.height << ")\n";
    return {};
}

// --- window ---------------------------------------------------------------------------------------

struct Pane {
    std::string title;
    const golden::Image* image = nullptr; // null or empty: black
    std::string note;                     // a second line of the title
};

int lineHeight(const platform::Window& window) { return static_cast<int>(24.0f * window.dpiScale()); }

std::string upscalerNote(const Side& s) { return s.upscaler.empty() ? "" : "upscaler " + s.upscaler; }
bool usesDlss(const Side& s) { return s.upscaler.starts_with("ON") && s.upscaler.find(", DLSS ") != std::string::npos; }

void textLine(HDC dc, const RECT& where, const std::string& utf8) {
    const std::wstring text = golden::fromUtf8(utf8).wstring();
    ExtTextOutW(dc, where.left + 8, where.top + (where.bottom - where.top) / 4, ETO_OPAQUE | ETO_CLIPPED, &where, text.c_str(),
                static_cast<UINT>(text.size()), nullptr);
}

// The panes side by side in equal columns, each under its title; an image is scaled to its column and keeps its shape.
// `wide` is a line of the whole width under the titles; empty: none.
void paint(const platform::Window& window, const std::vector<Pane>& panes, const std::string& wide) {
    const HWND hwnd = static_cast<HWND>(window.nativeHandle());
    const int width = static_cast<int>(window.size().width), height = static_cast<int>(window.size().height);
    const bool notes = std::any_of(panes.begin(), panes.end(), [](const Pane& p) { return !p.note.empty(); });
    const int line = lineHeight(window), titles = notes ? 2 * line : line, caption = titles + (wide.empty() ? 0 : line), count = static_cast<int>(panes.size());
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

// Both images at full size, or smaller so that the window fits on the desktop.
platform::Window::Size windowSize(uint32_t width, uint32_t height) {
    RECT work{0, 0, 1280, 720};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const double scale = std::min({1.0, (work.right - work.left - 40) / (2.0 * width), (work.bottom - work.top - 100) / double(height)});
    return {std::max(1u, static_cast<uint32_t>(2.0 * width * scale)), std::max(1u, static_cast<uint32_t>(height * scale)) + (upscalerAsked() ? 3 * 24 : 24)}; // paint: 1 to 3 lines
}

// The frames until the window closes, or `total` of them (< 0: no end).
Result<void> loop(const CompareOptions& o, Sides& sides, platform::Window& window, int total) {
    const float aspect = float(o.renderer.width) / float(o.renderer.height);
    Orbit orbit;
    orbit.reset(sides[0].renderer->fitCamera(sides[0].scene, aspect));
    AnimationState anim;
    anim.clock = o.time.value_or(0.0);
    anim.play(o.play);
    for (size_t i = 0; i < o.layers.size(); ++i) {
        auto l = resolveLayerSpec(*sides[0].renderer, sides[0].scene, o.layers[i]);
        if (!l) {
            return std::unexpected(Error{kExitError, "--layer " + std::to_string(i + 1) + ": " + l.error()});
        }
        anim.layers.push_back({std::move(*l)});
    }
    std::optional<golden::CompareResult> result; // of the images that are shown
    bool difference = false, rotating = false, panning = false;
    float mouseX = 0.0f, mouseY = 0.0f;
    int still = 0; // frames of the same picture so far
    auto last = std::chrono::steady_clock::now();
    for (int frame = 0; total < 0 || frame < total; ++frame) {
        if (total < 0 && !anim.playing && result) {
            window.waitEvents(250); // nothing changes: the images are painted again, not rendered
        } else {
            window.pollEvents();
        }
        if (window.shouldClose()) {
            if (total > 0 && !o.out.empty()) {
                return std::unexpected(Error{kExitError, "the window was closed before the image was written"});
            }
            return {};
        }
        const auto now = std::chrono::steady_clock::now();
        const double dt = std::chrono::duration<double>(now - last).count();
        last = now;
        for (const std::string& path : window.takeDroppedFiles()) {
            std::printf("viewer: dropped %s\n", path.c_str());
            if (auto r = loadScene(sides, path); !r) {
                std::cerr << "[error] viewer: cannot load the dropped file: " << r.error().message << "\n";
                continue;
            }
            anim.layers.clear(); // node / animation indices of the old asset
            orbit.reset(sides[0].renderer->fitCamera(sides[0].scene, aspect));
            still = 0;
        }
        for (const platform::InputEvent& e : window.takeEvents()) {
            using T = platform::InputEvent::Type;
            if (e.type == T::MouseMove) {
                const float dx = e.x - mouseX, dy = e.y - mouseY;
                mouseX = e.x;
                mouseY = e.y;
                if (rotating) {
                    orbit.rotate(dx, dy);
                    still = 0;
                } else if (panning) {
                    orbit.pan(dx, dy, std::max(1.0f, float(window.size().height)));
                    still = 0;
                }
            } else if (e.type == T::MouseButton) {
                (e.button == 0 ? rotating : panning) = e.down && e.button <= 1;
            } else if (e.type == T::MouseWheel) {
                orbit.zoom(e.y);
                still = 0;
            } else if (e.type == T::Key && e.key == platform::Key::F && e.down) {
                orbit.reset(sides[0].renderer->fitCamera(sides[0].scene, aspect));
                still = 0;
            } else if (e.type == T::Key && e.key == platform::Key::Space && e.down) {
                anim.play(!anim.playing);
                still = 0;
                std::printf("viewer: %s\n", anim.playing ? "play" : "pause");
                std::fflush(stdout);
            } else if (e.type == T::Char && (e.ch == 'd' || e.ch == 'D')) {
                difference = !difference;
                std::printf("viewer: compare difference view %s\n", difference ? "on" : "off");
                std::fflush(stdout);
            }
        }
        if (anim.playing) {
            anim.clock = total > 0 ? anim.playStart + static_cast<double>(++anim.playedFrames) / 60.0 : anim.clock + dt;
            still = 0;
        }
        if (still == 0) {
            result.reset();
        }
        if (!result) {
            if (auto r = render(sides, orbit.camera(), anim); !r) {
                return r;
            }
            if (++still >= kSettleFrames || (total > 0 && frame == total - 1)) {
                auto r = compareImages(sides);
                if (!r) {
                    return std::unexpected(r.error());
                }
                result = std::move(*r);
            }
        }
        if (!window.minimized()) {
            char flip[96];
            std::snprintf(flip, sizeof(flip), result ? "mean FLIP %.6f, PSNR %.2f dB" : "mean FLIP: when the picture stands still",
                          result ? result->flipMean : 0.0, result ? result->psnr : 0.0);
            std::vector<Pane> panes{{std::string(nameOf(sides[0])) + "   " + flip, &sides[0].image, upscalerNote(sides[0])},
                                    {nameOf(sides[1]), &sides[1].image, upscalerNote(sides[1])}};
            if (difference) {
                panes.push_back({"difference (FLIP)", result ? &result->diffHeatmap : nullptr, ""});
            }
            paint(window, panes, usesDlss(sides[0]) || usesDlss(sides[1]) ? kDlssAttribution : "");
        }
        // tests/viewer/run_viewer.py waits on this counter and for the line below.
        SetPropW(static_cast<HWND>(window.nativeHandle()), L"eng.Viewer.Frames", reinterpret_cast<HANDLE>(static_cast<intptr_t>(frame) + 1));
        if (frame == 0) {
            std::printf("viewer: first frame presented\n");
            std::fflush(stdout);
        }
    }
    return o.out.empty() ? Result<void>{} : saveSideBySide(o.out, sides[0].image, sides[1].image);
}

} // namespace

Result<BackendPair> parseBackendPair(std::string_view pair) {
    const size_t comma = pair.find(',');
    if (comma == std::string_view::npos || comma == 0 || comma + 1 == pair.size() || pair.find(',', comma + 1) != std::string_view::npos) {
        return std::unexpected(Error{kExitError, "--compare expects <backendA>,<backendB> (got '" + std::string(pair) + "')"});
    }
    const std::array<std::string_view, 2> names{pair.substr(0, comma), pair.substr(comma + 1)};
    static constexpr std::string_view kKnown[] = {"vulkan", "d3d11", "d3d12", "metal", "gles", "webgpu"}; // engine/rhi/Types.h
    for (const std::string_view n : names) {
        if (std::find(std::begin(kKnown), std::end(kKnown), n) == std::end(kKnown)) {
            return std::unexpected(Error{kExitError, "--compare: unknown backend '" + std::string(n) + "'"});
        }
    }
    BackendPair out{};
    for (size_t i = 0; i < 2; ++i) {
        const auto compiled = Renderer::compiledBackends();
        const auto it = std::find_if(compiled.begin(), compiled.end(), [&](rhi::Backend b) { return names[i] == rhi::toString(b); });
        if (it == compiled.end()) {
            return std::unexpected(Error{rhi::kExitNoBackend, "--compare: backend '" + std::string(names[i]) + "' not available in this build"});
        }
        out[i] = *it;
    }
    return out;
}

int runCompare(const CompareOptions& o) {
    Sides sides;
    Result<void> result;
    std::string backends;
    for (size_t i = 0; i < 2 && result; ++i) {
        RendererDesc desc = o.renderer;
        desc.backend = o.backends[i];
        auto r = Renderer::create(desc);
        if (!r) {
            result = std::unexpected(Error{r.error().exitCode, (r.error().exitCode == rhi::kExitNoBackend ? "backend not available: " : "") +
                                                                   r.error().message});
            break;
        }
        sides[i].renderer = std::move(*r);
        const rhi::DeviceCaps& caps = sides[i].renderer->caps();
        std::cerr << "[info] viewer: backend " << nameOf(sides[i]) << ": " << caps.adapterName << " (API " << caps.apiVersion
                  << ", tier " << caps.tier << ")\n";
        backends += (i ? ", " : "") + std::string(nameOf(sides[i]));
    }
    if (result && o.applyCVars && !o.applyCVars()) {
        result = std::unexpected(Error{kExitError, "invalid --cvar"});
    }
    if (result) {
        result = loadScene(sides, o.scene);
    }
    if (result) {
        platform::WindowDesc wd;
        wd.title = "eng viewer - " + backends + " - " + o.scene + " (D: difference, F: fit, Space: play / pause)";
        const platform::Window::Size size = windowSize(o.renderer.width, o.renderer.height);
        wd.width = size.width;
        wd.height = size.height;
        wd.markedMouseOnly = o.markedInput;
        const auto window = platform::Window::create(wd);
        result = window ? loop(o, sides, **window, o.frames ? *o.frames : o.out.empty() ? -1 : 1)
                        : Result<void>(std::unexpected(window.error()));
    }
    uint32_t messages = 0;
    for (Side& s : sides) { // also after an error: a second D3D12 renderer reports what is left only when the last one ends
        if (s.renderer) {
            if (auto r = s.renderer->finish(); !r && result) {
                result = r;
            }
            messages += s.renderer->validationErrorCount();
        }
    }
    std::printf("viewer: validation messages: %u\n", messages);
    std::fflush(stdout);
    if (result && messages > 0) {
        result = std::unexpected(Error{rhi::kExitValidation, "validation messages"});
    }
    if (!result) {
        std::cerr << "viewer: " << result.error().message << "\n";
        return result.error().exitCode;
    }
    return kExitOk;
}

} // namespace eng::viewer
