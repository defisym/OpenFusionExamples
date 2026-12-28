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

// Borrowed straight ARGB. The caller keeps all rows alive for the operation.
// first points to logical row zero, including when the byte pitch is negative.
class PixelView {
    const std::uint32_t* first;
    Texture::Size size;
    std::ptrdiff_t stride;
public:
    PixelView(const PixelBuffer& image)
        : first(image.Data()), size(image.GetSize()), stride(size.width) {}
    PixelView(PixelBuffer&&) = delete;
    PixelView(const std::uint32_t* data, Texture::Size s, std::ptrdiff_t pitch)
        : first(data), size(s), stride(pitch / 4) {
        if (!data || !PixelBuffer::Valid(s) || pitch % 4 ||
            (stride > -s.width && stride < s.width) ||
            pitch > PTRDIFF_MAX / s.height || pitch < -PTRDIFF_MAX / s.height)
            throw std::invalid_argument("Invalid ARGB view");
    }
    Texture::Size GetSize() const { return size; }
    const std::uint32_t* Row(int y) const { return first + y * stride; }
    void Upload(std::uint8_t* out, std::size_t capacity, bool premultiply) const;
};

} // namespace ofe::graphics
