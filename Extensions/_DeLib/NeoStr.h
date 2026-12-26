#pragma once

// Windows compatibility entry point. The layout engine only borrows the
// renderer, word-break cache and adapter. Construct them before its base.
#pragma push_macro("Font")
#pragma push_macro("fpFont")
#undef Font
#undef fpFont

#include "NeoStrCore.h"
#include "NeoStrRendererGDIPlus.h"
#include "NeoStrAdapterFusion.h"

struct NeoStrWindows {
    NeoStrRendererGDIPlus glyphs;
    NeoStrAdapterFusion fusion;

    NeoStrWindows(const LOGFONT& font, NeoStrContextGDIPlus* context,
        NeoStrFontCacheGDIPlus* cache, NeoStrAdapterFusion::IConData* icons)
        : glyphs(font, context, cache), fusion(icons) {}
};

class NeoStr : private NeoStrWindows, public NeoStrCore {
    bool frameReady = false;

    static NeoStrRect Bounds(const RECT& rect) {
        return {rect.left, rect.top, rect.right, rect.bottom};
    }
public:
    using IConData = NeoStrAdapterFusion::IConData;
    using IConLib = NeoStrAdapterFusion::IConLib;
    using IConParamParser = NeoStrAdapterFusion::IConParamParser;
    using BlitOptions = NeoStrAdapterFusion::BlitOptions;

    NeoStr(const LOGFONT& font, COLORREF color, DWORD flags, const NeoStr* other)
        : NeoStr(font, color, flags, other->glyphs.Context(), other->glyphs.Cache(),
            other->fusion.Icons()) {}

    NeoStr(const LOGFONT& font, COLORREF color, DWORD flags,
        NeoStrContextGDIPlus* context = nullptr, NeoStrFontCacheGDIPlus* cache = nullptr,
        IConData* icons = nullptr, NeoStrFormatDefinitions* definitions = nullptr)
        : NeoStrWindows(font, context, cache, icons),
          NeoStrCore(glyphs, fusion, *glyphs.Cache()->pWordBreakCache,
              glyphs.InitialStyle(), GetDWORD(GetColor(color, false)), flags, definitions) {}

    static Color GetColor(std::wstring_view hex) {
        return Color(_h2d(hex.data(), hex.size()));
    }

    static Color GetColor(DWORD color, bool alpha) {
        return alpha ? Color(color)
                     : Color(255, GetRValue(color), GetGValue(color), GetBValue(color));
    }

    static DWORD GetDWORD(Color color) { return color.GetValue(); }

    static COLORREF GetColor(DWORD argb) {
        return RGB((argb >> 16) & 255, (argb >> 8) & 255, argb & 255);
    }

    void SetColor(DWORD color, bool alpha = false) {
        SetArgb(alpha ? color : GetDWORD(GetColor(color, false)));
    }

    void LinkObject(LPRO object, const IConParamParser& parser) {
        fusion.LinkObject(object, parser);
    }
    void SetHWA(int driver, bool premultiply) { fusion.SetHWA(driver, premultiply); }
    void SetHotSpot(int x = 0, int y = 0) { fusion.SetHotSpot(x, y); }
    void SetScale(float x = 1, float y = 1) { fusion.SetScale(x, y); }
    void SetAngle(float angle = 0) { fusion.SetAngle(angle); }

    void SetSmooth(Gdiplus::TextRenderingHint hint = Gdiplus::TextRenderingHintAntiAlias,
        Gdiplus::SmoothingMode smoothing = Gdiplus::SmoothingModeHighQuality,
        Gdiplus::PixelOffsetMode pixelOffset = Gdiplus::PixelOffsetModeHalf) {
        glyphs.hint = hint;
        glyphs.smoothing = smoothing;
        glyphs.pixelOffset = pixelOffset;
    }

    void CopyProperties(const NeoStr* other) {
        NeoStrCore::CopyProperties(other);
        const auto icons = other->fusion.Icons();
        LinkObject(icons->pIConObject, icons->iconParamParser);
        SetSmooth(other->glyphs.hint, other->glyphs.smoothing, other->glyphs.pixelOffset);
    }

    struct RenderOptions : NeoStrCore::RenderOptions {
        using GraphicCallback = std::function<Graphics*()>;
        GraphicCallback graphicCallback;

        void UpdateRenderCallback(const PositionCallback& position, const GraphicCallback& graphic) {
            positionCallback = position;
            graphicCallback = graphic;
        }
    };

    CharPos CalculateRange(LPRECT rect) {
        const auto bounds = Bounds(*rect);
        return NeoStrCore::CalculateRange(&bounds);
    }

    void RenderPerChar(LPRECT rect, RenderOptions& options) {
        const auto bounds = Bounds(*rect);
        if (!HasText()) return;
        auto* target = options.graphicCallback ? options.graphicCallback() : nullptr;
        if (!target) {
            frameReady = NeoStrCore::RenderPerChar(&bounds, options);
            return;
        }
        glyphs.SetExternalTarget(target);
        RenderInto(&bounds, options);
        glyphs.SetExternalTarget(nullptr);
    }

    void BlitResult(LPSURFACE dst, LPRECT rect, BlitOptions& options) const {
        if (HasText() && frameReady) fusion.BlitResult(dst, rect, options, BorderX(), BorderY(), StartY());
    }
};

#pragma pop_macro("fpFont")
#pragma pop_macro("Font")
