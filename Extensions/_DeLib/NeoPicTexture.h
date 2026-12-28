#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>

struct SurfaceMemUsage {
    std::uint64_t estimateRAMSizeMB = 0;
    std::uint64_t estimateVRAMSizeMB = 0;

    SurfaceMemUsage& operator+=(SurfaceMemUsage other) {
        estimateRAMSizeMB += other.estimateRAMSizeMB;
        estimateVRAMSizeMB += other.estimateVRAMSizeMB;
        return *this;
    }
};

// Each handle owns one backend resource. Replacing pixels publishes a new
// handle so consumers can distinguish two images with identical dimensions.
class NeoPicTexture {
public:
    struct Size {
        int width = 0, height = 0;
        bool operator==(const Size&) const = default;
    };

    virtual ~NeoPicTexture() = default;
    virtual Size GetSize() const = 0;
    virtual bool IsValid() const = 0;
    virtual bool IsHardware() const = 0;
    virtual bool IsTransparent() const = 0;
    virtual SurfaceMemUsage GetEstimateMemUsage() const = 0;
};

using NeoPicTextureHandle = std::shared_ptr<NeoPicTexture>;

// Only the owner thread changes the library. The preload thread reads the
// totals without walking the map or touching any graphics resources.
class NeoPicCacheUsage {
    std::atomic<std::uint64_t> ram{0}, vram{0};

public:
    void Add(SurfaceMemUsage usage) {
        ram += usage.estimateRAMSizeMB;
        vram += usage.estimateVRAMSizeMB;
    }
    void Remove(SurfaceMemUsage usage) {
        ram -= usage.estimateRAMSizeMB;
        vram -= usage.estimateVRAMSizeMB;
    }
    SurfaceMemUsage Read() const { return {ram.load(), vram.load()}; }
};

// Local pictures and library entries use exactly the same variant cache.
class NeoPicTextureCache {
    std::array<NeoPicTextureHandle, 4> images{};
    std::optional<bool> transparent;

public:
    enum Variant : unsigned { Original, Horizontal, Vertical, Both };

    NeoPicTextureCache() = default;
    explicit NeoPicTextureCache(NeoPicTextureHandle image) { images[Original] = std::move(image); }

    const NeoPicTextureHandle& Base() const { return images[Original]; }
    const NeoPicTextureHandle& Get(Variant variant) const { return images[variant]; }

    bool IsTransparent() {
        if (!transparent) transparent = !Base() || Base()->IsTransparent();
        return *transparent;
    }

    SurfaceMemUsage GetEstimateMemUsage() const {
        SurfaceMemUsage result;
        for (const auto& image : images)
            if (image) result += image->GetEstimateMemUsage();
        return result;
    }

    template<class Mirror>
    bool Resolve(Variant variant, Mirror&& mirror, NeoPicCacheUsage* usage) {
        if (!Base() || !Base()->IsValid()) return false;
        if (images[variant]) return true;

        auto from = Original;
        bool horizontal = variant == Horizontal;
        if (variant == Both) {
            // Reuse either existing flip. With a cold cache build X then Y.
            horizontal = !images[Horizontal] && images[Vertical];
            from = horizontal ? Vertical : Horizontal;
            if (!Resolve(from, mirror, usage)) return false;
        }
        auto image = mirror(*images[from], horizontal);
        if (!image || !image->IsValid()) return false;
        if (usage) usage->Add(image->GetEstimateMemUsage());
        images[variant] = std::move(image);
        return true;
    }
};
