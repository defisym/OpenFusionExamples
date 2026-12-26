#include "NeoPicRaster.h"

namespace {
using Image = NeoPicPixels;

// Sample in premultiplied space to avoid color fringes at transparent edges.
std::uint32_t Filter(const Image& src, double x, double y) {
    const auto [w,h] = src.GetSize();
    x = std::clamp(x - .5, 0., w - 1.);
    y = std::clamp(y - .5, 0., h - 1.);
    int x0 = int(x), y0 = int(y);
    double alpha = 0, channels[3]{};
    for (int j = 0; j <= 1; ++j) {
        for (int i = 0; i <= 1; ++i) {
            auto pixel = src.Data()[std::min(y0+j,h-1)*w + std::min(x0+i,w-1)];
            double a = (pixel >> 24) * (i ? x-x0 : 1-x+x0) * (j ? y-y0 : 1-y+y0);
            alpha += a;
            for (int k = 0; k < 3; ++k) channels[k] += ((pixel >> (k*8)) & 255) * a;
        }
    }
    if (alpha < .5) return 0;
    auto result = std::uint32_t(alpha + .5) << 24;
    for (int k = 0; k < 3; ++k) result |= std::uint32_t(channels[k]/alpha + .5) << (k*8);
    return result;
}
}

void NeoPicRaster::WithTransformedBitmap(const NeoPicTexture& input, const Transform& t,
                                                  const BitmapCallback& callback) {
    const auto& src = Native(input);
    const auto [w,h] = src.GetSize();
    const auto sx = std::abs(t.scaleX), sy = std::abs(t.scaleY);
    if (!sx || !sy) return;
    int hx = int(t.hotX * sx), hy = int(t.hotY * sy);
    const auto size = Bounds(t.Scaled(src.GetSize()), t.angle, hx, hy);
    auto dst = Allocate(size);
    if (!dst) return;
    const auto rad = t.angle * std::numbers::pi / 180.;
    const auto c = std::cos(rad), s = std::sin(rad);
    for (int y = 0; y < size.height; ++y) {
        for (int x = 0; x < size.width; ++x) {
            const auto dx = x + .5 - hx, dy = y + .5 - hy;
            const auto u = (c*dx - s*dy)/sx + t.hotX, v = (s*dx + c*dy)/sy + t.hotY;
            if (u < 0 || u >= w || v < 0 || v >= h) continue;
            dst->Data()[y * size.width + x] = t.resample ? Filter(src,u,v) : src.Data()[int(v)*w + int(u)];
        }
    }
    callback(*dst, hx, hy);
}
