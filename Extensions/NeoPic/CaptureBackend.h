#pragma once
#include <cstdint>

// Stable property values, also used by the runtime factory and diagnostics.
enum class CaptureBackend : std::uint32_t {
    Dc = 0,
    Secondary = 1,
    // Value 2 was used by a retired prototype. Never reuse it.
};

constexpr CaptureBackend NormalizeCaptureBackend(std::uint32_t value) {
    return value <= static_cast<std::uint32_t>(CaptureBackend::Secondary)
        ? static_cast<CaptureBackend>(value) : CaptureBackend::Dc;
}
