# Mandatory baseline for every platform port

Before feasibility research, design, prototypes or implementation for any platform
(including HTML5 and future platforms), read and follow
[`fusion-extension-porting`](../.agents/skills/fusion-extension-porting/SKILL.md)
and its build contract, then the applicable platform skill. Reuse the original
C++ core, common libraries and existing build/publishing tools. Do not start an
independent implementation before checking these contracts. Platform details
refine the baseline; an undecided platform does not waive it.

For Android work, also read
[`fusion-android-porting`](../.agents/skills/fusion-android-porting/SKILL.md).
For iOS work, also read
[`fusion-ios-porting`](../.agents/skills/fusion-ios-porting/SKILL.md).
Split PR commits by functional logic, C++ core changes first and platform
integration last. See the baseline for shared component, naming and directory
requirements and configuration-driven RunOnly publishing.

# Required cross-platform RunOnly publishing workflow

Every cross-platform extension must use its Windows RunOnly entry point to
orchestrate dependency resolution and platform publishing. Register each native
dependency that needs a hosted toolchain in `_Script/NativeArtifacts.json`.
Reuse `_Script/NativeArtifacts.py` and the shared GitHub Actions workflow.
Choose the runner from the component configuration. Use hosted macOS for
Apple SDK compilation and supported local tools for Windows packaging and any
local adapter builds. Release builds must require no physical Mac or manual
transfer of native artifacts.

Fingerprint native source inputs, dependencies and producer configuration.
Verify the full fingerprint and file hashes in the local cache first. On a
miss, look up and verify the matching Actions artifact. Dispatch a hosted build
only when the artifact is missing and published native inputs match the local
checkout. Wait for the job, download and verify its output, then continue the
same RunOnly invocation. Keep export-only adapters and Windows publishing code
out of native fingerprints. Log the component version, platform, cache and
Actions status. Stop on dependency failure before creating the release archive.

Stage the packages Fusion consumes under `ToInstall/Files/Data/Runtime` and
install them into the configured Fusion directory. Windows generates and
validates the actual iOS .ext from the verified native artifacts. Keep
intermediate native/source archives in CI or the cache. Verify the RunOnly
handoff, actual Fusion export, final app build and device behavior separately.

# Android runtime and Windows helper synchronization

For every Android extension/runtime update, and changes to the Windows object
selection/creation helpers, read and follow
[`android-runtime-parity`](../.agents/skills/android-runtime-parity/SKILL.md).

Check the current Windows helpers for additions or behavior changes on every
such update, synchronize portable behavior to Android, and preserve necessary
platform-specific runtime implementations. The skill includes the comparison
paths, reviewed revision, compatibility requirements and validation workflow.

# FFmpeg Android export for diagnosis

Use `FFMpeg/ToInstall/Files/Examples/FFMpeg/FFMpeg.zip` as the Gradle project
source for Android build and device diagnosis. Fusion refreshes this ZIP
alongside `FFMpeg.apk` on each example build. Check the export timestamp and
extract the latest ZIP into a fresh scratch directory for local edits or
rebuilds. Retire old exports such as `D:\Temp\FFMpeg` from the diagnostic
workflow. The extension installer ZIP for Fusion lives under
`FFMpeg/ToInstall/Files/Data/Runtime/Android/FFMpeg.zip`.

# Android Fusion renderer JNI contracts

Inspect the Runtime from the actual Fusion exporter used for testing. A Java
renderer method that accepts ITexture can still read Banks.CImage.ptr in JNI.
For image draw calls, use a Runtime-allocated CImage and its supported texture
and destruction APIs. Keep platform adapters from passing synthetic ITexture
objects or manufacturing native pointers. Preserve renderer transforms and ink
effects through the existing Fusion API.

Before claiming Android rendering is verified, test the first displayed frame
in a real Fusion-exported APK on a device and check Logcat for JNI aborts.
Standalone GL probes and Java signature fixtures do not cover this JNI contract.

# iOS Runtime object helpers

For iOS Runtime and object helper changes, follow
[`fusion-ios-porting`](../.agents/skills/fusion-ios-porting/SKILL.md).
Keep generic ObjectBase, ObjectSelection and ObjectCreation classes separate
from plugin adapters. Compare their portable APIs with the current Windows and
Android helpers, and validate generic helpers without linking a plugin core.

# Shared encryption runtime

For plugin encryption or shared encryption packaging, follow
[`fusion-shared-encryption`](../.agents/skills/fusion-shared-encryption/SKILL.md).
Use the shared component for each platform and preserve the Mac build and
Windows RunOnly handoff for Apple artifacts.
