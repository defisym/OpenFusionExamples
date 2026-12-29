"""Windows RunOnly release for the Encrypter extension."""
import argparse
import json
import os
from pathlib import Path
import shutil
import sys
import tempfile
import zipfile

import NativeArtifacts
import PackageExtension

EXT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(EXT/'Android_Gradle/cmake/Encrypter'), str(EXT/'iOS/Encrypter'),
                str(EXT/'iOS/Tools')]
import build as android
import publish as ios
from apple_artifacts import atomic_write

CONFIG = json.loads(Path(__file__).with_suffix('.json').read_bytes())
FILES = EXT/'Encrypter/ToInstall/Files'
EDITOR = 'Extensions/Unicode/Encrypter.mfx'
RUNTIME = 'Data/Runtime/Unicode/Encrypter.mfx'
ANDROID = 'Data/Runtime/Android'
APPLE = 'Data/Runtime/iPhone'


def android_runtime(cache, installed):
    config = CONFIG['android']
    files = android.prebuilt.find(config, cache, installed)
    if files is not None:
        return files
    component = NativeArtifacts.resolve(config['component'], cache)
    return android.prebuilt.select(component/'OFEEncryption.zip', installed, config['abis'], 'Encrypter')


def release(fusion, editor, runtime, cache):
    for directory in (Path(EDITOR).parent, Path(RUNTIME).parent, ANDROID, APPLE):
        if not (fusion/directory).is_dir():
            raise ValueError('Missing Fusion directory: ' + str(fusion/directory))
    if editor.samefile(runtime):
        raise ValueError('Separate editor and runtime builds are required')
    for module in (editor, runtime):
        if module.read_bytes()[:2] != b'MZ':
            raise ValueError('Invalid Windows module: ' + str(module))

    shared = android_runtime(cache, fusion/ANDROID)
    apple = NativeArtifacts.resolve(CONFIG['ios']['component'], cache)
    output = EXT/'Encrypter_Release.zip'
    (EXT.parent/'work').mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=EXT.parent/'work', prefix='encrypter-') as tmp:
        stage = Path(tmp)/'Files'
        for name, src in ((EDITOR, editor), (RUNTIME, runtime)):
            (stage/name).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(src, stage/name)
        for group, types in [('Examples', ('.mfa', '.jpg', '.txt')), ('Help', ('.md',))]:
            for src in (FILES/group/'Encrypter').iterdir():
                if src.is_file() and src.suffix.lower() in types:
                    dest = stage/src.relative_to(FILES)
                    dest.parent.mkdir(parents=True, exist_ok=True)
                    shutil.copyfile(src, dest)
        client = android.package(stage/ANDROID, shared, CONFIG['android'])
        android.check_compatibility(client, fusion/ANDROID/'Fini.zip')
        ios.package(stage/APPLE, apple, CONFIG['ios'])

        pending = Path(tmp)/output.name
        PackageExtension.make_zip(stage, pending)
        with zipfile.ZipFile(pending) as archive:
            expected = {EDITOR, RUNTIME, ANDROID+'/Encrypter.zip', APPLE+'/Encrypter.ext',
                        'Help/Encrypter/Encrypter.md', 'Examples/Encrypter/Encrypter.mfa'}
            if {n for n in archive.namelist() if n.startswith(ANDROID+'/')} != {ANDROID+'/Encrypter.zip'}:
                raise ValueError('Expected a standalone Encrypter Android ZIP')
            if not expected.issubset(archive.namelist()):
                raise ValueError('Missing Encrypter release files')
            for name in archive.namelist():
                if not archive.getinfo(name).file_size or archive.read(name) != (stage/name).read_bytes():
                    raise ValueError('Invalid Encrypter release file: ' + name)
        for src in stage.rglob('*'):
            if not src.is_file():
                continue
            name = src.relative_to(stage)
            for root in (FILES, fusion):
                if root == FILES and name.parts[0] in ('Examples', 'Help'):
                    continue
                dest = root/name
                if name.parts[0] == 'Examples' and dest.exists():
                    continue
                if not dest.exists() or dest.read_bytes() != src.read_bytes():
                    atomic_write(dest, src.read_bytes())
        pending.replace(output)
    print('Verified Encrypter release:', output)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--editor', type=Path, required=True)
    parser.add_argument('--runtime', type=Path, required=True)
    parser.add_argument('--fusion', type=Path, required=True)
    default = Path(os.environ.get('LOCALAPPDATA', Path.home()/'.cache'))/'OFE/native-artifacts'
    parser.add_argument('--cache', type=Path, default=os.environ.get('OFE_NATIVE_CACHE', default))
    args = parser.parse_args()
    release(args.fusion, args.editor, args.runtime, args.cache)
