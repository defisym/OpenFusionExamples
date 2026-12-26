#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

// Borrowed straight-alpha BGRA8 pixels. Row 0 is the top row, stride is
// signed and measured in bytes. A consumer must copy before Submit returns.
struct NeoStrTexture {
    const std::uint8_t* pixels;
    int width;
    int height;
    std::ptrdiff_t stride;
};

struct NeoStrTextureSink {
    virtual ~NeoStrTextureSink() = default;
    virtual bool Submit(const NeoStrTexture& texture) = 0;
};

// Icons are Fusion resources. Composite them after the text has been copied
// and before uploading the completed frame to the runtime.
struct NeoStrAdapter : NeoStrTextureSink {
    using ControlParams = std::vector<std::u32string_view>;
    virtual std::uint32_t ResolveIcon(ControlParams& params) = 0;
    virtual void DrawIcon(std::uint32_t id, int x, int y, int size, bool resample) = 0;
    virtual void Finish() = 0;
};
