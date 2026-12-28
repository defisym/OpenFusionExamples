#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

struct NeoStrRect {
    long left, top, right, bottom;
};

// Bit values are part of the existing format language and saved properties.
namespace NeoStrAlign {
    constexpr std::uint32_t Center = 1;
    constexpr std::uint32_t Right = 2;
    constexpr std::uint32_t VerticalCenter = 4;
    constexpr std::uint32_t Bottom = 8;
}

// Only attributes changed by text commands. Device-specific font settings
// stay with the renderer that supplied the initial style.
struct NeoStrFontStyle {
    std::u32string face;
    int height = 0;
    int weight = 400;
    bool italic = false;
    bool underline = false;
    bool strikeOut = false;

    bool operator==(const NeoStrFontStyle&) const = default;
};

struct CharSize {
    long width = 0;
    long height = 0;
};

struct CharPos {
    long x = 0;
    long y = 0;
    long maxWidth = 0;
    long totalHeight = 0;
};

struct StrPos {
    size_t start;
    size_t end;
    size_t length;
    long width;
    long height;
    long x;
    long y;
};