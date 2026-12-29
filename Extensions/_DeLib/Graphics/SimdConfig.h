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
