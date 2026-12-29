# NeoPic mobile SDK comparison

The display token identifies the source image. A horizontal or vertical mirror
belongs to a draw until a consumer requests actual pixels. Never flip a shared
CImage in place. Preserve the positive scale, source hotspot, scroll, tint,
filter, shader index and independent secondary sampler leases.

| Operation | Android Fusion SDK | iOS Fusion SDK | NeoPic decision |
| --- | --- | --- | --- |
| Scale, rotate, tint and effects | GLRenderer.renderScaledRotatedImage | CRenderer::renderScaledRotatedImage | Continue native rendering for unflipped images. |
| Mirror for display | GLRenderer.renderScaledRotatedImageWrapAndFlip | CRenderer::renderScaledRotatedImageWrapAndFlip | Reuse the source token and pass flip flags. Android probes the signature and retries software on failure. iOS checks matrix mutation and falls back for premultiplied images because this SDK method disables premultiplication. |
| Mirror stored pixels | CImage.flipHorizontally / flipVertically | CBitmap.reverseX / reverseY | Avoid mutating aliases. Materialize the C++ variant for a borrowed display handle or raw bitmap export. |
| Snapshot | readFrameToTexture, readFramePixels | frameRtt, readFBO | Borrow the Android snapshot until CPU data is needed. iOS retains its supported UIImage capture path. |
| Image upload | CImage.createTexture and GL upload | CImage.initWithWidth:andHeight: | Populate the final native resource. Sprite and repeating sampler state stay separate. |
| Offset, wrap and mosaic | WrapAndFlip and renderPattern | WrapAndFlip and renderPattern | A16 and A28 replace image contents. A draw-only offset or repeat would lose the edit on the next operation or export. |
| Nine-slice and backdrop | GLRenderer.renderBlit, renderPattern, image bank | CBitmap stretch/rotate, renderPattern, image bank | Keep the composed output and transformed hotspot in the common raster path. Use the native image bank for the final backdrop. |
| Perspective, blur and alpha | No verified equivalent with matching pixels | renderPerspective takes a directional effect, not the A15 matrix | Keep C++ sampling, edge handling, alpha and rounding. |

## Software fallback

The shared _DeLib/Graphics/Raster.cpp defaults to scalar kernels. Android, iOS and
the optional Win32 clang-cl raster set OFE_RASTER_ENABLE_SIMD=1. This enables 128-bit
vectors on supported NEON and SSE2 targets with Clang or GCC 12+. Defining
OFE_RASTER_FORCE_SCALAR=1 overrides the opt-in. Windows retains cSurface for
resource ownership and passes locked planes to the shared raster kernels. Host tests explicitly opt in for comparison.
Operations cover ARGB to RGBA conversion, optional premultiplication,
alpha replacement, transparency scanning, horizontal mirroring and the four
StackBlur channel sums. Vertical mirrors copy rows. CTest builds both modes.

Raster accepts a PixelView over straight ARGB with a signed byte pitch.
Keep the backing memory alive and point to the first logical row. PixelView::Bgrx borrows writable 32-bit rows
with separate alpha or opaque pixels. Its color stride is in pixels and its
alpha stride is in bytes. The packed constructor accepts a byte pitch. Both layouts share projection, color keying
and StackBlur. FusionPixelView owns the SDK locks until the operation finishes.
The Fusion surface must outlive that view. Premultiplied keying uses the Fusion
channel lookup table and rescales RGB only for pixels whose alpha changes.

ImportRgba consumes native RGBA bytes on little-endian targets. On Android the
NDK lock is scoped to the import. The retained pixel buffer outlives the Java
bitmap. On iOS Core Graphics writes into the retained buffer and the import
normalizes its channels in place. Neither path borrows a GPU texture as CPU memory.

StackBlur
can reuse caller-provided scratch storage. Its vertical pass works on 64
adjacent columns per block. The upload kernel uses eight 16-bit products.

To compare optimized and reference kernels from Extensions, build twice
with the same compiler and flags. Run both binaries and compare the dumps.

```sh
src="Android_Gradle/tests/neopic/RasterBench.cpp _DeLib/Graphics/Raster.cpp"
c++ -std=c++20 -O2 -pthread -I_DeLib -DOFE_RASTER_ENABLE_SIMD=1 $src -o raster
c++ -std=c++20 -O2 -pthread -I_DeLib -DOFE_RASTER_FORCE_SCALAR=1 $src -o scalar
./raster raster.bin
./scalar scalar.bin
cmp raster.bin scalar.bin
```

For hardware acceptance, draw two displays of the same library image with
different signs, a custom hotspot, rotation, scroll and an effect sampler.
Check non-square, non-power-of-two images and both alpha modes. Flip a captured
frame before the scene changes, then export it and compare all four corners.
Check fallback on exporters without the flip method. The host fixtures verify
calls and pixel results but do not exercise the mobile drivers.
