#include "../EventFiles.h"
#ifdef _WIN32
constexpr auto nativeName = L"https://example.invalid/movie.mp4";
static_assert(ofe::files::localPath(nativeName) == nativeName);
static_assert(ofe::files::writePath(nativeName) == nativeName);
#endif
#include "../FileAccess.h"
#include <future>
#include <iostream>

using namespace ofe::files;
static void expect(bool ok) {
    if (!ok) throw std::runtime_error("File access regression");
}
struct ShortSource : RandomAccessSource {
    std::uint64_t size() const override { return (1ULL << 33) + 2; }
    std::size_t read_at(std::uint64_t off, Byte* out, std::size_t len) override {
        if (!len || off >= size()) return 0;
        *out = static_cast<Byte>(off);
        return 1;
    }
};
int main(int argc, char** argv) {
    expect(argc == 2);
    auto memory = std::make_shared<std::string>("hello");
    Reader first(std::make_shared<MemorySource>(reinterpret_cast<const Byte*>(memory->data()),5,memory));
    memory.reset();
    first.seek(4);
    auto preview = first.clone();
    Byte buf[2]{};
    expect(first.read(buf,2)==1 && *buf=='o' && !first.read(buf,1));
    expect(preview->read(buf,1)==1 && *buf=='h');
    try { preview->seek(6); return 1; } catch (const FileError&) {}
    expect(preview->tell()==1);
    ShortSource sparse;
    sparse.read_exact(1ULL<<33,buf,2);
    expect(buf[0]==0 && buf[1]==1);
    const std::filesystem::path path(argv[1]);
    writeAll(path,std::string("a\0b",3));
    {
        auto source=openRead(path);
        auto read=[source]{for(int i=0;i<500;++i)expect(readAll(*source)==std::string("a\0b",3));};
        auto task=std::async(std::launch::async,read);
        read();
        task.get();
    }
    std::filesystem::remove(path);
    std::cout<<"PASS: retained memory, independent cursors, large offsets, short reads and concurrent file access\n";
}
