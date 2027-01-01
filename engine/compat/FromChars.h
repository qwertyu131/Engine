#pragma once
// std::from_chars for float and double, with a fallback for a standard library that has only the integer overloads (libc++
// of Xcode 16.4). Integers use std::from_chars directly. No engine types: the apps and tools/golden use this header too.
#include <cerrno>
#include <charconv>
#include <cmath>
#include <concepts>
#include <cstdlib>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>

#if defined(__APPLE__)
#include <xlocale.h>
#else
#include <locale.h>
#endif

namespace eng::compat {

template <class T>
concept StdFromChars = requires(const char* p, T& v) { std::from_chars(p, p, v); };

// The grammar of std::chars_format::general: no leading space or '+', no hexadecimal. Independent of the global locale.
template <std::floating_point T>
std::from_chars_result fromCharsFallback(const char* first, const char* last, T& value) {
    static_assert(std::is_same_v<T, float> || std::is_same_v<T, double>);
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    const auto word = [&](const char* p, std::string_view w) {
        for (const char c : w) {
            if (p == last || lower(*p++) != c) {
                return false;
            }
        }
        return true;
    };
    const auto digits = [&](const char*& p) {
        const char* const begin = p;
        while (p != last && *p >= '0' && *p <= '9') {
            ++p;
        }
        return p != begin;
    };

    const char* p = first;
    if (p != last && *p == '-') {
        ++p;
    }
    if (word(p, "inf") || word(p, "nan")) {
        const bool nan = word(p, "nan");
        p += word(p, "infinity") ? 8 : 3;
        if (nan && p != last && *p == '(') { // nan(n-char-sequence), only with its closing bracket
            const char* q = p + 1;
            while (q != last && (*q == '_' || (*q >= '0' && *q <= '9') || (lower(*q) >= 'a' && lower(*q) <= 'z'))) {
                ++q;
            }
            if (q != last && *q == ')') {
                p = q + 1;
            }
        }
    } else {
        bool any = digits(p);
        if (p != last && *p == '.') {
            const char* q = p + 1;
            const bool fraction = digits(q);
            if (any || fraction) {
                p = q;
                any = true;
            }
        }
        if (!any) {
            return {first, std::errc::invalid_argument};
        }
        if (p != last && lower(*p) == 'e') { // an exponent without digits is not part of the number
            const char* q = p + 1;
            if (q != last && (*q == '+' || *q == '-')) {
                ++q;
            }
            if (digits(q)) {
                p = q;
            }
        }
    }

    const std::string text(first, p); // strtod needs a terminator
    const int savedErrno = errno;
    errno = 0;
    T v{};
#if defined(_WIN32)
    static const _locale_t c = _create_locale(LC_ALL, "C");
#elif defined(__APPLE__)
    const locale_t c = LC_C_LOCALE;
#else
    static const locale_t c = newlocale(LC_ALL_MASK, "C", locale_t{});
#endif
#if defined(_WIN32)
    if constexpr (std::is_same_v<T, float>) {
        v = _strtof_l(text.c_str(), nullptr, c);
    } else {
        v = _strtod_l(text.c_str(), nullptr, c);
    }
#else
    if constexpr (std::is_same_v<T, float>) {
        v = strtof_l(text.c_str(), nullptr, c);
    } else {
        v = strtod_l(text.c_str(), nullptr, c);
    }
#endif
    // ERANGE also marks a denormal result, which is a good one.
    const bool outOfRange = errno == ERANGE && (std::isinf(v) || v == T{});
    errno = savedErrno;
    if (outOfRange) {
        return {p, std::errc::result_out_of_range};
    }
    value = v;
    return {p, std::errc{}};
}

template <std::floating_point T>
std::from_chars_result fromChars(const char* first, const char* last, T& value) {
    if constexpr (StdFromChars<T>) {
        return std::from_chars(first, last, value);
    } else {
        return fromCharsFallback(first, last, value);
    }
}

} // namespace eng::compat
