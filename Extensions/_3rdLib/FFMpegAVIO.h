#pragma once

#include "../_DeLib/FileAccess.h"
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <new>
#include <stdexcept>
#include <utility>

extern "C" {
#include <libavformat/avio.h>
#include <libavutil/error.h>
#include <libavutil/mem.h>
}

namespace ofe::avio {

// Only custom inputs use these owners. FFmpeg manages native file and URL IO.
using Context = std::unique_ptr<AVIOContext, void (*)(AVIOContext*)>;
using Factory = std::function<Context()>;

template<class Reader>
int read(void* opaque, std::uint8_t* output, int capacity) noexcept {
    if (!output || capacity <= 0) return AVERROR(EINVAL);

    try {
        auto reader = static_cast<Reader*>(opaque);
        const auto count = reader->read(output, static_cast<std::size_t>(capacity));
        return count ? static_cast<int>(count) : AVERROR_EOF;
    } catch (...) {
        return AVERROR(EIO);
    }
}

template<class Reader>
std::int64_t seek(void* opaque, std::int64_t offset, int whence) noexcept {
    try {
        auto reader = static_cast<Reader*>(opaque);
        const auto size = static_cast<std::int64_t>(reader->size());

        whence &= ~AVSEEK_FORCE;
        if (whence == AVSEEK_SIZE) return size;

        auto base = std::int64_t{0};
        switch (whence) {
        case SEEK_SET: break;
        case SEEK_CUR: base = static_cast<std::int64_t>(reader->tell()); break;
        case SEEK_END: base = size; break;
        default: return AVERROR(EINVAL);
        }

        if (offset < -base || offset > size - base) return AVERROR(EINVAL);

        const auto position = base + offset;
        reader->seek(static_cast<std::uint64_t>(position));
        return position;
    } catch (...) {
        return AVERROR(EIO);
    }
}

template<class Reader>
void release(AVIOContext* io) noexcept {
    auto reader = std::unique_ptr<Reader>(static_cast<Reader*>(io->opaque));

    // FFmpeg may replace the buffer during probing.
    av_freep(&io->buffer);
    avio_context_free(&io);
}

// Capture constructor arguments only. Playback, preview and decoder retries
// each construct a fresh reader at offset zero over the same source.
template<class Reader, class... Args>
Factory makeInput(Args... args) {
    return [args...] {
        auto reader = std::make_unique<Reader>(args...);
        if (reader->size() > std::uint64_t(INT64_MAX)) {
            throw std::length_error("AVIO input too large");
        }

        constexpr auto capacity = 4 * 1024;
        auto buffer = static_cast<std::uint8_t*>(av_malloc(capacity));
        if (!buffer) throw std::bad_alloc();

        auto io = avio_alloc_context(buffer, capacity, 0, reader.get(),
            read<Reader>, nullptr, seek<Reader>);
        if (!io) {
            av_free(buffer);
            throw std::bad_alloc();
        }

        reader.release();
        return Context(io, release<Reader>);
    };
}

inline Factory fromMemory(const std::uint8_t* data, std::size_t size) {
    return makeInput<files::Reader>(std::make_shared<files::MemorySource>(data, size));
}

inline int open(const Factory& create, Context& context) noexcept {
    try {
        context = create();
        return 0;
    } catch (const std::bad_alloc&) {
        return AVERROR(ENOMEM);
    } catch (...) {
        return AVERROR_EXTERNAL;
    }
}

} // namespace ofe::avio
