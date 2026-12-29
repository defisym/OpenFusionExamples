#pragma once

#include <algorithm>
#include <cstdint>
#include <thread>

namespace ofe::graphics {
// The caller supplies the working dimensions after downsampling. Only the
// automatic mode trades throughput for headroom on the Fusion runtime.
inline constexpr int BlurWorkers(int divide, int width, int height,
                                 unsigned available = std::thread::hardware_concurrency()) {
    const int limit = (std::max)(1, static_cast<int>(available));
    if (divide == -1)
        return std::int64_t(width)*height <= 128*1024 ? 1 : (std::min)(4,limit);
    return (std::clamp)(divide,1,limit);
}
} // namespace ofe::graphics
