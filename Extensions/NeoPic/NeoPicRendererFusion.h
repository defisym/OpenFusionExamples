#pragma once

#include "NeoPicRenderer.h"

#include "NeoPicTextureFusion.h"

// The only persistent native drawing resource here is the offscreen target.
class NeoPicRendererFusion final : public NeoPicRenderer {
    LPRDATA rdPtr;
    std::unique_ptr<cSurface> target;

    std::unique_ptr<cSurface> NewTarget(cSurface& source, Size size) const {
        std::unique_ptr<cSurface> result(rdPtr->HWA
            ? CreateHWASurface(rdPtr, source.GetDepth(), size.width, size.height, ST_HWA_RTTEXTURE)
            : CreateSurface(source.GetDepth(), size.width, size.height));
        if (!result || !result->IsValid()) return {};
        result->CreateAlpha();
        return result;
    }

    NeoPicTextureHandle Mirror(const NeoPicTexture& input, bool horizontal) override {
        auto source = NeoPicTextureFusion::Native(input);
        if (!source) return {};
        auto flip = [horizontal](cSurface& image) {
            return horizontal ? image.ReverseX() : image.ReverseY();
        };
        std::unique_ptr<cSurface> variant;
        if (rdPtr->pData->bDX11) {
            variant.reset(CreateCloneSurface(rdPtr, source));
            if (!variant || !variant->IsValid() || !flip(*variant)) return {};
        } else {
            // DX9 can change the original texture when flipping a direct clone.
            ProcessBitmap(source, [&](LPSURFACE bitmap) {
                auto copy = std::make_unique<cSurface>();
                copy->Clone(*bitmap);
                if (copy->IsValid() && flip(*copy)) variant = std::move(copy);
            });
            if (!variant) return {};
            if (IsHWA(source) && !IsHWA(variant.get())) variant.reset(ConvertHWATexture(rdPtr, variant.get()));
        }
        return NeoPicTextureFusion::Adopt(std::move(variant));
    }

    bool Blit(cSurface& source, cSurface& dest, int x, int y, const Transform& t,
              BlitMode mode, DWORD flags) const {
        POINT hotspot{t.hotX, t.hotY};
        return source.BlitEx(dest, static_cast<float>(x), static_cast<float>(y),
            std::abs(t.scaleX), std::abs(t.scaleY), 0, 0, source.GetWidth(), source.GetHeight(),
            &hotspot, t.angle, mode, BlitOp(rdPtr->rs.rsEffect & EFFECT_MASK),
            rdPtr->rs.rsEffectParam, flags) != FALSE;
    }

    void Draw(const NeoPicTexture& input, int x, int y, const Transform& t) override {
        auto window = WinGetSurface((int)rdPtr->rHo.hoAdRunHeader->rhIdEditWin);
        if (!window) return;
        auto source = NeoPicTextureFusion::Native(input);
        if (!source) return;
        Blit(*source, *window, x, y, t,
            (rdPtr->rs.rsEffect & EFFECTFLAG_TRANSPARENT) ? BMODE_TRANSP : BMODE_OPAQUE,
            t.resample ? STRF_RESAMPLE : 0);
    }

    bool Begin(Size size) override {
        if (!target || !target->IsValid() || Measure(*target) != size) {
            target.reset(CreateHWASurface(rdPtr, 32, size.width, size.height, ST_HWA_RTTEXTURE));
            if (!target || !target->IsValid()) {
                target.reset();
                return false;
            }
            target->CreateAlpha();
        }
        target->BeginRendering(TRUE, 0);
        return true;
    }

    bool DrawTile(const NeoPicTexture& input, Rect r, bool stretch) override {
        auto image = NeoPicTextureFusion::Native(input);
        if (!image) return false;
        if (stretch)
            return image->Stretch(*target, r.x, r.y, r.width, r.height, BMODE_OPAQUE) == TRUE;
        return image->Blit(*target, r.x, r.y, 0, 0, r.width, r.height, BMODE_OPAQUE) == TRUE;
    }

    void End() noexcept override { target->EndRendering(); }

    NeoPicTextureHandle Snapshot() override {
        std::unique_ptr<cSurface> result(CreateCloneSurface(rdPtr, target.get()));
        if (!result || !result->IsValid()) return {};
        return NeoPicTextureFusion::Adopt(std::move(result));
    }

public:
    explicit NeoPicRendererFusion(LPRDATA object) : rdPtr(object) {}

    static Size Measure(const cSurface& image) {
        return {image.GetWidth(), image.GetHeight()};
    }

    void WithTransformedBitmap(const NeoPicTexture& input, const Transform& t,
                               const BitmapCallback& callback) override {
        auto native = NeoPicTextureFusion::Native(input);
        if (!native) return;
        auto& source = *native;
        auto size = t.Scaled(input.GetSize());
        cSurface::GetSizeOfRotatedRect(&size.width, &size.height, t.angle);
        auto bitmap = NewTarget(source, size);
        if (!bitmap) return;
        ProcessHWA(rdPtr, &source, [&](LPSURFACE texture) {
            bitmap->BeginRendering(TRUE, 0);
            auto surface = texture->GetRenderTargetSurface();
            const auto scaled = t.Scaled(Measure(*texture));
            int x = static_cast<int>(t.hotX * std::abs(t.scaleX));
            int y = static_cast<int>(t.hotY * std::abs(t.scaleY));
            RotatePoint(t.angle, &x, &y, scaled.width, scaled.height);
            const bool ok = Blit(*texture, *bitmap, x, y, t, BMODE_TRANSP,
                                 t.resample ? STRF_RESAMPLE | STRF_COPYALPHA : 0);
            texture->ReleaseRenderTargetSurface(surface);
            bitmap->EndRendering();
            if (ok) ProcessBitmap(rdPtr, bitmap.get(), [&](LPSURFACE result) {
                callback(NeoPicTextureFusion(*result), x, y);
            });
        });
    }

    NeoPicTextureHandle OffsetImage(const NeoPicTexture& input, int x, int y, bool wrap) override {
        auto native = NeoPicTextureFusion::Native(input);
        if (!native) return {};
        auto& source = *native;
        auto result = NewTarget(source, input.GetSize());
        if (!result) return {};
        ProcessHWA(rdPtr, &source, [&](LPSURFACE texture) {
            Offset(texture, result.get(), x, y, wrap);
        });
        // ConvertBitmap returns its argument for a software surface.
        if (IsHWA(result.get())) {
            result.reset(ConvertBitmap(result.get()));
            if (!result || !result->IsValid()) return {};
        }
        return NeoPicTextureFusion::Adopt(std::move(result));
    }

    NeoPicTextureHandle Mosaic(const NeoPicTexture& input, Size size) override {
        auto native = NeoPicTextureFusion::Native(input);
        if (!native || size.width <= 0 || size.height <= 0) return {};
        auto& source = *native;
        std::unique_ptr<cSurface> result(CreateSurface(source.GetDepth(), size.width, size.height));
        if (!result || !result->IsValid()) return {};
        if (source.HasAlpha()) result->CreateAlpha();
        bool complete = false;
        ProcessBitmap(rdPtr, &source, [&](LPSURFACE tile) {
            const auto step = Measure(*tile);
            if (step.width <= 0 || step.height <= 0) return;
            for (int y = 0; y < size.height; y += step.height) {
                for (int x = 0; x < size.width; x += step.width) {
                    if (!tile->Blit(*result, x, y, BMODE_OPAQUE, BOP_COPY, 0, BLTF_COPYALPHA))
                        return;
                }
            }
            complete = true;
        });
        if (!complete) return {};
        return NeoPicTextureFusion::Adopt(std::move(result));
    }
};
