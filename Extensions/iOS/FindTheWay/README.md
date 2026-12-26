# FindTheWay iOS

## Native artifacts and Windows publishing

The Runtime implements the Windows C++ condition/action/expression set, except
condition 27, which accepts a Windows-only `cSurface*`. On iOS use picture import
(condition 12) or an Active's fixed value/frame (condition 26). This is source
coverage, not a claim that Fusion export or device tests have already passed.

Build FindTheWay **Run_Only Unicode / Win32** in Visual Studio. The Windows
publisher verifies the local cache for the ABI 2 core (iOS 17.0, device and
simulator arm64). On a miss it checks GitHub Actions, dispatches the hosted
macOS job when necessary, verifies the resulting XCFramework and resumes
packaging. Install Python 3.10+ on Windows and authenticate GitHub CLI
(`gh auth login`) for remote lookup and dispatch. Push changes to native
inputs before requesting their hosted build.

RunOnly generates `FindTheWay.ext`, stages it under
`ToInstall/Files/Data/Runtime/iPhone`, installs it to Fusion and includes it
in the combined release archive. When testing a custom Fusion installation,
set `FusionRoot` or pass `/p:FusionRoot=...` to MSBuild.

Standalone packaging and installation use the same resolver:

```bat
python Extensions\_Script\FindTheWayIOS.py --install
```

Use `--artifacts <directory>` or `/p:FindTheWayIOSArtifacts=<directory>` to test
an explicitly supplied, verified native bundle. The Apple Silicon build
command remains available for local producer diagnosis with full Xcode:

```sh
python3 Extensions/iOS/FindTheWay/build.py --minimum-ios 17.0 --output /tmp/findtheway-core
```

## Configure a Fusion iOS export

After each Fusion iOS export, close Xcode and run the included Python
configurator in the exported folder before reopening the project:

```sh
python3 configure_findtheway_export.py .
```

For an existing export, use the repository copy instead:

```sh
python3 Extensions/iOS/FindTheWay/configure_export.py /path/to/FindTheWay.xcodeproj
```

The configurator detects the App/linked static targets and their actual IDs,
fixes stale shared Scheme references after project renaming, sets arm64 for all
configurations, removes architecture exclusions, and explicitly links the right
FTW archive for each SDK. Static libraries such as Box2D use required linkage and
an explicit target dependency. Existing flags, search paths and device signing
are preserved; simulator signing is disabled. The minimum OS is the highest of
existing explicit values and the requested floor (17.0 by default). Use
`--minimum-ios` when the core was built for a higher minimum. Both exported FTW
archives must exist before any project edits are written.

To preview changes from the repository root:

```sh
python3 Extensions/iOS/FindTheWay/configure_export.py /path/to/FindTheWay.xcodeproj --dry-run
```

The path may also be the exported folder containing one .xcodeproj. For projects
with multiple App targets, specify `--target` with the actual App target name.
Repeated runs do not duplicate settings/dependencies.
This does not remove GDPR/advertising extensions or install their SDKs. Close
Xcode while running it, reopen, select the App scheme and an iPhone simulator,
clean the build folder and build/run. No native core rebuild is needed.
The .ext contains the configurator, owned Runtime sources/helpers, C header, both platform
archives, XCFramework and generated PBX source references. Mach-O autolink selects
the platform archive plus libc++/iconv, and the configurator adds explicit
SDK-conditional linker flags. Library lookup uses the supplied exporter's
`LIBRARY_SEARCH_PATHS = $(SRCROOT)`. The Runtime requires C++11, while shared C++20
is precompiled. Adapter-only edits do not require a native rebuild; native source,
ABI or producer configuration edits do.

## Windows behavior and iOS resources

Portable behavior follows `Extensions/FindTheWay/Main.cpp`, `Func.h` and the
shared C++ algorithms: named/last paths, ignore flags, force/diagonal searches,
unit/ZOC lists, area rings and move/attack boundaries, line range, AOE filtering,
caching, serialization and map display. Runtime integration includes qualifiers,
selection/negation, object creation by parameter/name, collision/map/area/ZOC
iteration, map-update events and grid backdrops. Immediate events preserve the
outer selection and action state; object snapshots use slot plus creation ID.
Selection and creation use the independent `FusionIOS::ObjectSelection` and
`FusionIOS::ObjectCreation` classes in `../Helpers`. Their three inline headers
are general Runtime utilities, with no FindTheWay core dependency.

Grid backdrops preserve Windows surface origins: cell center minus the source
Active's hotspot, plus the configured border offset. The iOS adapter converts
each surface origin to the selected frame's hotspot anchor and stores the same
hotspot in the backdrop's visibility bounds. This avoids subtracting a hotspot
twice and keeps border frames with different hotspots aligned.

Picture imports call Fusion's `loadResourceData:`. The supplied SDK normalizes
Windows editor/export paths and backslashes, searches the sandbox and bundle,
opens embedded data elements, and handles security-scoped/file URLs. No writable
path is synthesized and no directory is created to read an image. iOS filenames
retain their actual case. File formats are those decoded by UIImage.

Images are read from CPU pixels, including when the Runtime must reload purged
image data. Sampling follows Windows: dimensions use integer division by grid
size, cells sample at grid centers plus offsets, red is terrain cost, green is
dynamic cost. Picture sampling is orthogonal before applying isometric geometry.
The reader handles RGBA8888/JPEG, RGB888, RGBA4444, RGBA5551 and RGB565 with their
row pitch and premultiplication. Display-color getters do not scale costs by
alpha. Use opaque, lossless 32-bit map images for exact 8-bit costs; color already
lost to export quantization or fully transparent premultiplication cannot be
recovered. Signed offsets are normalized in the iOS C boundary to avoid Windows
LLP64 versus arm64 LP64 arithmetic differences.

The independently implemented .ext codec uses observed SDK framing and standard
ZIP encryption, verifies decryption/CRC and writes six PBX insertion blocks.
Official maker and guide remain in `../Tools`; architectural references live in
the English iOS skill. The generic CLI packages an owned Runtime pair:

```bat
python Extensions\iOS\Tools\make_ext.py --name Probe --project-zip RuntimeIPhone.zip --output Probe.ext
```

## Validation

```sh
cmake -S Extensions/iOS/FindTheWay -B /tmp/ftw-host -DCMAKE_BUILD_TYPE=Debug
cmake --build /tmp/ftw-host
ctest --test-dir /tmp/ftw-host --output-on-failure
python3 -m unittest discover -s Extensions/iOS/tests -p 'test_*.py'
python3 Extensions/iOS/tests/run_runtime_fixture.py --core-library /tmp/ftw-host/core/libFindTheWayCore.a
```

The direct C++ oracle compares paths, 32 ignore flag combinations, area layers,
line ranges, ZOC, AOE, stash behavior and display output. Runtime fixture checks
use the actual adapter/core and Foundation (or GNUstep on Linux), with owned
models for SDK APIs. They cover selection, qualifiers, creation, callbacks,
image formats/pitch/alpha, resource-loader delegation and nested iteration.
Grid checks compare rendered origins and visibility bounds against Windows
positions with different per-frame hotspots, zero hotspots and obstacle/boundary
border offsets.
These models do not replace actual Fusion or iOS execution.

On Apple Silicon, check all Runtime sources against a real exported project's
private SDK declarations before the final Xcode build:

```sh
python3 Extensions/iOS/Helpers/check_helpers.py --runtime-project /path/to/Proj \
  --runtime-source Extensions/iOS/FindTheWay/Runtime \
  --include Extensions/iOS/FindTheWay/Core/include
```

Final Fusion export, Xcode linking and simulator/device behavior remain external
validation steps. Keep the PR draft until those checks pass.
