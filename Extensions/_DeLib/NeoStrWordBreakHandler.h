#pragma once

#include <string_view>

// The original regex ranges evaluated on whole code points. Supplementary
// characters cannot alias a BMP letter through truncation.
struct WordBreakHandler {
    static constexpr bool WordBreak(char32_t ch) {
        return (ch >= U'0' && ch <= U'9') || (ch >= U'a' && ch <= U'z')
            || (ch >= U'A' && ch <= U'Z') || (ch >= 0x00c0 && ch <= 0x024f)
            || (ch >= 0x0370 && ch <= 0x04ff) || (ch >= 0xac00 && ch <= 0xd7af);
    }

    static constexpr bool NotEmpty(char32_t ch) {
        return ch != U' ' && !(ch >= U'\t' && ch <= U'\r');
    }

    static constexpr bool NotEmpty(std::u32string_view text) {
        for (auto ch : text) if (NotEmpty(ch)) return true;
        return false;
    }
};
