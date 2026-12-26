#include "NeoStrFontCacheGDIPlus.h"
#include "NeoStrDefinitions.h"
#include "UnicodeConversion.h"
#include <format>

#ifdef ENABLE_GDIPLUS

NeoStrFontInfoGDIPlus::NeoStrFontInfoGDIPlus(const LOGFONT& logFont) {
    this->logFont = logFont;
}

bool NeoStrFontCacheGDIPlus::CacheValid() const {
    if (!NeoStrFontCache::CacheValid()) { return false; }
    if (pFontCache == nullptr) { return false; }
    if (pCharSzCacheWithFont == nullptr) { return false; }
    if (pFontCollection == nullptr) { return false; }
    
    return true;
}

void NeoStrFontCacheGDIPlus::Alloc() {
    NeoStrFontCacheGDIPlus::Release();

    NeoStrFontCache::Alloc();
    pFontCache = new FontCache{};
    pCharSzCacheWithFont = new CharSizeCacheWithFont{};
    pFontCollection = new PrivateFontCollection{};
}

void NeoStrFontCacheGDIPlus::Release() {
    NeoStrFontCache::Release();

    if (pFontCache) {
        for (const auto& [key, font] : *pFontCache) delete font;
    }
    delete pFontCache;
    pFontCache = nullptr;

    delete pCharSzCacheWithFont;
    pCharSzCacheWithFont = nullptr;

    delete pFontCollection;
    pFontCollection = nullptr;
}

// reference:
//  https://stackoverflow.com/questions/42595856/fonts-added-with-addfontresourceex-are-not-working-in-gdi
//  https://docs.microsoft.com/zh-cn/windows/win32/api/gdiplusheaders/nf-gdiplusheaders-privatefontcollection-addfontfile
//  https://www.codeproject.com/Articles/42041/How-to-Use-a-Font-Without-Installing-it
//  https://blog.csdn.net/analogous_love/article/details/45845971

bool NeoStrFontCacheGDIPlus::EmbedFontFromFile(const std::filesystem::path& filePath) {    
    auto gdipRet = pFontCollection->AddFontFile(filePath.wstring().c_str());

    return gdipRet == Gdiplus::Status::Ok;
}

bool NeoStrFontCacheGDIPlus::EmbedFontFromMemory(const char* pData, const size_t sz) {
    auto gdipRet = pFontCollection->AddMemoryFont((const PBYTE)pData, (DWORD)sz);

    return gdipRet == Gdiplus::Status::Ok;
}

bool NeoStrFontCacheGDIPlus::HasFont(const NeoStrFontInfo& fontInfo) const {
    const auto& logFont = static_cast<const NeoStrFontInfoGDIPlus&>(fontInfo).logFont;
    return FontEmbed(logFont.lfFaceName);
}

NeoStrFont NeoStrFontCacheGDIPlus::GetFont(const NeoStrFontInfo& fontInfo) const {
    const auto& logFont = static_cast<const NeoStrFontInfoGDIPlus&>(fontInfo).logFont;
    return GetFontPointerWithCache(logFont);
}

CharSize NeoStrFontCacheGDIPlus::GetCharSize(const char32_t wChar,
    const NeoStrFontInfo& fontInfo) {
    const auto& logFont = static_cast<const NeoStrFontInfoGDIPlus&>(fontInfo).logFont;
    return GetCharSizeWithCache(wChar, logFont);
}

Font* NeoStrFontCacheGDIPlus::GetFontPointer(const LOGFONT& logFont) const {
    do {
        if (pFontCollection == nullptr) { break; }

        const int n = pFontCollection->GetFamilyCount();
        if (n == 0) { break; }

        int found;
        auto pFFS = std::make_unique<FontFamily[]>(n);
        pFontCollection->GetFamilies(n, pFFS.get(), &found);

        if (found == 0) { break; }
        wchar_t name[LF_FACESIZE] = { 0 };

        struct MatchedFont {
            FontNameScore score = 0;
            const FontName* pFontName = nullptr;
            const FontFamily* pFamily = nullptr;
        };

        std::vector<MatchedFont> matchNameVec = {};
        matchNameVec.reserve(found);

        const auto fontName = std::wstring(logFont.lfFaceName);

        for (int i = 0; i < found; i++) {
            memset(name, 0, LF_FACESIZE * sizeof(wchar_t));
            pFFS[i].GetFamilyName(name);

            const auto pFontName = GetEmbedFontName(name);
            if (pFontName == nullptr) { continue; }

            const auto score = pFontName->GetMatchScore(fontName);
            if (score == 0) { continue; }

            matchNameVec.emplace_back(score, pFontName, &pFFS[i]);
        }

        if (matchNameVec.empty()) { break; }
        std::ranges::sort(matchNameVec,
            [] (const MatchedFont& l, const MatchedFont& r) {return l.score > r.score; });

        return new Font(matchNameVec.front().pFamily,
            (float)abs(logFont.lfHeight),
            GetFontStyle(logFont),
            Gdiplus::UnitWorld);
    } while (false);

    // use global font collection
    return new Font(logFont.lfFaceName,
        (float)abs(logFont.lfHeight),
        GetFontStyle(logFont),
        Gdiplus::UnitWorld,
        nullptr);
}

Font* NeoStrFontCacheGDIPlus::GetFontPointerWithCache(const LOGFONT& logFont) const {
    const auto logFontHash = LogFontHasher(logFont);
    const auto it = pFontCache->find(logFontHash);

    if (it != pFontCache->end()) {
        return it->second;
    }
    else {
        const auto newFont = GetFontPointer(logFont);
        (*pFontCache)[logFontHash] = newFont;

        return newFont;
    }
}

CharSize NeoStrFontCacheGDIPlus::GetCharSizeWithCache(const char32_t wChar, const LOGFONT& logFont) {
    const auto logFontHash = LogFontHasher(logFont);
    const auto it = pCharSzCacheWithFont->find(logFontHash);

    if (it != pCharSzCacheWithFont->end()) {
        auto& cacheSecond = it->second;
        auto& charCache = cacheSecond.cache;

        const auto charIt = charCache.find(wChar);
        if (charIt != charCache.end()) {
            return charIt->second;
        }
        else {
            const auto sz = measurement == Measurement::GDI
                ? GetCharSizeRaw(wChar, cacheSecond.hdc)
                : MeasureGDIPlus(wChar, *GetFontPointerWithCache(logFont), cacheSecond);
            charCache[wChar] = sz;

            return sz;
        }
    }
    else {
#ifdef COUNT_GDI_OBJECT
        GDIObjectCounter objectCounter;

        objectCounter.UpdateObjectCount();
#endif
        if (measurement == Measurement::GDI) {
            pCharSzCacheWithFont->try_emplace(logFontHash, logFont);
        } else {
            pCharSzCacheWithFont->try_emplace(logFontHash, *GetFontPointerWithCache(logFont));
        }

#ifdef COUNT_GDI_OBJECT
        const auto count = objectCounter.objectCount;

        objectCounter.UpdateObjectCount();
        if (count < objectCounter.objectCount) {
            const auto info = std::format(L"Add when Cache\n");
            OutputDebugStringW(info.c_str());
        }
#endif
        return GetCharSizeWithCache(wChar, logFont);
    }
}

const CharSizeCacheItem& NeoStrFontCacheGDIPlus::GetCharSizeCacheItem(const LOGFONT& logFont) {
    const auto logFontHash = LogFontHasher(logFont);
    auto it = pCharSzCacheWithFont->find(logFontHash);

    if (it != pCharSzCacheWithFont->end()) { return it->second; }

    // force font load
    const auto charSz = GetCharSizeWithCache(DEFAULT_CHARACTER, logFont);

    return GetCharSizeCacheItem(logFont);
}

// Adapted from GDI+Measure (cad70a57). The typographic metrics use the
// actual family and style, including private fonts and synthetic styles.
CharSizeCacheItem::CharSizeCacheItem(Font& font)
    : measureBitmap(std::make_unique<Bitmap>(1, 1, PixelFormat32bppARGB)),
      measureGraphics(std::make_unique<Graphics>(measureBitmap.get())) {
    FontFamily family;
    if (font.GetFamily(&family) != Gdiplus::Ok) return;
    const auto style = font.GetStyle() & (Gdiplus::FontStyleBold | Gdiplus::FontStyleItalic);
    const auto em = family.GetEmHeight(style);
    if (!em) return;
    const double scale = static_cast<double>(font.GetSize()) / em;
    tm.tmAscent = std::lround(scale * family.GetCellAscent(style));
    tm.tmDescent = std::lround(scale * family.GetCellDescent(style));
    tm.tmHeight = tm.tmAscent + tm.tmDescent;
    const auto spacing = std::lround(scale * family.GetLineSpacing(style));
    tm.tmExternalLeading = (std::max)(0L, spacing - tm.tmHeight);
}

CharSize NeoStrFontCacheGDIPlus::MeasureGDIPlus(char32_t ch, Font& font, CharSizeCacheItem& item) {
    CharSize size{0, item.tm.tmHeight};
    if (!ch || ch == L'\r' || ch == L'\n') return size;

    StringFormat format(StringFormat::GenericTypographic());
    format.SetFormatFlags(format.GetFormatFlags() | Gdiplus::StringFormatFlagsMeasureTrailingSpaces);
    const auto units = utf32_to_wide({&ch, 1});
    const auto length = static_cast<INT>(units.size());
    Gdiplus::CharacterRange range(0, length);
    format.SetMeasurableCharacterRanges(1, &range);
    Gdiplus::Region region;
    const RectF layout(0, 0, 65535, 65535);
    RectF bounds;
    auto& graphics = *item.measureGraphics;
    if (graphics.MeasureCharacterRanges(units.data(), length, &font, layout, &format, 1, &region) == Gdiplus::Ok
        && region.GetBounds(&bounds, &graphics) == Gdiplus::Ok) {
        size.width = std::lround(bounds.Width);
    }
    return size;
}

int NeoStrFontCacheGDIPlus::GetFontStyle(const LOGFONT& logFont) {
    int fontStyle = Gdiplus::FontStyleRegular;

    if (logFont.lfWeight >= FW_SEMIBOLD) {
        fontStyle = fontStyle | Gdiplus::FontStyleBold;
    }
    if (logFont.lfItalic) {
        fontStyle = fontStyle | Gdiplus::FontStyleItalic;
    }
    if (logFont.lfUnderline) {
        fontStyle = fontStyle | Gdiplus::FontStyleUnderline;
    }
    if (logFont.lfStrikeOut) {
        fontStyle = fontStyle | Gdiplus::FontStyleStrikeout;
    }

    return fontStyle;
}

CharSize NeoStrFontCacheGDIPlus::GetCharSizeRaw(const char32_t wChar, const HDC hdc) {
    SIZE sz = { 0,0 };
    const auto units = utf32_to_wide({&wChar, 1});
    GetTextExtentPoint32W(hdc, units.data(), static_cast<int>(units.size()), &sz);

    // special: shouldn't have width to fix non-left align offset		
    if (wChar == L'\r' || wChar == L'\n' || wChar == L'\0') {
        sz.cx = 0;
    }
    // general: has both width & height
    else {

    }

    return {sz.cx, sz.cy};
}

size_t NeoStrFontCacheGDIPlus::LogFontHasher(const LOGFONT& logFont) {
    constexpr auto HASHER_MAGICNUMBER = 0x9e3779b9;
    constexpr auto HASHER_MOVE = [] (const size_t seed) { return HASHER_MAGICNUMBER + (seed << 6) + (seed >> 2); };

    size_t seed = 65535;

    seed ^= logFont.lfHeight + HASHER_MOVE(seed);
    seed ^= logFont.lfWidth + HASHER_MOVE(seed);
    seed ^= logFont.lfEscapement + HASHER_MOVE(seed);
    seed ^= logFont.lfOrientation + HASHER_MOVE(seed);
    seed ^= logFont.lfWeight + HASHER_MOVE(seed);
    seed ^= logFont.lfItalic + HASHER_MOVE(seed);
    seed ^= logFont.lfUnderline + HASHER_MOVE(seed);
    seed ^= logFont.lfStrikeOut + HASHER_MOVE(seed);
    seed ^= logFont.lfCharSet + HASHER_MOVE(seed);
    seed ^= logFont.lfOutPrecision + HASHER_MOVE(seed);
    seed ^= logFont.lfClipPrecision + HASHER_MOVE(seed);
    seed ^= logFont.lfQuality + HASHER_MOVE(seed);
    seed ^= logFont.lfPitchAndFamily + HASHER_MOVE(seed);

    for (auto i = 0; i < LF_FACESIZE; i++) {
        seed ^= logFont.lfFaceName[i] + HASHER_MOVE(seed);
    }

    return seed;
}

#endif // ENABLE_GDIPLUS