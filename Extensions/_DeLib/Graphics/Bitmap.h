#pragma once

#include <cstddef>

namespace ofe::graphics {
// Borrowed 24/32-bit BGR with optional separate 8-bit alpha. Both pointers
// address logical row zero, with signed strides in bytes. No ownership crosses
// the compiler boundary. The fourth color byte is reserved and never changed.
struct Bitmap {
    unsigned char* color;
    unsigned char* alpha;
    int width, height, pitch, alphaPitch, bytes;
};

bool ProjectBitmap(Bitmap src, Bitmap dst, const double inverse[3][3], int x0, int y0) noexcept;
bool KeyBitmap(Bitmap image, int colorRef, int alpha, bool premultiplied) noexcept;
// One intermediate plane and one input row per horizontal worker.
// Optional scratch must be disjoint from both planes. Capacity is in pixels.
std::size_t BlurScratchSize(Bitmap image, int workers) noexcept;
bool BlurBitmap(Bitmap image, int radius, int workers, unsigned* scratch = nullptr,
                std::size_t capacity = 0) noexcept;
} // namespace ofe::graphics
