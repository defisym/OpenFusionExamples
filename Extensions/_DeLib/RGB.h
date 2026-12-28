#pragma once

#include <cstdint>
#include <tuple>

// Fusion effect coefficients store red in bits 16-23, green in 8-15 and blue in 0-7.
namespace RGB32 {
    constexpr auto Unpack(std::uint32_t rgb) {
        return std::make_tuple(static_cast<std::uint8_t>(rgb >> 16),
                               static_cast<std::uint8_t>(rgb >> 8),
                               static_cast<std::uint8_t>(rgb));
    }

    constexpr std::uint32_t Pack(std::uint8_t r, std::uint8_t g, std::uint8_t b) {
        return (std::uint32_t{r} << 16) | (std::uint32_t{g} << 8) | b;
    }
}
