#pragma once

#include <cstdint>
#include <memory>

namespace ofe::graphics {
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
class Texture {
public:
    struct Size {
        int width = 0, height = 0;
        bool operator==(const Size&) const = default;
    };

    virtual ~Texture() = default;
    virtual Size GetSize() const = 0;
    virtual bool IsValid() const = 0;
    virtual bool IsHardware() const = 0;
    virtual bool IsTransparent() const = 0;
    virtual SurfaceMemUsage GetEstimateMemUsage() const = 0;
};

using TextureHandle = std::shared_ptr<Texture>;

} // namespace ofe::graphics
