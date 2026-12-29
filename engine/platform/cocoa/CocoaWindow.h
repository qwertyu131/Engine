#pragma once
// The view of the Cocoa window (plan F13 Task 7). It has the CAMetalLayer, and as first responder, drag destination and window
// delegate it gets everything that happens to the window.
#include "platform/Window.h"

#import <AppKit/AppKit.h>

#include <cstdint>
#include <string>
#include <vector>

namespace eng::platform {

struct CocoaInput {
    std::vector<InputEvent> events;
    std::vector<std::string> dropped;
    bool close = false;

    NSEventModifierFlags modifiers = 0; // as last seen
    NSUInteger held = 0;                // mouse buttons, one bit each
    bool outside = false;               // the last move was outside the client area (only possible with a held button)
    bool left = true;                   // MouseLeave was sent, or the pointer was never here
};

} // namespace eng::platform

@interface EngWindowView : NSView <NSWindowDelegate>
@property(nonatomic) eng::platform::CocoaInput* input; // of the C++ window; null once that is gone
@end
