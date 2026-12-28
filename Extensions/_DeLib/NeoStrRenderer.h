#pragma once

#include "NeoStrLayout.h"
#include <limits>

struct NeoStrFontMetrics {
    long descent;
    long externalLeading;
};

struct NeoStrRenderer {
    virtual ~NeoStrRenderer() = default;
    // Fusion coordinates are logical pixels. Convert points once at 96 DPI
    // for every backend, including relative sizes and named formats.
    static constexpr int LogicalDpi = 96;
    virtual int PointHeight(int points) const {
        const auto scaled = -std::int64_t(points) * LogicalDpi;
        const auto height = (scaled + (scaled < 0 ? -36 : 36)) / 72;
        constexpr auto limit = (std::numeric_limits<int>::max)();
        return height > limit ? limit : height < -limit ? -limit : int(height);
    }
    virtual CharSize Measure(char32_t ch, const NeoStrFontStyle& style) = 0;
    virtual NeoStrFontMetrics Metrics(const NeoStrFontStyle& style) = 0;

    // One frame includes the main string and all its nested remarks.
    virtual bool Begin(int width, int height) = 0;
    virtual void SelectFont(const NeoStrFontStyle& style) = 0;
    virtual void Draw(char32_t ch, float x, float y, std::uint32_t argb,
        const CharSize* debugBounds) = 0;
    // Hand off the completed frame using the backend-specific binding.
    virtual bool Submit() = 0;
};
