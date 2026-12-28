#pragma once
// What the X11 and the Wayland window share (plan F12 Task 5): keyboard events through xkbcommon, and dropped files.
#include "platform/Window.h"

#include <xkbcommon/xkbcommon.h>

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace eng::platform {

Key keyFromSym(xkb_keysym_t sym); // None for unmapped keys

// The local files of a text/uri-list (RFC 2483), percent-decoded: file:// with no host, localhost or this machine's name.
// Comments, other schemes and malformed lines are left out.
std::vector<std::string> pathsFromUriList(std::string_view text);

// The keymap of the display server and the state of its modifiers.
class XkbKeyboard {
public:
    XkbKeyboard();

    xkb_context* context() const { return context_.get(); }
    // Takes the reference. Null: the server gave no keymap, and no key has a meaning until the next call.
    void setKeymap(xkb_keymap* keymap);
    // The modifiers (bit masks of the keymap's modifiers) and the active layout, as the server reports them.
    void setModifiers(uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group);

    // The key at this place, as Win32 names it: the symbol without Shift in the active layout; for a layout without Latin
    // letters the symbol of another layout of the keymap. The keypad follows Num Lock.
    Key key(xkb_keycode_t code) const;
    // The Unicode character that a press of the key types; 0 for none, for control characters and with Ctrl or Alt held.
    // Dead keys type nothing: there is no compose table.
    uint32_t character(xkb_keycode_t code) const;
    // Whether a held key repeats; the X server repeats by itself, a Wayland client has to do it.
    bool repeats(xkb_keycode_t code) const;

private:
    struct Unref {
        void operator()(xkb_context* p) const { xkb_context_unref(p); }
        void operator()(xkb_keymap* p) const { xkb_keymap_unref(p); }
        void operator()(xkb_state* p) const { xkb_state_unref(p); }
    };
    std::unique_ptr<xkb_context, Unref> context_;
    std::unique_ptr<xkb_keymap, Unref> keymap_;
    std::unique_ptr<xkb_state, Unref> state_;
};

} // namespace eng::platform
