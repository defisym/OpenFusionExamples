#pragma once

#include "Texture.h"
#include <atomic>
#include <stdexcept>
#include <vector>

namespace ofe::graphics {
// Owned top-down, straight ARGB. A new allocation gets a new resource ID.
class PixelBuffer final : public Texture {
    inline static std::atomic<std::uint64_t> nextId{1};
    Size size;
    std::vector<std::uint32_t> pixels;

public:
    PixelBuffer(const PixelBuffer&) = delete;
    PixelBuffer& operator=(const PixelBuffer&) = delete;
    const std::uint64_t id = nextId++;
    static bool Valid(Size s) {
        return s.width > 0 && s.height > 0 && s.width <= 32768 && s.height <= 32768
            && std::int64_t{s.width} * s.height <= 67108864;
    }
    explicit PixelBuffer(Size s) : size(s) {
        if (!Valid(s)) throw std::invalid_argument("Invalid texture size");
        pixels.resize(std::size_t(s.width) * s.height);
    }
    std::uint32_t* Data() { return pixels.data(); }
    const std::uint32_t* Data() const { return pixels.data(); }
    Size GetSize() const override { return size; }
    bool IsValid() const override { return !pixels.empty(); }
    bool IsHardware() const override { return false; }
    bool IsTransparent() const override;
    SurfaceMemUsage GetEstimateMemUsage() const override { return {(pixels.size() * 4) >> 20, 0}; }

    // RGBA bytes for glTexSubImage2D, independent of Java buffer byte order.
    void Upload(std::uint8_t* out, std::size_t capacity, bool premultiply) const;
};
} // namespace ofe::graphics
