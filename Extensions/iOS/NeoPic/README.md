# NeoPic on iOS

The exported NeoPicAdapter.mm uses Fusion's CRunApp, CImage and CRenderer.
Each CRunApp owns one OFENeoPic runtime. Matching Fusion object names share
a library across frames. The adapter translates the 28-byte editor payload,
ACE arguments, scroll, tint and the premultiplication flag. UIKit decodes
images, Core Graphics supplies pixels and the C++ runtime in _DeLib/NeoPic
owns caching, transforms, animation and nine-slice composition.

Choose a file URL, an absolute sandbox path, a relative Documents, Caches or
bundle path, or asset:// for bundle resources. Synchronous reads also use
Fusion's embedded resource table. The background worker enumerates accessible
folders and bundle resources only. Use files or bundle assets for preload.
Memory accounting uses the process footprint, cache estimates and an early
warning when available process memory drops below 64 MiB.

## Platform integration

The common mobile ACE table and handle lifetime rules are documented in
NeoPic-JNI.md. On iOS obtain the application bridge from a live CRunNeoPic
instance via sharedRuntime. Use publishImage:, imageForHandle:, publishList:
and releaseHandle: for explicit image and list exchange. No cSurface pointer
or C++ vector address crosses the Fusion integer ABI.

* A11 uploads the transformed pixels to CImageBank, then passes a CBkd2
  to CRun.addBackdrop2. The CExtension convenience method in the inspected
  exporter has an empty body. A30 reads the frame RTT with readFBO(1).
  The exporter supplies the swapped projection and returns a retained UIImage.
  Validate the actual frame timing, orientation, scrolling and collision masks
  in a Fusion app on a device.
* A29/A31 write [PNG](https://developer.apple.com/documentation/uikit/uiimage/pngdata%28%29)
  or JPEG atomically. Use relative names in Documents, writable absolute
  paths or local file URLs. Bundle and asset URLs are read-only.
* E21 uses the process physical footprint. E22/E34 identify the current
  [OpenGL ES renderer](https://developer.apple.com/documentation/opengles/glgetstring%28_%3A%29).
  E23 counts live uploaded NeoPic texture dimensions at four bytes per pixel.
  E24/E25 return -1, as in Windows with DXGI disabled. A Metal
  [working set recommendation](https://developer.apple.com/documentation/metal/mtldevice/recommendedmaxworkingsetsize)
  does not describe the Fusion OpenGL context's VRAM budget or reservations.

## Set Effect Image Param (Action 25)

On the display, pass the Lib, file, decryption key and exact Fusion surface
parameter name. The shared runtime pins the original image until reassignment,
effect replacement or object destruction. Reapply the action to pick up a
new version after a reload. The adapter merges these textures with Fusion
image-bank parameters in declaration order before each draw. CRenderer
reserves unit 0 for the display and supports seven extra textures.

## Build and configure

Build NeoPic Run_Only Unicode for Win32. This also builds Release Unicode,
resolves neopic-ios and encryption-ios from the verified native cache or
GitHub Actions, and writes NeoPic_Release.zip. Hosted builds require published
native inputs. Both components target iOS 17, arm64 device and arm64/x86_64
simulators. Only the shared framework links the encryption provider.

1. Install NeoPic.ext from Data/Runtime/iPhone and export the Fusion project.
2. Unzip OFEEncryption.xcframework.zip from the same release once.
3. Run the command below from the exported project. The configurator sets the
   platform archive, links the common framework, enables signing on copy and
   refuses to overwrite a different installed framework.

~~~sh
python3 configure_neopic_export.py . --common /path/to/OFEEncryption.xcframework
~~~

Use --dry-run to inspect the project changes. Build the app with Xcode.
The extension adapter uses Fusion's manual reference counting. The archive's
Apple bridge uses ARC. The shared C++ code is compiled as C++20. Neither the
Fusion SDK nor an implementation of the encryption provider is bundled in
NeoPic.ext.

## Verification

Run tests/test_publisher.py on Windows or macOS to check the .ext round trip,
ABI header validation and idempotent Xcode configuration using owned fixtures.
On macOS, tests/check_adapter.py checks the glue against the Apple SDK and
Fusion declarations. It also exercises sampler order, cleanup, backdrop,
capture, blur and export dispatch with a recording renderer and ABI stub on macOS. Pass --native with a directory containing the two verified
component folders to package NeoPic.ext and link its contents against the real
OFEEncryption framework for all three targets. Only the Fusion symbols are
substituted. Run an actual Fusion export to verify SDK integration and rendering. See ../../Android_Gradle/NeoPic-JNI.md for mobile ACE coverage.

## Display and image storage

Sprite and effect uploads write RGBA directly into an owned CImage created
with initWithWidth:andHeight:. Backdrops copy their transformed output into
the same native allocation. No temporary CBitmap or loadBitmap copy is needed.
The renderer can use renderScaledRotatedImageWrapAndFlip when its texture
matrix supports in-place flips and premultiplication is disabled. Otherwise
the C++ renderer supplies a mirrored image. See the [mobile SDK comparison](../../_DeLib/NeoPic/MobileRendering.md).
