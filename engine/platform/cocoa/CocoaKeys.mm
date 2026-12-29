#include "platform/cocoa/CocoaKeys.h"

#import <Carbon/Carbon.h> // kVK_*; only the header

namespace eng::platform {

Key keyFromMac(uint16_t keyCode) {
    switch (keyCode) {
    case kVK_Tab: return Key::Tab;
    case kVK_LeftArrow: return Key::Left;
    case kVK_RightArrow: return Key::Right;
    case kVK_UpArrow: return Key::Up;
    case kVK_DownArrow: return Key::Down;
    case kVK_PageUp: return Key::PageUp;
    case kVK_PageDown: return Key::PageDown;
    case kVK_Home: return Key::Home;
    case kVK_End: return Key::End;
    case kVK_Help: return Key::Insert; // the same place; a PC keyboard's Insert sends this code
    case kVK_ForwardDelete: return Key::Delete;
    case kVK_Delete: return Key::Backspace;
    case kVK_Space: return Key::Space;
    case kVK_Return: case kVK_ANSI_KeypadEnter: return Key::Enter;
    case kVK_Escape: return Key::Escape;
    case kVK_ANSI_A: return Key::A;
    case kVK_ANSI_C: return Key::C;
    case kVK_ANSI_F: return Key::F;
    case kVK_ANSI_V: return Key::V;
    case kVK_ANSI_X: return Key::X;
    case kVK_ANSI_Y: return Key::Y;
    case kVK_ANSI_Z: return Key::Z;
    case kVK_F1: return Key::F1;
    case kVK_F12: return Key::F12;
    case kVK_Control: case kVK_RightControl: case kVK_Command: case kVK_RightCommand: return Key::Ctrl;
    case kVK_Shift: case kVK_RightShift: return Key::Shift;
    case kVK_Option: case kVK_RightOption: return Key::Alt;
    default: return Key::None;
    }
}

std::vector<uint32_t> textOf(NSString* characters, NSEventModifierFlags flags) {
    std::vector<uint32_t> out;
    if ((flags & (NSEventModifierFlagCommand | NSEventModifierFlagControl)) != 0) {
        return out;
    }
    const NSUInteger length = characters.length;
    for (NSUInteger i = 0; i < length; ++i) {
        uint32_t ch = [characters characterAtIndex:i];
        if (ch >= 0xD800 && ch <= 0xDBFF && i + 1 < length) { // a surrogate pair
            ch = 0x10000 + ((ch - 0xD800) << 10) + ([characters characterAtIndex:++i] - 0xDC00u);
        }
        const bool functionKey = ch >= 0xF700 && ch <= 0xF8FF; // NSUpArrowFunctionKey and so on
        if (ch >= 32 && ch != 127 && !functionKey) {
            out.push_back(ch);
        }
    }
    return out;
}

} // namespace eng::platform
