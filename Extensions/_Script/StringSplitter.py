"""One Run_Only Unicode build publishes the editor, runtime and both mobile packages."""
import argparse
import os
from pathlib import Path
import shutil
import sys
import tempfile
import zipfile

EXT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(EXT/'Android_Gradle/cmake/StringSplitter'), str(EXT/'iOS/StringSplitter'),
                str(EXT/'iOS/Tools'), str(EXT/'_Script')]
import NativeArtifacts
import PackageExtension
import StringSplitterAndroid as android
import StringSplitterIOS as ios
from apple_artifacts import atomic_write

FILES = EXT/'StringSplitter/ToInstall/Files'
WINDOWS = ('Extensions/Unicode/StringSplitter.mfx', 'Data/Runtime/Unicode/StringSplitter.mfx')
ANDROID = 'Data/Runtime/Android/StringSplitter.zip'
APPLE = 'Data/Runtime/iPhone/StringSplitter.ext'
TARGETS = (*WINDOWS, ANDROID, APPLE)
EXAMPLES = ('StringSpliter.mfa','Test_ANSI.asc','Test_UTF8.asc','Test_Pic.asc')
HELP = 'Help/StringSplitter/StringSplitter.md'
OUTPUT = EXT/'StringSplitter_Release.zip'


def cache_path():
    default = Path(os.environ.get('LOCALAPPDATA',Path.home()/'.cache'))/'OFE/native-artifacts'
    return Path(os.environ.get('OFE_NATIVE_CACHE',default))


def release(fusion, editor, runtime):
    for name in TARGETS:
        if not (fusion/name).parent.is_dir():
            raise ValueError('Missing Fusion destination: '+str((fusion/name).parent))
    for module in (editor,runtime):
        with module.open('rb') as file:
            if file.read(2) != b'MZ':
                raise ValueError('Invalid editor/runtime: '+str(module))
    if editor.read_bytes() == runtime.read_bytes():
        raise ValueError('Expected distinct Windows editor and RunOnly modules')
    installed = (fusion/ANDROID).parent
    shared = android.runtime(cache_path(),installed)
    apple = NativeArtifacts.resolve('encryption-ios',cache_path())
    with tempfile.TemporaryDirectory(dir=EXT,prefix='splitter-release-') as tmp:
        stage = Path(tmp)/'Files'
        assets = [HELP]+['Examples/StringSpliter/'+name for name in EXAMPLES]
        for name,src in [*zip(WINDOWS,(editor,runtime)), *((name,FILES/name) for name in assets)]:
            (stage/name).parent.mkdir(parents=True,exist_ok=True)
            shutil.copyfile(src,stage/name)
        print('Building StringSplitter for Android', *android.ABI, flush=True)
        android.package(shared,stage/ANDROID)
        android.check_shared(stage/ANDROID,installed)
        print('Packaging iOS device and simulator sources and OFEEncryption',flush=True)
        ios.package(apple,stage/APPLE)
        pending = Path(tmp)/OUTPUT.name
        PackageExtension.make_zip(stage,pending)
        with zipfile.ZipFile(pending) as archive:
            if sorted(archive.namelist()) != sorted([*TARGETS,*assets]):
                raise ValueError('Unexpected release contents')
            for name in archive.namelist():
                data = archive.read(name)
                if not data or data != (stage/name).read_bytes():
                    raise ValueError('Invalid release file '+name)
        # Nested packages have passed the ELF and .ext round-trip checks.
        for name in TARGETS:
            data = (stage/name).read_bytes()
            for root in (FILES,fusion):
                atomic_write(root/name,data)
        atomic_write(fusion/HELP,(stage/HELP).read_bytes())
        pending.replace(OUTPUT)
    print('Verified StringSplitter release:',OUTPUT)


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    for option in ('fusion','editor','runtime'):
        parser.add_argument('--'+option,type=Path,required=True)
    args=parser.parse_args()
    release(args.fusion,args.editor,args.runtime)
