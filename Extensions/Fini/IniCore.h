#pragma once
#include <array>
#include <bit>
#include <variant>
#include <cstdint>
#include <format>
#include <functional>
#include <utility>
#include <memory>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>
#include "../_3rdLib/simpleini/SimpleIni.h"
#include "../_DeLib/StrNum.h"
#include "../_3rdLib/Base64.h"
#include <zlib.h>

namespace fini {
#if defined(_UNICODE) && !defined(SI_NO_CONVERSION)
using Document = CSimpleIniW;
using Text = std::wstring;
#else
using Document = CSimpleIniA;
using Text = std::string;
#endif
inline void requireValid(bool ok, const char* message) {
    if (!ok)
        throw std::runtime_error(message);
}
// Reuse the Windows extension's C++ codecs, not platform copies.
inline std::string base64(const std::string& data) {
    requireValid(data.size() <= UINT_MAX, "Base64 input too large");
    return Base64<std::string>{}.base64_encode(reinterpret_cast<const unsigned char*>(data.data()),
                                               data.size());
}
inline std::string unbase64(const std::string& text) {
    auto bytes = Base64<std::string>{}.base64_decode(text);
    return std::string(bytes.begin(), bytes.end());
}
inline std::string compress(const std::string& data) {
    requireValid(data.size() <= (std::numeric_limits<uLong>::max)(), "Input too large");
    const auto size = static_cast<uLong>(data.size());
    auto length = compressBound(size);
    requireValid(length >= size, "Compressed buffer too large");

    auto out = std::string(length, '\0');
    const auto result = ::compress(reinterpret_cast<Bytef*>(out.data()), &length,
                                   reinterpret_cast<const Bytef*>(data.data()), size);
    requireValid(result == Z_OK, "Compress failed");

    out.resize(length);
    return out;
}

inline std::string decompress(const std::string& data) {
    constexpr auto maxSize = (std::numeric_limits<uLong>::max)();
    requireValid(!data.empty() && data.size() <= maxSize, "Invalid zlib input");

#ifdef _WIN32
    constexpr auto limit = maxSize;
#else
    constexpr auto limit = uLong{64 * 1024 * 1024};
#endif
    const auto size = static_cast<uLong>(data.size());
    auto capacity = size > limit / 4 ? limit : size * 4;
    auto out = std::string();

    while (true) {
        out.resize(capacity);
        auto length = capacity;
        const auto result = ::uncompress(reinterpret_cast<Bytef*>(out.data()), &length,
                                         reinterpret_cast<const Bytef*>(data.data()), size);
        if (result == Z_OK) {
            out.resize(length);
            return out;
        }

        requireValid(result == Z_BUF_ERROR && capacity < limit, "Invalid or oversized zlib data");
        capacity = capacity > limit / 2 ? limit : capacity * 2;
    }
}

inline std::string encode(const std::string& bytes, bool zipped) {
    return base64(zipped ? compress(bytes) : bytes);
}
inline std::string decode(const std::string& text, bool zipped) {
    auto bytes = unbase64(text);
    return zipped ? decompress(bytes) : bytes;
}
inline void put32(std::string& out, uint32_t n) {
    for (int i = 0; i < 4; ++i)
        out += static_cast<char>(n >> (8 * i));
}
inline uint32_t get32(const std::string& in, size_t& p) {
    requireValid(p + 4 <= in.size(), "Truncated object data");
    uint32_t n = 0;
    for (int i = 0; i < 4; ++i)
        n |= uint32_t(static_cast<unsigned char>(in[p++])) << (8 * i);
    return n;
}

inline std::string packPosition(int32_t x, int32_t y) {
    std::string bytes;
    put32(bytes, x);
    put32(bytes, y);
    return base64(bytes);
}
inline std::array<int32_t, 2> unpackPosition(const std::string& text) {
    auto bytes = unbase64(text);
    requireValid(bytes.size() == 8, "Invalid position data");
    size_t p = 0;
    return {static_cast<int32_t>(get32(bytes, p)), static_cast<int32_t>(get32(bytes, p))};
}

// The Win32 wire format is independent of the host SDK's object layout.
struct Values {
    uint32_t flags = 0;
    std::vector<std::variant<int32_t, double>> numbers;
    std::vector<std::u16string> strings;
};
inline std::string packValues(const Values& data) {
    std::string out;
    put32(out, data.flags);
    for (const auto& v : data.numbers) {
        const auto integer = std::get_if<int32_t>(&v);
        put32(out, integer ? 0 : 2);
        put32(out, 0);
        uint64_t bits =
            integer ? static_cast<uint32_t>(*integer) : std::bit_cast<uint64_t>(std::get<double>(v));
        put32(out, static_cast<uint32_t>(bits));
        put32(out, static_cast<uint32_t>(bits >> 32));
    }
    for (const auto& str : data.strings) {
        for (auto c : str) {
            out += static_cast<char>(c);
            out += static_cast<char>(c >> 8);
        }
        out.append(2, '\0');
    }
    return base64(out);
}
inline Values unpackValues(const std::string& text, size_t numbers, size_t strings) {
    auto in = unbase64(text);
    size_t p = 0;
    Values data;
    data.flags = get32(in, p);
    requireValid(numbers <= (in.size() - p) / 16, "Truncated numeric records");
    for (size_t i = 0; i < numbers; ++i) {
        auto type = get32(in, p);
        get32(in, p);
        auto low = get32(in, p), high = get32(in, p);
        requireValid(type == 0 || type == 2, "Invalid numeric value type");
        if (type == 0)
            data.numbers.emplace_back(static_cast<int32_t>(low));
        else {
            auto value = std::bit_cast<double>(uint64_t(low) | (uint64_t(high) << 32));
            data.numbers.emplace_back(value);
        }
    }

    // Legacy saves have no counts. Restore complete strings up to the target's capacity.
    for (size_t i = 0; i < strings && p < in.size(); ++i) {
        auto& str = data.strings.emplace_back();
        for (;;) {
            requireValid(p + 2 <= in.size(), "Truncated UTF-16 string");
            auto c = static_cast<unsigned char>(in[p]) | (static_cast<unsigned char>(in[p + 1]) << 8);
            p += 2;
            if (!c)
                break;
            str += static_cast<char16_t>(c);
        }
    }

    return data;
}

// Only file resolution and the platform encryption entry point vary by runtime.
class State {
  public:
    using Writer = std::function<void(Document&, const Text&, const Text&)>;
    explicit State(Writer writer) : writeFile(std::move(writer)) {}
    std::unique_ptr<Document> ini;
    Document localization;
    Text language;
    bool autoSave = true, modified = false;
    Text path, key;

    void reset() {
        ini = std::make_unique<Document>();
        ini->SetUnicode();
        modified = false;
    }
    void release() {
        ini.reset();
        modified = false;
    }
    void enableAutoSave(const Text& file, const Text& password) {
        autoSave = true;
        path = file;
        key = password;
    }
    void saveFile(const Text& file, const Text& password) const {
        if (ini)
            writeFile(*ini, file, password);
    }
    void flush() const {
        if (autoSave && modified && !path.empty())
            saveFile(path, key);
    }
    // Windows flushes the previous document before opening even the same file.
    // Install the new target before reading, including on a failed open.
    void beginLoad() {
        flush();
        reset();
    }
    void beginFile(const Text& file, const Text& password) {
        beginLoad();
        if (autoSave)
            enableAutoSave(file, password);
    }
    void load(const std::string& data) {
        beginLoad();
        requireValid(ini->LoadData(data.data(), data.size()) >= 0, "Parse INI");
    }
    void loadEncoded(const std::string& data, bool zipped) {
        beginLoad();
        auto bytes = decode(data, zipped);
        requireValid(ini->LoadData(bytes.data(), bytes.size()) >= 0, "Parse INI");
    }
    void localizeFrom(const std::string& data) {
        localization.Reset();
        localization.SetUnicode();
        requireValid(localization.LoadData(data.data(), data.size()) >= 0, "Parse localization INI");
    }
    std::string save() const {
        auto out = std::string();
        if (ini)
            requireValid(ini->Save(out) >= 0, "Serialize INI");

        return out;
    }
    void assign(const Text& section, const Text& item, const Text& value) {
        if (!ini)
            reset();
        if (section.empty() || item.empty())
            return;
        const auto result = ini->SetValue(section.c_str(), item.c_str(), value.c_str());
        modified |= result == SI_UPDATED || result == SI_INSERTED;
    }
    void assignNumber(const Text& section, const Text& item, float value) {
        auto digits = std::format("{}", value);
        assign(section, item, Text(digits.begin(), digits.end()));
    }
    void erase(const Text& section, const Text& item) {
        if (ini && !section.empty())
            modified |= ini->Delete(section.c_str(), item.empty() ? nullptr : item.c_str(), true);
    }
    void copySection(const Text& src, const Text& dst, bool remove) {
        if (!ini || src.empty() || dst.empty())
            return;

        if (ini->GetSection(src.c_str()) == ini->GetSection(dst.c_str()))
            return;

        auto keys = names(&src);
        for (const auto& name : keys) {
            Text value = ini->GetValue(src.c_str(), name.c_str());
            ini->SetValue(dst.c_str(), name.c_str(), value.c_str());
        }
        modified |= !keys.empty();
        if (remove)
            modified |= ini->Delete(src.c_str(), nullptr, true);
    }
    bool hasSection(const Text& section) const {
        return ini && !section.empty() && ini->SectionExists(section.c_str());
    }
    bool hasItem(const Text& section, const Text& item) const {
        return hasSection(section) && !item.empty() && ini->KeyExists(section.c_str(), item.c_str());
    }
    float number(const Text& section, const Text& item) const {
        if (!ini || section.empty() || item.empty())
            return 0;
        auto value = ini->GetValue(section.c_str(), item.c_str());
        return value ? _stof(value) : 0;
    }
    Text get(const Text& section, const Text& item, const Document* linked = nullptr) const {
        if (!ini || section.empty())
            return {};
        auto value = ini->GetValue(section.c_str(), item.c_str());
        if (!value)
            return {};
        if (!language.empty()) {
            auto& translations = linked ? *linked : localization;
            auto translated = translations.GetValue(language.c_str(), value);
            if (translated && *translated)
                return translated;
        }
        return value;
    }
    // Fusion callbacks may mutate or release the INI while iterating.
    std::vector<Text> names(const Text* section = nullptr) const {
        std::vector<Text> result;
        if (!ini)
            return result;
        Document::TNamesDepend names;
        if (section)
            ini->GetAllKeys(section->c_str(), names);
        else
            ini->GetAllSections(names);
        for (const auto& name : names)
            result.emplace_back(name.pItem);
        return result;
    }

  private:
    Writer writeFile;
};
} // namespace fini
