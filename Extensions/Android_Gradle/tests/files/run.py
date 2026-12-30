"""Exercise direct asset and bundle access with a temporary game tree."""
import argparse
import zipfile
from pathlib import Path
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
ANDROID = HERE.parents[1]
EXT = ANDROID.parent
JAVA = ANDROID / 'app/src/main/java/_DeLib'
sys.path.insert(0, str(EXT / '_Script'))
sys.path.insert(0, str(HERE.parent / 'fini'))
from PackageFiles import package, path_key, verify_apk
from fixture import create


def run(*args):
    subprocess.run(args, check=True)


def projects(root, src, rules, gradle):
    android = root / 'gradle'
    main = android / 'app/src/main'
    (main / 'assets/mmf').mkdir(parents=True)
    (main / 'assets/mmf/game').write_bytes(b'fusion')
    (main / 'AndroidManifest.xml').write_text(
        '<manifest xmlns:android="http://schemas.android.com/apk/res/android">'
        '<application android:hasCode="false"/></manifest>')
    (android / 'settings.gradle').write_text("include ':app'\n")
    (android / 'build.gradle').write_text("""
buildscript {
    repositories { google(); mavenCentral() }
    dependencies { classpath 'com.android.tools.build:gradle:8.13.0' }
}
""")
    script = android / 'app/build.gradle'
    script.write_text("""
apply plugin: 'com.android.application'
repositories { google(); mavenCentral() }
android {
    namespace 'org.ofe.test'
    compileSdk 36
    defaultConfig { minSdk 21 }
}
""")
    (android / 'app/build').mkdir()
    (android / 'app/build/stale').touch()
    out = root / 'prepared'
    package(src, rules, out, 'android', android)
    assert not (out / 'app/build/stale').exists()
    assert (android / 'app/build/stale').exists()
    assert 'ignoreAssetsPatterns' not in script.read_text()
    assert 'ignoreAssetsPatterns' in (out / 'app/build.gradle').read_text()
    assert not (main / 'assets/ofe').exists()
    if gradle:
        subprocess.run([*gradle, '--no-daemon', ':app:assembleDebug'], cwd=out, check=True)
        built = out / 'app/build/outputs/apk/debug/app-debug.apk'
        verify_apk(src, rules, built)
        with zipfile.ZipFile(built) as apk:
            assert apk.read('assets/mmf/game') == b'fusion'
            assert apk.read('assets/ofe/content/savings/_Global/Definition') == b'seed'
            assert apk.read('assets/ofe/content/settings/settings.ini') == b'default'

    apple = root / 'apple-export'
    pbx = apple / 'Game.xcodeproj/project.pbxproj'
    pbx.parent.mkdir(parents=True)
    pbx.write_text("""{rootObject = P; objects = {
        P = {isa = PBXProject; mainGroup = G; targets = (A,);};
        G = {isa = PBXGroup; children = ();};
        A = {isa = PBXNativeTarget; productType = "com.apple.product-type.application";
             name = Game; buildPhases = (R,);};
        R = {isa = PBXResourcesBuildPhase; files = (Original,);};
        Original = {isa = PBXBuildFile; fileRef = Existing;};
    };}""")
    bundle = root / 'bundle'
    package(src, rules, bundle, 'ios', apple, 'Game')
    from xcode_project import Project
    parsed = Project((bundle / pbx.relative_to(apple)).read_text())
    item, original = parsed.plain('R')['files']
    ref = parsed.plain(item)['fileRef']
    assert original == 'Original' and parsed.plain('G')['children'] == [ref]
    assert parsed.plain(ref)['lastKnownFileType'] == 'folder'
    assert parsed.plain(ref)['path'] == 'ofe'
    assert 'ofe' not in pbx.read_text()
    return bundle, out / 'app/src/main/assets'


def android_checks(root):
    src = root / 'filter-test'
    rules = {'resources': ['data']}
    blocked = ['data/.extra/a', 'data/.test', 'data/extra~', 'data/Thumbs.db', 'data/a.SCC']
    for name in blocked:
        path = src / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.touch()
    try:
        package(src, rules, root / 'rejected', 'android')
        raise AssertionError('Filtered Android resources accepted')
    except ValueError as error:
        assert all(name in str(error) for name in blocked)
        assert not (root / 'rejected').exists()
    assert package(src, rules, root / 'ios-preview', 'ios') == len(blocked)

    apk = root / 'sample.apk'
    with zipfile.ZipFile(apk, 'w') as archive:
        archive.writestr('assets/mmf/game', b'fusion')
        archive.writestr('assets/ofe/content/data/extra', b'')
    try:
        verify_apk(src, rules, apk)
        raise AssertionError('APK mismatch ignored')
    except ValueError as error:
        assert 'Missing: assets/ofe/content/data/.extra/a' in str(error)
        assert 'Unexpected: assets/ofe/content/data/extra' in str(error)
        assert 'mmf/game' not in str(error)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--android-jar', type=Path)
    parser.add_argument('--gradle')
    parser.add_argument('--offline', action='store_true')
    args = parser.parse_args()
    # Check logical names without relying on the host volume's case rules.
    assert path_key('DATA/Straße.TXT') == 'data/straße.txt'
    assert path_key('data/STRASSE.txt') == 'data/strasse.txt'
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        android_checks(root)
        src = root / 'game'
        for name, value in [('data/UI/Title.PNG', 'image'), ('data/UI/ambiguous.png', 'a'),
                            ('data/UI/ambiguous.jpg', 'b'), ('data/chars/title.png', 'character'),
                            ('data/中文🎵.ogg', 'unicode'), ('settings/settings.ini', 'default'),
                            ('savings/_Global/Definition', 'seed')]:
            path = src / name
            path.parent.mkdir(exist_ok=True, parents=True)
            path.write_bytes(value.encode())
        rules = {'resources': ['data', 'savings/_Global/Definition', 'settings/settings.ini']}
        gradle = [args.gradle] if args.gradle else []
        if gradle and args.offline:
            gradle.append('--offline')
        assets, apk = projects(root, src, rules, gradle)
        for directory in (assets, apk):
            assert (directory / 'ofe/content/data/UI/Title.PNG').read_bytes() == b'image'
            assert (directory / 'ofe/content/settings/settings.ini').read_bytes() == b'default'
            assert {p.name for p in (directory / 'ofe').iterdir()} == {'content'}
            assert sum(p.is_file() for p in (directory / 'ofe').rglob('*')) == 7
        for bad in [{'resources': ['../outside']}, {'resources': ['data', 'data']},
                    {'resources': ['missing']}, {'resources': 'data'},
                    {'resources': ['data'], 'writable': ['data']},
                    {'resources': ['data'], 'defaults': {}}]:
            try:
                package(src, bad, root / 'failed', 'host')
                raise AssertionError('Invalid package accepted')
            except (ValueError, OSError):
                assert not (root / 'failed').exists()
        if sys.platform == 'darwin':
            run('xcrun', 'clang++', '-std=c++17', '-framework', 'Foundation',
                '-I', EXT / 'iOS/tests/runtime_fixture', EXT / 'iOS/tests/Files.mm', '-o', assets / 'test')
            run(assets / 'test', root / 'apple')
            (root / 'apple/unregistered').write_text('outside')
            run(assets / 'test', root / 'apple', 'restart')
            (root / 'apple/.ofe-private-v1').write_bytes(b'bad')
            run(assets / 'test', root / 'apple', 'recover')
        create(root / 'fixture')
        ctx = root / 'fixture/android/content/Context.java'
        ctx.write_text("""package android.content;
        public class Context {
            public Context getApplicationContext() {return this;}
            public java.io.File getFilesDir(){return new java.io.File(System.getProperty("user.root"));}
            public java.io.File getCacheDir(){return getFilesDir();}
            public Context getAssets(){return this;}
            public String[] list(String name) {
                return new java.io.File(System.getProperty("assets"), name).list();
            }
            public Context getContentResolver(){return this;}
            public java.io.InputStream open(String name) throws java.io.IOException {
                return new java.io.FileInputStream(new java.io.File(System.getProperty("assets"), name));
            }
            public java.io.InputStream openInputStream(android.net.Uri uri){return null;}
        }""")
        classes = root / 'classes'
        sources = [JAVA / (f + '.java') for f in ('AndroidFiles', 'FileAccess', 'MediaSource', 'MediaCrypto')]
        sources.append(HERE / 'CRunApp.java')
        if args.android_jar:
            run('javac', '--release', '8', '-cp', args.android_jar, '-d', root / 'sdk', *sources)
        run('javac', '--release', '8', '-encoding', 'UTF-8', '-d', classes, ctx,
            root / 'fixture/android/net/Uri.java', *sources, HERE / 'PackageTest.java', HERE / 'FileAccessTest.java')
        run('java', '-cp', classes, 'FileAccessTest')
        for directory in (root / 'absent', apk):
            sandbox = root / ('user-' + directory.name)
            sandbox.mkdir()
            (sandbox / 'migration').mkdir()
            (sandbox / 'migration/previous').write_bytes(bytes([37]))
            run('java', '-cp', classes, '-Dassets=' + str(directory),
                '-Duser.root=' + str(sandbox), '_DeLib.PackageTest', directory)
            if directory == apk:
                (sandbox / 'unregistered').touch()
                for mode in ('restart', 'recover'):
                    if mode == 'recover':
                        (sandbox / '.ofe-private-v1').write_bytes(b'bad')
                    run('java', '-cp', classes, '-Dassets=' + str(directory),
                        '-Duser.root=' + str(sandbox), '_DeLib.PackageTest', directory, mode)


if __name__ == '__main__':
    main()
