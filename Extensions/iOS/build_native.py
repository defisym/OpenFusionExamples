"""Batch driver for the shared Apple encryption runtime and the NeoStr static client."""
import argparse
from pathlib import Path
import shutil
import subprocess
import sys

IOS = Path(__file__).resolve().parent
EXT = IOS.parent
sys.path.insert(0, str(EXT / '_Script'))
import HarfBuzzGPU


def run(*cmd):
    print('+', *cmd, flush=True)
    subprocess.run(list(map(str, cmd)), check=True)


def client(work, output):
    source = HarfBuzzGPU.source(work/'harfbuzz')
    shutil.copyfile(source/'COPYING', output/'HarfBuzz-COPYING.txt')
    for sdk in ('iphoneos', 'iphonesimulator'):
        path = work/sdk
        run('cmake', '-G', 'Xcode', '-S', IOS/'NeoStr', '-B', path,
            '-DCMAKE_SYSTEM_NAME=iOS', '-DCMAKE_OSX_SYSROOT='+sdk,
            '-DCMAKE_OSX_ARCHITECTURES=arm64', '-DCMAKE_OSX_DEPLOYMENT_TARGET=17.0',
            '-DCMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED=NO', '-DCMAKE_POLICY_VERSION_MINIMUM=3.5',
            '-DHB_SOURCE='+str(source), *HarfBuzzGPU.OPTIONS)
        run('xcodebuild', '-project', path/'NeoStr.xcodeproj', '-target', 'NeoStr',
            '-sdk', sdk, '-configuration', 'Release', 'ARCHS=arm64', 'ONLY_ACTIVE_ARCH=NO',
            'CODE_SIGNING_ALLOWED=NO', 'CONFIGURATION_BUILD_DIR='+str(path/'lib'))
        archive = output/f'libNeoStr_{sdk}.a'
        run('xcrun', '--sdk', sdk, 'libtool', '-static', '-o', archive,
            *(path/'lib'/lib for lib in ('libNeoStr.a','libharfbuzz-gpu.a','libharfbuzz.a')))
        run('xcrun', 'lipo', '-verify_arch', 'arm64', archive)
        symbols = subprocess.check_output(['xcrun','nm','-g',archive], text=True)
        if ' T _NeoStr_Create' not in symbols or ' U _Encryption_DecryptBuffer' not in symbols:
            raise RuntimeError('Missing NeoStr ABI or shared runtime reference in '+str(archive))


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('work',type=Path)
    parser.add_argument('output',type=Path)
    parser.add_argument('components',nargs='+',choices=('encryption','neostr'))
    parser.add_argument('--native-only',action='store_true',help='CI component build. Windows resolves dependencies independently.')
    args=parser.parse_args()
    work, out=args.work.resolve(), args.output.resolve()
    work.mkdir(exist_ok=True,parents=True)
    out.mkdir(exist_ok=True,parents=True)
    selected=set(args.components)
    if 'neostr' in selected and not args.native_only:
        selected.add('encryption')
    if 'encryption' in selected:
        run(sys.executable, IOS/'Encryption/build.py', '--prepare-openssl','--openssl',work/'openssl',
            '--output',work/'encryption','--handoff',out)
    if 'neostr' in selected:
        client(work, out)


if __name__=='__main__':
    main()
