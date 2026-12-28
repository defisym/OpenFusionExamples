#include "NeoPicRaster.h"

void NeoPicRaster::WithTransformedBitmap(const NeoPicTexture& input, const Transform& t,
                                                  const BitmapCallback& callback) {
    int hx, hy;
    if (auto result = Transformed(input,t,hx,hy)) callback(*result,hx,hy);
}

std::shared_ptr<NeoPicPixels> NeoPicRaster::Transformed(const NeoPicTexture& input, const Transform& t,
                                                  int& hx, int& hy) {
    const auto& src = Native(input);
    const auto [w,h] = src.GetSize();
    const auto sx = std::abs(t.scaleX), sy = std::abs(t.scaleY);
    if (!sx || !sy) return {};
    hx = int(t.hotX * sx);
    hy = int(t.hotY * sy);
    const auto size = Bounds(t.Scaled(src.GetSize()), t.angle, hx, hy);
    auto dst = Raster::Allocate(size);
    if (!dst) return {};
    const auto rad = t.angle * std::numbers::pi / 180.;
    const auto c = std::cos(rad), s = std::sin(rad);
    for (int y = 0; y < size.height; ++y) {
        for (int x = 0; x < size.width; ++x) {
            const auto dx = x + .5 - hx, dy = y + .5 - hy;
            const auto u = (c*dx - s*dy)/sx + t.hotX, v = (s*dx + c*dy)/sy + t.hotY;
            if (u < 0 || u >= w || v < 0 || v >= h) continue;
            dst->Data()[y * size.width + x] = t.resample ? Raster::Filter(src,u,v) : src.Data()[int(v)*w + int(u)];
        }
    }
    return dst;
}
