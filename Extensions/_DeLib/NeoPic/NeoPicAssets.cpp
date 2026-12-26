#include "NeoPicAssets.h"
#include "Encryption/CAPI.h"
#include "UnicodeConversion.h"
#include <stdexcept>

namespace neopic {
std::string Assets::Read(const std::wstring& path, const std::wstring& password) {
    auto data = Bytes(path);
    if (password.empty()) return data;
    const auto units = to_utf16_bytes(password);
    std::uint8_t key[ENCRYPTION_AES_KEY_SIZE], iv[ENCRYPTION_AES_IV_SIZE];
    std::string result(data.size(), '\0');
    std::size_t size = 0;
    if (Encryption_DeriveKeyAndIv(units.data(),units.size(),key,iv) != ENCRYPTION_OK ||
        Encryption_DecryptBuffer(key,iv,reinterpret_cast<const std::uint8_t*>(data.data()),data.size(),
                                 reinterpret_cast<std::uint8_t*>(result.data()),result.size(),&size) != ENCRYPTION_OK)
        throw std::runtime_error("NeoPic cannot decrypt the asset");
    result.resize(size);
    return result;
}

NeoPicTextureHandle Assets::Decode(const std::wstring& path, const std::wstring& key) {
    if (key.empty()) return Image(path,nullptr);
    const auto data = Read(path,key);
    return Image(path,&data);
}

static std::vector<std::wstring> Paths(Assets& assets, const std::wstring& base,
                                       const std::wstring& list, bool selected) {
    auto paths = assets.List(base);
    if (!selected) return paths;
    std::vector<std::wstring> matches;
    std::wstring prefix = base;
    if (!prefix.empty() && prefix.back() != L'/') prefix += L'/';
    for (std::size_t begin = 0; begin < list.size();) {
        const auto end = list.find(L'|',begin);
        auto name = list.substr(begin,end-begin);
        std::replace(name.begin(),name.end(),L'\\',L'/');
        if (!name.empty()) {
            const auto count = matches.size();
            for (auto& path : paths) {
                if (path.substr(path.find_last_of(L'/')+1) == name || path == prefix + name)
                    matches.push_back(path);
            }
            // Document URIs and embedded resources may have no directory index.
            if (matches.size() == count) matches.push_back(prefix + name);
        }
        if (end == std::wstring::npos) break;
        begin = end + 1;
    }
    return matches;
}

Library::Library(bool clean, int limit)
    : autoClean(clean), memoryLimit(std::clamp(limit,0,MAX_MEMORYLIMIT)) {}

int Library::Limit() const {
    return memoryLimit < CLEAR_MEMRANGE ? MAX_MEMORYLIMIT : memoryLimit - CLEAR_MEMRANGE;
}

std::uint64_t Library::Usage(int process) const {
    const auto m = GetEstimateMemUsage();
    return std::max({m.estimateRAMSizeMB,m.estimateVRAMSizeMB,std::uint64_t(std::max(process,0))});
}

Library::Job::~Job() {
    {
        std::lock_guard lock(mutex);
        cancelled = true;
    }
    wake.notify_one();
    if (thread.joinable()) thread.join();
}
void Library::Job::SetActive(bool enabled) {
    std::lock_guard lock(mutex);
    active = enabled;
    if (enabled) wake.notify_one();
}
bool Library::Job::Wait() {
    std::unique_lock lock(mutex);
    wake.wait(lock,[this] { return active || cancelled; });
    return !cancelled;
}
void Library::Attach(Object* owner) {
    owners.push_back(owner);
    if (job && !recipient) { recipient = owner; job->SetActive(true); }
}
void Library::Detach(Object* owner) {
    std::erase(owners,owner);
    if (recipient == owner) recipient = owners.empty() ? nullptr : owners.front();
    if (job && owners.empty()) job->SetActive(false);
}
void Library::Keep(Assets& assets, const std::wstring& base, const std::wstring& list) {
    if (list.empty()) gc.ClearKeepList();
    else gc.AppendKeepList(Paths(assets,base,list,true));
}
void Library::Start(Object* from, Assets& assets, std::wstring base, std::wstring key,
                    std::wstring list, bool selected) {
    if (job) return;
    auto next = std::make_unique<Job>();
    std::set<std::wstring> existing;
    for (const auto& it : entries) existing.insert(it.first);
    next->thread = std::thread([this, task=next.get(), reader=assets.Worker(), base=std::move(base),
                               key=std::move(key), list=std::move(list), selected,
                               seen=std::move(existing)]() mutable {
        try {
            if (!task->Wait()) return;
            const auto limit = std::uint64_t(Limit()/2);
            std::uint64_t staged = 0;
            for (const auto& path : Paths(*reader,base,list,selected)) {
                if (!task->Wait()) break;
                if (!seen.insert(path).second) continue;
                const int process = reader->MemoryMB();
                if (process < 0 || Usage(process)+staged >= limit) break;
                try {
                    auto image = reader->Decode(path,key);
                    if (!image) continue;
                    auto usage = image->GetEstimateMemUsage();
                    staged += std::max(usage.estimateRAMSizeMB,usage.estimateVRAMSizeMB);
                    task->staged.try_emplace(path,L"",std::move(image));
                } catch (const std::runtime_error&) {
                    // An unreadable image does not discard the rest of the batch.
                }
            }
        } catch (...) {
            // Publish the completed prefix on a platform or allocation failure.
        }
        task->ready.store(true,std::memory_order_release);
    });
    recipient = from;
    job = std::move(next);
}
void Library::Clean(Assets& assets, bool force, int target) {
    if (job || entries.empty()) return;
    const auto process = assets.MemoryMB();
    if (!force && process >= 0 && Usage(process) < std::uint64_t(Limit())) return;
    if (target < 0) target = memoryLimit/2;
    gc.UpdateCleanVec();
    while (gc.AbleToClean() && (process < 0 || Usage(assets.MemoryMB()) >= std::uint64_t(target)))
        EraseUnused(gc.GetCleanItem().first);
}
int Library::Tick(Object* owner, Assets& assets) {
    if (job && recipient == owner && job->ready.load(std::memory_order_acquire)) {
        auto done = std::move(job);
        recipient = nullptr;
        done->thread.join();
        Clean(assets);
        Merge(done->staged);
        return 1;
    }
    if (autoClean && !owners.empty() && owners.front() == owner) Clean(assets);
    return 0;
}
}
