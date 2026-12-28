#pragma once

#include "NeoPicTexture.h"

// SDK surfaces only enter the cache through Adopt. Views borrowed from
// ProcessBitmap are scoped to its callback and never become owning handles.
class NeoPicTextureFusion final : public NeoPicTexture {
    std::unique_ptr<cSurface> owned;
    cSurface* surface;

public:
    explicit NeoPicTextureFusion(std::unique_ptr<cSurface> image)
        : owned(std::move(image)), surface(owned.get()) {}
    explicit NeoPicTextureFusion(cSurface& borrowed) : surface(&borrowed) {}

    static NeoPicTextureHandle Adopt(std::unique_ptr<cSurface> image) {
        if (!image || !image->IsValid()) return {};
        return std::make_shared<NeoPicTextureFusion>(std::move(image));
    }
    static NeoPicTextureHandle Adopt(cSurface* image) {
        return Adopt(std::unique_ptr<cSurface>(image));
    }

    static cSurface* Native(const NeoPicTexture& image) {
        const auto* view = dynamic_cast<const NeoPicTextureFusion*>(&image);
        return view ? view->surface : nullptr;
    }
    static cSurface* Native(const NeoPicTextureHandle& handle) {
        return handle ? Native(*handle) : nullptr;
    }

    Size GetSize() const override { return {surface->GetWidth(), surface->GetHeight()}; }
    bool IsValid() const override { return surface && surface->IsValid(); }
    bool IsHardware() const override { return ::IsHWA(surface); }
    bool IsTransparent() const override { return ::IsTransparent(surface) != FALSE; }
    SurfaceMemUsage GetEstimateMemUsage() const override {
        const auto mb = GetEstimateSizeMB(surface);
        return IsHardware() ? SurfaceMemUsage{0, mb} : SurfaceMemUsage{mb, 0};
    }
};
