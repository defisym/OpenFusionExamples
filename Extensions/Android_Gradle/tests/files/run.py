"""Exercise the real JNI binding with a temporary APK asset directory on the host."""
import argparse
import hashlib
import os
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
from PackageFiles import package
from fixture import create


def run(*args):
    subprocess.run(args, check=True)


def verify_package(assets):
    index = assets / 'ofe/files.tsv'
    files = {}
    for line in index.read_text(encoding='utf-8').splitlines()[1:]:
        if line.startswith('W\t'):
            continue
        _, name, physical, expected = line.split('\t')
        path = assets / 'ofe/content' / physical
        if name in files or hashlib.md5(path.read_bytes(), usedforsecurity=False).hexdigest() != expected:
            raise ValueError(f'Missing, duplicate or changed asset {name}')
        files[name] = physical
    assert files and len(files) == len(list((assets / 'ofe/content').iterdir()))
    print('Verified', len(files), 'file digests', flush=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--build', type=Path, required=True)
    parser.add_argument('--assets', type=Path)
    parser.add_argument('--android-jar', type=Path)
    args = parser.parse_args()
    build = args.build.resolve()
    run('cmake', '-S', ANDROID / 'app/src/main/cpp/Files', '-B', build)
    run('cmake', '--build', build, '--config', 'Release')
    lib = build / 'Release' if (build / 'Release').is_dir() else build
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        src = root / 'game'
        for name, value in [('data/UI/Title.PNG', 'image'), ('data/UI/ambiguous.png', 'a'),
                            ('data/UI/ambiguous.jpg', 'b'), ('data/chars/title.png', 'character'),
                            ('data/中文🎵.ogg', 'unicode'), ('settings/default.ini', 'default'),
                            ('savings/_Global/Definition', 'seed')]:
            path = src / name
            path.parent.mkdir(exist_ok=True, parents=True)
            path.write_bytes(value.encode())
        rules = {'resources': ['data', 'savings/_Global/Definition'],
                 'defaults': {'settings/settings.ini': 'settings/default.ini'},
                 'writable': ['savings', 'data/dialogue/_External']}
        assets = root / 'bundle'
        package(src, rules, assets, 'ios')
        verify_package(assets)
        for bad in [{'resources': ['../outside']}, {'resources': ['data', 'data']},
                    {'defaults': {'a': 'missing'}}, {'writable': ['bad:root']}]:
            try:
                package(src, bad, root / 'failed', 'host')
                raise AssertionError('Invalid package accepted')
            except (ValueError, OSError):
                assert not (root / 'failed').exists()
        run(lib / ('files_test.exe' if os.name == 'nt' else 'files_test'), assets, root / 'user')
        if sys.platform == 'darwin':
            run('xcrun', 'clang++', '-std=c++17', '-framework', 'Foundation',
                '-I', EXT / 'iOS/tests/runtime_fixture', EXT / 'iOS/tests/Files.mm', '-o', assets / 'test')
            run(assets / 'test', root / 'apple')
        create(root / 'fixture')
        ctx = root / 'fixture/android/content/Context.java'
        ctx.write_text("""package android.content;
        public class Context {
            public Context getApplicationContext() {return this;}
            public java.io.File getFilesDir(){return new java.io.File(System.getProperty("user.root"));}
            public java.io.File getCacheDir(){return getFilesDir();}
            public Context getAssets(){return this;}
            public Context getContentResolver(){return this;}
            public java.io.InputStream open(String name) throws java.io.IOException {
                return new java.io.FileInputStream(new java.io.File(System.getProperty("assets"), name));
            }
            public java.io.InputStream openInputStream(android.net.Uri uri){return null;}
        }""")
        classes = root / 'classes'
        sources = [JAVA / (f + '.java') for f in ('AndroidFiles', 'FileAccess', 'MediaSource', 'MediaCrypto')]
        if args.android_jar:
            run('javac', '--release', '8', '-cp', args.android_jar, '-d', root / 'sdk', *sources)
        run('javac', '--release', '8', '-encoding', 'UTF-8', '-d', classes, ctx,
            root / 'fixture/android/net/Uri.java', *sources, HERE / 'PackageTest.java', HERE / 'FileAccessTest.java')
        run('java', '-cp', classes, 'FileAccessTest')
        for i, directory in enumerate([root / 'absent', assets] + ([args.assets.resolve()] if args.assets else [])):
            if i == 2:
                verify_package(directory)
            sandbox = root / ('application-' + str(i))
            sandbox.mkdir()
            run('java', '-cp', classes, '-Djava.library.path=' + str(lib), '-Dassets=' + str(directory),
                '-Duser.root=' + str(sandbox), '_DeLib.PackageTest', directory,
                *(['verify'] if directory != assets else []))


if __name__ == '__main__':
    main()
