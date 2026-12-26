#pragma once
#include "NeoPicCache.h"
#include "MemoryConstants.h"
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace neopic {
// The worker owns a separate platform reader. Only its staging map is writable
// off the runtime thread. No platform object or GPU resource is borrowed.
struct Assets {
    virtual ~Assets() = default;
    virtual std::string Bytes(const std::wstring& path) = 0;
    virtual NeoPicTextureHandle Image(const std::wstring& path, const std::string* bytes) = 0;
    virtual std::vector<std::wstring> List(const std::wstring& base) = 0;
    virtual std::unique_ptr<Assets> Worker() = 0;
    // Negative values signal system memory pressure.
    virtual int MemoryMB() = 0;
    std::string Read(const std::wstring& path, const std::wstring& key);
    NeoPicTextureHandle Decode(const std::wstring& path, const std::wstring& key);
};

struct Object;
class Library final : public NeoPicLibrary {
    const bool autoClean;
    const int memoryLimit;
    std::vector<Object*> owners;
    Object* recipient = nullptr;
    struct Job {
        std::mutex mutex;
        std::condition_variable wake;
        bool active = true;
        bool cancelled = false;
        std::atomic<bool> ready{false};
        NeoPicPreload staged;
        std::thread thread;
        ~Job();
        void SetActive(bool enabled);
        bool Wait();
    };
    std::unique_ptr<Job> job;
    int Limit() const;
    std::uint64_t Usage(int process) const;

public:
    Library(bool clean, int limit);
    void Attach(Object* object);
    void Detach(Object* object);
    void Start(Object* from, Assets& assets, std::wstring base, std::wstring key,
               std::wstring list, bool selected);
    void Keep(Assets& assets, const std::wstring& base, const std::wstring& list);
    void Clean(Assets& assets, bool force = false, int target = -1);
    int Tick(Object* object, Assets& assets);
};
}
