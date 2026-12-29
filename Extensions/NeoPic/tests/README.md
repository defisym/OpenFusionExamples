# NeoPic portable core and Fusion checks

The shared headers live in Extensions/_DeLib. NeoPicTexture defines the
resource interface. NeoPicTextureHandle owns one resource. NeoPicTextureCache
keeps the original image and up to three lazily created flips.

NeoPicLibrary owns stable SurfaceLibValue entries. Each NeoPicPicture
references one entry or holds a local cache. The library must outlive its
displays and nine-slice references. A reload keeps the entry and its reference
counts, replaces all variants, and invalidates the selected image on each
display. A shader can retain the previous image until its binding expires.
Preload workers stage independent handles for merging on the runtime thread.

NeoPicRenderer selects a variant and computes nine-slice geometry. A backend
receives the selected texture for drawing. On Windows, NeoPicTextureFusion
owns the native surface, NeoPicImageIOFusion decodes or promotes images, and
NeoPicRendererFusion submits blits and maintains the offscreen target.
Bitmap callbacks borrow the view only for the duration of the call.

Named library tests cover exact Fusion object names, independent entries for
the same file path, display-first creation, separate cleanup settings and
handoff to a surviving or recreated same-name instance.

## Win32 bitmap kernels

Fusion, cSurface locks, scaling, shader handling and callbacks remain in
MSVC. The Win32 build compiles only Graphics/Raster.cpp with
clang-cl when available. FusionPixelView holds the SDK locks and exposes a
borrowed BGRX view with optional separate alpha. Moving it transfers the locks.
Projection shares matrix validation, inversion and truncation with mobile. Color keying resolves
the first pixel before parallel work. For premultiplied input, a zero-alpha
pixel is treated as black. Only changed opacity rescales premultiplied RGB. StackBlur packs one row per horizontal worker and writes the vertical result
directly into the locked BGR and alpha planes. The runtime thread reuses one
workspace per application, sized for the largest request until app teardown.
For W by H pixels and T horizontal workers this takes 4 * W * (H + T) bytes.

StackBlur with divide = -1 uses one worker for up to 131,072 pixels after
scaling and at most four above that limit. Explicit counts retain the existing
hardware limit and may exceed four. The calling thread participates in SIMD
passes. A pass can use fewer workers when it has fewer rows or column blocks.

Raster.targets checks LLVMInstallDir, VS LLVM, standalone LLVM and the
Android r28c NDK. Set OfeRasterClang to an explicit clang-cl.exe path when
needed. Use /p:OfeRasterSimd=true to require this backend and fail on a
missing compiler, or /p:OfeRasterSimd=false to compile the same kernels with MSVC.
MSVC scalar is the default when clang-cl is unavailable. Neither build
uses OpenMP. The Win32 SIMD variant requires SSE2.

BitmapRasterTest.cpp links the MSVC test driver with the Win32 clang-cl
raster. It checks odd widths, padded rows, reverse alpha pitch, 32-bit BGRX
color, keying, projection and blur against independent calculations.
For Fusion acceptance, exercise the same actions with a bitmap and a texture,
including a scaled blur, a custom hotspot and a transparent first pixel.

## Portable

Run from this directory with a C++20 compiler. The test uses fake textures
to check sharing, flipping, failed creation and retry, replacement, shader
retention, memory accounting, preload conflicts, collection and keep lists.
It also checks signed transforms, scrolling, clipping, stretching, minimum
dimensions and nine-slice invalidation after a same-size tile replacement.

~~~sh
c++ -std=c++20 -Wall -Wextra -Werror -O2 RendererTest.cpp -o renderer-test
./renderer-test
~~~

## Animation and nine-slice

Initialize the pinned nlohmann submodule in Extensions/_3rdLib. These tests
use the same JSON and playback headers as the Fusion extension. They exercise
bounded UTF-8 and JSONC input, Unicode filenames, frame inheritance, speed,
pause, hotspot offsets, effect composition, playback replacement in a finish
callback, tile lookup failures, source changes, cache hits and reference release.

~~~sh
c++ -std=c++20 -Wall -Wextra -Werror -O2 -I../../_DeLib -I../../_3rdLib \
    AnimationNineSliceTest.cpp -o animation-test
./animation-test
~~~

The host reads or decrypts the asset and passes a bounded UTF-8 buffer to
JsonInterface::Load(std::string_view). Enable SetComment() for JSONC.
Parse failures return false and expose LastError(). Animation and NineSlice
validate the resulting data and throw on invalid definitions.

NeoPicAnimation::Start and Advance take a lookup returning a NeoPicTextureHandle
for the requested file or the current picture. Advance also takes the completion
callback. Apply Compose to the returned animation's current frame only if
Advance returns a live animation. NeoPicNineSlice::Render looks up stable
library entries and delegates tile layout to NeoPicRenderer. Call ResetReference
when switching sources. The Fusion adapters own file paths, event dispatch,
error dialogs and writes to runtime objects.

## Windows

Use a Visual Studio x86 developer prompt, the Fusion SDK under Inc and
Extensions\Lib, and the project's regular third-party dependencies. Put the
Fusion Unicode runtime directory containing mmfs2.dll on PATH. From this
directory in a local development checkout, run the following commands.

~~~bat
if not exist Obj mkdir Obj
cl /std:c++20 /O2 /EHsc /W4 /WX RendererTest.cpp /FoObj\renderer.obj /FeObj\renderer.exe
Obj\renderer.exe
cl /std:c++20 /O2 /EHsc /W4 /WX /utf-8 /I..\..\_DeLib /I..\..\_3rdLib AnimationNineSliceTest.cpp /FoObj\animation.obj /FeObj\animation.exe
Obj\animation.exe
cl /std:c++20 /EHsc /O2 /Gy /Zc:wchar_t- /MD /DNDEBUG /DWIN32 /D_WINDOWS /DSTRICT /DUNICODE /D_UNICODE /DHWABETA /DRUN_ONLY /utf-8 ^
    /I.. /I..\..\_3rdLib /I..\..\_DeLib /I..\..\..\Inc /I..\..\_3rdLib\Boost /I..\..\_3rdLib\Encrypt-sdk\x86\include ^
    /FoObj\ /FeObj\fusion.exe RendererFusionTest.cpp ..\..\_DeLib\Graphics\Raster.cpp ^
    /link /OPT:REF /LIBPATH:..\..\Lib mmfs2.lib user32.lib gdi32.lib shell32.lib advapi32.lib comdlg32.lib ole32.lib
Obj\fusion.exe
~~~

To exercise both filter entry points, pass the directory containing the
Fusion .ift files (with a trailing backslash) followed by sample image paths.
For example, run `Obj\fusion.exe C:\Fusion\Filters\ rgb.png alpha.png test.jpg test.bmp`.
Use RGB and RGBA PNGs, an RGB JPEG and a 24-bit BMP. The test reports the
default import depth and verifies 32-bit file and memory imports at original
and scaled sizes. It checks the independent alpha plane against the default
decode at original size. With no arguments the test skips filter loading.

The Fusion test checks RGB and alpha values on real software surfaces, shared
flips in both clone paths, pointer import, detachment and size refresh on reload.
For GPU validation, run the NeoPic, animation and nine-slice MFAs in Fusion
with DX9 and DX11. Exercise both flip axes, scrolling, rotated hotspots, ink
effects, collision masks, pasting into a backdrop and preloading across frames.
