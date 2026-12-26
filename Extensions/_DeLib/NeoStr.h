#pragma once

// Windows compatibility entry point. The layout engine only borrows the
// renderer, word-break cache and adapter. Construct them before its base.
#pragma push_macro("Font")
#pragma push_macro("fpFont")
#undef Font
#undef fpFont

#include "NeoStrCore.h"
#include "UnicodeConversion.h"
#include <optional>
#include "NeoStrRendererGDIPlus.h"
#include "NeoStrAdapterFusion.h"
#ifdef NEOSTR_HARFBUZZ_GPU
#include "NeoStrRendererHarfBuzz.h"
#endif

struct NeoStrWindows {
    NeoStrAdapterFusion fusion;
#ifdef NEOSTR_HARFBUZZ_GPU
    NeoStrRendererHarfBuzz glyphs;
#else
    NeoStrRendererGDIPlus glyphs;
#endif

    NeoStrWindows(const LOGFONT& font, NeoStrContextGDIPlus* context,
        NeoStrFontCacheGDIPlus* cache, NeoStrAdapterFusion::IConData* icons)
        : fusion(icons), glyphs(fusion,
#ifdef NEOSTR_HARFBUZZ_GPU
            fusion,
#endif
            font, context, cache) {}
};

class NeoStr : private NeoStrWindows, public NeoStrCore {
    bool frameReady = false;
    std::wstring nativeRaw, nativeText;
    std::optional<std::wstring> legacyPrefix;
    UnicodeIndexMap rawUnits, textUnits;

    static NeoStrRect Bounds(const RECT& rect) {
        return {rect.left, rect.top, rect.right, rect.bottom};
    }
public:
    using ControlParams = NeoStrAdapterFusion::ControlParams;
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

    bool DefineFormat(std::wstring_view expression) {
        return NeoStrCore::DefineFormat(to_utf32_string(expression));
    }

    // Fusion uses UTF-16 offsets in both the original and the filtered text.
    void GetFormat(const wchar_t* input, size_t flags = FORMAT_IGNORE_DEFAULTFLAG,
        bool forced = false, size_t operation = 0, size_t limit = 0) {
        const std::wstring_view text = input ? input : L"";
        const bool changed = rawUnits.offsets.empty() || text != nativeRaw;
        std::u32string decoded;
        if (changed) {
#ifdef NEOSTR_HARFBUZZ_GPU
            glyphs.ReleaseGeometry();
#endif
            nativeRaw.assign(text);
            decoded = to_utf32_string(nativeRaw, &rawUnits);
        }
        legacyPrefix.reset();
        const auto points = changed ? std::u32string_view(decoded) : NeoStrCore::GetRawText();
        if (NeoStrCore::GetFormat(points, flags, forced || changed)) {
            nativeText = utf32_to_wide(NeoStrCore::GetText(), &textUnits);
        }
        // Preserve the original prefix operation for callers using its exception API.
        if ((operation & FORMAT_OPERATION_GetRawStringByFilteredStringLength) && limit <= nativeText.size()) {
            legacyPrefix.emplace(RawPrefix(limit));
            throw NeoStrFormatException("Get Raw String By Filtered String Length",
                FORMAT_OPERATION_GetRawStringByFilteredStringLength);
        }
    }

    std::wstring_view RawPrefix(size_t filteredUnits) const {
        const auto points = textUnits.prefixLength(filteredUnits);
        const auto end = rawUnits.sourceOffset(RawPrefixEnd(points));
        return std::wstring_view(nativeRaw).substr(0, end);
    }

    const wchar_t* GetRawText() const { return legacyPrefix ? legacyPrefix->c_str() : nativeRaw.c_str(); }
    const wchar_t* GetText() const { return nativeText.c_str(); }

    size_t SourceOffset(size_t filteredPoint) const {
        return rawUnits.sourceOffset(RawIndex(filteredPoint));
    }

    CharPos GetCharPos(size_t unit) const {
        return NeoStrCore::GetCharPos(textUnits.codePointAt(unit));
    }

    size_t OverlapTrigger(int x, int y, const wchar_t* name = nullptr) {
        return NeoStrCore::OverlapTrigger(x, y, name ? to_utf32_string(name).c_str() : nullptr);
    }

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
    void SetHWA(int driver, bool premultiply, cSurface* screen = nullptr) {
        fusion.SetHWA(driver, premultiply);
#ifdef NEOSTR_HARFBUZZ_GPU
        glyphs.EnableGPU(fusion.EnableDirect(screen));
#endif
    }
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
        size_t tagCallbackIndex = static_cast<size_t>(-1);

        bool UpdateTagCallbackIndex(const NeoStr* text) {
            if (!text) return false;
            const auto length = text->nativeRaw.size();
            const auto index = length ? length - 1 : 0;
            return std::exchange(tagCallbackIndex, index) != index;
        }

        using NativeTagCallback = std::function<void(const std::wstring&, const std::vector<std::wstring>&)>;
        void UpdateTagCallback(const NativeTagCallback& callback) {
            if (!callback) {
                NeoStrCore::RenderOptions::UpdateTagCallback(nullptr);
                return;
            }
            NeoStrCore::RenderOptions::UpdateTagCallback([callback](const auto& name, const auto& args) {
                std::vector<std::wstring> native;
                native.reserve(args.size());
                for (const auto& arg : args) native.push_back(utf32_to_wide(arg));
                callback(utf32_to_wide(name), native);
            });
        }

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
        options.tagCallbackPoint = rawUnits.codePointAt(options.tagCallbackIndex);
        auto* target = options.graphicCallback ? options.graphicCallback() : nullptr;
        if (!target) {
            frameReady = NeoStrCore::RenderPerChar(&bounds, options);
#ifdef NEOSTR_HARFBUZZ_GPU
            if (!GetShakeUpdateState() && options.visibleRatio >= 1) glyphs.ReleaseGeometry();
#endif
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
