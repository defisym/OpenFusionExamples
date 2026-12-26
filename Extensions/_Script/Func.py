"""Stage Func for Fusion and publish the complete Windows RunOnly release."""
import argparse
import importlib.util
import os
from pathlib import Path
import shutil
import sys
import tempfile
import zipfile

import NativeArtifacts
import PackageExtension

EXT = Path(__file__).resolve().parents[1]
FILES = EXT / 'Func/ToInstall/Files'
RELEASE = EXT / 'Func_Release.zip'
EDITOR = 'Extensions/Unicode/Func.mfx'
RUNTIME = 'Data/Runtime/Unicode/Func.mfx'
ANDROID = 'Data/Runtime/Android/Func.zip'
IOS = 'Data/Runtime/iPhone/Func.ext'
SUPPORT = ('Examples/Func/Func.mfa', 'Help/Func/Func.md')
sys.path.insert(0, str(EXT / 'iOS/Tools'))
from apple_artifacts import atomic_write


def publisher(path):
    spec = importlib.util.spec_from_file_location('func_publish', EXT / path / 'publish.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


android = publisher('Android_Gradle/cmake/Func')
ios = publisher('iOS/Func')


def install(stage, names, fusion):
    for name in names:
        data = (stage / name).read_bytes()
        for root in (FILES, fusion):
            dest = root / name
            if not dest.exists() or dest.read_bytes() != data:
                atomic_write(dest, data)
            if dest.read_bytes() != data:
                raise ValueError('Failed installation: ' + str(dest))
        print('Verified and installed', name)


def validate(archive, stage):
    with zipfile.ZipFile(archive) as z:
        expected = {ANDROID, IOS, EDITOR, RUNTIME, *SUPPORT}
        if set(z.namelist()) != expected or len(z.namelist()) != len(expected):
            raise ValueError('Invalid Func release file list')
        for name in expected:
            if not z.getinfo(name).file_size or z.read(name) != (stage / name).read_bytes():
                raise ValueError('Invalid release entry: ' + name)
        android.validate(z.read(ANDROID))
        ios.validate(z.read(IOS))


def release(fusion, editor, runtime, cache, android_only=False):
    names = [ANDROID] if android_only else [EDITOR, RUNTIME, ANDROID, IOS]
    for name in names:
        directory = (fusion / name).parent
        if not directory.is_dir():
            raise FileNotFoundError('Missing Fusion directory: ' + str(directory))
    with tempfile.TemporaryDirectory(prefix='func-release-', dir=EXT) as tmp:
        stage = Path(tmp) / 'Files'
        if android_only:
            android.build(stage / ANDROID)
            install(stage, names, fusion)
            print('Android diagnostic install only. No release archive written.')
            return
        if not editor or not runtime or editor.samefile(runtime):
            raise ValueError('Separate Windows editor and runtime MFX files required')
        for name, path in [(EDITOR, editor), (RUNTIME, runtime)]:
            data = path.read_bytes()
            if not data.startswith(b'MZ') or b'GetRunObjectInfos' not in data:
                raise ValueError('Invalid MFX: ' + str(path))
            (stage / name).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(path, stage / name)
        for name in SUPPORT:
            (stage / name).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(FILES / name, stage / name)
        native = NativeArtifacts.resolve('func', cache)
        ios.build(native, stage / IOS)
        android.build(stage / ANDROID)
        pending = Path(tmp) / RELEASE.name
        PackageExtension.make_zip(stage, pending)
        validate(pending, stage)
        install(stage, names, fusion)
        pending.replace(RELEASE)
        print('Verified Func release:', RELEASE)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--editor', type=Path)
    parser.add_argument('--runtime', type=Path)
    parser.add_argument('--fusion', type=Path, required=True)
    parser.add_argument('--android-only', action='store_true', help='Diagnostic install without a combined release')
    cache = Path(os.environ.get('LOCALAPPDATA', Path.home()/'.cache')) / 'OFE/native-artifacts'
    parser.add_argument('--cache', type=Path, default=os.environ.get('OFE_NATIVE_CACHE', cache))
    args = parser.parse_args()
    release(args.fusion, args.editor, args.runtime, args.cache, args.android_only)
