#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

// A backend binds its native frame type to a compatible receiver at construction.
// The renderer owns the frame and lends it for the duration of Submit.
template<class Frame>
struct NeoStrFrameSink {
    virtual ~NeoStrFrameSink() = default;
    virtual bool Submit(Frame& frame) = 0;
};

// The core only needs runtime resources and composition after a successful submit.
struct NeoStrAdapter {
    virtual ~NeoStrAdapter() = default;
    using ControlParams = std::vector<std::u32string_view>;
    virtual std::uint32_t ResolveIcon(ControlParams& params) = 0;
    virtual void DrawIcon(std::uint32_t id, int x, int y, int size, bool resample) = 0;
    virtual void Finish() = 0;
};
