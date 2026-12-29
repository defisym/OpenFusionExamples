#pragma once

// Explicit opt-in on supported targets. Scalar mode always takes precedence.
#ifndef OFE_RASTER_ENABLE_SIMD
#define OFE_RASTER_ENABLE_SIMD 0
#endif
#if OFE_RASTER_ENABLE_SIMD && !defined(OFE_RASTER_FORCE_SCALAR) && \
    (defined(__clang__) || (defined(__GNUC__) && __GNUC__ >= 12)) && \
    (defined(__ARM_NEON) || defined(__SSE2__)) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
#define OFE_RASTER_SIMD 1
#else
#define OFE_RASTER_SIMD 0
#endif

#if defined(OFE_BITMAP_REQUIRE_SIMD) && !OFE_RASTER_SIMD
#error Win32 SIMD raster requires clang-cl with SSE2 enabled
#endif

#if OFE_RASTER_SIMD
#include <cstdint>
#include <cstring>

namespace ofe::graphics::detail {
using U8x4 = std::uint8_t __attribute__((vector_size(4)));
using U32x4 = std::uint32_t __attribute__((vector_size(16)));

inline U32x4 Load4(const void* p) {
    U32x4 v;
    std::memcpy(&v, p, sizeof(v));
    return v;
}
inline void Store4(void* p, U32x4 v) { std::memcpy(p, &v, sizeof(v)); }

inline U32x4 ExpandBytes(const void* p) {
    U8x4 bytes;
    std::memcpy(&bytes,p,sizeof bytes);
    return __builtin_convertvector(bytes,U32x4);
}
} // namespace ofe::graphics::detail
#endif
