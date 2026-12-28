#pragma once

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

// One source offset per Unicode scalar, followed by the one-past-end offset.
// Units are bytes for UTF-8 and code units for UTF-16 or a native wide string.
struct UnicodeIndexMap {
    std::vector<std::size_t> offsets;

    std::size_t sourceOffset(std::size_t point) const {
        return point < offsets.size() ? offsets[point] : std::size_t(-1);
    }

    // A position inside a multi-unit character selects that character.
    std::size_t codePointAt(std::size_t unit) const {
        if (offsets.empty() || unit > offsets.back()) return std::size_t(-1);
        return std::upper_bound(offsets.begin(), offsets.end(), unit) - offsets.begin() - 1;
    }

    // A prefix ending inside a character includes the entire character.
    std::size_t prefixLength(std::size_t units) const {
        if (offsets.empty() || units > offsets.back()) return std::size_t(-1);
        return std::lower_bound(offsets.begin(), offsets.end(), units) - offsets.begin();
    }
};

namespace UnicodeDetail {
    inline char32_t scalar(char32_t ch) {
        return ch > 0x10ffff || (ch >= 0xd800 && ch <= 0xdfff) ? U'\ufffd' : ch;
    }

    // Keep the existing strict UTF-8 validation for all consumers.
    inline char32_t readUtf8(std::string_view input, std::size_t& i) {
        const auto first = static_cast<unsigned char>(input[i++]);
        std::uint32_t code = 0, minimum = 0;
        unsigned trailing = 0;
        if (first < 0x80) code = first;
        else if (first >= 0xc2 && first <= 0xdf) { code = first & 31; trailing = 1; minimum = 0x80; }
        else if (first >= 0xe0 && first <= 0xef) { code = first & 15; trailing = 2; minimum = 0x800; }
        else if (first >= 0xf0 && first <= 0xf4) { code = first & 7; trailing = 3; minimum = 0x10000; }
        else throw std::invalid_argument("Invalid UTF-8 input");

        if (trailing > input.size() - i) throw std::invalid_argument("Truncated UTF-8 input");

        while (trailing--) {
            const auto byte = static_cast<unsigned char>(input[i++]);
            if ((byte & 0xc0) != 0x80) throw std::invalid_argument("Invalid UTF-8 continuation");
            code = (code << 6) | (byte & 63);
        }

        if (code < minimum || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff))
            throw std::invalid_argument("Invalid UTF-8 code point");

        return static_cast<char32_t>(code);
    }

    template<class Unit>
    inline char32_t readWide(std::basic_string_view<Unit> input, std::size_t& i) {
        const auto first = static_cast<char32_t>(input[i++]);
        if constexpr (sizeof(Unit) == 2) {
            if (first >= 0xd800 && first <= 0xdbff && i < input.size()) {
                const auto next = static_cast<char32_t>(input[i]);
                if (next >= 0xdc00 && next <= 0xdfff) {
                    ++i;
                    return 0x10000 + ((first - 0xd800) << 10) + (next - 0xdc00);
                }
            }
        }
        // Native text may contain an unpaired surrogate. Preserve its position.
        return scalar(first);
    }

    template<class Unit, class Read>
    inline std::u32string decode(std::basic_string_view<Unit> input, UnicodeIndexMap* map, Read read) {
        std::u32string result;
        result.reserve(input.size());
        UnicodeIndexMap index;
        if (map) index.offsets.reserve(input.size() + 1);
        for (std::size_t i = 0; i < input.size();) {
            if (map) index.offsets.push_back(i);
            result.push_back(read(input, i));
        }
        if (map) {
            index.offsets.push_back(input.size());
            map->offsets.swap(index.offsets);
        }
        return result;
    }

    template<class Unit>
    inline void appendWide(std::basic_string<Unit>& result, char32_t ch) {
        if (sizeof(Unit) == 2 && ch > 0xffff) {
            result.push_back(static_cast<Unit>(0xd800 + ((ch - 0x10000) >> 10)));
            result.push_back(static_cast<Unit>(0xdc00 + ((ch - 0x10000) & 0x3ff)));
        } else result.push_back(static_cast<Unit>(ch));
    }

    template<class Unit>
    inline std::basic_string<Unit> encodeWide(std::u32string_view text, UnicodeIndexMap* map) {
        std::basic_string<Unit> result;
        result.reserve(text.size());
        if (map) map->offsets.resize(text.size() + 1);
        for (std::size_t i = 0; i < text.size(); ++i) {
            if (map) map->offsets[i] = result.size();
            appendWide(result, scalar(text[i]));
        }
        if (map) map->offsets.back() = result.size();
        return result;
    }
}

inline std::u32string to_utf32_string(std::string_view input, UnicodeIndexMap* map = nullptr) {
    return UnicodeDetail::decode(input, map, UnicodeDetail::readUtf8);
}

inline std::u32string to_utf32_string(std::u16string_view input, UnicodeIndexMap* map = nullptr) {
    return UnicodeDetail::decode(input, map, UnicodeDetail::readWide<char16_t>);
}

inline std::u32string to_utf32_string(std::wstring_view input, UnicodeIndexMap* map = nullptr) {
    return UnicodeDetail::decode(input, map, UnicodeDetail::readWide<wchar_t>);
}

inline std::wstring utf32_to_wide(std::u32string_view text, UnicodeIndexMap* map = nullptr) {
    return UnicodeDetail::encodeWide<wchar_t>(text, map);
}

inline std::u16string to_utf16_string(std::u32string_view text, UnicodeIndexMap* map = nullptr) {
    return UnicodeDetail::encodeWide<char16_t>(text, map);
}

inline std::string to_utf8_string(std::u32string_view text, UnicodeIndexMap* map = nullptr) {
    std::string result;
    result.reserve(text.size());
    if (map) map->offsets.resize(text.size() + 1);
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (map) map->offsets[i] = result.size();
        const auto ch = UnicodeDetail::scalar(text[i]);
        if (ch < 0x80) result.push_back(static_cast<char>(ch));
        else {
            const int extra = ch < 0x800 ? 1 : ch < 0x10000 ? 2 : 3;
            const unsigned lead = extra == 1 ? 0xc0 : extra == 2 ? 0xe0 : 0xf0;
            result.push_back(static_cast<char>(lead | (ch >> (6 * extra))));
            for (int j = extra - 1; j >= 0; --j)
                result.push_back(static_cast<char>(0x80 | ((ch >> (6 * j)) & 0x3f)));
        }
    }
    if (map) map->offsets.back() = result.size();
    return result;
}

inline std::u16string to_utf16_string(std::string_view input) {
    std::u16string result;
    for (std::size_t i = 0; i < input.size();)
        UnicodeDetail::appendWide(result, UnicodeDetail::readUtf8(input, i));
    return result;
}

// Preserve existing UTF-16 units, including isolated surrogates, for storage.
inline std::u16string to_utf16_string(std::wstring_view text) {
    std::u16string result;
    for (auto value : text) {
        const auto ch = static_cast<char32_t>(value);
        if (ch > 0x10ffff) throw std::invalid_argument("Invalid wide character");
        UnicodeDetail::appendWide(result, ch);
    }
    return result;
}

// UTF-16LE without a BOM, independent of the host byte order.
inline std::vector<std::uint8_t> to_utf16_bytes(std::wstring_view text) {
    const auto units = to_utf16_string(text);
    std::vector<std::uint8_t> bytes;
    bytes.reserve(units.size() * 2);
    for (const auto unit : units) {
        bytes.push_back(static_cast<std::uint8_t>(unit));
        bytes.push_back(static_cast<std::uint8_t>(unit >> 8));
    }

    return bytes;
}
