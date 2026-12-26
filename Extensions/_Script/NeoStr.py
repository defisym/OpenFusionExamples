"""Build the selected NeoStr runtimes. Run_Only Unicode also packages the installer."""
import argparse
import datetime
import graphlib
import hashlib
import json
import os
from pathlib import Path
import shutil
import sys
import tempfile
import zipfile

EXT = Path(__file__).resolve().parents[1]
FILES = EXT/'NeoStr/ToInstall/Files'
CACHE = Path(os.environ.get('LOCALAPPDATA', Path.home()/'.cache'))/'OFE/native-artifacts'
CONFIG = json.loads(Path(__file__).with_suffix('.json').read_text())
sys.path[:0] = [str(EXT/p) for p in ('iOS/Tools', 'iOS/NeoStr', 'Android_Gradle/cmake/NeoStr')]
import apple_artifacts
import NativeArtifacts
import neostr_android
import neostr_ios
import PackageExtension


def dependencies(config, platforms):
    graph = {}
    pending = [config[p]['component'] for p in platforms]
    while pending:
        node = pending.pop()
        if node in graph:
            continue
        if node not in config['dependencies'] or (
                node != 'neostr-android' and node not in NativeArtifacts.CONFIG['components']):
            raise ValueError('Unknown native dependency '+node)
        graph[node] = config['dependencies'][node]
        pending.extend(graph[node])
    return tuple(graphlib.TopologicalSorter(graph).static_order())


def verify_common(existing, source):
    if not existing.is_file():
        return
    def libraries(path):
        with zipfile.ZipFile(path) as archive:
            return {name: archive.read(name) for name in archive.namelist()
                    if name.startswith(('app/src/main/jniLibs/', 'OFEEncryption.xcframework/'))
                    and name.endswith(('.so', '/OFEEncryption', '/CAPI.h'))}
    expected = libraries(source)
    present = libraries(existing)
    if expected and present == expected:
        return
    if existing.name == 'OFEEncryption.zip':
        # A previously released ABI 1 build has different OpenSSL build paths.
        # Allow it to remain installed only if all pinned ELF hashes and the
        # selected NDK STL match. The release still uses the current CI build.
        pin = CONFIG['android']['installed_encryption_abi1']
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            (work/'app').mkdir()
            neostr_android.android_runtime.install_once(existing, work)
        def matches(name, data):
            if name.endswith('/libc++_shared.so'):
                return data == expected[name]
            return hashlib.sha256(data).hexdigest() == pin.get(name.split('/')[-2])
        if expected.keys() == present.keys() and all(matches(k,v) for k,v in present.items()):
            print('Keeping verified installed OFEEncryption ABI 1:', existing)
            return
    raise ValueError(f'Conflicting installed runtime {existing}. Update shared dependencies together.')


def release(stage, output):
    for item in ('Extensions/Unicode/NeoStr.mfx', 'Data/Runtime/Unicode/NeoStr.mfx',
                 'Data/Runtime/Android/NeoStr.zip', 'Data/Runtime/Android/OFEEncryption.zip',
                 'Data/Runtime/iPhone/NeoStr.ext', 'Data/Runtime/iPhone/OFEEncryption-iOS.zip'):
        if not (stage/item).stat().st_size:
            raise ValueError('Empty release file '+item)
    def include(relative):
        return (relative.name != '.gitignore' and 'Modules' not in relative.parts and
                relative.suffix.lower() not in {'.exe', '.apk', '.dat'})
    PackageExtension.make_zip(stage, output, include=include)
    with zipfile.ZipFile(output) as package:
        if package.testzip():
            raise ValueError('Invalid release archive')


def publish(args):
    platforms = [args.platform] if args.platform else CONFIG['platforms']
    if args.project and args.release:
        raise ValueError('Use --project on the exported Android app after publishing')
    if args.release and args.platform:
        raise ValueError('A release requires all enabled platforms')
    if args.configuration and args.configuration != CONFIG['run_only']:
        raise ValueError('Unexpected VS configuration')
    plan = dependencies(CONFIG, platforms)
    build = args.build.resolve()
    build.mkdir(parents=True, exist_ok=True)
    artifacts = {}
    with tempfile.TemporaryDirectory(prefix='stage-', dir=build) as scratch:
        scratch = Path(scratch)
        stage = scratch/'Files'
        outputs = {}
        if args.release:
            shutil.copytree(args.stage, stage, ignore=shutil.ignore_patterns('Android', 'iPhone'))
        for node in plan:
            if node != 'neostr-android':
                artifacts[node] = NativeArtifacts.resolve(node, args.cache)
        for platform in platforms:
            config = CONFIG[platform]
            common = artifacts[config['common']]
            if platform == 'android':
                relative = Path('Data/Runtime/Android')
                files = neostr_android.package(stage/relative, config, build/'android',
                                               common/'OFEEncryption.zip', args.hb_source)
            elif platform == 'ios':
                relative = Path('Data/Runtime/iPhone')
                files = neostr_ios.package(stage/relative, common, artifacts[config['component']])
            else:
                raise ValueError('Unsupported platform '+platform)
            for source in files:
                outputs[args.stage/relative/source.name] = source
                if args.fusion:
                    destination = args.fusion/relative
                    if not destination.is_dir():
                        raise FileNotFoundError(destination)
                    if source.name.startswith('OFEEncryption'):
                        verify_common(destination/source.name, source)
                        if (destination/source.name).exists():
                            continue
                    outputs[destination/source.name] = source
        if args.project:
            if 'android' not in platforms:
                raise ValueError('--project requires Android')
            neostr_android.install_common(stage/'Data/Runtime/Android', args.project)
        if args.release:
            archive = scratch/'NeoStr_Release.zip'
            release(stage, archive)
            outputs[args.release] = archive
            outputs[args.release.with_name(f'NeoStr_B{datetime.date.today():%Y%m%d}.zip')] = archive
        for destination, source in outputs.items():
            print('Publishing', destination, flush=True)
            apple_artifacts.atomic_write(destination, source.read_bytes())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--stage', type=Path, default=FILES)
    parser.add_argument('--platform', choices=CONFIG['platforms'])
    parser.add_argument('--configuration')
    parser.add_argument('--build', type=Path, default=EXT.parent/'work/neostr')
    parser.add_argument('--cache', type=Path, default=CACHE)
    parser.add_argument('--hb-source', type=Path)
    parser.add_argument('--fusion', type=Path, help='Also install mobile runtimes in this Fusion directory')
    parser.add_argument('--project', type=Path, help='Install the common runtime once in an Android export')
    parser.add_argument('--release', type=Path, nargs='?', const=EXT/'NeoStr_Release.zip')
    args = parser.parse_args()
    publish(args)


if __name__ == '__main__':
    main()
