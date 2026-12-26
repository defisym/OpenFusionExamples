"""Build the selected self-contained iOS CMake libraries for each SDK."""
import argparse
from pathlib import Path
import shutil
import subprocess

IOS = Path(__file__).resolve().parents[1]


def build(plugins, work, output, minimum):
    for plugin in dict.fromkeys(plugins):
        source = IOS / plugin
        if not plugin.isidentifier() or not (source / 'CMakeLists.txt').is_file():
            raise ValueError(f'Unknown static core: {plugin}')
        target = plugin + 'Core'
        output.mkdir(parents=True, exist_ok=True)
        for sdk in ('iphoneos', 'iphonesimulator'):
            build_dir = work / plugin / sdk
            root = subprocess.check_output(['xcrun', '--sdk', sdk, '--show-sdk-path'], text=True).strip()
            subprocess.run(['cmake', '-S', source, '-B', build_dir, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release',
                            '-DCMAKE_SYSTEM_NAME=iOS', '-DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY',
                            '-DCMAKE_OSX_ARCHITECTURES=arm64', f'-DCMAKE_OSX_SYSROOT={root}',
                            f'-DCMAKE_OSX_DEPLOYMENT_TARGET={minimum}'], check=True)
            subprocess.run(['cmake', '--build', build_dir, '--target', target], check=True)
            archive = build_dir / f'lib{target}.a'
            subprocess.run(['xcrun', 'lipo', '-verify_arch', 'arm64', archive], check=True)
            subprocess.run(['xcrun', 'nm', '-gU', archive], check=True)
            shutil.copyfile(archive, output / f'lib{target}_{sdk}.a')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('plugins', nargs='+')
    parser.add_argument('--work', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--minimum-ios', required=True)
    args = parser.parse_args()
    build(args.plugins, args.work, args.output, args.minimum_ios)
