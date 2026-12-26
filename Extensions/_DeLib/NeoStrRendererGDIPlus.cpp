#include "NeoStrRendererGDIPlus.h"
#include "NeoStrDefinitions.h"
#include "UnicodeConversion.h"

NeoStrRendererGDIPlus::NeoStrRendererGDIPlus(NeoStrFrameSink<Bitmap>& sink, const LOGFONT& base,
    NeoStrContextGDIPlus* context, NeoStrFontCacheGDIPlus* cache)
    : sink(sink), base(base), context(context), cache(cache) {
    if (!context) {
        ownedContext = std::make_unique<NeoStrContextGDIPlus>();
        this->context = ownedContext.get();
        this->context->Initialize();
    }
    if (!cache) {
        ownedCache = std::make_unique<NeoStrFontCacheGDIPlus>();
        this->cache = ownedCache.get();
        this->cache->SetContext(this->context);
        this->cache->Alloc();
    }
    brush = std::make_unique<SolidBrush>(Color(0, 0, 0, 0));
}

NeoStrRendererGDIPlus::~NeoStrRendererGDIPlus() {
    brush.reset();
    graphics.reset();
    bitmap.reset();
    if (ownedCache) ownedCache->Release();
    if (ownedContext) ownedContext->Shutdown();
}

NeoStrFontStyle NeoStrRendererGDIPlus::InitialStyle() const {
    return {to_utf32_string(std::wstring_view(base.lfFaceName, wcsnlen(base.lfFaceName, LF_FACESIZE))),
        static_cast<int>(base.lfHeight), static_cast<int>(base.lfWeight),
        base.lfItalic != 0, base.lfUnderline != 0, base.lfStrikeOut != 0};
}

LOGFONT NeoStrRendererGDIPlus::NativeFont(const NeoStrFontStyle& style) const {
    auto font = base;
    std::fill_n(font.lfFaceName, LF_FACESIZE, L'\0');
    const auto face = utf32_to_wide(style.face);
    auto length = (std::min)(face.size(), size_t(LF_FACESIZE - 1));
    if (length && face[length - 1] >= 0xd800 && face[length - 1] <= 0xdbff) --length;
    face.copy(font.lfFaceName, length);
    font.lfHeight = style.height;
    font.lfWeight = style.weight;
    font.lfItalic = style.italic;
    font.lfUnderline = style.underline;
    font.lfStrikeOut = style.strikeOut;
    return font;
}

int NeoStrRendererGDIPlus::ScreenDpi() {
    const auto dc = GetDC(nullptr);
    if (!dc) return LogicalDpi;
    const auto dpi = GetDeviceCaps(dc, LOGPIXELSY);
    ReleaseDC(nullptr, dc);
    return dpi > 0 ? dpi : LogicalDpi;
}

namespace {
    LOGFONT ConvertFontDpi(LOGFONT font, int from, int to) {
        if (from <= 0 || to <= 0 || from == to) return font;
        // Recover integral point sizes before rounding again. For example,
        // 11 pt is 18 px at 120 DPI but 15 px at 96 DPI. Direct scaling would give 14.
        const auto points = MulDiv(font.lfHeight, 72, from);
        font.lfHeight = MulDiv(points, from, 72) == font.lfHeight
            ? MulDiv(points, to, 72) : MulDiv(font.lfHeight, to, from);
        font.lfWidth = MulDiv(font.lfWidth, to, from);
        return font;
    }
}

LOGFONT NeoStrRendererGDIPlus::FromFusion(LOGFONT font, int dpi) {
    return ConvertFontDpi(font, dpi, LogicalDpi);
}

LOGFONT NeoStrRendererGDIPlus::ToFusion(LOGFONT font, int dpi) {
    return ConvertFontDpi(font, LogicalDpi, dpi);
}

CharSize NeoStrRendererGDIPlus::Measure(char32_t ch, const NeoStrFontStyle& style) {
    return cache->GetCharSize(ch, NeoStrFontInfoGDIPlus(NativeFont(style)));
}

NeoStrFontMetrics NeoStrRendererGDIPlus::Metrics(const NeoStrFontStyle& style) {
    const auto& tm = cache->GetCharSizeCacheItem(NativeFont(style)).tm;
    return {tm.tmDescent, tm.tmExternalLeading};
}

bool NeoStrRendererGDIPlus::Begin(int width, int height) {
    width = (std::min)(width, static_cast<int>(D3D11_TEXTURE_SIZE));
    height = (std::min)(height, static_cast<int>(D3D11_TEXTURE_SIZE));
    graphics.reset();
    target = nullptr;
    if (width <= 0 || height <= 0) return false;
    if (!bitmap || bitmap->GetWidth() < static_cast<UINT>(width)
        || bitmap->GetHeight() < static_cast<UINT>(height)) {
        bitmap = std::make_unique<Bitmap>(width, height, PixelFormat32bppARGB);
        if (bitmap->GetLastStatus() != Gdiplus::Ok) {
            bitmap.reset();
            return false;
        }
    }
    graphics = std::make_unique<Graphics>(bitmap.get());
    target = graphics.get();
    if (target->Clear(Color(0, 0, 0, 0)) != Gdiplus::Ok) return false;
    target->SetTextRenderingHint(hint);
    target->SetSmoothingMode(smoothing);
    target->SetPixelOffsetMode(pixelOffset);
    return true;
}

void NeoStrRendererGDIPlus::SelectFont(const NeoStrFontStyle& style) {
    selected = static_cast<Font*>(cache->GetFont(NeoStrFontInfoGDIPlus(NativeFont(style))));
}

void NeoStrRendererGDIPlus::Draw(char32_t ch, float x, float y, std::uint32_t argb,
    const CharSize* debugBounds) {
    brush->SetColor(Color(argb));
    const auto units = utf32_to_wide({&ch, 1});
    target->DrawString(units.data(), static_cast<INT>(units.size()), selected,
        PointF(x, y), StringFormat::GenericTypographic(), brush.get());
    if (debugBounds) {
        Pen pen(brush.get(), 1);
        target->DrawRectangle(&pen, x, y, static_cast<float>(debugBounds->width),
            static_cast<float>(debugBounds->height));
    }
}

bool NeoStrRendererGDIPlus::Submit() {
    if (!graphics || !bitmap) return false;
    target = nullptr;
    graphics.reset();
#ifdef _BLUR
    const int width = bitmap->GetWidth();
    const int height = bitmap->GetHeight();
    Blur blur;
    BlurParams params{5, FALSE};
    RECT area{0, 0, width, height};
    blur.SetParameters(&params);
    bitmap->ApplyEffect(&blur, &area);
#endif
    return sink.Submit(*bitmap);
}
