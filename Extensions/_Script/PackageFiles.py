"""Stage an OFE game's release resources without changing its MFA or exporter."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile

EXT = Path(__file__).resolve().parents[1]


def relative(name: str) -> str:
    name = name.replace('\\', '/')
    if (any(p in ('', '.', '..') for p in name.split('/'))
            or any(c in name for c in ':\t\r\n\0')):
        raise ValueError(f'Invalid package path {name!r}')
    return name


def stage_content(source: Path, rules: dict, out: Path):
    source = source.resolve(strict=True)
    files = {}
    dirs = set()
    roots = []
    if rules.keys() - {'resources', 'defaults', 'writable'}:
        raise ValueError('Unknown package option')

    def add(logical, path, mode):
        logical = relative(logical)
        identifier = logical.casefold()
        if identifier in files:
            raise ValueError(f'Duplicate logical name: {logical}')
        if not path.is_file() or not path.resolve().is_relative_to(source):
            raise ValueError(f'Invalid input file: {path}')
        files[identifier] = logical, path, mode
        dirs.update(p.as_posix() for p in Path(identifier).parents)

    for name in rules.get('resources', []):
        path = source / relative(name)
        if not path.resolve(strict=True).is_relative_to(source):
            raise ValueError(f'Outside content root: {path}')
        if path.is_dir():
            for item in path.rglob('*'):
                if item.is_file():
                    add(item.relative_to(source).as_posix(), item, 'R')
        else:
            add(name, path, 'R')
    for logical, origin in rules.get('defaults', {}).items():
        add(logical, source / relative(origin), 'C')
    for name in rules.get('writable', []):
        root = relative(name)
        if root.casefold() in {p.casefold() for p in roots}:
            raise ValueError(f'Duplicate writable directory: {root}')
        dirs.add(root.casefold())
        dirs.update(p.as_posix() for p in Path(root.casefold()).parents)
        roots.append(root)
    if dirs.intersection(files):
        raise ValueError('Logical path is both file and directory')
    if not files and not roots:
        raise ValueError('Empty file package')

    lines = ['OFE-FILES-1'] + ['W\t' + root for root in sorted(roots)]
    content = out / 'ofe/content'
    content.mkdir(parents=True)
    for identifier, (logical, path, mode) in sorted(files.items()):
        suffix = path.suffix.lower()
        if not re.fullmatch(r'\.[a-z0-9]{1,12}', suffix):
            suffix = '.bin'
        # Stable, exporter-safe filenames keep duplicate basenames and Unicode distinct.
        physical = 'r' + hashlib.sha256(logical.encode()).hexdigest() + suffix
        target = content / physical
        shutil.copyfile(path, target)
        # Match WinAPI GetFileHash on release bytes, including encrypted input.
        md5 = hashlib.md5(usedforsecurity=False)
        with target.open('rb') as stream:
            for block in iter(lambda: stream.read(1024 * 1024), b''):
                md5.update(block)
        lines.append('\t'.join((mode, logical, physical, md5.hexdigest())))
    (out / 'ofe/files.tsv').write_bytes(('\n'.join(lines) + '\n').encode())
    return len(files)


def android_runtime(output: Path, builds: Path):
    from AndroidNative import ABIS, check_elf, native_tools
    ndk, cmake, ninja = native_tools()
    host = {'win32': 'windows-x86_64', 'linux': 'linux-x86_64', 'darwin': 'darwin-x86_64'}[sys.platform]
    readelf = ndk / 'toolchains/llvm/prebuilt' / host / 'bin' / ('llvm-readelf.exe' if os.name == 'nt' else 'llvm-readelf')
    src = EXT / 'Android_Gradle/app/src/main/cpp/Files'
    for abi, (_, machine) in ABIS.items():
        build = builds / abi
        subprocess.run([cmake, '-S', src, '-B', build, '-G', 'Ninja',
                        '-DCMAKE_MAKE_PROGRAM=' + ninja.as_posix(),
                        '-DCMAKE_TOOLCHAIN_FILE=' + (ndk / 'build/cmake/android.toolchain.cmake').as_posix(),
                        '-DCMAKE_BUILD_TYPE=Release', '-DANDROID_ABI=' + abi,
                        '-DANDROID_PLATFORM=android-21', '-DANDROID_STL=c++_static'], check=True)
        subprocess.run([cmake, '--build', build], check=True)
        library = build / 'libofefiles.so'
        deps = check_elf(library, readelf, machine)
        if 'libc++_shared.so' in deps:
            raise ValueError('File component requires static libc++')
        symbols = subprocess.check_output([readelf, '--dyn-syms', '--wide', library], text=True)
        if not all('Java__1DeLib_AndroidFiles_' + op in symbols for op in ('mount', 'resolve', 'query')):
            raise ValueError('Missing OFE Files JNI exports')
        dest = output / 'app/src/main/jniLibs' / abi
        dest.mkdir(parents=True)
        shutil.copyfile(library, dest / library.name)
    libs = output / 'app/libs'
    libs.mkdir(parents=True)
    with zipfile.ZipFile(libs / 'OFEFiles-rules.jar', 'w') as z:
        z.writestr('META-INF/proguard/OFEFiles.pro', '-keep class _DeLib.AndroidFiles { native <methods>; }\n')


def package(source: Path, rules: dict, output: Path, platform: str):
    source, output = source.resolve(strict=True), output.absolute()
    if output.exists() or output.is_symlink() or output.resolve().is_relative_to(source):
        raise ValueError('Use a new output directory outside the input tree')
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as temporary:
        stage = Path(temporary) / 'package'
        assets = stage / 'app/src/main/assets' if platform == 'android' else stage
        count = stage_content(source, rules, assets)
        if platform == 'android':
            android_runtime(stage, EXT.parent / 'work/ofefiles/android')
        stage.rename(output)
    return count


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path, help='Prepared release tree, after per-file encryption')
    parser.add_argument('rules', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--platform', choices=('android', 'ios', 'host'), required=True)
    args = parser.parse_args()
    count = package(args.source, json.loads(args.rules.read_text(encoding='utf-8-sig')), args.output, args.platform)
    print(f'Staged {count} files for {args.platform} in {args.output}')
