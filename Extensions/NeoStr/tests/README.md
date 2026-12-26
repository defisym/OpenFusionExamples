# NeoStr regression checks

`NeoStrCore` owns text, layout, events and remark placement. It borrows a word
break cache, a `NeoStrRenderer` and a `NeoStrAdapter` for its entire lifetime.
`NeoStr.h` wires these up for Windows. Two runtimes can share a renderer
implementation when they use the same font library.

A renderer measures glyphs and draws the main text and all remarks into one
frame. Its only output to the adapter is a synchronous call to
`NeoStrTextureSink::Submit`. The view contains straight-alpha BGRA8 pixels
with a signed byte stride from the logical top row. Copy it during the call.
After a successful copy, the core places runtime icons and calls `Finish`.
Only the Fusion adapter deals with DIB orientation, the separate alpha plane,
premultiplication, hardware upload, scrolling and blitting.

Windows uses the original GDI measurements by default. To evaluate the
alternative from `GDI+Measure`, create a `NeoStrFontCacheGDIPlus` with
`NeoStrFontCacheGDIPlus::Measurement::GDIPlus` before `Alloc`. Use a separate
cache for each policy. The measurement policy leaves saved properties unchanged.

## Format commands

`NeoStrFormatParser::FindStyle` maps each built-in name and alias to one
handler. For example, `Weight` and `W` use `FontNumber` with the font weight
member. A reversible style added here also works inside named formats.

Call `core.DefineFormat(L"Title=[B][Size=24]")` before `GetFormat`, then use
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
  simulated parameter callbacks. It also exercises the GDI+ renderer, actual Fusion memory
  surfaces, positive and negative row strides, icon caching and the raw-prefix
  operation. It reports measurement differences to stderr and writes layout
  and pixel signatures to `results.txt`. Compare results on the same host with
  the same fonts and DPI. A universal pixel hash would be machine-dependent.
- To capture the pre-refactor signatures, run just the `RenderCase` cases and
  raw-prefix check against the original `Common.h` and original Release objects.
  The renderer and adapter checks require the new interfaces.

These tests do not start a Fusion display or exercise device GPU drivers.
Check hardware upload, transforms and scrolling in a Fusion application.
