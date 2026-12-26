#pragma once

#include <map>

#include "NeoStrFontCache.h"
#include "NeoStrDefinitionGDIPlus.h"

#ifdef ENABLE_GDIPLUS

struct CharSizeCacheItem;
struct NeoStrFontInfoGDIPlus :public NeoStrFontInfo { 
    LOGFONT logFont = {}; 

    NeoStrFontInfoGDIPlus(const LOGFONT& logFont);
};

struct NeoStrFontCacheGDIPlus :public NeoStrFontCache {
    // Keep the original Windows metrics by default. Each cache has one
    // measurement policy so a font key cannot mix results from both engines.
    enum class Measurement { GDI, GDIPlus };
    const Measurement measurement;
    NeoStrFontCacheGDIPlus(Measurement mode = Measurement::GDI) : measurement(mode) {}

    using LogFontHash = size_t;
    struct CachedFont {
        std::unique_ptr<Font> font;
        TEXTMETRIC metrics{};
    };
    using FontCache = std::map<LogFontHash, CachedFont>;

    using CharSizeCacheWithFont = std::map<LogFontHash, CharSizeCacheItem>;

    FontCache* pFontCache = nullptr;
    CharSizeCacheWithFont* pCharSzCacheWithFont = nullptr;
    PrivateFontCollection* pFontCollection = nullptr;

    bool CacheValid() const override;  
    void Alloc() override;
    void Release() override;

    bool EmbedFontFromFile(const std::filesystem::path& filePath) override;
    bool EmbedFontFromMemory(const char* pData, const size_t sz) override;

    bool HasFont(const NeoStrFontInfo& fontInfo) const override;
    NeoStrFont GetFont(const NeoStrFontInfo& fontInfo) const override;
    CharSize GetCharSize(const char32_t wChar, const NeoStrFontInfo& fontInfo) override;

    Font* GetFontPointerWithCache(const LOGFONT& logFont) const;
    CharSize GetCharSizeWithCache(const char32_t wChar,
         const LOGFONT& logFont);
    const CharSizeCacheItem& GetCharSizeCacheItem(const LOGFONT& logFont);

    static CharSize MeasureGDIPlus(char32_t ch, Font& font, CharSizeCacheItem& item);
    static int GetFontStyle(const LOGFONT& logFont);
    static CharSize GetCharSizeRaw(const char32_t wChar, const HDC hdc);
    static size_t LogFontHasher(const LOGFONT& logFont);

private:
    std::vector<std::filesystem::path> privateFiles;
    std::vector<std::pair<HANDLE, std::vector<char>>> memoryFonts;
    const CachedFont& Resolve(const LOGFONT& logFont) const;
    bool Register(const std::filesystem::path& path, const char* data, size_t size);
};

struct CharSizeCacheItem {
    HDC hdc = nullptr;
    HGDIOBJ hOldObj = nullptr;
    HFONT hFont = nullptr;
    TEXTMETRIC tm = { 0 };

    // GDI+ needs a graphics context, but no screen DC or GDI font.
    std::unique_ptr<Bitmap> measureBitmap;
    std::unique_ptr<Graphics> measureGraphics;
    NeoStrFontCache::CharSizeCache cache;

    CharSizeCacheItem() {};
    CharSizeCacheItem(CharSizeCacheItem& other) = delete;
    CharSizeCacheItem(CharSizeCacheItem&& other) = delete;
    CharSizeCacheItem& operator=(CharSizeCacheItem& other) = delete;
    CharSizeCacheItem& operator=(CharSizeCacheItem&& other) = delete;

    explicit CharSizeCacheItem(const LOGFONT& logFont) {
        hFont = CreateFontIndirect(&logFont);

        hdc = GetDC(nullptr);
        hOldObj = SelectObject(hdc, hFont);
        GetTextMetrics(hdc, &tm);
    }

    explicit CharSizeCacheItem(const TEXTMETRIC& metrics);
    ~CharSizeCacheItem() {
        if (!hdc) return;
        SelectObject(hdc, hOldObj);
        ReleaseDC(nullptr, hdc);
        DeleteObject(hFont);
    }
};

#endif // ENABLE_GDIPLUS