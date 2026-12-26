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
untracked Fusion SDK, Boost and OpenSSL dependencies. The runner writes only
to the intermediate directory.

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

These tests do not start a Fusion display or exercise device GPU drivers.
Check hardware upload, transforms and scrolling in a Fusion application.
