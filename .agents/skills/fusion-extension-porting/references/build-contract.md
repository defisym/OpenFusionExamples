# Shared build and publishing contract

Read the [baseline](../SKILL.md) before research or implementation. This is the
required behavior for new and revised porting workflows, not a claim that every
current publisher implements it. Extend existing tools and codecs first.

## Configuration and orchestration

Use one common entry point and a documented configuration format. Keep target
versions and commands in configuration/platform handlers rather than in copied
plugin scripts. Declare:

- Selected plugins and enabled platforms; explicit RunOnly configuration names.
- Plugin-to-common-component and component-to-component dependencies, including
  the existing source/build target, component version and ABI contract.
- Toolchain, architecture/ABI, SDK, deployment target, configuration and static
  or dynamic linkage. Keep device and simulator products distinct.
- Platform project/build/staging locations, artifact manifests, package ownership
  and optional install destinations. Never require another plugin's paths.
- Native build location: supported Windows toolchain for local compilation or
  a configured GitHub Actions runner for hosted dependencies. Log cache reuse,
  artifact downloads and hosted builds.

Resolve the complete dependency graph before changing published outputs. Reject
unknown components, missing configuration and cycles with a dependency path.
Build in topological order. Deduplicate by component **and build variant**:
version, source/configuration fingerprint, ABI, SDK/platform, deployment target,
toolchain and linkage. Building Encryption for device arm64 does not satisfy
simulator arm64; changing a dependency must invalidate affected consumers.

Use native build-system incremental checks plus verified manifests, not mere file
existence. If a selected plugin requires Encryption and it is missing or stale,
one invocation must build Encryption first, then the plugin. Several consumers
of the same Encryption variant share one build and one deployment decision.
A failure stops dependent builds and final publishing; never substitute an old
library, silently skip an enabled platform, or regenerate hashes to bless it.

## Git source dependencies for all platforms

Declare Git submodule requirements once in `sourceDependencies` in
`Extensions/_Script/NativeArtifacts.json`. Keys are case-sensitive Windows project
stems, hosted component IDs or reusable source groups. Values are arrays of
other keys or repository-relative gitlink paths starting with `Extensions/`.
Use an empty array for a component with no source dependencies. Keep versions
in the Git index and URLs in `.gitmodules`. Keep SDK downloads, binary hashes
and platform build recipes in their existing owners.

For example, a port using JSON can depend on `Json`. A hosted producer that
compiles the same code references that port or the narrower shared group.
Add a `<Project>.windows` group only for Windows-specific prerequisites.
Run these commands from the checkout root to exercise both selections.

```sh
python -B Extensions/_Script/SourceDependencies.py Fini NeoPic
python -B Extensions/_Script/SourceDependencies.py --windows SDL_Mixer
```

- Import `..\_Script\SourceDependencies.targets` after Microsoft.Cpp.targets.
  RunOnly prepares the graph before compilation and includes Windows groups.
  Debug, Release and design-time builds skip this target. Windows SDL and
  SoundTouch SDK preparation also uses Python 3 and Git via the shared resolver.
- Invoke the resolver in every independent CI checkout before compiling,
  testing, reading licenses or packaging. Pass every port exercised by that
  job. A checkout in a sibling job cannot provide these files. Cover the
  resolver, configuration, gitlinks and `.gitmodules` in workflow triggers.
- NativeArtifacts expands the component graph into input paths and hashes
  pinned gitlink revisions without downloading source during cache lookup.
  The producer prepares its own checkout. Use the same resolver in direct
  build entry points. Keep private exporter inputs out of the graph.
- Run `python -m unittest discover -s Extensions/_Script/tests -v`. Verify
  clean and offline repeat builds, concurrent consumers, changed pins, and
  rejected missing, dirty or cyclic inputs. Verify the real MSBuild target
  and the affected CI jobs separately. Never overwrite local source edits.

## iOS intermediate project and batch script

Provide a reusable **batch build script** under `Extensions/iOS` together with
the intermediate library build project/generator. This is a native-library
project, separate from Fusion's exported application. The script accepts the
selected plugins/components and build variants, expands dependencies, generates
or updates the intermediate project, builds dependencies and clients, creates
XCFrameworks if used, and writes verified handoff manifests. It must support a
single plugin and multiple plugins without hand-building their dependencies.
Keep per-plugin configuration under its iOS directory and shared component
configuration in a sibling common-component directory.

For example, selecting a plugin with `Plugin -> Encryption -> crypto backend`
must produce/verify that entire chain. Only the Encryption component owns its
crypto linkage when the dynamic common-runtime design is selected. A second
plugin in the same invocation must not rebuild the same Encryption variant or
embed an incompatible second copy.

CMake and Xcode can both express these dependencies:

- In CMake, use real component targets and `target_link_libraries` for link
  dependencies. Use `add_dependencies` for ordering not implied by linkage, and
  declared outputs/byproducts and dependencies for generated files. Generate an
  Xcode project with CMake's Xcode generator when that fits the existing tools.
- In a maintained Xcode project, configure Target Dependencies and link products
  of the corresponding targets. For separate projects, add them to a workspace,
  establish cross-project target/product references and dependency relationships,
  and provide shared Schemes usable by `xcodebuild`. Merely placing projects in
  a workspace or listing framework search paths does not establish build order.
- A CMake IMPORTED target or a prebuilt framework file reference does not build
  its producer. Have the batch orchestrator build/verify that producer first,
  then configure consumers, or connect a real producer target explicitly.
- If independent per-platform projects cannot share a native graph, the batch
  orchestrator must still resolve and execute their dependency closure. Avoid
  recursive per-plugin scripts that rebuild the same common component.

Derive actual schemes, target names, configurations and commands from generated
projects. Use `xcodebuild` for unattended builds; do not require opening the GUI.
Validate shared Scheme references and source/product paths after generation or
renaming. Do not equate listing targets or generating a project with compiling it.

A self-contained core without external dependencies may be static. For dynamic
frameworks, verify Mach-O type, install names, runtime search paths, transitive
libraries, one-time embedding and signing in the final app. A static XCFramework
must be linked rather than embedded as a dynamic framework. Verify each device
and simulator slice independently and never mix platform slices via lipo.

## VS RunOnly and hosted artifact handoff

```text
VS RunOnly / common publishing entry point
  -> load configuration and resolve selected platform/component dependencies
  -> verify the local native artifact cache
  -> on a miss, query GitHub Actions for the matching artifact
  -> on a remote miss, dispatch on a matching published revision and wait
  -> download and verify hosted output, then finish any local adapter builds
  -> validate all selected artifacts and stage platform packages
  -> create final release archive and perform configured installation
```

Register hosted components in `Extensions/_Script/NativeArtifacts.json` and
reuse `NativeArtifacts.py`. CI runs the Apple native builder on hosted macOS
with Xcode. Windows verifies the full input fingerprint and payload hashes,
then generates and installs the actual Fusion .ext. The same RunOnly invocation
continues through the release archive. Fingerprint compiled adapters and
producer logic. Exclude export-only adapters and Windows publisher logic.
When local native inputs differ from the published revision, report the need
to commit and push those inputs. Stop on CI or verification failure. A
developer may run the native builder locally for diagnosis.

Integrate one ordered VS target with the existing release flow; do not retain
old per-platform hooks that publish twice or race with the final archive. Handle
VS fast up-to-date checks so changes to adapters, shared sources, configuration
and dependencies reach the publisher. Exclude design-time builds, preserve the
existing Release/Debug semantics, quote paths, log commands, propagate nonzero
exit codes and never pause for keyboard input under MSBuild.

Retain the verified independent .ext codec and platform publishers where useful;
factor their common orchestration rather than copying or rewriting them. Track
compiled adapter sources in native fingerprints. An edit to an adapter compiled
into a library requires rebuilding it; an export-only source adapter edit need
not rebuild an unchanged native core.

Stage into temporary locations and validate before replacing known-good packages.
Do not include stale products for a disabled platform in a new combined release.
Publish the final archive only after all enabled platforms succeed. For common
runtime deployment, reuse identical artifacts and reject name/version/hash
conflicts; define cleanup without deleting another plugin's required component.
Keep private SDK material and build caches out of packages and commits.

## Acceptance checks when implementing the workflow

- A clean selected-plugin build automatically builds all missing dependencies.
- Two plugins sharing a component build/deploy each identical variant once;
  differing variants remain separate and conflicting runtime versions fail.
- An unchanged repeat is incremental; core, dependency, toolchain and relevant
  configuration changes rebuild the affected products.
- Invalid graphs and failed dependencies stop before publishing. Existing
  packages survive failures; disabled platforms cannot leak stale output.
- VS RunOnly uses the same entry point and finishes packaging before archiving;
  Debug, Release and design-time builds do not accidentally trigger mobile work.
- The iOS batch script works for device and simulator separately. Test generated
  projects with actual `xcodebuild` on Mac, not only project-text assertions.
- Exercise a verified local cache hit, reuse of an existing Actions artifact
  and dispatch on a remote miss. Verify that failures stop publishing. Apply
  the baseline's text/binary hash regressions.
- Inspect final APK/app dependency loading, common-library coexistence, and iOS
  linkage/embedding/signing. Report fixture, build, packaging and device evidence
  separately; unavailable platforms remain explicitly unverified.
