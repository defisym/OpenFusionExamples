#pragma once
#include <fstream>
#include "GeneralDefinition.h"
using BYTE = unsigned char;
using LPWSTR = wchar_t*;
using LPCWSTR = const wchar_t*;

// Platform file providers resolve assets, content URIs and encrypted files first.
// Only the synchronous open call uses this binding. Never persist a temporary path.
struct SourceBinding {
    inline static thread_local const SourceBinding* active = nullptr;
    const std::string& path;
    const SourceBinding* previous = active;
    explicit SourceBinding(const std::string& file) : path(file) { active = this; }
    ~SourceBinding() { active = previous; }
};

// BinaryData uses the Windows file interface for an already decrypted byte buffer.
class Encryption {
    std::vector<BYTE> bytes;
public:
    void GenerateKey(LPCWSTR key) {
        if (key && *key) throw std::invalid_argument("Decrypt through the platform file provider");
    }
    bool DecryptFileDirectly(LPCWSTR) { return false; }
    bool OpenFile(LPCWSTR) {
        std::ifstream file(SourceBinding::active->path, std::ios::binary | std::ios::ate);
        auto size = file.tellg();
        if (size <= 0 || size > INT_MAX) return false;
        bytes.resize(static_cast<size_t>(size));
        file.seekg(0);
        return bool(file.read(reinterpret_cast<char*>(bytes.data()), size));
    }
    BYTE* GetData() { return bytes.data(); }
    BYTE* GetOutputData() { return GetData(); }
    size_t GetOutputDataLength() const { return bytes.size(); }
};

inline std::wstring GetFileHash(const std::wstring&) {
    // A provider may replace content at the same URI. Identify its bytes.
    std::ifstream file(SourceBinding::active->path, std::ios::binary);
    uint64_t hash = 14695981039346656037ULL;
    char block[16384];
    while (file) {
        file.read(block, sizeof block);
        for (std::streamsize i = 0; i < file.gcount(); ++i)
            hash = (hash ^ static_cast<unsigned char>(block[i])) * 1099511628211ULL;
    }
    return std::to_wstring(hash);
}
