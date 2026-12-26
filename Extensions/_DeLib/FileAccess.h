#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#ifndef _WIN32
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace ofe::files {

using Byte = std::uint8_t;

enum class Failure { argument, io };

struct FileError : std::runtime_error {
    Failure code;

    FileError(Failure reason, const char* message) : std::runtime_error(message), code(reason) {}
};

inline void checkFile(bool ok, Failure code, const char* message) {
    if (!ok) throw FileError(code, message);
}

// Sources must support concurrent read_at calls if shared between decoders.
class RandomAccessSource {
public:
    virtual ~RandomAccessSource() = default;
    virtual std::uint64_t size() const = 0;
    virtual std::size_t read_at(std::uint64_t offset, Byte* output, std::size_t capacity) = 0;

    void read_exact(std::uint64_t offset, Byte* output, std::size_t size) {
        checkFile(offset <= this->size() && size <= this->size() - offset, Failure::io, "Truncated source");
        checkFile(!size || output, Failure::argument, "Null output");

        while (size) {
            const auto count = read_at(offset, output, size);
            checkFile(count != 0 && count <= size, Failure::io, "Truncated source");

            offset += count;
            output += count;
            size -= count;
        }
    }
};

class FileSource final : public RandomAccessSource {
    struct Close {
        void operator()(FILE* p) const { std::fclose(p); }
    };

    std::unique_ptr<FILE, Close> file_;
    std::uint64_t size_ = 0;
    std::mutex mutex_;

    static int seek(FILE* file, std::int64_t offset, int whence) {
#ifdef _WIN32
        return _fseeki64(file, offset, whence);
#else
        static_assert(sizeof(off_t) >= 8, "Build with _FILE_OFFSET_BITS=64");
#if defined(__ANDROID__) && !defined(__LP64__) && __ANDROID_API__ < 24
        // API 21-23 supports the 64-bit descriptor APIs but not 64-bit stdio.
        return lseek(fileno(file), static_cast<off_t>(offset), whence) < 0 ? -1 : 0;
#else
        return fseeko(file, static_cast<off_t>(offset), whence);
#endif
#endif
    }

public:
    explicit FileSource(const std::filesystem::path& path) {
#ifdef _WIN32
        file_.reset(_wfopen(path.c_str(), L"rb"));
#else
        file_.reset(std::fopen(path.c_str(), "rb"));
#endif
        checkFile(file_ != nullptr, Failure::io, "Open asset");

        checkFile(seek(file_.get(), 0, SEEK_END) == 0, Failure::io, "Seek asset");
#ifdef _WIN32
        const auto size = _ftelli64(file_.get());
#elif defined(__ANDROID__) && !defined(__LP64__) && __ANDROID_API__ < 24
        const auto size = lseek(fileno(file_.get()), 0, SEEK_CUR);
#else
        const auto size = ftello(file_.get());
#endif
        checkFile(size >= 0, Failure::io, "Get asset size");
        size_ = static_cast<std::uint64_t>(size);
    }

    std::uint64_t size() const override { return size_; }

    std::size_t read_at(std::uint64_t offset, Byte* output, std::size_t capacity) override {
        checkFile(offset <= size_, Failure::argument, "Source offset beyond EOF");
        if (capacity == 0) return 0;
        if (!output) throw FileError(Failure::argument, "Null source output");

        const auto count = static_cast<std::size_t>((std::min)(size_ - offset,
            static_cast<std::uint64_t>(capacity)));
        if (!count) return 0;

        const auto lock = std::lock_guard(mutex_);

#if defined(__ANDROID__) && !defined(__LP64__) && __ANDROID_API__ < 24
        const auto read = pread(fileno(file_.get()), output,
            (std::min)(count, static_cast<std::size_t>((std::numeric_limits<ssize_t>::max)())),
            static_cast<off_t>(offset));
        checkFile(read >= 0, Failure::io, "Read asset");
        return static_cast<std::size_t>(read);
#else
        checkFile(seek(file_.get(), static_cast<std::int64_t>(offset), SEEK_SET) == 0,
                Failure::io, "Seek asset");

        const auto read = std::fread(output, 1, count, file_.get());
        checkFile(!std::ferror(file_.get()), Failure::io, "Read asset");
        return read;
#endif
    }
};

#ifndef _WIN32
// A borrowed POSIX descriptor may refer to a bounded asset within a larger file.
// Own a duplicate and use positional reads: playback and preview share the source
// without sharing the descriptor's seek position.
class FileDescriptorSource final : public RandomAccessSource {
    struct Descriptor {
        int fd = -1;
        ~Descriptor() { if (fd >= 0) ::close(fd); }
    } file_;
    std::uint64_t offset_ = 0, size_ = 0;

public:
    // An unknown length (-1) means the remainder of a seekable file.
    FileDescriptorSource(int fd, std::int64_t offset, std::int64_t length) {
        static_assert(sizeof(off_t) >= 8, "Build with _FILE_OFFSET_BITS=64");
        checkFile(fd >= 0 && offset >= 0 && length >= -1, Failure::argument,
                  "Invalid file descriptor range");
        do { file_.fd = ::fcntl(fd, F_DUPFD_CLOEXEC, 0); }
        while (file_.fd < 0 && errno == EINTR);
        checkFile(file_.fd >= 0, Failure::io, "Duplicate media descriptor");
        struct stat info{};
        checkFile(::fstat(file_.fd, &info) == 0 && info.st_size >= 0 &&
                  ::lseek(file_.fd, 0, SEEK_CUR) >= 0,
                  Failure::io, "Media descriptor is not seekable; use a local file");
        checkFile(offset <= info.st_size &&
                  (length < 0 || length <= info.st_size - offset),
                  Failure::argument, "Media descriptor range exceeds file");
        offset_ = static_cast<std::uint64_t>(offset);
        size_ = static_cast<std::uint64_t>(length < 0 ? info.st_size - offset : length);
    }

    FileDescriptorSource(const FileDescriptorSource&) = delete;
    FileDescriptorSource& operator=(const FileDescriptorSource&) = delete;

    std::uint64_t size() const override { return size_; }

    std::size_t read_at(std::uint64_t offset, Byte* output, std::size_t capacity) override {
        checkFile(offset <= size_, Failure::argument, "Source offset beyond EOF");
        const auto count = (std::min)({size_ - offset, std::uint64_t(capacity),
            std::uint64_t((std::numeric_limits<ssize_t>::max)())});
        if (!count) return 0;
        checkFile(output != nullptr, Failure::argument, "Missing source output");
        ssize_t result;
        do {
            result = ::pread(file_.fd, output, static_cast<std::size_t>(count),
                             static_cast<off_t>(offset_ + offset));
        } while (result < 0 && errno == EINTR);
        checkFile(result >= 0, Failure::io, "Read media descriptor");
        return static_cast<std::size_t>(result);
    }
};
#endif

// Pass a lifetime token for retained buffers. A borrowed span must outlive every cursor.
class MemorySource final : public RandomAccessSource {
    const Byte* data_;
    std::size_t length_;
    std::shared_ptr<const void> owner_;

public:
    MemorySource(const Byte* data, std::size_t length, std::shared_ptr<const void> owner = {})
        : data_(data), length_(length), owner_(std::move(owner)) {
        checkFile(data || !length, Failure::argument, "Missing buffer");
    }

    std::uint64_t size() const override { return length_; }

    std::size_t read_at(std::uint64_t offset, Byte* out, std::size_t capacity) override {
        checkFile(offset <= length_, Failure::argument, "Invalid memory read");
        if (!capacity) return 0;
        if (!out) throw FileError(Failure::argument, "Invalid memory read");

        const auto n = (std::min)(capacity, length_ - static_cast<std::size_t>(offset));
        if (n) std::memcpy(out, data_ + offset, n);
        return n;
    }
};

using Source = std::shared_ptr<RandomAccessSource>;

inline Source openRead(const std::filesystem::path& path) {
    return std::make_shared<FileSource>(path);
}

// Each playback, preview or probe gets its own position over a shared source.
class Reader {
    Source source_;
    std::uint64_t position_ = 0;

public:
    explicit Reader(Source source) : source_(std::move(source)) {
        checkFile(bool(source_), Failure::argument, "Missing source");
    }

    std::uint64_t size() const { return source_->size(); }
    std::uint64_t tell() const { return position_; }

    void seek(std::uint64_t offset) {
        checkFile(offset <= size(), Failure::argument, "Seek beyond EOF");
        position_ = offset;
    }

    std::size_t read(Byte* output, std::size_t capacity) {
        const auto n = static_cast<std::size_t>((std::min)(size() - position_, std::uint64_t(capacity)));
        if (!n) return 0;
        checkFile(output != nullptr, Failure::argument, "Missing output");

        const auto count = source_->read_at(position_, output, n);
        checkFile(count && count <= n, Failure::io, "Short source");
        position_ += count;
        return count;
    }

    std::unique_ptr<Reader> clone() const { return std::make_unique<Reader>(source_); }
};

inline std::string readAll(RandomAccessSource& source) {
    const auto size = source.size();
    checkFile(size <= std::string().max_size(), Failure::io, "File too large");

    auto result = std::string(static_cast<std::size_t>(size), '\0');
    source.read_exact(0, reinterpret_cast<Byte*>(result.data()), result.size());
    return result;
}

inline void writeAll(const std::filesystem::path& path, const std::string& bytes) {
    checkFile(bytes.size() <= static_cast<std::uint64_t>((std::numeric_limits<std::streamsize>::max)()),
              Failure::io, "Output too large");

    auto out = std::ofstream(path, std::ios::binary | std::ios::trunc);
    checkFile(bool(out), Failure::io, "Open output");

    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    out.close();
    checkFile(bool(out), Failure::io, "Write output");
}
} // namespace ofe::files
