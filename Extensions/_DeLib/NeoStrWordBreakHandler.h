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
        // Preserve the Windows regex whitespace set, including U+180E.
        return !((ch >= U'\t' && ch <= U'\r') || ch == U' ' || ch == 0x85
            || ch == 0xa0 || ch == 0x1680 || ch == 0x180e
            || (ch >= 0x2000 && ch <= 0x200a) || ch == 0x2028 || ch == 0x2029
            || ch == 0x202f || ch == 0x205f || ch == 0x3000);
    }

    static constexpr bool NotEmpty(std::u32string_view text) {
        for (auto ch : text) if (NotEmpty(ch)) return true;
        return false;
    }
};
