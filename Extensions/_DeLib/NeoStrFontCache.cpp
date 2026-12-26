#include "NeoStrFontCache.h"
#include <climits>
#include <fstream>
#include <span>

bool NeoStrFontCache::FontName::NameIDValid(const std::uint16_t id) {
    do {
        if (id == static_cast<std::uint16_t>(FontNameID::Family)) { return true; }
        if (id == static_cast<std::uint16_t>(FontNameID::Subfamily)) { return true; }
        if (id == static_cast<std::uint16_t>(FontNameID::FullName)) { return true; }
        if (id == static_cast<std::uint16_t>(FontNameID::PreferredFamily)) { return true; }
        if (id == static_cast<std::uint16_t>(FontNameID::PreferredSubfamily)) { return true; }
    } while (false);

    return false;
}

bool NeoStrFontCache::FontName::HasName(const std::wstring& fontName) const {
    if (std::ranges::contains(FullNames, fontName)) {
        return true;
    }
    if (std::ranges::contains(FamilyNames, fontName)) {
        return true;
    }
    if (std::ranges::contains(PreferredFamilyNames, fontName)) {
        return true;
    }

    return false;
}

bool NeoStrFontCache::FontName::HasName(const FontName& fontName) const {
    // Regular and bold often share the family name.
    if (!FullNames.empty() && !fontName.FullNames.empty()) {
        for (const auto& full : fontName.FullNames)
            if (std::ranges::contains(FullNames, full)) return true;
        return false;
    }
    return FamilyNames == fontName.FamilyNames && SubFamilyNames == fontName.SubFamilyNames
        && PreferredFamilyNames == fontName.PreferredFamilyNames
        && PreferredSubFamilyNames == fontName.PreferredSubFamilyNames;
}

// Ref: https://learn.microsoft.com/typography/opentype/spec/name
NeoStrFontCache::FontNameScore NeoStrFontCache::FontName::GetMatchScore(const std::wstring& fontName) const {
    FontNameScore score = 0;

    if (std::ranges::contains(FullNames, fontName)) {
        score += GetFontNameScore(FontNameID::FullName);
    }
    if (std::ranges::contains(FamilyNames, fontName)) {
        score += GetFontNameScore(FontNameID::Family);
    }
    if (std::ranges::contains(PreferredFamilyNames, fontName)) {
        score += GetFontNameScore(FontNameID::PreferredFamily);
    }

    if (score == 0) { return 0; }

    // add extra score if this is regular font
    const static std::wstring regular = L"Regular";

    if (PreferredSubFamilyNames.empty()) {
        if (std::ranges::contains(SubFamilyNames, regular)) {
            score += GetFontNameScore(FontNameID::Subfamily);
        }
    }
    else {
        if (std::ranges::contains(PreferredSubFamilyNames, regular)) {
            score += GetFontNameScore(FontNameID::PreferredSubfamily);
        }
    }

    return score;
}


bool NeoStrFontCache::CacheValid() const {
    return pWordBreakCache != nullptr;
}

void NeoStrFontCache::Alloc() {
    NeoStrFontCache::Release();

    pWordBreakCache = new WordBreakHandler{};
}

void NeoStrFontCache::Release() {
    embedFontList.clear();
    delete pWordBreakCache;
    pWordBreakCache = nullptr;
}

namespace {
    using Bytes = std::span<const unsigned char>;

    std::uint16_t U16(Bytes data, size_t at) {
        return (data[at] << 8) | data[at + 1];
    }

    std::uint32_t U32(Bytes data, size_t at) {
        return (std::uint32_t(U16(data, at)) << 16) | U16(data, at + 2);
    }

    // In a collection, offsets in the table directory still refer to the
    // beginning of the entire file. String offsets refer to name storage.
    Bytes NameTable(Bytes file, size_t offset) {
        if (offset > file.size() || file.size() - offset < 12) return {};
        const auto face = file.subspan(offset);
        const auto type = U32(face, 0);
        if (type != 0x00010000 && type != 0x4f54544f && type != 0x74727565) return {}; // TrueType, OTTO, true
        const auto count = U16(face, 4);
        if (count > (face.size() - 12) / 16) return {};
        for (size_t i = 0; i < count; ++i) {
            const auto record = face.subspan(12 + 16 * i, 16);
            if (U32(record, 0) != 0x6e616d65) continue; // name
            const auto start = U32(record, 8), length = U32(record, 12);
            if (start > file.size() || length > file.size() - start) return {};
            return file.subspan(start, length);
        }
        return {};
    }

    NeoStrFontCache::FontName ReadNames(Bytes table) {
        using ID = NeoStrFontCache::FontNameID;
        NeoStrFontCache::FontName result;
        if (table.size() < 6 || U16(table, 0) > 1) return {};
        const auto count = U16(table, 2), storage = U16(table, 4);
        if (storage > table.size() || storage < 6u + 12u * count) return {};
        // Preserve Windows ordering for the indexed family-name expression.
        // Fall back to Unicode records for fonts without Windows names.
        for (const int platform : {3, 0}) {
            for (size_t i = 0; i < count; ++i) {
                const auto record = table.subspan(6 + i * 12, 12);
                const auto id = U16(record, 6);
                if (U16(record, 0) != platform || !result.NameIDValid(id)) continue;
                const auto length = U16(record, 8);
                const size_t start = storage + U16(record, 10);
                if (!length || length % 2 || start > table.size() || length > table.size() - start) continue;
                std::wstring text;
                text.reserve(length / 2);
                for (size_t j = 0; j < length; j += 2) text += wchar_t(U16(table, start + j));
                if (text.find(L'\0') != std::wstring::npos) continue;
                switch (static_cast<ID>(id)) {
                case ID::Family: result.FamilyNames.push_back(std::move(text)); break;
                case ID::Subfamily: result.SubFamilyNames.push_back(std::move(text)); break;
                case ID::FullName: result.FullNames.push_back(std::move(text)); break;
                case ID::PreferredFamily: result.PreferredFamilyNames.push_back(std::move(text)); break;
                case ID::PreferredSubfamily: result.PreferredSubFamilyNames.push_back(std::move(text)); break;
                }
            }
            if (!result.FamilyNames.empty() || !result.PreferredFamilyNames.empty()) return result;
        }
        return {};
    }
}

NeoStrFontCache::FontNames NeoStrFontCache::GetFontNamesFromFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const std::streamoff length = file.tellg();
    if (length < 12 || length > INT_MAX) return {};
    auto data = std::make_unique_for_overwrite<char[]>(size_t(length));
    if (!file.seekg(0).read(data.get(), length)) return {};
    return GetFontNamesFromMemory(data.get(), size_t(length));
}

NeoStrFontCache::FontNames NeoStrFontCache::GetFontNamesFromMemory(const char* data, size_t size) {
    if (!data || size < 12) return {};
    const Bytes file(reinterpret_cast<const unsigned char*>(data), size);
    const bool collection = U32(file, 0) == 0x74746366; // ttcf
    const auto count = collection ? U32(file, 8) : 1u;
    if (collection && (count > (size - 12) / 4 || count > 65535)) return {};
    FontNames faces;
    for (size_t i = 0; i < count; ++i) {
        auto names = ReadNames(NameTable(file, collection ? U32(file, 12 + 4 * i) : 0));
        if (!names.FamilyNames.empty() || !names.PreferredFamilyNames.empty())
            faces.push_back(std::move(names));
    }
    return faces;
}

bool NeoStrFontCache::FontEmbed(const std::wstring& fontName) const {
    for (const auto& fontNameItem : embedFontList) {
        if (fontNameItem.HasName(fontName)) { return true; }
    }

    return false;
}

bool NeoStrFontCache::FontEmbed(const FontName& fontName) const {
    for (const auto& fontNameItem : embedFontList) {
        if (fontNameItem.HasName(fontName)) { return true; }
    }

    return false;
}

const NeoStrFontCache::FontName* NeoStrFontCache::GetEmbedFontName(const std::wstring& fontName) const {
    for (const auto& it : embedFontList) {
        if (std::ranges::contains(it.FullNames, fontName)) { return &it; }
    }

    for (const auto& it : embedFontList) {
        if (std::ranges::contains(it.FamilyNames, fontName)) { return &it; }
    }

    for (const auto& it : embedFontList) {
        if (std::ranges::contains(it.PreferredFamilyNames, fontName)) { return &it; }
    }

    return nullptr;
}
