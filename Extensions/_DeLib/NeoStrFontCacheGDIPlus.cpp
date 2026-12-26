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

    delete pFontCache;
    pFontCache = nullptr;

    delete pCharSzCacheWithFont;
    pCharSzCacheWithFont = nullptr;

    delete pFontCollection;
    pFontCollection = nullptr;
    for (const auto& file : privateFiles) RemoveFontResourceExW(file.c_str(), FR_PRIVATE, nullptr);
    for (const auto& [handle, bytes] : memoryFonts) RemoveFontMemResourceEx(handle);
    privateFiles.clear();
    memoryFonts.clear();
}

// Register with GDI too, so Fusion's built-in String can use private fonts.
// Keep decrypted bytes alive until the GDI+ collection is released.
bool NeoStrFontCacheGDIPlus::EmbedFontFromFile(const std::filesystem::path& path) {
    return Register(path, nullptr, 0);
}

bool NeoStrFontCacheGDIPlus::EmbedFontFromMemory(const char* data, size_t size) {
    return data && size && size <= INT_MAX && Register({}, data, size);
}

bool NeoStrFontCacheGDIPlus::Register(const std::filesystem::path& path, const char* data, size_t size) {
    if (!CacheValid()) return false;
    auto faces = data ? GetFontNamesFromMemory(data, size) : GetFontNamesFromFile(path);
    std::erase_if(faces, [this](const FontName& face) { return FontEmbed(face); });
    if (faces.empty()) return false;

    if (data) {
        std::vector<char> bytes(data, data + size);
        DWORD count = 0;
        auto handle = AddFontMemResourceEx(bytes.data(), DWORD(size), nullptr, &count);
        if (!handle) return false;
        if (pFontCollection->AddMemoryFont(bytes.data(), int(size)) != Gdiplus::Ok) {
            RemoveFontMemResourceEx(handle);
            return false;
        }
        memoryFonts.emplace_back(handle, std::move(bytes));
    }
    else {
        if (!AddFontResourceExW(path.c_str(), FR_PRIVATE, nullptr)) return false;
        if (pFontCollection->AddFontFile(path.c_str()) != Gdiplus::Ok) {
            RemoveFontResourceExW(path.c_str(), FR_PRIVATE, nullptr);
            return false;
        }
        privateFiles.push_back(path);
    }

    for (auto& face : faces) embedFontList.push_back(std::move(face));
    // A previous lookup may have cached a system fallback.
    pFontCache->clear();
    pCharSzCacheWithFont->clear();
    return true;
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

// Font::GetFamily on a private GDI+ font can return a family that is
// still owned by its collection. Read the metrics from the selected family
// while GetFamilies' clones are alive. Keep only the values in the cache.
static TEXTMETRIC MeasureFamily(const Font& font, const FontFamily& family) {
    TEXTMETRIC tm{};
    const auto style = font.GetStyle() & (Gdiplus::FontStyleBold | Gdiplus::FontStyleItalic);
    const auto em = family.GetEmHeight(style);
    if (!em) return tm;
    const double scale = static_cast<double>(font.GetSize()) / em;
    tm.tmAscent = std::lround(scale * family.GetCellAscent(style));
    tm.tmDescent = std::lround(scale * family.GetCellDescent(style));
    tm.tmHeight = tm.tmAscent + tm.tmDescent;
    const auto spacing = std::lround(scale * family.GetLineSpacing(style));
    tm.tmExternalLeading = (std::max)(0L, spacing - tm.tmHeight);
    return tm;
}

const NeoStrFontCacheGDIPlus::CachedFont& NeoStrFontCacheGDIPlus::Resolve(const LOGFONT& logFont) const {
    const auto key = LogFontHasher(logFont);
    if (const auto it = pFontCache->find(key); it != pFontCache->end()) return it->second;

    CachedFont entry;
    const auto size = std::abs(float(logFont.lfHeight));
    const auto style = GetFontStyle(logFont);
    const int count = pFontCollection ? pFontCollection->GetFamilyCount() : 0;
    if (count > 0) {
        auto families = std::make_unique<FontFamily[]>(count);
        int found = 0;
        pFontCollection->GetFamilies(count, families.get(), &found);
        const FontFamily* best = nullptr;
        FontNameScore bestScore = 0;
        for (int i = 0; i < found; ++i) {
            wchar_t name[LF_FACESIZE]{};
            if (families[i].GetFamilyName(name) != Gdiplus::Ok) continue;
            const auto* face = GetEmbedFontName(name);
            if (!face) continue;
            const auto score = face->GetMatchScore(logFont.lfFaceName);
            if (score <= bestScore) continue;
            bestScore = score;
            best = &families[i];
        }
        if (best) {
            entry.font = std::make_unique<Font>(best, size, style, Gdiplus::UnitWorld);
            if (measurement == Measurement::GDIPlus) entry.metrics = MeasureFamily(*entry.font, *best);
        }
    }
    if (!entry.font) {
        entry.font = std::make_unique<Font>(logFont.lfFaceName, size, style, Gdiplus::UnitWorld, nullptr);
        FontFamily family;
        if (measurement == Measurement::GDIPlus && entry.font->GetFamily(&family) == Gdiplus::Ok)
            entry.metrics = MeasureFamily(*entry.font, family);
    }
    return pFontCache->emplace(key, std::move(entry)).first->second;
}

Font* NeoStrFontCacheGDIPlus::GetFontPointerWithCache(const LOGFONT& logFont) const {
    return Resolve(logFont).font.get();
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
            pCharSzCacheWithFont->try_emplace(logFontHash, Resolve(logFont).metrics);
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

CharSizeCacheItem::CharSizeCacheItem(const TEXTMETRIC& metrics)
    : tm(metrics), measureBitmap(std::make_unique<Bitmap>(1, 1, PixelFormat32bppARGB)),
      measureGraphics(std::make_unique<Graphics>(measureBitmap.get())) {}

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