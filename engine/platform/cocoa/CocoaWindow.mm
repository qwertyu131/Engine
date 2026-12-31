// Cocoa window (plan F13 Task 7): an NSWindow whose view has a CAMetalLayer. Cocoa counts in points from the bottom left, the
// facade in pixels from the top left.
#include "platform/cocoa/CocoaWindow.h"

#include "platform/cocoa/CocoaKeys.h"

#import <CoreGraphics/CoreGraphics.h>
#import <QuartzCore/CAMetalLayer.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#include <utility>

using eng::platform::CocoaInput;
using eng::platform::InputEvent;
using eng::platform::Key;

namespace {

constexpr NSEventModifierFlags kCtrlFlags = NSEventModifierFlagControl | NSEventModifierFlagCommand; // CocoaKeys.h

InputEvent keyEvent(Key key, bool down) {
    InputEvent e;
    e.type = InputEvent::Type::Key;
    e.key = key;
    e.down = down;
    return e;
}

// One Key event when the first of the keys with this meaning goes down, one when the last goes up.
void setModifiers(CocoaInput& in, NSEventModifierFlags now) {
    const struct {
        Key key;
        NSEventModifierFlags flags;
    } all[] = {{Key::Shift, NSEventModifierFlagShift}, {Key::Ctrl, kCtrlFlags}, {Key::Alt, NSEventModifierFlagOption}};
    for (const auto& [key, flags] : all) {
        const bool down = (now & flags) != 0;
        if (down != ((in.modifiers & flags) != 0)) {
            in.events.push_back(keyEvent(key, down));
        }
    }
    in.modifiers = now;
}

void focus(CocoaInput& in, bool gained) {
    if (!gained) {
        setModifiers(in, 0); // their release goes to another window
    }
    InputEvent e;
    e.type = InputEvent::Type::Focus;
    e.down = gained;
    in.events.push_back(e);
}

void leave(CocoaInput& in) {
    if (!in.left) {
        in.left = true;
        InputEvent e;
        e.type = InputEvent::Type::MouseLeave;
        in.events.push_back(e);
    }
}

NSArray<NSURL*>* filesOf(NSPasteboard* pasteboard) {
    return [pasteboard readObjectsForClasses:@[ [NSURL class] ] options:@{NSPasteboardURLReadingFileURLsOnlyKey : @YES}];
}

} // namespace

@implementation EngWindowView

- (instancetype)initWithFrame:(NSRect)frame {
    self = [super initWithFrame:frame];
    if (self) {
        self.wantsLayer = YES;
        self.layerContentsRedrawPolicy = NSViewLayerContentsRedrawNever; // the swapchain draws
        // InVisibleRect: the area follows the size of the view.
        [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect
                                                           options:NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited |
                                                                   NSTrackingActiveAlways | NSTrackingInVisibleRect
                                                             owner:self
                                                          userInfo:nil]];
        [self registerForDraggedTypes:@[ NSPasteboardTypeFileURL ]];
    }
    return self;
}

- (CALayer*)makeBackingLayer {
    return [CAMetalLayer layer];
}

- (BOOL)isOpaque {
    return YES;
}
- (BOOL)acceptsFirstResponder {
    return YES;
}
- (BOOL)acceptsFirstMouse:(NSEvent*)__unused event { // the click that brings the window to the front counts, as on Win32
    return YES;
}

// --- keyboard ---

- (void)keyDown:(NSEvent*)event { // also for the repeats of a held key; not passed on, or the system beeps
    if (!_input) {
        return;
    }
    if (const Key key = eng::platform::keyFromMac(event.keyCode); key != Key::None) {
        _input->events.push_back(keyEvent(key, true));
    }
    for (const uint32_t ch : eng::platform::textOf(event.characters, event.modifierFlags)) {
        InputEvent e;
        e.type = InputEvent::Type::Char;
        e.ch = ch;
        _input->events.push_back(e);
    }
}

- (void)keyUp:(NSEvent*)event {
    if (const Key key = eng::platform::keyFromMac(event.keyCode); _input && key != Key::None) {
        _input->events.push_back(keyEvent(key, false));
    }
}

- (void)flagsChanged:(NSEvent*)event {
    if (_input) {
        setModifiers(*_input, event.modifierFlags);
    }
}

// --- pointer ---

- (void)moveTo:(NSEvent*)event {
    if (!_input) {
        return;
    }
    const NSPoint at = [self convertPoint:event.locationInWindow fromView:nil];
    const NSSize size = self.bounds.size;
    const double scale = self.window.backingScaleFactor;
    InputEvent e;
    e.type = InputEvent::Type::MouseMove;
    e.x = static_cast<float>(at.x * scale);
    e.y = static_cast<float>((size.height - at.y) * scale);
    _input->events.push_back(e);
    _input->outside = at.x < 0 || at.y <= 0 || at.x >= size.width || at.y > size.height;
    _input->left = false;
}

- (void)button:(int)button down:(bool)down {
    if (!_input) {
        return;
    }
    InputEvent e;
    e.type = InputEvent::Type::MouseButton;
    e.button = button;
    e.down = down;
    _input->events.push_back(e);
    const NSUInteger bit = NSUInteger{1} << button;
    _input->held = down ? _input->held | bit : _input->held & ~bit;
    if (_input->held == 0 && _input->outside) {
        leave(*_input); // held back while the button was down
    }
}

- (void)mouseMoved:(NSEvent*)event {
    [self moveTo:event];
}
- (void)mouseEntered:(NSEvent*)event {
    [self moveTo:event];
}
- (void)mouseDragged:(NSEvent*)event {
    [self moveTo:event];
}
- (void)rightMouseDragged:(NSEvent*)event {
    [self moveTo:event];
}
- (void)otherMouseDragged:(NSEvent*)event {
    [self moveTo:event];
}
- (void)mouseExited:(NSEvent*)__unused event {
    if (_input && _input->held == 0) {
        leave(*_input);
    }
}
- (void)mouseDown:(NSEvent*)__unused event {
    [self button:0 down:true];
}
- (void)mouseUp:(NSEvent*)__unused event {
    [self button:0 down:false];
}
- (void)rightMouseDown:(NSEvent*)__unused event {
    [self button:1 down:true];
}
- (void)rightMouseUp:(NSEvent*)__unused event {
    [self button:1 down:false];
}
- (void)otherMouseDown:(NSEvent*)event {
    if (event.buttonNumber == 2) {
        [self button:2 down:true];
    }
}
- (void)otherMouseUp:(NSEvent*)event {
    if (event.buttonNumber == 2) {
        [self button:2 down:false];
    }
}

- (void)scrollWheel:(NSEvent*)event {
    // A wheel gives lines, a trackpad points: 10 points are taken as a notch. The signs are those of InputEvent.
    const double unit = event.hasPreciseScrollingDeltas ? 0.1 : 1.0;
    InputEvent e;
    e.type = InputEvent::Type::MouseWheel;
    e.x = static_cast<float>(event.scrollingDeltaX * unit);
    e.y = static_cast<float>(event.scrollingDeltaY * unit);
    if (_input && (e.x != 0.0f || e.y != 0.0f)) { // the begin and end of a gesture have none
        _input->events.push_back(e);
    }
}

// --- files ---

- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)drag {
    return filesOf(drag.draggingPasteboard).count > 0 ? drag.draggingSourceOperationMask & NSDragOperationCopy
                                                      : NSDragOperationNone;
}

- (BOOL)performDragOperation:(id<NSDraggingInfo>)drag {
    NSArray<NSURL*>* files = filesOf(drag.draggingPasteboard);
    for (NSURL* url in files) {
        const char* path = url.filePathURL.path.UTF8String; // Finder may give a URL with a file number instead of a path
        if (_input && path) {
            _input->dropped.emplace_back(path);
        }
    }
    return files.count > 0;
}

// --- NSWindowDelegate ---

- (BOOL)windowShouldClose:(NSWindow*)__unused window {
    if (_input) {
        _input->close = true;
    }
    return NO; // it stays open until the host destroys it
}

- (void)windowDidBecomeKey:(NSNotification*)__unused note {
    if (_input) {
        focus(*_input, true);
    }
}

- (void)windowDidResignKey:(NSNotification*)__unused note {
    if (_input) {
        focus(*_input, false);
    }
}

@end

// Quit in the Dock, or the end of the session. The default ends the process at once, also while the GPU works on a frame, which
// can break the GPU for other processes of a virtual machine (plan F13, M4). The windows ask to be closed instead.
@interface EngAppDelegate : NSObject <NSApplicationDelegate>
@end
@implementation EngAppDelegate
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication*)app {
    NSApplicationTerminateReply reply = NSTerminateNow;
    for (NSWindow* window in app.windows) {
        if ([window.contentView isKindOfClass:[EngWindowView class]]) {
            if (CocoaInput* input = static_cast<EngWindowView*>(window.contentView).input) {
                input->close = true;
                reply = NSTerminateCancel;
            }
        }
    }
    return reply;
}
@end

namespace eng::platform {

namespace {

constexpr uint32_t kAnimationMs = 2000; // the longest wait for the Dock's animation

std::unexpected<rhi::Error> fail(std::string text) {
    return std::unexpected(rhi::Error{rhi::kExitUsage, "window: " + std::move(text)});
}

// A program without a main bundle starts as a background process. A host that runs its own NSApplication keeps its setup.
void prepareApplication() {
    static EngAppDelegate* delegate = nil; // NSApplication does not retain it
    NSApplication* app = [NSApplication sharedApplication];
    if (delegate || app.running) {
        return;
    }
    delegate = [[EngAppDelegate alloc] init];
    if (!app.delegate) {
        app.delegate = delegate;
    }
    [app setActivationPolicy:NSApplicationActivationPolicyRegular];
    [app finishLaunching];
}

void dispatch(NSEvent* event) {
    // NSApplication does not deliver the release of a key while Command is held: the key would stay down.
    if (event.type == NSEventTypeKeyUp && (event.modifierFlags & NSEventModifierFlagCommand) != 0) {
        [event.window sendEvent:event];
    } else {
        [NSApp sendEvent:event];
    }
}

// Screen positions: pixels of the primary screen, the one with the menu bar, for every screen. Pixels of each screen's own
// scale would overlap.
struct Desktop {
    double height = 0.0, scale = 1.0;
    Desktop() {
        if (NSScreen* primary = NSScreen.screens.firstObject) {
            height = primary.frame.size.height;
            scale = primary.backingScaleFactor;
        }
    }
};

class CocoaWindow final : public Window {
public:
    explicit CocoaWindow(const WindowDesc& desc) {
        const Desktop desktop;
        const NSRect content = NSMakeRect(0, 0, std::max(1u, desc.width) / desktop.scale, std::max(1u, desc.height) / desktop.scale);
        window_ = [[NSWindow alloc] initWithContentRect:content
                                              styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                                        NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable
                                                backing:NSBackingStoreBuffered
                                                  defer:NO];
        window_.releasedWhenClosed = NO;                       // ARC does it
        window_.tabbingMode = NSWindowTabbingModeDisallowed;   // a tab bar would take a part of the client area
        NSString* title = [NSString stringWithUTF8String:desc.title.c_str()]; // nil when it is not UTF-8
        window_.title = title ? title : @"";
        view_ = [[EngWindowView alloc] initWithFrame:content];
        view_.input = &input_;
        window_.contentView = view_;
        window_.delegate = view_;
        [window_ makeFirstResponder:view_];
        if (desc.x && desc.y) {
            [window_ setFrameTopLeftPoint:NSMakePoint(*desc.x / desktop.scale, desktop.height - *desc.y / desktop.scale)];
        } else {
            [window_ center];
        }
        [window_ makeKeyAndOrderFront:nil];
        [NSApp activateIgnoringOtherApps:YES];
        setClientSize(desc.width, desc.height); // it may be on a screen with another scale
    }

    ~CocoaWindow() override {
        @autoreleasepool {
            view_.input = nullptr;
            window_.delegate = nil;
            [window_ close];
        }
    }

    void* nativeHandle() const override { return (__bridge void*)view_.layer; }
    rhi::WindowSystem windowSystem() const override { return rhi::WindowSystem::MetalLayer; }
    void* nativeDisplay() const override { return nullptr; }

    void pollEvents() override {
        while (next(NSDate.distantPast)) {
        }
    }

    void waitEvents(uint32_t timeoutMs) override {
        next([NSDate dateWithTimeIntervalSinceNow:timeoutMs / 1000.0]);
        pollEvents();
    }

    Size size() const override {
        if (minimized()) {
            return {0, 0};
        }
        const NSSize points = view_.bounds.size;
        const double scale = window_.backingScaleFactor;
        return {static_cast<uint32_t>(std::lround(points.width * scale)), static_cast<uint32_t>(std::lround(points.height * scale))};
    }

    Position position() const override {
        const Desktop desktop;
        const NSRect frame = window_.frame;
        return {static_cast<int32_t>(std::lround(NSMinX(frame) * desktop.scale)),
                static_cast<int32_t>(std::lround((desktop.height - NSMaxY(frame)) * desktop.scale))};
    }

    bool minimized() const override { return window_.miniaturized; }
    bool shouldClose() const override { return input_.close; }
    float dpiScale() const override { return static_cast<float>(window_.backingScaleFactor); }
    std::vector<InputEvent> takeEvents() override { return std::exchange(input_.events, {}); }
    std::vector<std::string> takeDroppedFiles() override { return std::exchange(input_.dropped, {}); }

    void setClientSize(uint32_t width, uint32_t height) override {
        @autoreleasepool {
            if (minimized()) {
                restore();
            }
            const double scale = window_.backingScaleFactor;
            const NSRect old = [window_ contentRectForFrameRect:window_.frame];
            const double w = std::max(1u, width) / scale, h = std::max(1u, height) / scale;
            // The top left corner stays; Cocoa's origin is the bottom left one.
            [window_ setFrame:[window_ frameRectForContentRect:NSMakeRect(NSMinX(old), NSMaxY(old) - h, w, h)] display:YES];
        }
        pollEvents();
    }

    void minimize() override {
        [window_ miniaturize:nil];
        waitFor([this] { return minimized(); });
    }

    void restore() override {
        [window_ deminiaturize:nil];
        waitFor([this] { return !minimized(); });
    }

private:
    // Handles the next event; false when none came until then.
    bool next(NSDate* until) {
        @autoreleasepool {
            NSEvent* event = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:until inMode:NSDefaultRunLoopMode dequeue:YES];
            if (event) {
                dispatch(event);
            }
            return event != nil;
        }
    }

    // The state of the window changes at the end of an animation, for which there is no event.
    template <class Done>
    void waitFor(Done done) {
        using Clock = std::chrono::steady_clock;
        const auto end = Clock::now() + std::chrono::milliseconds(kAnimationMs);
        pollEvents();
        while (!done() && Clock::now() < end) {
            waitEvents(10);
        }
    }

    NSWindow* window_ = nil;
    EngWindowView* view_ = nil;
    CocoaInput input_;
};

} // namespace

rhi::Result<std::unique_ptr<Window>> Window::create(const WindowDesc& desc) {
    @autoreleasepool {
        if (!NSThread.isMainThread) {
            return fail("macOS allows windows on the main thread only");
        }
        if (desc.markedMouseOnly) {
            return fail("markedMouseOnly is Win32 only");
        }
        const rhi::WindowSystem system = desc.system.value_or(rhi::WindowSystem::Default);
        if (system != rhi::WindowSystem::Default && system != rhi::WindowSystem::MetalLayer) {
            return fail(std::string("the window system must be metal-layer on macOS, got ") + toString(system));
        }
        // Without a session of the window server (a login over ssh) NSApplication ends the process.
        const CFDictionaryRef session = CGSessionCopyCurrentDictionary();
        if (!session) {
            return fail("this process has no window server session");
        }
        CFRelease(session);
        prepareApplication();
        return std::make_unique<CocoaWindow>(desc);
    }
}

} // namespace eng::platform
