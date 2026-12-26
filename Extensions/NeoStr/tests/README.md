# NeoStr regression checks

`NeoStrCore` owns text, layout, events and remark placement. It borrows a word
break cache, a `NeoStrRenderer` and a `NeoStrAdapter` for its entire lifetime.
`NeoStr.h` wires these up for Windows. Two runtimes can share a renderer
implementation when they use the same font library.

A renderer measures glyphs and draws the main text and all remarks into one
frame. The core calls `Submit()` without handling the frame or its format.
Each backend binds a compatible `NeoStrFrameSink<Frame>` at construction.
The sink borrows the frame only during the call and must outlive the renderer.
Icons and `Finish` run only after a successful submission.

On Windows, GDI+ releases its graphics context and passes the original `Bitmap&`
to the Fusion adapter. The adapter locks the bitmap, copies its signed-stride
rows into the Fusion DIB and separates alpha. It then composites icons, applies
premultiplication when needed and uploads the result. A different backend can
submit its own native type without exposing pixel storage to the core.

Windows uses the original GDI measurements by default. To evaluate the
alternative from `GDI+Measure`, create a `NeoStrFontCacheGDIPlus` with
`NeoStrFontCacheGDIPlus::Measurement::GDIPlus` before `Alloc`. Use a separate
cache for each policy. The measurement policy leaves saved properties unchanged.

### Font sizes

NeoStr stores font heights in logical pixels at 96 DPI. The Windows editor
and runtime convert Fusion LOGFONT values on input and output. Base fonts,
inline sizes and named formats use the same scale for measurement and drawing.
Pass point sizes directly. Remove manual DPI corrections from setters and
save/load expressions when upgrading. Existing stored heights are retained
because projects carry no record of the original display DPI.

## Text and index boundaries

The parser, font styles, word wrapping, remarks, tag and icon parameters and
renderer interfaces use `char32_t` and `std::u32string_view`. All core indices
count Unicode code points. Keep the source map next to the platform string.

```cpp
UnicodeIndexMap rawUnits;
auto points = to_utf32_string(nativeInput, &rawUnits);
core.GetFormat(points);
auto sourceOffset = rawUnits.sourceOffset(core.RawIndex(filteredPoint));
```

`UnicodeConversion.h` accepts UTF-8, UTF-16 and native wide string views.
`to_utf8_string`, `to_utf16_string` and `utf32_to_wide` encode the result and
can also populate a map. The last offset is the input or output length in its
own units. `codePointAt` maps any unit inside one character to its code point.
`prefixLength` rounds a partial character up. Out-of-range lookups return
`size_t(-1)`. Invalid UTF-8 throws. When decoding native UTF-16, each unpaired
surrogate becomes U+FFFD and retains its source offset.

`RawIndex` tracks the start of a filtered character in the original markup.
`RawPrefixEnd` tracks the end of a filtered prefix, including escapes and
whole icon commands and excluding trailing tags. Windows `NeoStr::SourceOffset`
composes the first mapping with the original UTF-16 offsets. GDI and GDI+
consume both halves of a surrogate pair in one measurement or drawing call.
A multi-code-point grapheme may still require several calls.

## Format commands

`NeoStrFormatParser::FindStyle` maps each built-in name and alias to one
handler. For example, `Weight` and `W` use `FontNumber` with the font weight
member. A reversible style added here also works inside named formats.

Call `core.DefineFormat(U"Title=[B][Size=24]")` before `GetFormat`, then use
`[Title]Heading[/Title]` in the original string. The parser stores the handler
and its argument, evaluates relative values on entry and restores the stack
depths on exit. A borrowed `NeoStrFormatDefinitions` must outlive the core.
Fusion holds one set per runtime object, including its filters and remarks.

## Embedded fonts

Pass one file or a directory to the existing `Embed Font` action. A directory
is read in filename order without recursion. Plain directories accept .ttf,
.otf, .ttc and .otc, case-insensitively. With a key, NeoStr tries each regular
file because encrypted assets may have custom names. For a single file the
extension is unrestricted. Invalid files and duplicate faces are skipped.
Windows requires both GDI and GDI+ to accept each file. Prefer fonts with
TrueType outlines for compatibility.

The shared OpenType renderer exposes `AddFonts(path)` and `AddFonts(blob)`.
Both return the number of newly registered faces. A platform can supply a
decrypted or packaged font as a HarfBuzz blob. Register before layout.

## Host checks

Use an x86 VS developer prompt and the project's matching v143 toolset. Build
`Release Unicode|Win32` first. Set `PostBuildEventUseInBuild=false` to avoid
installing the build. Add the Unicode runtime directory containing `mmfs2.dll`
to `PATH`. From `Extensions\NeoStr` run the following with the actual
intermediate directory containing the Release object files and `NeoStr.mfx`.

```bat
tests\RunRegression.cmd Obj\Unicode\Release
```

An optional second argument gives the root of a checkout containing the
untracked Fusion SDK, Boost and OpenSSL dependencies. The runner writes binaries to the
intermediate directory. The font tests create a temporary folder with copies
of installed Arial faces and remove it afterwards. Microsoft YaHei collection
checks run when msyh.ttc is installed. The bundled SetoFont sample exercises
file and memory registration, drawing and teardown with both measurement
policies. The tests register private fonts only in their own process.

- `NeoStrCoreRegression.cpp` uses a recording renderer and adapter without
  Windows or Fusion headers. It checks style scopes, newlines, nested remarks,
  redefinition, removal, invalid definitions, raw offsets, partial visibility,
  icon ordering and rejected frames.
- `NeoStrRegression.cpp` loads `NeoStr.mfx`, checks menu IDs and calls the
  format action and two expressions through the exported jump tables with
  simulated parameter callbacks. It checks supplementary characters in callbacks,
  positions and raw prefixes. It also exercises the GDI+ renderer, actual Fusion
  memory surfaces, both row stride signs, icon caching and the raw-prefix
  operation. Scroll queries use a staged bitmap with `bNoBlit` and check the
  vertical layout origin independently of the crop and border.
  It reports measurement differences to stderr and writes layout
  and pixel signatures to `results.txt`. Compare results on the same host with
  the same fonts and DPI. A universal pixel hash would be machine-dependent.
- To capture the pre-refactor signatures, run just the `RenderCase` cases and
  raw-prefix check against the original `Common.h` and original Release objects.
  The renderer and adapter checks require the new interfaces.

The standard tests use memory surfaces and need no Fusion display.

## Shared OpenType renderer

`Extensions/_DeLib` holds the shared C++ implementation. The dependency path
is NeoStrCore, NeoStrRendererOpenType, NeoStrHarfBuzzBatch and a native frame
sink. HarfBuzz supplies font tables, glyph advances and outlines. The platform
owns the font sources, graphics context, target, icons and final presentation.
The existing Windows extension keeps its GDI measurements. The platform sink
receives positioned glyphs, straight ARGB colors and target dimensions.

Register scalable fonts before constructing the core. AddFont takes a borrowed
HarfBuzz blob and a zero-based face index for collections. AddFace accepts a
borrowed face from a platform loader. The renderer keeps its own reference.
Keep each renderer on one thread. Point sizes use 96 logical pixels per inch.
The family name is the name used by the format commands.

~~~cpp
NeoStrRendererOpenType renderer(sink);
if (!renderer.AddFont(U"Body", latin) || !renderer.AddFont(U"Japanese", cjk))
    return false;
WordBreakHandler words;
NeoStrCore text(renderer, adapter, words, {U"Body", -32}, 0xffffffff, 0);
~~~

Measurement and encoding share face selection. A missing code point tries
registered families in order, then U+FFFD and a question mark. The original
string and its offsets stay intact. Register real bold or italic faces for
the best results. Variable weight and synthetic styles are also supported.
The existing character-based layout still uses nominal advances. Hinting
and rounding can differ from GDI. The host can call SetAnimating(true)
during reveal or shake to reuse an unchanged prefix, then SetAnimating(false)
to release it. The default drops geometry after submission.

RunRegression includes the SDK-independent OpenType fixture in the optional
build below. This change adds no mobile Runtime adapter or release package.

### OpenGL ES 3 target

Pair one `NeoStrGLES3` sink with one renderer and context. Bind a complete
offscreen framebuffer of the requested size before submission. The sink
clears color attachment 0, draws premultiplied text and restores host state.
Composite icons in the platform adapter afterwards. Call `Release()` while
the context is current or `ContextLost()` after it disappears.

When the host lends a 2D texture directly, call `SubmitToTexture(batch, id,
premultiplied)` with a level-zero RGBA target matching the frame. The sink
restores the draw framebuffer and leaves the read framebuffer alone. A
premultiplied texture receives glyphs directly. Straight-alpha output uses
one reusable RGBA8 intermediate texture (four bytes per pixel) and a GPU
pass that divides by the final alpha after blending. Neither path reads
pixels back to the CPU.

Build `tests/NeoStrGLES3Regression.cpp` and `../_DeLib/NeoStrGLES3.cpp`
with the same C++ and include settings as the OpenType test. Link HarfBuzz
GPU, HarfBuzz, EGL and GLES 3. Pass a Noto Sans JP font file as the first
argument. The standalone EGL test checks translucent edges, inherited GL
state, both alpha modes, repeat draws, release and recreation, and an empty reveal. It does
not require a Fusion mobile runtime.

## Optional Windows GPU backend

The default build has no HarfBuzz dependency. To opt in, use an x86 v143
developer prompt with CMake, Ninja and the Windows SDK shader tools. Build
[HarfBuzz 15.2.0](https://github.com/harfbuzz/harfbuzz/tree/15.2.0)
with DirectWrite and GPU support. Keep its source checkout outside the
extension. Set `HB` to the absolute path of that checkout and run the following
from `Extensions\NeoStr`.

```bat
set "NeoStrHarfBuzz=true"
set "HarfBuzzInclude=%HB%\src"
set "HarfBuzzLib=%HB%\build-x86"
cmake -S "%HB%" -B "%HarfBuzzLib%" -G Ninja -DCMAKE_BUILD_TYPE=Release ^
  -DHB_HAVE_DIRECTWRITE=ON -DHB_BUILD_GPU=ON -DHB_BUILD_GPU_DEMO=OFF ^
  -DHB_BUILD_RASTER=OFF -DHB_BUILD_VECTOR=OFF -DHB_BUILD_SUBSET=OFF ^
  -DHB_BUILD_UTILS=OFF -DBUILD_SHARED_LIBS=OFF
cmake --build "%HarfBuzzLib%"
msbuild NeoStr.vcxproj /t:Rebuild /p:Platform=Win32 "/p:Configuration=Release Unicode" /p:PostBuildEventUseInBuild=false
tests\RunRegression.cmd Obj\Unicode\Release
```

MSBuild imports these environment variables and defines `NEOSTR_HARFBUZZ_GPU`.
Use matching x86 Debug libraries for Debug Unicode. Build Run_Only Unicode
with the Release libraries. Use a clean intermediate directory when changing
the switch. FxCompile reads HarfBuzz's HLSL from the same source tree as the
encoder and writes bytecode headers into the intermediate directory. Include
HarfBuzz's [license notice](https://github.com/harfbuzz/harfbuzz/blob/15.2.0/COPYING)
when distributing a build that links it.

The opt-in tests need a D3D11 desktop, the Unicode Fusion runtime, Arial,
Noto Sans SC and Noto Sans JP. The portable fixture checks outline offsets,
style changes, missing glyphs and prefix reuse. The host fixture uses a hidden
screen and reads its pixels after EndRendering. It verifies the active path
separately so a successful GDI+ fallback cannot conceal a failed GPU test.

### Drawing and fallback

- GDI continues to measure. DirectWrite opens the face selected in that DC.
  HarfBuzz GPU encodes outlines for the code points positioned by NeoStr.
  This preserves character indices and wrapping. It does not add run shaping,
  ligatures or bidirectional layout.
- The adapter lends the final Fusion RTT's render target view during its
  active pass. A deferred D3D11 command list restores the immediate context
  before native icon Blit and screen BlitEx. There is no CPU text readback.
- Static text keeps its final surface. During shake or partial reveal, only
  that object's active sequence can reuse geometry. Position and tint can
  change independently. No font atlas is preloaded or shared across objects.
- The direct path requires a D3D11 screen, feature level 11 and premultiplied
  alpha. The editor, external Graphics targets and GDI+ measurement stay on
  GDI+. Private or simulated faces, missing outlines, underline, strikeout,
  debug rectangles, more than 32 MiB of encoded outlines or a rejected GPU
  submission use GDI+. Replaying the draw list leaves callbacks untouched.
- Still check exported applications, device resets, custom effects and
  transformed RTT-to-RTT destinations separately. The automated fixture
  presents to a Fusion screen.
