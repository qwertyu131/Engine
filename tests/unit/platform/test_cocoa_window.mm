// The Cocoa window (plan F13 Task 7).
//
// Suites, one ctest entry each:
//   platform.keys              key codes and text; no window (unit.platform.keys)
//   platform.cocoa             a real window; the events are made here and handed to it (unit.platform.cocoa)
//   platform.cocoa_swapchain   a Metal swapchain in such a window (unit.platform.cocoa_swapchain)
// `--needs-window`: exit 77 with the error text when this process has no window server session. Any other failure of
// Window::create is one of the code (a CI runner opened windows in run 52584679607), so the tests run and fail.
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include "MetalValidation.h"
#include "platform/Window.h"
#include "platform/cocoa/CocoaKeys.h"
#include "rhi/Rhi.h"

#import <Carbon/Carbon.h> // kVK_*
#import <Cocoa/Cocoa.h>
#import <QuartzCore/CAMetalLayer.h>

#include <chrono>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <set>
#include <string>
#include <thread>

using namespace eng::platform;
using eng::rhi::WindowSystem;
using Type = InputEvent::Type;

// What -performDragOperation: reads of a drag.
@interface TestDrag : NSObject
@property(strong) NSPasteboard* draggingPasteboard;
@property(readonly) NSDragOperation draggingSourceOperationMask;
@end
@implementation TestDrag
- (NSDragOperation)draggingSourceOperationMask {
    return NSDragOperationCopy;
}
@end

namespace {

constexpr const char* kTitle = "eng test \xC3\xA7\xC4\xB1kt\xC4\xB1";

WindowDesc desc320x240() {
    WindowDesc d;
    d.title = kTitle;
    d.width = 320;
    d.height = 240;
    return d;
}

std::unique_ptr<Window> open(const WindowDesc& desc = desc320x240()) {
    auto w = Window::create(desc);
    REQUIRE_MESSAGE(w.has_value(), (w ? std::string() : w.error().message));
    (*w)->pollEvents();
    (*w)->takeEvents(); // focus, and the pointer may be over the new window
    return std::move(*w);
}

NSWindow* cocoaWindow() {
    for (NSWindow* w in NSApp.windows) {
        if ([w.title isEqualToString:@(kTitle)] && w.visible) {
            return w;
        }
    }
    FAIL("the window is not in NSApp.windows");
    return nil;
}

std::string errorOf(const WindowDesc& desc) { // of a create that must fail
    auto w = Window::create(desc);
    REQUIRE_FALSE(w.has_value());
    CHECK(w.error().exitCode == 2);
    return w.error().message;
}

NSEvent* keyEvent(NSEventType type, unsigned short code, NSString* text, NSEventModifierFlags flags, NSWindow* window) {
    return [NSEvent keyEventWithType:type
                            location:NSZeroPoint
                       modifierFlags:flags
                           timestamp:0
                        windowNumber:window.windowNumber
                             context:nil
                          characters:text
         charactersIgnoringModifiers:text
                           isARepeat:NO
                             keyCode:code];
}

// x, y in client pixels from the top left, as InputEvent has them.
NSEvent* mouseEvent(NSEventType type, double x, double y, NSWindow* window) {
    const double scale = window.backingScaleFactor;
    return [NSEvent mouseEventWithType:type
                              location:NSMakePoint(x / scale, window.contentView.bounds.size.height - y / scale)
                         modifierFlags:0
                             timestamp:0
                          windowNumber:window.windowNumber
                               context:nil
                           eventNumber:0
                            clickCount:1
                              pressure:0];
}

NSEvent* wheelEvent(CGScrollEventUnit unit, int32_t y, int32_t x) {
    CGEventRef cg = CGEventCreateScrollWheelEvent(nullptr, unit, 2, y, x);
    NSEvent* e = [NSEvent eventWithCGEvent:cg];
    CFRelease(cg);
    return e;
}

} // namespace

TEST_SUITE("platform.keys") {

TEST_CASE("keyFromMac: every Key has a key code") {
    const struct {
        Key key;
        uint16_t code;
    } all[] = {{Key::Tab, kVK_Tab}, {Key::Left, kVK_LeftArrow}, {Key::Right, kVK_RightArrow}, {Key::Up, kVK_UpArrow},
               {Key::Down, kVK_DownArrow}, {Key::PageUp, kVK_PageUp}, {Key::PageDown, kVK_PageDown}, {Key::Home, kVK_Home},
               {Key::End, kVK_End}, {Key::Insert, kVK_Help}, {Key::Delete, kVK_ForwardDelete}, {Key::Backspace, kVK_Delete},
               {Key::Space, kVK_Space}, {Key::Enter, kVK_Return}, {Key::Escape, kVK_Escape}, {Key::A, kVK_ANSI_A},
               {Key::C, kVK_ANSI_C}, {Key::V, kVK_ANSI_V}, {Key::X, kVK_ANSI_X}, {Key::Y, kVK_ANSI_Y}, {Key::Z, kVK_ANSI_Z},
               {Key::F12, kVK_F12}, {Key::Ctrl, kVK_Control}, {Key::Shift, kVK_Shift}, {Key::Alt, kVK_Option},
               {Key::F, kVK_ANSI_F}, {Key::F1, kVK_F1}};
    CHECK(std::size(all) == static_cast<size_t>(Key::F1)); // Key::None is 0, F1 the last one
    std::set<Key> seen;
    for (const auto& [key, code] : all) {
        CAPTURE(code);
        CHECK((keyFromMac(code) == key));
        CHECK(seen.insert(key).second);
    }
}

TEST_CASE("keyFromMac: Command is Ctrl too, both sides of the keyboard, the keypad's Enter, unmapped keys") {
    for (const uint16_t code : {kVK_Command, kVK_RightCommand, kVK_RightControl}) {
        CHECK((keyFromMac(code) == Key::Ctrl));
    }
    CHECK((keyFromMac(kVK_RightShift) == Key::Shift));
    CHECK((keyFromMac(kVK_RightOption) == Key::Alt));
    CHECK((keyFromMac(kVK_ANSI_KeypadEnter) == Key::Enter));
    CHECK((keyFromMac(kVK_ANSI_B) == Key::None));
    CHECK((keyFromMac(kVK_F5) == Key::None));
    CHECK((keyFromMac(0xFFFF) == Key::None));
}

TEST_CASE("textOf: code points, no shortcuts, no control and function keys") {
    CHECK(textOf(@"a", 0) == std::vector<uint32_t>{'a'});
    CHECK(textOf(@"\u0131", NSEventModifierFlagShift) == std::vector<uint32_t>{0x131});
    CHECK(textOf(@"\U0001F600", 0) == std::vector<uint32_t>{0x1F600});
    CHECK(textOf(@"@", NSEventModifierFlagOption) == std::vector<uint32_t>{'@'}); // Option types characters on a Mac
    CHECK(textOf(@"c", NSEventModifierFlagCommand).empty());
    CHECK(textOf(@"c", NSEventModifierFlagControl).empty());
    CHECK(textOf(@"\r", 0).empty());
    CHECK(textOf(@"\x7F", 0).empty());
    const unichar up = NSUpArrowFunctionKey;
    CHECK(textOf([NSString stringWithCharacters:&up length:1], 0).empty());
    CHECK(textOf(@"", 0).empty()); // a dead key
    CHECK(textOf(nil, 0).empty());
}

} // TEST_SUITE

TEST_SUITE("platform.cocoa") {

TEST_CASE("create: size in pixels, handles, title, scale") {
    const auto w = open();
    NSWindow* window = cocoaWindow();
    MESSAGE("backingScaleFactor ", double(window.backingScaleFactor), ", screen ", double(window.screen.frame.size.width), " x ",
            double(window.screen.frame.size.height), ", key window ", bool(window.keyWindow));
    CHECK(w->size() == Window::Size{320, 240});
    CHECK((w->windowSystem() == WindowSystem::MetalLayer));
    CHECK(w->nativeDisplay() == nullptr);
    REQUIRE(w->nativeHandle() != nullptr);
    CHECK([(__bridge id)w->nativeHandle() isKindOfClass:[CAMetalLayer class]]);
    CHECK(w->nativeHandle() == (__bridge void*)window.contentView.layer);
    CHECK(w->dpiScale() == float(window.backingScaleFactor));
    CHECK_FALSE(w->minimized());
    CHECK_FALSE(w->shouldClose());
}

TEST_CASE("setClientSize: the new size at once") {
    const auto w = open();
    const Window::Position before = w->position();
    w->setClientSize(400, 300);
    CHECK(w->size() == Window::Size{400, 300});
    CHECK(w->position() == before); // the top left corner stays
    w->setClientSize(1, 1);
    MESSAGE("setClientSize(1, 1) gives ", w->size().width, " x ", w->size().height); // the system may clamp
    CHECK(w->size().width >= 1);
    CHECK(w->size().height >= 1);
    w->setClientSize(400, 300);
    CHECK(w->size() == Window::Size{400, 300});
}

TEST_CASE("position: the desc's place") {
    WindowDesc d = desc320x240();
    d.x = 130;
    d.y = 140;
    CHECK(open(d)->position() == Window::Position{130, 140});
}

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

TEST_CASE("off the main thread: Error{2}") {
    std::string message;
    int code = 0;
    std::thread([&] {
        auto w = Window::create(desc320x240());
        if (!w) {
            message = w.error().message;
            code = w.error().exitCode;
        }
    }).join();
    CHECK(code == 2);
    CHECK(message == "window: macOS allows windows on the main thread only");
}

TEST_CASE("what Win32 and Linux have is an error") {
    WindowDesc d = desc320x240();
    d.markedMouseOnly = true;
    CHECK(errorOf(d) == "window: markedMouseOnly is Win32 only");
    d.markedMouseOnly = false;
    d.system = WindowSystem::Xcb;
    CHECK(errorOf(d) == "window: the window system must be metal-layer on macOS, got xcb");
    d.system = WindowSystem::MetalLayer;
    CHECK((open(d)->windowSystem() == WindowSystem::MetalLayer));
}

TEST_CASE("keyboard: Key and Char events; modifiers as one key each") {
    const auto w = open();
    NSWindow* window = cocoaWindow();
    NSView* view = window.contentView;
    w->takeEvents();
    [view keyDown:keyEvent(NSEventTypeKeyDown, kVK_ANSI_A, @"a", 0, window)];
    [view keyUp:keyEvent(NSEventTypeKeyUp, kVK_ANSI_A, @"a", 0, window)];
    auto e = w->takeEvents();
    REQUIRE(e.size() == 3);
    CHECK((e[0].type == Type::Key));
    CHECK((e[0].key == Key::A));
    CHECK(e[0].down);
    CHECK((e[1].type == Type::Char));
    CHECK(e[1].ch == 'a');
    CHECK((e[2].type == Type::Key));
    CHECK_FALSE(e[2].down);

    const auto flags = [&](unsigned short code, NSEventModifierFlags held) {
        [view flagsChanged:keyEvent(NSEventTypeFlagsChanged, code, @"", held, window)];
    };
    flags(kVK_Command, NSEventModifierFlagCommand);
    flags(kVK_Control, NSEventModifierFlagCommand | NSEventModifierFlagControl); // Ctrl is down already
    flags(kVK_Command, NSEventModifierFlagControl);
    flags(kVK_Control, 0);
    e = w->takeEvents();
    REQUIRE(e.size() == 2);
    CHECK((e[0].key == Key::Ctrl));
    CHECK(e[0].down);
    CHECK((e[1].key == Key::Ctrl));
    CHECK_FALSE(e[1].down);
}

TEST_CASE("keyboard: the release of a key while Command is held") { // NSApplication keeps it for itself
    const auto w = open();
    NSWindow* window = cocoaWindow();
    w->takeEvents();
    [NSApp postEvent:keyEvent(NSEventTypeKeyUp, kVK_ANSI_C, @"c", NSEventModifierFlagCommand, window) atStart:NO];
    w->pollEvents();
    int releases = 0;
    for (const InputEvent& e : w->takeEvents()) {
        releases += e.type == Type::Key && e.key == Key::C && !e.down;
    }
    CHECK(releases == 1);
}

TEST_CASE("mouse: pixels from the top left, buttons, wheel notches") {
    const auto w = open();
    NSWindow* window = cocoaWindow();
    NSView* view = window.contentView;
    w->takeEvents();
    [view mouseMoved:mouseEvent(NSEventTypeMouseMoved, 10, 20, window)];
    [view mouseDown:mouseEvent(NSEventTypeLeftMouseDown, 10, 20, window)];
    [view mouseUp:mouseEvent(NSEventTypeLeftMouseUp, 10, 20, window)];
    [view rightMouseDown:mouseEvent(NSEventTypeRightMouseDown, 10, 20, window)];
    [view rightMouseUp:mouseEvent(NSEventTypeRightMouseUp, 10, 20, window)];
    for (const CGEventType type : {kCGEventOtherMouseDown, kCGEventOtherMouseUp}) {
        CGEventRef cg = CGEventCreateMouseEvent(nullptr, type, CGPointZero, kCGMouseButtonCenter);
        NSEvent* middle = [NSEvent eventWithCGEvent:cg];
        CFRelease(cg);
        type == kCGEventOtherMouseDown ? [view otherMouseDown:middle] : [view otherMouseUp:middle];
    }
    auto e = w->takeEvents();
    REQUIRE(e.size() == 7);
    CHECK((e[0].type == Type::MouseMove));
    CHECK(e[0].x == doctest::Approx(10.0f));
    CHECK(e[0].y == doctest::Approx(20.0f));
    for (int i = 0; i < 6; ++i) {
        CAPTURE(i);
        CHECK((e[size_t(i) + 1].type == Type::MouseButton));
        CHECK(e[size_t(i) + 1].button == i / 2);
        CHECK(e[size_t(i) + 1].down == (i % 2 == 0));
    }
    [view scrollWheel:wheelEvent(kCGScrollEventUnitLine, 1, 0)];   // up
    [view scrollWheel:wheelEvent(kCGScrollEventUnitPixel, -20, 0)]; // a trackpad, down
    e = w->takeEvents();
    REQUIRE(e.size() == 2);
    CHECK((e[0].type == Type::MouseWheel));
    CHECK(e[0].x == 0.0f);
    CHECK(e[0].y == doctest::Approx(1.0f));
    CHECK(e[1].y == doctest::Approx(-2.0f));
}

TEST_CASE("mouse: MouseLeave once, and not while a button is held") {
    const auto w = open();
    NSWindow* window = cocoaWindow();
    NSView* view = window.contentView;
    w->takeEvents();
    NSEvent* moved = mouseEvent(NSEventTypeMouseMoved, 5, 5, window);
    [view mouseMoved:moved];
    [view mouseExited:moved];
    [view mouseExited:moved];
    auto e = w->takeEvents();
    REQUIRE(e.size() == 2);
    CHECK((e[1].type == Type::MouseLeave));

    [view mouseMoved:moved];
    [view mouseDown:mouseEvent(NSEventTypeLeftMouseDown, 5, 5, window)];
    [view mouseExited:moved];
    [view mouseDragged:mouseEvent(NSEventTypeLeftMouseDragged, -8, 5, window)]; // a drag goes on outside
    e = w->takeEvents();
    REQUIRE(e.size() == 3);
    CHECK((e[2].type == Type::MouseMove));
    CHECK(e[2].x == doctest::Approx(-8.0f));
    [view mouseUp:mouseEvent(NSEventTypeLeftMouseUp, -8, 5, window)];
    e = w->takeEvents();
    REQUIRE(e.size() == 2);
    CHECK((e[0].type == Type::MouseButton));
    CHECK((e[1].type == Type::MouseLeave));
}

TEST_CASE("focus: held modifiers are released when it goes") {
    const auto w = open();
    NSWindow* window = cocoaWindow();
    w->takeEvents();
    NSNotification* note = [NSNotification notificationWithName:@"test" object:window];
    [window.delegate windowDidBecomeKey:note];
    [window.contentView flagsChanged:keyEvent(NSEventTypeFlagsChanged, kVK_Command, @"", NSEventModifierFlagCommand, window)];
    [window.delegate windowDidResignKey:note];
    const auto e = w->takeEvents();
    REQUIRE(e.size() == 4);
    CHECK((e[0].type == Type::Focus));
    CHECK(e[0].down);
    CHECK((e[1].key == Key::Ctrl));
    CHECK(e[1].down);
    CHECK((e[2].key == Key::Ctrl));
    CHECK_FALSE(e[2].down);
    CHECK((e[3].type == Type::Focus));
    CHECK_FALSE(e[3].down);
}

TEST_CASE("files dropped onto the window") {
    const auto w = open();
    NSView* view = cocoaWindow().contentView;
    CHECK([view.registeredDraggedTypes containsObject:NSPasteboardTypeFileURL]);
    TestDrag* drag = [TestDrag new];
    drag.draggingPasteboard = [NSPasteboard pasteboardWithUniqueName];
    // Not the literal: the path of a file URL has the accents as characters of their own (c, then U+0327). It is the same file.
    NSURL* first = [NSURL fileURLWithPath:@"/tmp/eng \u00e7 1.glb"];
    REQUIRE([drag.draggingPasteboard writeObjects:@[ first, [NSURL fileURLWithPath:@"/tmp/2.gltf"] ]]);
    const id<NSDraggingInfo> info = (id<NSDraggingInfo>)drag;
    CHECK([view draggingEntered:info] == NSDragOperationCopy);
    CHECK([view performDragOperation:info]);
    CHECK(w->takeDroppedFiles() == std::vector<std::string>{first.path.UTF8String, "/tmp/2.gltf"});
    CHECK(w->takeDroppedFiles().empty());

    [drag.draggingPasteboard clearContents];
    REQUIRE([drag.draggingPasteboard writeObjects:@[ @"text" ]]);
    CHECK([view draggingEntered:info] == NSDragOperationNone);
    CHECK_FALSE([view performDragOperation:info]);
    CHECK(w->takeDroppedFiles().empty());
    [drag.draggingPasteboard releaseGlobally];
}

TEST_CASE("shouldClose: the close button, and Quit, which must not end the process") {
    const auto w = open();
    NSWindow* window = cocoaWindow();
    SUBCASE("close button") {
        CHECK_FALSE([window.delegate windowShouldClose:window]);
    }
    SUBCASE("Quit") {
        CHECK([NSApp.delegate applicationShouldTerminate:NSApp] == NSTerminateCancel);
    }
    CHECK(w->shouldClose());
    CHECK(window.visible); // until the host destroys it
}

TEST_CASE("waitEvents: until the timeout, or the next event") {
    const auto w = open();
    using Clock = std::chrono::steady_clock;
    using std::chrono::milliseconds;
    auto start = Clock::now();
    for (int i = 0; i < 20; ++i) { // events of the new window may end single waits
        w->waitEvents(50);
    }
    CHECK(Clock::now() - start >= milliseconds(40));
    [NSApp postEvent:[NSEvent otherEventWithType:NSEventTypeApplicationDefined
                                        location:NSZeroPoint
                                   modifierFlags:0
                                       timestamp:0
                                    windowNumber:0
                                         context:nil
                                         subtype:0
                                           data1:0
                                           data2:0]
             atStart:NO];
    start = Clock::now();
    w->waitEvents(5000);
    CHECK(Clock::now() - start < milliseconds(2500));
}

TEST_CASE("two windows, one after the other and at once") {
    { const auto first = open(); }
    const auto a = open(), b = open();
    a->setClientSize(200, 100);
    CHECK(a->size() == Window::Size{200, 100});
    CHECK(b->size() == Window::Size{320, 240});
}

} // TEST_SUITE

TEST_SUITE("platform.cocoa_swapchain") {

TEST_CASE("a swapchain in the window: frames, readback, resize, minimise") {
    using namespace eng::rhi;
    const auto w = open();
    DeviceDesc dd;
    dd.backend = Backend::Metal;
    auto made = createDevice(dd);
    REQUIRE_MESSAGE(made.has_value(), (made ? std::string() : made.error().message));
    IDevice& d = **made;
    SwapchainDesc sd;
    sd.nativeWindow = w->nativeHandle();
    sd.nativeDisplay = w->nativeDisplay();
    sd.windowSystem = w->windowSystem();
    sd.width = w->size().width;
    sd.height = w->size().height;
    sd.format = Format::BGRA8_UNORM;
    auto created = d.createSwapchain(sd);
    REQUIRE_MESSAGE(created.has_value(), (created ? std::string() : created.error().message));
    const SwapchainHandle sc = *created;

    const auto frame = [&](bool capture) { // whether there was an image
        w->pollEvents();
        const Window::Size size = w->size();
        REQUIRE(d.resizeSwapchain(sc, size.width, size.height).has_value());
        ICommandList& cmd = d.beginFrame();
        const auto back = d.acquireNextImage(sc);
        REQUIRE(back.has_value());
        if (*back) {
            RenderPassDesc pass;
            pass.colors.push_back({*back, LoadOp::Clear, StoreOp::Store, {0.25f, 0.5f, 0.75f, 1.0f}});
            cmd.beginRenderPass(pass);
            cmd.endRenderPass();
            if (capture) {
                REQUIRE(d.submitAndWait().has_value());
                const auto image = d.readback(*back);
                REQUIRE_MESSAGE(image.has_value(), (image ? std::string() : image.error().message));
                CHECK(image->width == size.width);
                CHECK(image->height == size.height);
                const size_t middle = (size_t(size.height) / 2 * size.width + size.width / 2) * 4;
                CHECK(int(image->rgba8[middle]) == 64);
                CHECK(int(image->rgba8[middle + 1]) == 128);
                CHECK(int(image->rgba8[middle + 2]) == 191);
                d.beginFrame();
            }
        }
        const auto presented = d.present(sc);
        REQUIRE_MESSAGE(presented.has_value(), (presented ? std::string() : presented.error().message));
        return bool(*back);
    };
    int images = 0;
    for (int i = 0; i < 10; ++i) {
        images += frame(false);
    }
    CHECK(images == 10);
    CHECK(frame(true));
    w->setClientSize(400, 300);
    CHECK(frame(true));
    w->minimize();
    REQUIRE(w->minimized());
    frame(false); // with or without an image, no error
    w->restore();
    CHECK(frame(true));
    CHECK(d.submitAndWait().has_value());
    CHECK(d.validationErrorCount() == 0);
    d.destroy(sc);
}

} // TEST_SUITE

int main(int argc, char** argv) {
    eng::app::prepareMetalValidation(true);
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--needs-window") == 0) {
            if (auto w = Window::create({}); !w && w.error().message.ends_with("no window server session")) {
                std::printf("SKIP: NOT RUN: %s\n", w.error().message.c_str());
                return 77;
            }
        }
    }
    return doctest::Context(argc, argv).run();
}
