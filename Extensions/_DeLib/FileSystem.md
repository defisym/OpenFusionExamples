# Game files in Fusion exports

Use Fusion to export a Gradle or Xcode project containing extensions built with
the current [file adapters](FileAccess.md). PackageFiles.py copies the project
to a new directory and adds resources. Build and sign the copy using your
usual tools. The stock File and Array objects are unchanged.

## Layout

Use the original spelling and extension in events. Both adapters accept
backslashes. A single leading slash from an empty Apppath$ is tried as a
game path. If no private or packaged file matches, the platform receives
the original path. URLs keep their platform handling. Case sensitivity follows
the platform. No directory scan or filename guessing is required.

```text
APK root = assets/
IPA root = Payload/<Game>.app/

<root>/ofe/
       +-- content/data/UI/Title.PNG
       +-- content/settings/settings.ini
```

## Resource rules

Keep the rules with your game. For the layout above, save this example as
`rules.json` next to the `release` directory. Paths are relative to `release`.

```json
{
    "resources": ["data", "settings/settings.ini"]
}
```

The script copies files unchanged. A Python tool can pass the same dictionary
directly to `PackageFiles.package(source, rules, output, platform, project, target)`
using `pathlib.Path` for directories. Both `project` and `target` are optional.

Read the private copy first, then packaged content, then the original name
through platform handling. Writing a relative game path creates missing
private directories. Deleting the private copy reveals the packaged file
again. The game manages configuration upgrades.

For writes, `savings/slot1/Main.sav`, `\savings\slot1\Main.sav` and
`/savings/slot1/Main.sav` all select the same private file on the first save.
Known system prefixes remain native (Android `/data/user/`, `/data/user_de/`,
`/data/data/`, `/storage/`, `/sdcard/`, `/mnt/`, `/tmp/` and Apple `/var/`,
`/private/`, `/Users/`, `/tmp/`, `/Volumes/`, `/System/`). Use an explicit
`file://` URL for other absolute file destinations.

The adapters reserve `.ofe-private-v1` and its temporary files at the private
root. Only private names are persisted. A missing or invalid index is rebuilt
from private storage. Use the callback API for every private write. A file
created outside the adapter or after an interrupted first save may be absent
from a valid index until it is rebuilt. The index is shared within one process.

## Integrate resources

Run from the repository root. Supply the directory containing the Gradle
settings file or the .xcodeproj. Choose a new output directory outside the
release tree and the export. Keep relative references to external dependencies
valid from the copy. The ofe resource directory is reserved for this script.

```sh
python Extensions/_Script/PackageFiles.py release rules.json work/android --platform android --project export/android
python Extensions/_Script/PackageFiles.py release rules.json work/ios --platform ios --project export/ios --target Game
```

Omit `--project` to preview just the resource layout.

* Android uses app/src/main/assets/ofe and permits underscore-prefixed
  directories. The script skips previous Gradle outputs and caches.
  All resources go into the base module.
* iOS adds ofe as a folder reference to the application's Copy Bundle
  Resources phase. Use --target when the project has several application
  targets.

## Check Android resources

Android preparation rejects paths matching the script's default asset filters,
including hidden files and directories, names ending in `~`, and `*.scc`.
Custom Gradle filters can exclude additional files. After building the APK,
run this check with the same release directory and rules used for packaging.

```sh
python Extensions/_Script/PackageFiles.py release rules.json --verify-apk work/android/app/build/outputs/apk/release/app-release.apk
```

The check reports missing, unexpected and duplicate file paths under
`assets/ofe/` and exits with an error on any difference. It checks exact
spelling and case. It does not compare file contents or add a runtime index.

## Tests

The first command checks both project layouts and Android file access.
On macOS it also exercises the Objective-C++ adapter. The second builds
a sample Gradle app and checks the files inside its APK.

```sh
python Extensions/Android_Gradle/tests/files/run.py
python Extensions/Android_Gradle/tests/files/run.py --android-jar "$ANDROID_HOME/platforms/android-36/android.jar" --gradle gradle
```
