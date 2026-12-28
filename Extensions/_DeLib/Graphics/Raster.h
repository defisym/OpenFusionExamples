#pragma once

#include "PixelBuffer.h"
#include <algorithm>
#include <string>
#include <span>

namespace ofe::graphics {
struct Raster {
    using Image = PixelBuffer;
    using Size = Texture::Size;
    struct Rect { int x, y, width, height; };
    static std::shared_ptr<Image> Allocate(Size s) {
        return Image::Valid(s) ? std::make_shared<Image>(s) : nullptr;
    }

    static void Blit(const PixelView& src, Image& dst, Rect r, bool stretch) {
        const auto [sw, sh] = src.GetSize();
        const auto [dw, dh] = dst.GetSize();
        const int w = std::min({r.width, dw - r.x, stretch ? r.width : sw});
        const int h = std::min({r.height, dh - r.y, stretch ? r.height : sh});
        const int left = std::max(0, -r.x);
        if (w <= left) return;
        for (int y = std::max(0, -r.y); y < h; ++y) {
            const int sy = stretch ? y * sh / r.height : y;
            const auto* row = src.Row(sy);
            auto* out = dst.Data() + (r.y + y) * dw + (r.x + left);
            if (!stretch || sw == r.width) std::copy(row + left, row + w, out);
            else for (int x = left; x < w; ++x) *out++ = row[x * sw / r.width];
        }
    }

    static std::shared_ptr<Image> OffsetImage(const PixelView& src, int x, int y, bool wrap) {
        const auto [w, h] = src.GetSize();
        auto dst = Allocate(src.GetSize());
        if (wrap) { x %= w; y %= h; }
        if (x <= -w || y <= -h || x >= w || y >= h) return dst;
        Blit(src, *dst, {x,y,w,h}, false);
        if (wrap) {
            const int nx = x > 0 ? x-w : x+w, ny = y > 0 ? y-h : y+h;
            if (x) Blit(src, *dst, {nx,y,w,h}, false);
            if (y) Blit(src, *dst, {x,ny,w,h}, false);
            if (x && y) Blit(src, *dst, {nx,ny,w,h}, false);
        }
        return dst;
    }

    static std::shared_ptr<Image> Mosaic(const PixelView& src, Size size) {
        auto dst = Allocate(size);
        if (!dst) return {};
        const auto [w, h] = src.GetSize();
        for (int y = 0; y < size.height; y += h)
            for (int x = 0; x < size.width; x += w)
                Blit(src, *dst, {x,y,w,h}, false);
        return dst;
    }

    static std::uint32_t Filter(const PixelView& src, double x, double y);
    static std::shared_ptr<Image> Mirror(const PixelView& src, bool horizontal);
    static std::shared_ptr<Image> Resize(const PixelView& image, Size size);
    static std::shared_ptr<Image> ChangeAlpha(const PixelView& image, int color, int alpha);
    // Optional scratch space is disjoint from the source. Size is in pixels.
    // Repeated calls can reuse one buffer without keeping it in the renderer.
    static std::shared_ptr<Image> StackBlur(const PixelView& image, int radius, float scale, int divide,
                                            std::span<std::uint32_t> scratch = {});
    static std::shared_ptr<Image> Perspective(const PixelView& image, const std::wstring& matrix, int& hx, int& hy);
};
} // namespace ofe::graphics
