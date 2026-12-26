#pragma once

#include "NeoPicTexture.h"

#include <algorithm>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

struct Count {
    std::size_t totalRef = 0;
    std::size_t priority = 0;
    std::size_t curRef = 0;

    std::size_t GetWeight(std::size_t countWeight) const {
        return totalRef * countWeight + priority;
    }
};

using RefCountPair = std::pair<std::wstring, Count>;
using RefCountVec = std::vector<RefCountPair>;

// The map slot stays stable across reloads. Display and nine-slice references
// protect the slot, while a shader can keep the previous texture alive.
class SurfaceLibValue {
    friend class NeoPicLibrary;
    friend class NeoPicPicture;
    NeoPicTextureCache textures;
    NeoPicCacheUsage* usage = nullptr;
    std::size_t revision = 0;
    using ShaderBinding = std::function<bool(const NeoPicTexture&)>;
    std::vector<ShaderBinding> shaders;

public:
    std::wstring Hash;
    Count refCount;

    const NeoPicTextureHandle& Base() const { return textures.Base(); }
    SurfaceMemUsage GetEstimateMemUsage() const { return textures.GetEstimateMemUsage(); }

    void RefImage() {
        ++refCount.curRef;
        ++refCount.totalRef;
    }
    void UnrefImage() { --refCount.curRef; }

    void RefShader(ShaderBinding binding) { shaders.push_back(std::move(binding)); }
    bool UpdateShaderUsage() {
        std::erase_if(shaders, [&](const auto& bound) { return !Base() || !bound(*Base()); });
        return !shaders.empty();
    }
    bool NotUsed() { return refCount.curRef == 0 && !UpdateShaderUsage(); }
};

using SurfaceLib = std::map<std::wstring, SurfaceLibValue>;
using NeoPicPreload = std::map<std::wstring, std::pair<std::wstring, NeoPicTextureHandle>>;

class GarbageCollection {
    SurfaceLib& entries;
    std::set<std::wstring> keep;
    RefCountVec candidates;

public:
    explicit GarbageCollection(SurfaceLib& library) : entries(library) {}

    void ClearKeepList() { keep.clear(); }
    void AppendKeepList(const std::vector<std::wstring>& paths) {
        keep.insert(paths.begin(), paths.end());
    }
    void UpdateCleanVec() {
        candidates.clear();
        candidates.reserve(entries.size());
        for (auto& [name, entry] : entries)
            if (!keep.contains(name) && entry.NotUsed())
                candidates.emplace_back(name, entry.refCount);
        const auto weight = entries.size();
        std::sort(candidates.begin(), candidates.end(), [weight](const auto& a, const auto& b) {
            return a.second.GetWeight(weight) > b.second.GetWeight(weight);
        });
    }
    bool AbleToClean() const { return !candidates.empty(); }
    RefCountPair GetCleanItem() {
        auto item = std::move(candidates.back());
        candidates.pop_back();
        return item;
    }
};

class NeoPicLibrary {
    NeoPicCacheUsage usage;
    std::size_t nextShaderId = 0;

public:
    SurfaceLib entries;
    GarbageCollection gc{entries};

    SurfaceMemUsage GetEstimateMemUsage() const { return usage.Read(); }
    bool Owns(const SurfaceLibValue* entry) const { return entry && entry->usage == &usage; }

    SurfaceLibValue& UpdateLib(const std::wstring& name, std::wstring hash,
                               NeoPicTextureCache textures) {
        const auto priority = entries.size();
        auto [it, inserted] = entries.try_emplace(name);
        auto& entry = it->second;
        if (inserted) {
            entry.refCount.priority = priority;
            entry.usage = &usage;
        } else if (entry.UpdateShaderUsage()) {
            std::wstring key;
            do {
                key = L"#shader/" + std::to_wstring(++nextShaderId);
            } while (entries.contains(key));
            auto& pinned = entries[key];
            pinned.usage = &usage;
            pinned.textures = std::move(entry.textures);
            pinned.shaders = std::move(entry.shaders);
            pinned.Hash = std::move(entry.Hash);
        } else {
            usage.Remove(entry.GetEstimateMemUsage());
        }
        entry.Hash = std::move(hash);
        entry.textures = std::move(textures);
        ++entry.revision;
        usage.Add(entry.GetEstimateMemUsage());
        return entry;
    }

    SurfaceLibValue& UpdateLib(const std::wstring& name, std::wstring hash,
                               NeoPicTextureHandle image) {
        return UpdateLib(name, std::move(hash), NeoPicTextureCache(std::move(image)));
    }

    void Merge(NeoPicPreload& pending) {
        for (auto& [name, item] : pending)
            if (!entries.contains(name)) UpdateLib(name, item.first, std::move(item.second));
        pending.clear();
    }

    void UpdateShaderUsage() {
        for (auto& item : entries) item.second.UpdateShaderUsage();
    }

    void EraseUnused(const std::wstring& name) {
        auto it = entries.find(name);
        if (it == entries.end() || !it->second.NotUsed()) return;
        usage.Remove(it->second.GetEstimateMemUsage());
        entries.erase(it);
    }

    void ResetLib() {
        std::erase_if(entries, [&](auto& item) {
            if (!item.second.NotUsed()) return false;
            usage.Remove(item.second.GetEstimateMemUsage());
            return true;
        });
    }
};

// One registry per application. Keys are copied verbatim from the host.
// Map nodes stay alive across frames, even with no current Lib instances.
template<class Library = NeoPicLibrary>
class NeoPicLibraryRegistry {
    std::map<std::wstring, Library> libraries;

public:
    // Only the first instance of each name supplies the library settings.
    template<class... Args>
    Library& GetOrCreate(const std::wstring& name, Args&&... args) {
        return libraries.try_emplace(name, std::forward<Args>(args)...).first->second;
    }

    SurfaceMemUsage GetEstimateMemUsage() const {
        SurfaceMemUsage total;
        for (const auto& item : libraries) total += item.second.GetEstimateMemUsage();
        return total;
    }

    template<class Visitor>
    void ForEach(Visitor&& visit) {
        for (auto& item : libraries) visit(item.second);
    }
};

// A display owns its local variants or leases one stable library slot.
// The selected variant belongs to the display, never to the shared entry.
class NeoPicPicture {
    NeoPicTextureCache local;
    SurfaceLibValue* entry = nullptr;
    std::size_t revision = 0;
    NeoPicTextureCache::Variant selected = NeoPicTextureCache::Original;

    NeoPicTextureCache& Cache() { return entry ? entry->textures : local; }

public:
    NeoPicPicture() = default;
    NeoPicPicture(const NeoPicPicture&) = delete;
    NeoPicPicture& operator=(const NeoPicPicture&) = delete;
    ~NeoPicPicture() { if (entry) entry->UnrefImage(); }

    SurfaceLibValue* Entry() const { return entry; }
    bool Changed() const { return entry && revision != entry->revision; }
    void Refresh() {
        if (!Changed()) return;
        revision = entry->revision;
        selected = NeoPicTextureCache::Original;
    }

    const NeoPicTextureHandle& Original() const {
        return entry ? entry->Base() : local.Base();
    }

    const NeoPicTextureHandle& Source() const {
        if (Changed()) return entry->Base();
        return (entry ? entry->textures : local).Get(selected);
    }
    bool IsTransparent() { return Cache().IsTransparent(); }

    void Attach(SurfaceLibValue& value) {
        if (entry) entry->UnrefImage();
        local = {};
        entry = &value;
        entry->RefImage();
        revision = entry->revision;
        selected = NeoPicTextureCache::Original;
    }
    void SetLocal(NeoPicTextureHandle image) {
        if (entry) entry->UnrefImage();
        entry = nullptr;
        local = NeoPicTextureCache(std::move(image));
        selected = NeoPicTextureCache::Original;
    }
    void Publish(NeoPicLibrary& library, const std::wstring& name) {
        if (!entry && local.Base()) Attach(library.UpdateLib(name, name, local));
    }

    template<class Mirror>
    bool Select(bool flipX, bool flipY, Mirror&& mirror) {
        Refresh();
        const auto variant = static_cast<NeoPicTextureCache::Variant>(
            (flipX ? NeoPicTextureCache::Horizontal : 0u) |
            (flipY ? NeoPicTextureCache::Vertical : 0u));
        if (!Cache().Resolve(variant, mirror, entry ? entry->usage : nullptr)) return false;
        selected = variant;
        return true;
    }
};
