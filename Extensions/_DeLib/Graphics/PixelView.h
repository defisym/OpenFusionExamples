#pragma once

#include "PixelBuffer.h"
#include <cstddef>
#include <type_traits>

namespace ofe::graphics {
static_assert(sizeof(std::uint32_t) == 4);

// Borrowed rows, starting at logical row zero. Stride is in elements.
template<class T>
struct PixelPlane {
    T* first = nullptr;
    std::ptrdiff_t stride = 0;

    T* Row(int y) { return first + y*stride; }
    const T* Row(int y) const { return first + y*stride; }
    bool Valid(int width, int height) const {
        if (!first || width <= 0 || height <= 0) return false;
        const auto limit = PTRDIFF_MAX / std::ptrdiff_t(sizeof(T)) / height;
        return (stride >= width || stride <= -width) && stride >= -limit && stride <= limit;
    }
};

enum class AlphaMode { Embedded, Separate, Opaque };

// Packed inputs may be genuinely read-only. Only Bgrx() borrows writable
// storage. Fusion's X byte must survive writes even without an alpha plane.
class PixelView {
    PixelPlane<const std::uint32_t> color;
    PixelPlane<std::uint8_t> alpha;
    std::uint32_t* writable = nullptr;
    Texture::Size size{};

    AlphaMode mode = AlphaMode::Embedded;

protected:
    // An owning platform adapter must never be sliced into a borrowed view.
    PixelView() = default;
    PixelView(PixelView&&) = default;
    PixelView& operator=(PixelView&&) = default;
    void Reset() noexcept { *this = PixelView{}; }
public:
    PixelView(const PixelBuffer& image)
        : PixelView(image.Data(),image.GetSize(),image.GetSize().width*4) {}
    PixelView(PixelBuffer&&) = delete;
    PixelView(const std::uint32_t* data, Texture::Size s, std::ptrdiff_t pitch)
        : color{data,pitch/4}, size(s) {
        if (pitch % 4 || !Valid()) throw std::invalid_argument("Invalid ARGB view");
    }

    static PixelView Bgrx(PixelPlane<std::uint32_t> pixels, PixelPlane<std::uint8_t> opacity,
                          Texture::Size dimensions) noexcept {
        PixelView view;
        view.color = {pixels.first,pixels.stride};
        view.writable = pixels.first;
        view.alpha = opacity;
        view.mode = opacity.first ? AlphaMode::Separate : AlphaMode::Opaque;
        view.size = dimensions;
        return view;
    }

    bool Valid() const {
        return PixelBuffer::Valid(size) && color.Valid(size.width,size.height)
            && (!alpha.first || alpha.Valid(size.width,size.height));
    }
    AlphaMode Mode() const { return mode; }
    bool Writable() const { return writable != nullptr; }
    std::uint32_t Read(int x, int y) const {
        const auto pixel = Row(y)[x];
        if (mode == AlphaMode::Embedded) return pixel;
        const unsigned a = mode == AlphaMode::Separate ? alpha.Row(y)[x] : 255;
        return (pixel & 0xffffffu) | (a << 24);
    }
    Texture::Size GetSize() const { return size; }
    const std::uint32_t* Row(int y) const { return color.Row(y); }
    const std::uint8_t* AlphaRow(int y) const { return alpha.first ? alpha.Row(y) : nullptr; }
    std::uint8_t* AlphaRow(int y) { return alpha.first ? alpha.Row(y) : nullptr; }

    void RequireValid() const {
        if (!Valid()) throw std::invalid_argument("Invalid pixel view");
    }
    void Upload(std::uint8_t* out, std::size_t capacity, bool premultiply) const;

private:
    friend struct Raster;
    void StoreBgrx(int x, int y, std::uint32_t rgb, std::uint8_t opacity) {
        auto& pixel = writable[y*color.stride+x];
        pixel = (pixel & 0xff000000u) | (rgb & 0xffffffu);
        if (alpha.first) alpha.Row(y)[x] = opacity;
    }
};
static_assert(std::is_trivially_copyable_v<PixelView>);

} // namespace ofe::graphics
