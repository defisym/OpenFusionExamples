#pragma once

#include "NeoPicRenderer.h"
#include "HotSpot.h"
#include <atomic>
#include <numbers>
#include <stdexcept>
#include <vector>

// Immutable top-down, straight ARGB from the platform decoder.
// Only the runtime thread uploads a selected variant to the host renderer.
class NeoPicPixels final : public NeoPicTexture {
    inline static std::atomic<std::uint64_t> nextId{1};
    Size size;
    std::vector<std::uint32_t> pixels;
    friend class NeoPicRaster;
public:
    const std::uint64_t id = nextId++;
    static bool Valid(Size s) {
        return s.width > 0 && s.height > 0 && s.width <= 32768 && s.height <= 32768
            && std::int64_t{s.width} * s.height <= 67108864;
    }
    explicit NeoPicPixels(Size s) : size(s) {
        if (!Valid(s)) throw std::invalid_argument("Invalid NeoPic texture size");
        pixels.resize(std::size_t(s.width) * s.height);
    }
    std::uint32_t* Data() { return pixels.data(); }
    const std::uint32_t* Data() const { return pixels.data(); }
    Size GetSize() const override { return size; }
    bool IsValid() const override { return !pixels.empty(); }
    bool IsHardware() const override { return false; }
    bool IsTransparent() const override {
        return std::none_of(pixels.begin(), pixels.end(), [](auto argb) { return argb >> 24; });
    }
    SurfaceMemUsage GetEstimateMemUsage() const override { return {(pixels.size() * 4) >> 20, 0}; }

    // RGBA bytes for glTexSubImage2D, independent of Java buffer byte order.
    void Upload(std::uint8_t* out, std::size_t capacity, bool premultiply) const {
        if (!out || capacity < pixels.size() * 4) throw std::invalid_argument("Short RGBA buffer");
        for (auto p : pixels) {
            const auto a = p >> 24;
            for (int shift : {16, 8, 0}) {
                const auto c = (p >> shift) & 255;
                *out++ = static_cast<std::uint8_t>(premultiply ? (c * a + 127) / 255 : c);
            }
            *out++ = static_cast<std::uint8_t>(a);
        }
    }
};

class NeoPicRaster final : public NeoPicRenderer {
    using Image = NeoPicPixels;
    std::shared_ptr<Image> target;
    static const Image& Native(const NeoPicTexture& texture) { return dynamic_cast<const Image&>(texture); }
    static std::shared_ptr<Image> Allocate(Size s) {
        return Image::Valid(s) ? std::make_shared<Image>(s) : nullptr;
    }

    static void Blit(const Image& src, Image& dst, Rect r, bool stretch) {
        const auto [sw, sh] = src.GetSize();
        const auto [dw, dh] = dst.GetSize();
        const int w = std::min({r.width, dw - r.x, stretch ? r.width : sw});
        const int h = std::min({r.height, dh - r.y, stretch ? r.height : sh});
        const int left = std::max(0, -r.x);
        if (w <= left) return;
        for (int y = std::max(0, -r.y); y < h; ++y) {
            const int sy = stretch ? y * sh / r.height : y;
            const auto* row = src.Data() + sy * sw;
            auto* out = dst.Data() + (r.y + y) * dw + (r.x + left);
            if (!stretch || sw == r.width) std::copy(row + left, row + w, out);
            else for (int x = left; x < w; ++x) *out++ = row[x * sw / r.width];
        }
    }

    void Draw(const NeoPicTexture& source, int x, int y, const Transform& t) override {
        const auto& image = Native(source);
        frame = {image.id, x, y, image.GetSize(), t};
    }
    bool Begin(Size size) override {
        target = Allocate(size);
        return target != nullptr;
    }
    bool DrawTile(const NeoPicTexture& source, Rect r, bool stretch) override {
        if (!target) return false;
        Blit(Native(source), *target, r, stretch);
        return true;
    }
    void End() noexcept override {}
    NeoPicTextureHandle Snapshot() override { return std::exchange(target, {}); }

public:
    struct Frame {
        std::uint64_t id;
        int x, y;
        Size size;
        Transform transform;
    } frame{};

    NeoPicTextureHandle Mirror(const NeoPicTexture& input, bool horizontal) override {
        const auto& src = Native(input);
        const auto [w, h] = src.GetSize();
        auto dst = Allocate(src.GetSize());
        for (int y = 0; y < h; ++y) {
            const auto* row = src.Data() + y * w;
            if (horizontal) std::reverse_copy(row, row + w, dst->Data() + y * w);
            else std::copy_n(row, w, dst->Data() + (h - 1 - y) * w);
        }
        return dst;
    }

    NeoPicTextureHandle OffsetImage(const NeoPicTexture& input, int x, int y, bool wrap) override {
        const auto& src = Native(input);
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

    NeoPicTextureHandle Mosaic(const NeoPicTexture& input, Size size) override {
        const auto& src = Native(input);
        auto dst = Allocate(size);
        if (!dst) return {};
        const auto [w, h] = src.GetSize();
        for (int y = 0; y < size.height; y += h)
            for (int x = 0; x < size.width; x += w)
                Blit(src, *dst, {x,y,w,h}, false);
        return dst;
    }

    static Size Bounds(Size scaled, float angle, int& hx, int& hy) {
        const auto rad = angle * std::numbers::pi / 180.0;
        RotateFunction::RotatePoint(rad, &hx, &hy, scaled.width, scaled.height);
        const double c = std::abs(std::cos(rad)), s = std::abs(std::sin(rad));
        return {int(std::ceil(scaled.width*c + scaled.height*s - 1e-7)),
                int(std::ceil(scaled.width*s + scaled.height*c - 1e-7))};
    }

    std::shared_ptr<Image> Transformed(const NeoPicTexture& input, const Transform& t, int& hx, int& hy);
    static std::shared_ptr<Image> Resize(const Image& image, Size size);
    static std::shared_ptr<Image> ChangeAlpha(const Image& image, int color, int alpha);
    static std::shared_ptr<Image> StackBlur(const Image& image, int radius, float scale, int divide);
    static std::shared_ptr<Image> Perspective(const Image& image, const std::wstring& matrix, int& hx, int& hy);
    void WithTransformedBitmap(const NeoPicTexture& input, const Transform& t,
                               const BitmapCallback& callback) override;
};
