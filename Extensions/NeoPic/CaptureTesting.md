# NeoPic frame capture

Select **Display Settings → Frame Capture → Capture Backend** in the object's
properties. One MFX contains both backends; there are no backend-selection
or benchmark macros. A normal Capture Frame Area action performs one capture and
hands off `_TempCapture` during the action.

| Property value | Backend | Source |
| --- | --- | --- |
| 0 (default) | Window DC | Existing `rhHEditWin` DC |
| 1 | Secondary Surface (DX11) | The Frame's valid secondary Surface region |

The selection belongs to each object, including library objects, and is saved in
the MFA/exported runtime data. Retired value 2 and other unknown values use DC. In a Fusion DX9
runtime, selecting Secondary Surface resolves to DC at object creation. The
ordinary and optional benchmark factories share this rule and log the fallback;
the saved property is retained so switching the project back to DX11 restores the
requested backend. DX11 captures still report their own failures rather than
falling back on an unavailable frame or failed copy.

The renderer is read from the window Surface metadata, or its
app Surface prototype if the window Surface is not created yet. No pixels are
copied from the current layer canvas to decide compatibility.

The DC backend uses a 32-bit BGRX DIB with a separate opaque Fusion alpha
plane. Check the published snapshot has depth 32 and alpha 255 after a
resize and a second capture. The fourth DIB byte is not the opacity.
The DX11 backend keeps its native 32-bit render target and writes opaque alpha.

## Structure and ownership

`FrameCapture` owns the common capture-and-publish transaction. `DcFrameCapture` and
`SecondaryFrameCapture` supply their respective images.
`Dx11FrameCapture` normalizes the image on Fusion’s immediate context.
The action calls `CaptureAndLoad` once using the available source. It never
waits for another Display.

The DC backend reuses its internal bitmap and clones it before publication. The GPU
backend transfers an owned RTT directly. Both reach
`LoadFromPointer(..., L"_TempCapture", ..., TakeOwnership)` without an additional
clone. Save or Show may follow in the same event. A source or submission
failure leaves the old image unchanged. Successful submission does not prove
GPU completion or detect later device loss.

The production path does not issue a completion query, flush, poll, or wait
during capture or destruction. Subsequent draws and effects on the same
immediate context follow the snapshot commands in order. CPU consumers such
as Save synchronize through Fusion’s bitmap readback. A different device or
external resource consumer must provide its own synchronization.

Production builds exclude the optional benchmark subclass or statistics runner.

## Output sizing and source limits

DC retains its normal client-sized output. GPU output uses the Fusion logical
viewport (`rh3WindowSx/rh3WindowSy`), preventing a physical-pixel screenshot from
being displayed oversized in a scaled scene. Client size, valid source image size,
native allocation size and destination size are separate quantities.

The full valid source rectangle is stretched to the destination size, following
the DC path's independent source/destination rectangles. Source dimensions need
not equal the viewport and aspect ratios need not match. For example, a 1920x1080
logical capture remains that size as a window is dragged through 1281x720,
1365x768 or other dimensions. Native allocation padding is excluded. The shared
GPU pass uses point/linear sampling according to the resize-filter option, writes
opaque alpha, supports the listed 8-bit RGBA/BGRA layouts and rejects unsupported
YUV/HDR formats. DX11.1 context-state swapping preserves Fusion's pipeline.

Secondary reads the full valid image of the current frame's DX11 render target
from texture coordinate (0, 0). It requires a valid DX11 display Surface but does not use client dimensions.
Frame effects, transforms, hotspot offsets and Surface drawing origins do not
block capture. Later composition can change what appears in the window.

The runtime may omit this target. Missing or invalid input returns immediately
and leaves the previous image unchanged. Unsupported resources, invalid sizes
and failed GPU copies also leave the previous image unchanged. The capture
never forces secondary rendering or substitutes the old transition surface.

## Edit-data compatibility

`Main.h` includes the versioned layout in `EditData.h`. V1 is frozen. V2 adds a
four-byte `CaptureBackend` and **64 reserved bytes**. Future fixed-size fields
must consume that reserve, reducing its length by their actual size/alignment;
the Win32 payload-budget assertion detects unintended growth.

`UpdateEditStructure` uses the same `UpdateEditData` helper as Fini. It copies all
V1 settings, defaults the new selector to DC, clears the reserve and updates the
allocation limit. The shared helper preserves the other SDK header fields and
sets the new size/version. New objects also initialize the selector and reserve
explicitly: Fusion's raw data allocation does not run C++ constructors.

## Optional derived benchmark

Production captures once and contains no timer, loop count or benchmark state.
To run the example, include the optional header in `Runtime.cpp`, after Common:

```cpp
#include "FrameCaptureBenchmark.h"
```

Replace the normal factory call in CreateRunObject with:

```cpp
rdPtr->pFrameCapture = CreateFrameCaptureBenchmark(rdPtr,
    NormalizeCaptureBackend(static_cast<std::uint32_t>(edPtr->captureBackend)),
    {100, 10}).release(); // Measured iterations, warmup calls.
```

The factory wraps the selected backend in `FrameCaptureBenchmark<Base>`. Counts
are constructor arguments, not macros. Restore `CreateFrameCapture` and remove
the optional include to return to the production implementation. No action,
property, serialized benchmark flag or saved event changes are required.

Let the scene render first, then call Capture
Frame Area once. The subclass performs warmup and measurement inside that action,
suppresses per-capture diagnostics and prints QPC wall-time statistics to VS debug
output/DebugView. Keep the same Release build, viewport, client size/DPI, filter,
effects, GPU and HWA/library settings when comparing backends. Keep any displayed
snapshot hidden to avoid recursion.

Samples include capture, allocation/normalization, synchronization and the
`_TempCapture` ownership handoff. DC is scaled to the same logical output size,
flushes GDI before cloning, and waits for its HWA upload under DX11. Saving a file
is outside measurement. Warmup and summary output are excluded. Success and
failure timings are separate; all-failed warmup skips measurement. P95 is nearest
rank. The first-call time is the first call of the batch, not necessarily a cold
process start. The last successful snapshot remains available after the loop.

There is no new Fusion Display between iterations.
Results measure snapshot processing throughput, not unique-frame capture FPS.
Only the benchmark inserts a GPU event and includes its 1 ms polling waits in wall time.
A query still pending after 250 ms fails that measurement.
Exception-safe session cleanup restores ordinary diagnostic behavior.

## Build and verification

Use VS2022, Win32, the existing private Fusion SDK/dependencies and Fusion 296 /
DX11. From an x86 VS Developer PowerShell:

```powershell
./Extensions/NeoPic/tests/CompileCapture.ps1 -RunGpuSmokeTest
msbuild Extensions/NeoPic/NeoPic.vcxproj /t:Rebuild /p:Configuration="Release Unicode" /p:Platform=Win32
```

The default script checks Main, Runtime, Edittime, General, the common capture
implementation and optional derived header against the real SDK, and compiles
the property resources. It fails if Inc/ccxhdr.h is absent. MFX linking is a
separate build step. Close Fusion before installing the rebuilt editor MFX;
rebuild/install Run_Only Unicode too when testing exported EXEs.

Public Windows CI uses `-NativeOnly -RunGpuSmokeTest`, with explicit scope:

- Production normalization runs with WARP: padded source cropping, logical
  resizing, RGBA/BGRA order, opaque alpha and state restoration. The second GPU
  pass reads the first snapshot immediately, before clearing the original.
  The first CPU synchronization point is the staging texture Map.
  Repeated 6x3, 2x6 and 2x2 outputs exercise independent aspect ratios and resizing.
- With the D3D debug layer available, a real WARP lifetime test checks named
  capture objects after one capture, 32 queued captures and repeated recreation. It
  verifies that live objects are observable during use, then that no named objects
  retain external references after destruction, without using ClearState. Missing
  debug-layer support is printed as SKIP, not represented as lifetime validation.
- Statistics tests check warmup, percentiles, failed samples and unavailable input.
- Production V1/V2 payload definitions and upgrade defaults are tested with a mock
  SDK header, including 64-byte reserve and backend-value validation.
- Production capture classes and optional subclass compile/run against small
  SDK test doubles: factory selection, virtual dispatch, owned publication,
  old-image preservation, failed warmup and exception/session cleanup.
- The secondary-source test supplies a real WARP texture through an SDK double.
  It covers absent and invalid surfaces, frame effects, rotation, scaling,
  offset hotspots, nonzero drawing origins and texture padding.

Test doubles never enter the plugin include path. They do not reproduce Fusion
layout/rendering, prove a real SDK build, or establish actual Fusion image
correctness. The Linux environment runs the portable completion, statistics
and edit-data tests; native/compiler/GPU evidence comes from the Windows workflow.

After installation, verify an old V1 MFA retains its settings and selects DC.
Select each new backend, save/reopen, and export to check persistence. On one
keypress, Capture then Save `_TempCapture` in the same event. Compare edge markers,
layers and image size against the intended child area. Test DX9 with Secondary selected (the log must show DC fallback), then
switch back to DX11 without changing the saved choice. Test fixed resolution
presets, drag smaller/larger, then return to a preset. Capture failures must
preserve the old snapshot. Runtime resizing and the optional benchmark subclass
need actual application retesting after this refactor.

## Investigating D3D live-object warnings

The author reported exit-time live-object warnings appearing after GPU capture
was introduced. Treat this as a capture-resource regression to investigate, not
as evidence that the warnings are harmless. The old anonymous shutdown report
cannot identify owners or distinguish intended snapshot retention from a leak.

When the device debug layer is enabled, objects created by the normalization pass
are named `NeoPic.Capture.*`: shaders, context state, samplers, pipeline states,
sampling/resolve textures and views, and the owned output texture/view. The shared
Fusion device and input secondary are not renamed. Immutable sampler/blend/
rasterizer/depth-state creation can return an existing shared interface, so a
capture-prefixed state name does not by itself prove exclusive ownership or a
NeoPic leak. Compare ownership and checkpoint reports. Production code never calls
ClearState on Fusion's context to suppress live-object reports.

Simple process-termination reporting may still omit names. Obtain a detailed
`ID3D11Debug::ReportLiveDeviceObjects(D3D11_RLDO_DETAIL)` report while the process is
alive, at a controlled checkpoint after capture objects and published snapshots
are released. A second report with `D3D11_RLDO_IGNORE_INTERNAL` helps separate
objects with external references from driver/runtime internal retention. Compare
no-capture, single-capture and repeated-capture runs at the same checkpoint.
A snapshot intentionally retained in the image library is expected to remain live
until the library releases it.

The standalone lifetime test isolates the native pass and its COM ownership.
It cannot prove that Fusion calls every extension destructor or releases its
image cache in the same order. A passing test therefore does not by
itself resolve the application's original exit warnings.

DX11 source destruction now explicitly drains work and resets its owned native
cache. A used source logs `native capture cache released (published snapshots
have separate ownership)`. This confirms the native-cache teardown path ran; it
does not claim that the separately owned `_TempCapture` image/library is gone.
Compare this marker's presence/order with the final live-object report. The same
reset is used when changing devices, so a failed reinitialization does not keep
old-device cache objects alive. The lifetime test covers idempotent reset and
reinitialization as well as ordinary destruction.
