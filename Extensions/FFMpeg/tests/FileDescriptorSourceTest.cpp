#include "FileAccess.h"
#include <array>
#include <iostream>

using namespace ofe::files;

static void require(bool ok, const char* what) {
    if (!ok) throw std::runtime_error(what);
}

int main() {
    // Sparse 10 GiB file; the regression requires neither a large download nor
    // allocating the entire file. A bounded asset starts past the 4 GiB boundary.
    char name[] = "/tmp/ofe-fd-XXXXXX";
    const int fd = mkstemp(name);
    require(fd >= 0, "create sparse file");
    ::unlink(name);
    constexpr std::int64_t size = 10LL * 1024 * 1024 * 1024;
    constexpr std::int64_t offset = 5LL * 1024 * 1024 * 1024;
    require(ftruncate(fd, size) == 0, "set sparse size");
    const std::array<Byte, 5> data{1, 2, 3, 4, 5};
    require(pwrite(fd, data.data(), data.size(), offset) == 5, "write asset");
    require(lseek(fd, 17, SEEK_SET) == 17, "set external cursor");

    auto whole = std::make_shared<FileDescriptorSource>(fd, 0, -1);
    auto asset = std::make_shared<FileDescriptorSource>(fd, offset, 5);
    auto tail = std::make_shared<FileDescriptorSource>(fd, offset, -1);
    require(whole->size() == size && asset->size() == 5 && tail->size() == size - offset,
            "64-bit descriptor sizes and slice length");
    Reader a(asset), b(asset), w(whole);
    std::array<Byte, 5> out{};
    w.seek(offset);
    require(w.read(out.data(), out.size()) == 5 && out == data, "read above 4 GiB");
    require(lseek(fd, 0, SEEK_CUR) == 17, "pread preserves external cursor");
    require(close(fd) == 0, "release borrowed descriptor");
    require(a.read(out.data(), 2) == 2 && out[1] == 2, "first reader after close");
    require(b.read(out.data(), 1) == 1 && out[0] == 1, "independent second cursor");
    a.seek(4);
    require(a.read(out.data(), 5) == 1 && out[0] == 5, "slice read stops at boundary");
    require(a.read(out.data(), 5) == 0 && a.tell() == 5, "slice EOF");

    int pipeFD[2];
    require(pipe(pipeFD) == 0, "create pipe");
    bool rejected = false;
    try { FileDescriptorSource input(pipeFD[0], 0, -1); }
    catch (const FileError&) { rejected = true; }
    close(pipeFD[0]); close(pipeFD[1]);
    require(rejected, "stream-only descriptor rejected, never materialized");
    std::cout << "PASS: 64-bit descriptor, bounded asset, independent cursors and ownership\n";
}
