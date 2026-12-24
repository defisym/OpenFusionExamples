#pragma once
#include "Encryption/CAPI.h"
#include "FileAccess.h"
#include <array>

// Use the shared media library's C ABI. No OpenSSL types cross the JNI libraries.
class CryptoReader {
    using Material = std::array<uint8_t, 32>;

    ofe::files::Source source;
    std::unique_ptr<EncryptionReaderContext, decltype(&Encryption_ReaderDestroy)>
        handle{nullptr, Encryption_ReaderDestroy};
    uint64_t length = 0, position = 0;

    static EncryptionResult readAt(void* user, uint64_t offset, uint8_t* out,
                                   size_t capacity, size_t* count) noexcept {
        try {
            *count = static_cast<ofe::files::RandomAccessSource*>(user)->read_at(offset,out,capacity);
            return ENCRYPTION_OK;
        } catch (...) { return ENCRYPTION_IO_ERROR; }
    }

    static void check(EncryptionResult result) {
        if (result != ENCRYPTION_OK) throw std::runtime_error("Encrypted input failed");
    }

public:
    CryptoReader(ofe::files::Source file, const Material& material) : source(std::move(file)) {
        EncryptionReaderContext* context = nullptr;
        check(Encryption_ReaderCreate(source->size(), readAt, source.get(),
                                      material.data(), material.data()+16, &context));
        handle.reset(context);
        check(Encryption_ReaderSize(context, &length));
    }

    uint64_t size() const { return length; }
    uint64_t tell() const { return position; }

    size_t read(uint8_t* output, size_t capacity) {
        size_t n = 0;
        check(Encryption_ReaderRead(handle.get(),output,capacity,&n));
        position += n;
        return n;
    }

    void seek(uint64_t offset) {
        check(Encryption_ReaderSeek(handle.get(),offset));
        position = offset;
    }
};
