// keyFromSym and XkbKeyboard (plan F12 Task 5). No display server: the keymaps are compiled from the system's XKB data.
#include "platform/linux/XkbKeys.h"

#include <doctest/doctest.h>

#include <xkbcommon/xkbcommon-keysyms.h>

#include <iterator>
#include <set>

using eng::platform::Key;
using eng::platform::keyFromSym;
using eng::platform::XkbKeyboard;

namespace {

// evdev keycodes + 8, as X11 and xkbcommon count them: the place of the key on a US keyboard.
enum Place : xkb_keycode_t { PlaceQ = 24, PlaceA = 38, PlaceZ = 52, PlaceDigit1 = 10, PlaceKeypad7 = 79 };
constexpr uint32_t kShift = 1, kCtrl = 4, kAlt = 8, kNumLock = 16; // the real modifiers Shift, Control, Mod1, Mod2

XkbKeyboard keyboard(const char* layouts) {
    XkbKeyboard k;
    REQUIRE(k.context() != nullptr);
    const xkb_rule_names names{"evdev", "pc105", layouts, nullptr, nullptr};
    xkb_keymap* keymap = xkb_keymap_new_from_names(k.context(), &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
    REQUIRE(keymap != nullptr);
    k.setKeymap(keymap);
    return k;
}

} // namespace

TEST_SUITE("platform.keys") {

TEST_CASE("keyFromSym") {
    CHECK(keyFromSym(XKB_KEY_a) == Key::A);
    CHECK(keyFromSym(XKB_KEY_A) == Key::A);
    CHECK(keyFromSym(XKB_KEY_Return) == Key::Enter);
    CHECK(keyFromSym(XKB_KEY_KP_Enter) == Key::Enter);
    CHECK(keyFromSym(XKB_KEY_ISO_Left_Tab) == Key::Tab);
    CHECK(keyFromSym(XKB_KEY_KP_Page_Up) == Key::PageUp);
    CHECK(keyFromSym(XKB_KEY_Control_R) == Key::Ctrl);
    CHECK(keyFromSym(XKB_KEY_Shift_L) == Key::Shift);
    CHECK(keyFromSym(XKB_KEY_Alt_L) == Key::Alt);
    CHECK(keyFromSym(XKB_KEY_F1) == Key::F1);
    CHECK(keyFromSym(XKB_KEY_F12) == Key::F12);
    CHECK(keyFromSym(XKB_KEY_F5) == Key::None);
    CHECK(keyFromSym(XKB_KEY_b) == Key::None);
    CHECK(keyFromSym(XKB_KEY_NoSymbol) == Key::None);
}

TEST_CASE("keyFromSym: every Key has a symbol") {
    const struct {
        Key key;
        xkb_keysym_t sym;
    } all[] = {{Key::Tab, XKB_KEY_Tab}, {Key::Left, XKB_KEY_Left}, {Key::Right, XKB_KEY_Right}, {Key::Up, XKB_KEY_Up},
               {Key::Down, XKB_KEY_Down}, {Key::PageUp, XKB_KEY_Page_Up}, {Key::PageDown, XKB_KEY_Page_Down},
               {Key::Home, XKB_KEY_Home}, {Key::End, XKB_KEY_End}, {Key::Insert, XKB_KEY_Insert},
               {Key::Delete, XKB_KEY_Delete}, {Key::Backspace, XKB_KEY_BackSpace}, {Key::Space, XKB_KEY_space},
               {Key::Enter, XKB_KEY_Return}, {Key::Escape, XKB_KEY_Escape}, {Key::A, XKB_KEY_a}, {Key::C, XKB_KEY_c},
               {Key::V, XKB_KEY_v}, {Key::X, XKB_KEY_x}, {Key::Y, XKB_KEY_y}, {Key::Z, XKB_KEY_z}, {Key::F12, XKB_KEY_F12},
               {Key::Ctrl, XKB_KEY_Control_L}, {Key::Shift, XKB_KEY_Shift_R}, {Key::Alt, XKB_KEY_Alt_R}, {Key::F, XKB_KEY_f},
               {Key::F1, XKB_KEY_F1}};
    CHECK(std::size(all) == static_cast<size_t>(Key::F1)); // Key::None is 0, F1 the last one
    std::set<Key> seen;
    for (const auto& [key, sym] : all) {
        CAPTURE(sym);
        CHECK(keyFromSym(sym) == key);
        CHECK(seen.insert(key).second);
    }
}

TEST_CASE("XkbKeyboard: key by place, character by modifiers") {
    XkbKeyboard k = keyboard("us");
    CHECK(k.key(PlaceA) == Key::A);
    CHECK(k.character(PlaceA) == 'a');
    k.setModifiers(kShift, 0, 0, 0);
    CHECK(k.key(PlaceA) == Key::A);
    CHECK(k.character(PlaceA) == 'A');
    CHECK(k.key(PlaceDigit1) == Key::None);
    CHECK(k.character(PlaceDigit1) == '!');
    k.setModifiers(kCtrl, 0, 0, 0); // a shortcut, not text
    CHECK(k.key(PlaceA) == Key::A);
    CHECK(k.character(PlaceA) == 0);
    CHECK(k.character(PlaceDigit1) == 0);
    k.setModifiers(kAlt, 0, 0, 0);
    CHECK(k.character(PlaceA) == 0);
}

TEST_CASE("XkbKeyboard: the keypad follows Num Lock") {
    XkbKeyboard k = keyboard("us");
    CHECK(k.key(PlaceKeypad7) == Key::Home);
    CHECK(k.character(PlaceKeypad7) == 0);
    k.setModifiers(0, 0, kNumLock, 0);
    CHECK(k.key(PlaceKeypad7) == Key::None);
    CHECK(k.character(PlaceKeypad7) == '7');
}

TEST_CASE("XkbKeyboard: another layout moves the keys") {
    XkbKeyboard k = keyboard("fr,us"); // AZERTY: A and Q, Z and W change places
    CHECK(k.key(PlaceQ) == Key::A);
    CHECK(k.key(PlaceA) == Key::None); // Q; never the A of the US layout
    k.setModifiers(0, 0, 0, 1);
    CHECK(k.key(PlaceA) == Key::A);
    CHECK(k.key(PlaceQ) == Key::None);
}

TEST_CASE("XkbKeyboard: a layout without Latin letters") {
    XkbKeyboard k = keyboard("ru,us");
    CHECK(k.key(PlaceA) == Key::A);
    CHECK(k.key(PlaceZ) == Key::Z);
    CHECK(k.character(PlaceA) == 0x0444); // Cyrillic ef
}

TEST_CASE("XkbKeyboard: no keymap, no keys") {
    XkbKeyboard k;
    k.setModifiers(kShift, 0, 0, 0);
    CHECK(k.key(PlaceA) == Key::None);
    CHECK(k.character(PlaceA) == 0);
    XkbKeyboard lost = keyboard("us");
    lost.setKeymap(nullptr);
    CHECK(lost.key(PlaceA) == Key::None);
}

} // TEST_SUITE
