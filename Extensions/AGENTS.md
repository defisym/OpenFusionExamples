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

# Mobile native artifacts for Windows publishing

Use the configured artifact resolver in `_Script/NativeArtifacts.py` when
wiring a migrated plugin into Windows RunOnly. Verify local artifacts first.
On a miss, fetch and verify the matching Actions artifact. Dispatch a hosted
build only when neither copy exists, and wait for verification before packaging.
Register producer inputs, the build command and required outputs in
`_Script/NativeArtifacts.json`.

A verified macOS Actions producer can replace the physical Mac for native
compilation and artifact handoff. FFmpeg uses the hosted producer for its iOS
device/simulator framework. Validate each new producer through Windows
packaging before depending on it for releases. Fusion export, app signing and
device testing are separate verification steps.

# Android runtime and Windows helper synchronization

For every Android extension/runtime update, and changes to the Windows object
selection/creation helpers, read and follow
[`android-runtime-parity`](../.agents/skills/android-runtime-parity/SKILL.md).

Check the current Windows helpers for additions or behavior changes on every
such update, synchronize portable behavior to Android, and preserve necessary
platform-specific runtime implementations. The skill includes the comparison
paths, reviewed revision, compatibility requirements and validation workflow.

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
