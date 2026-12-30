#pragma once
#include "IniCore.h"
#include "../_DeLib/FileAccess.h"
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
inline std::string documentBytes(Document& ini, const Text& password) {
    std::string bytes;
    requireValid(ini.Save(bytes) >= 0, "Serialize INI");
    if (!password.empty()) return crypt(bytes, password, true);
    return bytes;
}
inline void writeDocument(Document& ini, const Text& file, const Text& password) {
    requireValid(!file.empty(), "Empty INI path");
    ofe::files::writeAll(std::filesystem::path(std::u8string(file.begin(), file.end())),
                         documentBytes(ini, password));
}
inline void loadBytes(Document& ini, const std::string& bytes, const std::string& password) {
    auto data = password.empty() ? bytes : crypt(bytes, password, false);
    requireValid(ini.LoadData(data.data(), data.size()) >= 0, "Parse INI");
}
} // namespace fini
