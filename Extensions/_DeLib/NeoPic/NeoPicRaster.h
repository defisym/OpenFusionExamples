#pragma once

#include "NeoPicRenderer.h"
#include "HotSpot.h"
#include "Graphics/Raster.h"
#include <numbers>

using NeoPicPixels = ofe::graphics::PixelBuffer;

class NeoPicRaster final : public NeoPicRenderer {
    using Image = NeoPicPixels;
    std::shared_ptr<Image> target;
    static const Image& Native(const NeoPicTexture& texture) { return dynamic_cast<const Image&>(texture); }
    using Raster = ofe::graphics::Raster;

    void Draw(const NeoPicTexture& source, int x, int y, const Transform& t) override {
        const auto& image = Native(source);
        frame = {image.id, x, y, image.GetSize(), t};
    }
    bool Begin(Size size) override {
        target = Raster::Allocate(size);
        return target != nullptr;
    }
    bool DrawTile(const NeoPicTexture& source, Rect r, bool stretch) override {
        if (!target) return false;
        Raster::Blit(Native(source), *target, {r.x,r.y,r.width,r.height}, stretch);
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
        return Raster::Mirror(Native(input), horizontal);
    }
    NeoPicTextureHandle OffsetImage(const NeoPicTexture& input, int x, int y, bool wrap) override {
        return Raster::OffsetImage(Native(input), x, y, wrap);
    }
    NeoPicTextureHandle Mosaic(const NeoPicTexture& input, Size size) override {
        return Raster::Mosaic(Native(input), size);
    }

    static Size Bounds(Size scaled, float angle, int& hx, int& hy) {
        const auto rad = angle * std::numbers::pi / 180.0;
        RotateFunction::RotatePoint(rad, &hx, &hy, scaled.width, scaled.height);
        const double c = std::abs(std::cos(rad)), s = std::abs(std::sin(rad));
        return {int(std::ceil(scaled.width*c + scaled.height*s - 1e-7)),
                int(std::ceil(scaled.width*s + scaled.height*c - 1e-7))};
    }

    std::shared_ptr<Image> Transformed(const NeoPicTexture& input, const Transform& t, int& hx, int& hy);
    void WithTransformedBitmap(const NeoPicTexture& input, const Transform& t,
                               const BitmapCallback& callback) override;
};
