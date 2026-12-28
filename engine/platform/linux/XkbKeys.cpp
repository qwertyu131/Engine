#include "platform/linux/XkbKeys.h"

#include <xkbcommon/xkbcommon-keysyms.h>

#include <unistd.h>

#include <optional>

namespace eng::platform {

Key keyFromSym(xkb_keysym_t sym) {
    switch (sym) {
    case XKB_KEY_Tab: case XKB_KEY_ISO_Left_Tab: case XKB_KEY_KP_Tab: return Key::Tab;
    case XKB_KEY_Left: case XKB_KEY_KP_Left: return Key::Left;
    case XKB_KEY_Right: case XKB_KEY_KP_Right: return Key::Right;
    case XKB_KEY_Up: case XKB_KEY_KP_Up: return Key::Up;
    case XKB_KEY_Down: case XKB_KEY_KP_Down: return Key::Down;
    case XKB_KEY_Page_Up: case XKB_KEY_KP_Page_Up: return Key::PageUp;
    case XKB_KEY_Page_Down: case XKB_KEY_KP_Page_Down: return Key::PageDown;
    case XKB_KEY_Home: case XKB_KEY_KP_Home: return Key::Home;
    case XKB_KEY_End: case XKB_KEY_KP_End: return Key::End;
    case XKB_KEY_Insert: case XKB_KEY_KP_Insert: return Key::Insert;
    case XKB_KEY_Delete: case XKB_KEY_KP_Delete: return Key::Delete;
    case XKB_KEY_BackSpace: return Key::Backspace;
    case XKB_KEY_space: case XKB_KEY_KP_Space: return Key::Space;
    case XKB_KEY_Return: case XKB_KEY_KP_Enter: return Key::Enter;
    case XKB_KEY_Escape: return Key::Escape;
    case XKB_KEY_a: case XKB_KEY_A: return Key::A;
    case XKB_KEY_c: case XKB_KEY_C: return Key::C;
    case XKB_KEY_f: case XKB_KEY_F: return Key::F;
    case XKB_KEY_v: case XKB_KEY_V: return Key::V;
    case XKB_KEY_x: case XKB_KEY_X: return Key::X;
    case XKB_KEY_y: case XKB_KEY_Y: return Key::Y;
    case XKB_KEY_z: case XKB_KEY_Z: return Key::Z;
    case XKB_KEY_F1: return Key::F1;
    case XKB_KEY_F12: return Key::F12;
    case XKB_KEY_Control_L: case XKB_KEY_Control_R: return Key::Ctrl;
    case XKB_KEY_Shift_L: case XKB_KEY_Shift_R: return Key::Shift;
    case XKB_KEY_Alt_L: case XKB_KEY_Alt_R: return Key::Alt;
    default: return Key::None;
    }
}

namespace {

bool isLocalHost(std::string_view host) {
    if (host.empty() || host == "localhost") {
        return true;
    }
    char name[256] = {};
    return gethostname(name, sizeof(name) - 1) == 0 && host == name;
}

int hexDigit(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    const char lower = static_cast<char>(c | 0x20);
    return lower >= 'a' && lower <= 'f' ? lower - 'a' + 10 : -1;
}

std::optional<std::string> percentDecoded(std::string_view s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%') {
            out += s[i];
            continue;
        }
        const int high = i + 2 < s.size() ? hexDigit(s[i + 1]) : -1;
        const int low = high >= 0 ? hexDigit(s[i + 2]) : -1;
        if (low < 0 || (high == 0 && low == 0)) { // %00 cannot be in a path
            return std::nullopt;
        }
        out += static_cast<char>(high * 16 + low);
        i += 2;
    }
    return out;
}

} // namespace

std::vector<std::string> pathsFromUriList(std::string_view text) {
    constexpr std::string_view kScheme = "file://";
    std::vector<std::string> paths;
    while (!text.empty()) {
        const size_t end = text.find('\n');
        std::string_view line = text.substr(0, end);
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
        while (!line.empty() && (line.back() == '\r' || line.back() == '\0')) { // some sources end the list with a NUL
            line.remove_suffix(1);
        }
        if (!line.starts_with(kScheme)) {
            continue;
        }
        line.remove_prefix(kScheme.size());
        const size_t slash = line.find('/');
        if (slash == std::string_view::npos || !isLocalHost(line.substr(0, slash))) {
            continue;
        }
        if (auto path = percentDecoded(line.substr(slash))) {
            paths.push_back(std::move(*path));
        }
    }
    return paths;
}

XkbKeyboard::XkbKeyboard() : context_(xkb_context_new(XKB_CONTEXT_NO_FLAGS)) {}

void XkbKeyboard::setKeymap(xkb_keymap* keymap) {
    state_.reset(keymap ? xkb_state_new(keymap) : nullptr);
    keymap_.reset(keymap);
}

void XkbKeyboard::setModifiers(uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group) {
    if (state_) {
        xkb_state_update_mask(state_.get(), depressed, latched, locked, 0, 0, group);
    }
}

Key XkbKeyboard::key(xkb_keycode_t code) const {
    if (!state_) {
        return Key::None;
    }
    const xkb_keysym_t typed = xkb_state_key_get_one_sym(state_.get(), code);
    if (typed >= XKB_KEY_KP_Space && typed <= XKB_KEY_KP_9) {
        return keyFromSym(typed);
    }
    auto unshifted = [&](xkb_layout_index_t layout) -> xkb_keysym_t {
        const xkb_keysym_t* syms = nullptr;
        return xkb_keymap_key_get_syms_by_level(keymap_.get(), code, layout, 0, &syms) > 0 ? syms[0] : xkb_keysym_t{XKB_KEY_NoSymbol};
    };
    const xkb_layout_index_t active = xkb_state_key_get_layout(state_.get(), code);
    if (active == XKB_LAYOUT_INVALID) {
        return Key::None;
    }
    const xkb_keysym_t sym = unshifted(active);
    constexpr uint32_t kLatinEnd = 0x250; // Basic Latin to Latin Extended-B
    if (const Key k = keyFromSym(sym); k != Key::None || xkb_keysym_to_utf32(sym) < kLatinEnd) {
        return k;
    }
    for (xkb_layout_index_t layout = 0; layout < xkb_keymap_num_layouts_for_key(keymap_.get(), code); ++layout) {
        if (const Key k = keyFromSym(unshifted(layout)); k != Key::None) {
            return k;
        }
    }
    return Key::None;
}

uint32_t XkbKeyboard::character(xkb_keycode_t code) const {
    if (!state_) {
        return 0;
    }
    for (const char* modifier : {XKB_MOD_NAME_CTRL, XKB_MOD_NAME_ALT}) {
        if (xkb_state_mod_name_is_active(state_.get(), modifier, XKB_STATE_MODS_EFFECTIVE) > 0) {
            return 0;
        }
    }
    const uint32_t ch = xkb_state_key_get_utf32(state_.get(), code);
    return ch < 32 || ch == 127 ? 0 : ch;
}

bool XkbKeyboard::repeats(xkb_keycode_t code) const { return keymap_ && xkb_keymap_key_repeats(keymap_.get(), code) != 0; }

} // namespace eng::platform
