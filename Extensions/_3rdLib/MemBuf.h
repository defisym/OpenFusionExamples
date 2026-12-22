#pragma once

#include "../_DeLib/FileAccess.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <utility>
#include <memory>
#include <stdexcept>
extern "C" {
#include <libavformat/avio.h>
#include <libavutil/error.h>
}
#include <cerrno>

constexpr auto MEM_BUFFER_SIZE = 4 * 1024;

// Only the AVIO boundary knows FFmpeg flags and error codes. Each instance
// owns a cursor, while clones may share the same backing file or buffer.
class MemBuf final {
    struct Cursor {
        virtual ~Cursor() = default;
        virtual std::uint64_t size() const = 0;
        virtual std::uint64_t tell() const = 0;
        virtual std::size_t read(std::uint8_t*, std::size_t) = 0;
        virtual void seek(std::uint64_t) = 0;
        virtual std::unique_ptr<Cursor> clone() const = 0;
    };
    template<class Reader> struct Adapter final : Cursor {
        Reader reader;
        explicit Adapter(Reader r) : reader(std::move(r)) {}
        std::uint64_t size() const override { return reader.size(); }
        std::uint64_t tell() const override { return reader.tell(); }
        std::size_t read(std::uint8_t* out, std::size_t n) override { return reader.read(out,n); }
        void seek(std::uint64_t offset) override { reader.seek(offset); }
        std::unique_ptr<Cursor> clone() const override {
            return std::make_unique<Adapter>(std::move(*reader.clone()));
        }
    };
    std::unique_ptr<Cursor> cursor;
    const std::uint8_t* memory;
    MemBuf(std::unique_ptr<Cursor> c, const std::uint8_t* data)
        : cursor(std::move(c)), memory(data) {
        if (cursor->size() > std::uint64_t(INT64_MAX)) throw std::length_error("AVIO input too large");
    }

    static std::int64_t seekPosition(std::int64_t offset, int whence,
                                    std::int64_t position, std::int64_t size) noexcept {
        if (whence == AVSEEK_SIZE || whence == (AVSEEK_SIZE | AVSEEK_FORCE)) return size;
        std::int64_t base = 0;
        switch (whence & ~AVSEEK_FORCE) {
        case SEEK_SET: break;
        case SEEK_CUR: base = position; break;
        case SEEK_END: base = size; break;
        default: return AVERROR(EINVAL);
        }
        if (offset < -base || offset > size - base) return AVERROR(EINVAL);
        return base + offset;
    }

public:
    template<class Reader>
    explicit MemBuf(std::in_place_t, Reader reader)
        : MemBuf(std::make_unique<Adapter<Reader>>(std::move(reader)), nullptr) {}

    MemBuf(const std::uint8_t* data, std::size_t size)
        : MemBuf(std::make_shared<ofe::files::MemorySource>(data,size)) { memory=data; }
    explicit MemBuf(ofe::files::Source source)
        : MemBuf(std::in_place, ofe::files::Reader(std::move(source))) {}

    const std::uint8_t* getSrc() const { return memory; }
    std::int64_t getSrcSize() const { return static_cast<std::int64_t>(cursor->size()); }

    int read(std::uint8_t* output, int capacity) noexcept {
        if (!output || capacity <= 0) return AVERROR(EINVAL);

        try {
            const auto n = cursor->read(output, static_cast<std::size_t>(capacity));
            return n ? static_cast<int>(n) : AVERROR_EOF;
        } catch (...) {
            return AVERROR(EIO);
        }
    }

    std::int64_t seek(std::int64_t offset, int whence) noexcept {
        try {
            const auto result = seekPosition(offset, whence,
                static_cast<std::int64_t>(cursor->tell()), getSrcSize());

            if (result >= 0 && !(whence & AVSEEK_SIZE)) {
                cursor->seek(static_cast<std::uint64_t>(result));
            }

            return result;
        } catch (...) {
            return AVERROR(EIO);
        }
    }

    std::unique_ptr<MemBuf> clone() const {
        return std::unique_ptr<MemBuf>(new MemBuf(cursor->clone(),memory));
    }
};
