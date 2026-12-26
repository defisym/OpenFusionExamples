#pragma once

#include "NeoStrRenderer.h"
#include "NeoStrAdapter.h"
#include "NeoStrContextGDIPlus.h"
#include "NeoStrFontCacheGDIPlus.h"

// No Fusion headers, surfaces, objects or hardware driver dependencies.
class NeoStrRendererGDIPlus : public NeoStrRenderer {
    NeoStrFrameSink<Bitmap>& sink;
    LOGFONT base;
    std::unique_ptr<NeoStrContextGDIPlus> ownedContext;
    std::unique_ptr<NeoStrFontCacheGDIPlus> ownedCache;
    NeoStrContextGDIPlus* context;
    NeoStrFontCacheGDIPlus* cache;
    std::unique_ptr<Bitmap> bitmap;
    std::unique_ptr<Graphics> graphics;
    std::unique_ptr<SolidBrush> brush;
    Graphics* target = nullptr;
    Font* selected = nullptr;

protected:
    LOGFONT NativeFont(const NeoStrFontStyle& style) const;

public:
    Gdiplus::TextRenderingHint hint = Gdiplus::TextRenderingHintAntiAlias;
    Gdiplus::SmoothingMode smoothing = Gdiplus::SmoothingModeHighQuality;
    Gdiplus::PixelOffsetMode pixelOffset = Gdiplus::PixelOffsetModeHalf;

    NeoStrRendererGDIPlus(NeoStrFrameSink<Bitmap>& sink, const LOGFONT& base,
        NeoStrContextGDIPlus* context,
        NeoStrFontCacheGDIPlus* cache);
    ~NeoStrRendererGDIPlus() override;
    NeoStrContextGDIPlus* Context() const { return context; }
    NeoStrFontCacheGDIPlus* Cache() const { return cache; }
    NeoStrFontStyle InitialStyle() const;
    // LOGFONTs stored by NeoStr are logical. Only the Fusion font callbacks
    // exchange heights expressed in Windows device units.
    static int ScreenDpi();
    static LOGFONT FromFusion(LOGFONT font, int dpi = ScreenDpi());
    static LOGFONT ToFusion(LOGFONT font, int dpi = ScreenDpi());
    CharSize Measure(char32_t ch, const NeoStrFontStyle& style) override;
    NeoStrFontMetrics Metrics(const NeoStrFontStyle& style) override;
    bool Begin(int width, int height) override;
    void SelectFont(const NeoStrFontStyle& style) override;
    void Draw(char32_t ch, float x, float y, std::uint32_t argb, const CharSize* debugBounds) override;
    bool Submit() override;
    void SetExternalTarget(Graphics* external) { target = external; }
};
