#pragma once

#include "NeoStrLayout.h"

struct NeoStrFontMetrics {
    long descent;
    long externalLeading;
};

struct NeoStrRenderer {
    virtual ~NeoStrRenderer() = default;
    virtual int PointHeight(int points) const = 0;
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
