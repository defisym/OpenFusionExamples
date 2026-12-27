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
Fusion declarations. It also runs Action 25 against a recording renderer and
a stub native bridge on macOS to verify binding order and cleanup. Pass --native with a directory containing the two verified
component folders to package NeoPic.ext and link its contents against the real
OFEEncryption framework for all three targets. Only the Fusion symbols are
substituted. Run an actual Fusion export to verify SDK integration and rendering. See ../../Android_Gradle/NeoPic-JNI.md for mobile ACE coverage.
