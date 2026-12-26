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
cache for each policy. Neither the text syntax nor the saved properties change.

## Host checks

Use an x86 VS developer prompt and the project's matching v143 toolset. Build
`Release Unicode|Win32` first. Set `PostBuildEventUseInBuild=false` to avoid
installing the build. Add the Unicode runtime directory containing `mmfs2.dll`
to `PATH`. From `Extensions\NeoStr` run the following with the actual
intermediate directory containing the Release object files.

```bat
tests\RunRegression.cmd Obj\Unicode\Release
```

An optional second argument gives the root of a checkout containing the
untracked Fusion SDK, Boost and OpenSSL dependencies. The runner writes only
to the intermediate directory.

- `NeoStrCoreRegression.cpp` uses a recording renderer and adapter without
  Windows or Fusion headers. It checks style scopes, newlines, nested remarks,
  partial visibility, icon ordering and rejected frames.
- `NeoStrRegression.cpp` exercises the GDI+ renderer, actual Fusion memory
  surfaces, positive and negative row strides, icon caching and the raw-prefix
  operation. It reports measurement differences to stderr and writes layout
  and pixel signatures to `results.txt`. Compare results on the same host with
  the same fonts and DPI. A universal pixel hash would be machine-dependent.
- To capture the pre-refactor signatures, run just the `RenderCase` cases and
  raw-prefix check against the original `Common.h` and original Release objects.
  The renderer and adapter checks require the new interfaces.

These tests do not start a Fusion display or exercise device GPU drivers.
Check hardware upload, transforms and scrolling in a Fusion application.
