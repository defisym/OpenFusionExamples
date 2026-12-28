#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <functional>
#include <memory>
#include <utility>

#include "NeoPicCache.h"

// The shared layer selects textures and lays out tiles. An adapter only
// materializes missing resources and submits the resulting draw calls.
class NeoPicRenderer {
public:
    using Size = NeoPicTexture::Size;
    struct Transform {
        float scaleX, scaleY, angle;
        int hotX, hotY;
        bool resample;

        Size Scaled(Size original) const {
            return { static_cast<int>(original.width * std::abs(scaleX)),
                     static_cast<int>(original.height * std::abs(scaleY)) };
        }
    };
    struct Rect { int x, y, width, height; };
    using Tiles = std::array<NeoPicTextureHandle, 9>; // row-major, top left through bottom right
    using BitmapCallback = std::function<void(const NeoPicTexture&, int, int)>;

    virtual ~NeoPicRenderer() = default;
    virtual NeoPicTextureHandle Mirror(const NeoPicTexture& source, bool horizontal) = 0;

    bool Select(NeoPicPicture& picture, const Transform& transform) {
        return picture.Select(transform.scaleX < 0, transform.scaleY < 0,
            [this](const NeoPicTexture& source, bool horizontal) {
                return Mirror(source, horizontal);
            });
    }

    // Scales are signed. The hotspot is in source coordinates. The runtime
    // retains its native ink effect and any associated shader resources.
    void Display(NeoPicPicture& picture, int x, int y, int scrollX, int scrollY, const Transform& transform) {
        if (Select(picture, transform))
            Draw(*picture.Source(), x - scrollX, y - scrollY, transform);
    }

    // The bitmap and its rotated hotspot are lent for the synchronous callback.
    virtual void WithTransformedBitmap(const NeoPicTexture& source, const Transform& transform,
                                       const BitmapCallback& callback) = 0;
    virtual NeoPicTextureHandle OffsetImage(const NeoPicTexture& source, int x, int y, bool wrap) = 0;
    virtual NeoPicTextureHandle Mosaic(const NeoPicTexture& source, Size size) = 0;

    struct SliceResult {
        NeoPicTextureHandle image;
        float scaleX = 1, scaleY = 1;
    };

    // The offscreen target stays with the backend. Publish an independent
    // image only after a complete draw. Failed draws remain dirty for retry.
    SliceResult RenderNineSlice(const Tiles& tiles, Size requested, bool stretch,
                                bool reload, const Transform& transform) {
        if (reload) {
            cached = {};
            minimum = {};
        }
        Size target = TargetSize(requested);
        if (cached.width && cached == target && cachedStretch == stretch) {
            bool unchanged = true;
            for (std::size_t i = 0; i < tiles.size(); ++i)
                if (!tiles[i] || cachedTiles[i].lock() != tiles[i]) {
                    unchanged = false;
                    break;
                }
            if (unchanged) return {};
        }

        cached = {};
        std::array<Size, 9> sizes;
        for (std::size_t i = 0; i < tiles.size(); ++i) {
            if (!tiles[i] || !tiles[i]->IsValid()) return {};
            sizes[i] = tiles[i]->GetSize();
            if (sizes[i].width <= 0 || sizes[i].height <= 0) return {};
        }
        minimum = {sizes[0].width + sizes[2].width, sizes[0].height + sizes[6].height};
        target = TargetSize(requested);
        if (!Begin(target)) return {};
        {
            struct Finish {
                NeoPicRenderer& renderer;
                ~Finish() { renderer.End(); }
            } finish{*this};
            if (!Compose(tiles, sizes, target, stretch)) return {};
        }
        auto image = Snapshot();
        if (!image) return {};
        for (std::size_t i = 0; i < tiles.size(); ++i) cachedTiles[i] = tiles[i];
        cached = target;
        cachedStretch = stretch;
        // Preserve NeoPic's existing minimum-size scale adjustment.
        auto adjust = [](int wanted, int rendered, int minSize, float scale) {
            return rendered == minSize ? static_cast<float>(wanted) / minSize
                                       : std::copysign(1.0f, scale);
        };
        return {std::move(image),
                adjust(requested.width, target.width, minimum.width, transform.scaleX),
                adjust(requested.height, target.height, minimum.height, transform.scaleY)};
    }

protected:
    virtual void Draw(const NeoPicTexture& input, int x, int y, const Transform& transform) = 0;
    virtual bool Begin(Size target) = 0;
    // In tiled mode the rectangle clips the source from its top left.
    virtual bool DrawTile(const NeoPicTexture& source, Rect destination, bool stretch) = 0;
    virtual void End() noexcept = 0;
    virtual NeoPicTextureHandle Snapshot() = 0;

private:
    std::array<std::weak_ptr<NeoPicTexture>, 9> cachedTiles;
    Size cached, minimum;
    bool cachedStretch = false;

    Size TargetSize(Size requested) const {
        return {(std::max)(requested.width, minimum.width),
                (std::max)(requested.height, minimum.height)};
    }

    // A row and a column use the same three-part repeat calculation. Full
    // blits use the leading tile's clip extent, as in the original Fusion loop.
    template<class Emit>
    static bool Repeat(int total, int first, int middle, int last, Emit emit) {
        const int span = total - first - last;
        if (span < 0) return false;
        bool ok = emit(0, 0, first);
        int pos = first;
        for (int i = 0; i < span / middle; ++i, pos += middle)
            ok &= emit(1, pos, first);
        if (const int extra = span % middle)
            ok &= emit(1, pos, extra);
        ok &= emit(2, total - last, first);
        return ok;
    }

    bool Compose(const Tiles& tiles, const std::array<Size, 9>& sizes, Size target, bool stretch) {
        auto row = [&](int r, int y, int height) {
            const int i = r * 3;
            auto draw = [&](int col, int x, int width) {
                return DrawTile(*tiles[i + col], {x, y, width, height}, stretch);
            };
            const int left = sizes[i].width, right = sizes[i + 2].width;
            if (!stretch) return Repeat(target.width, left, sizes[i + 1].width, right, draw);
            bool ok = draw(0, 0, left);
            if (target.width > minimum.width) ok &= draw(1, left, target.width - minimum.width);
            ok &= draw(2, target.width - right, right);
            return ok;
        };
        const int top = sizes[0].height, bottom = sizes[6].height;
        if (!stretch) return Repeat(target.height, top, sizes[3].height, bottom, row);
        bool ok = row(0, 0, top);
        if (target.height > minimum.height) ok &= row(1, top, target.height - minimum.height);
        ok &= row(2, target.height - bottom, bottom);
        return ok;
    }
};
