#pragma once
#include "IniCore.h"
#include "../_DeLib/Encryption/CAPI.h"
#include "../_DeLib/UnicodeConversion.h"
#include <filesystem>
#include <fstream>
#include <limits>

namespace fini {
inline std::string crypt(const std::string& data, const std::string& password, bool encrypt) {
    // Call the common runtime C ABI; no EVP/core cipher implementation in Fini.
    const auto units = to_utf16_string(password);
    std::vector<uint8_t> encoded;
    for (auto unit : units) {
        encoded.push_back(static_cast<uint8_t>(unit));
        encoded.push_back(static_cast<uint8_t>(unit >> 8));
    }
    std::array<uint8_t, 16> key{}, iv{};
    requireValid(Encryption_DeriveKeyAndIv(encoded.data(), encoded.size(), key.data(), iv.data()) ==
                     ENCRYPTION_OK,
                 "Derive encryption material");
    requireValid(data.size() <= (std::numeric_limits<size_t>::max)() - 16, "Encryption input too large");
    std::string result(data.size() + 16, '\0');
    size_t written = 0;
    auto transform = encrypt ? Encryption_EncryptBuffer : Encryption_DecryptBuffer;
    requireValid(transform(key.data(), iv.data(), reinterpret_cast<const uint8_t*>(data.data()), data.size(),
                           reinterpret_cast<uint8_t*>(result.data()), result.size(),
                           &written) == ENCRYPTION_OK,
                 "Shared encryption operation failed");
    result.resize(written);
    return result;
}
inline void write(const std::string& path, const std::string& key, const std::string& data) {
    requireValid(!path.empty(), "Empty INI path");
    auto bytes = key.empty() ? data : crypt(data, key, true);
    std::ofstream out(
        std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(path.data()), path.size())),
        std::ios::binary | std::ios::trunc);
    requireValid(bool(out), "Open INI output");
    out.write(bytes.data(), bytes.size());
    out.close();
    requireValid(bool(out), "Write INI output");
}

inline void writeDocument(Document& ini, const Text& file, const Text& password) {
    std::string bytes;
    ini.Save(bytes);
    write(file, password, bytes);
}
inline void loadBytes(Document& ini, const std::string& bytes, const std::string& password) {
    auto data = password.empty() ? bytes : crypt(bytes, password, false);
    requireValid(ini.LoadData(data.data(), data.size()) >= 0, "Parse INI");
}
} // namespace fini
