#pragma once
// Keyboard input of the Cocoa window (plan F13 Task 7).
#include "platform/Window.h"

#import <AppKit/AppKit.h>

#include <cstdint>
#include <vector>

namespace eng::platform {

// NSEvent.keyCode: the place of the key on a US keyboard, whatever the layout. None for unmapped keys. Command is Ctrl too, so
// that Command+C copies.
Key keyFromMac(uint16_t keyCode);

// The Unicode code points that a key press types (NSEvent.characters). None for shortcuts with Command or Control, control
// characters, and the private codes of the function and arrow keys. Option types characters on a Mac, so it is not a shortcut.
// Dead keys type nothing: there is no composition.
std::vector<uint32_t> textOf(NSString* characters, NSEventModifierFlags flags);

} // namespace eng::platform
