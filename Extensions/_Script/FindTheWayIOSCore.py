"""Verify source identities and payloads for the FindTheWay iOS core."""
from __future__ import annotations
import hashlib
import json
from pathlib import Path, PurePosixPath
import plistlib


def sha(path: Path) -> str:
    data = path.read_bytes()
    # Git's Windows text checkout may change these Mac-generated artifacts to
    # CRLF. Normalize only known text payloads; archives/.ext stay byte-exact.
    if path.suffix == '.h' or path.name == 'Integration.md' or (
            path.name == 'Info.plist' and data.startswith(b'<?xml')):
        data = data.replace(b'\r\n', b'\n')
    return hashlib.sha256(data).hexdigest()


def source_hashes(root: Path, include_runtime: bool = True) -> dict[str, str]:
    import re
    owned = [root / 'iOS/FindTheWay/Core']
    pending = []
    if include_runtime:
        owned.append(root / 'iOS/Helpers')
        pending = [p for p in (root / 'iOS/FindTheWay/Runtime').glob('*')
                   if p.suffix in {'.h', '.m', '.mm'}]
    for folder in owned:
        pending.extend(p for p in folder.rglob('*') if p.suffix in {'.h', '.mm', '.cpp'}
                       and 'tests' not in p.parts)
    pending.append(root / 'iOS/FindTheWay/Core/CMakeLists.txt')
    # Producer configuration changes must also invalidate transferred binaries.
    project = root / 'iOS/FindTheWay'
    pending.extend(project / name for name in ('CMakeLists.txt', 'build.py')
                   if (project / name).is_file())
    pending.append(root / 'iOS/FindTheWay/Core/build_xcframework.py')
    hashes = {}
    while pending:
        source = pending.pop().resolve()
        name = (source.relative_to(root.resolve()).as_posix()
                if source.is_relative_to(root.resolve())
                else '../' + source.relative_to(root.resolve().parent).as_posix())
        if name in hashes:
            continue
        # Git may check text out as CRLF on Windows and LF on Mac.
        hashes[name] = hashlib.sha256(source.read_bytes().replace(b'\r\n', b'\n')).hexdigest()
        for include in re.findall(r'^\s*#\s*include\s*"([^"]+)"',
                                  source.read_text(encoding='utf-8-sig'), re.M):
            candidates = [source.parent / include, root / 'iOS/FindTheWay/Core/include' / include,
                          root / '_DeLib' / include, root / '_3rdLib' / include]
            match = next((p for p in candidates if p.is_file()), None)
            if match:
                pending.append(match)
            elif source.is_relative_to((root / 'iOS/FindTheWay/Core').resolve()):
                raise ValueError(f'Unresolved shared dependency: {include}; update the shared-core checkout')
    return hashes


def payload_files(bundle: Path, require_extension: bool = True) -> dict[str, Path]:
    files = {}
    for path in bundle.rglob('*'):
        if path.is_symlink():
            raise ValueError(f'Symlinks are not allowed: {path}')
        if path.is_file() and path != bundle / 'manifest.json':
            name = path.relative_to(bundle).as_posix()
            if name not in {'FindTheWay.ext', 'Integration.md'} and not name.startswith('FindTheWayCore.xcframework/'):
                raise ValueError(f'Unexpected artifact: {name}')
            files[name] = path
    required = ['Integration.md', 'FindTheWayCore.xcframework/Info.plist']
    if require_extension:
        required.append('FindTheWay.ext')
    if not all(name in files for name in required):
        raise ValueError('Bundle requires FindTheWay.ext, Integration.md and FindTheWayCore.xcframework')
    if (require_extension and not files['FindTheWay.ext'].stat().st_size) or not files['Integration.md'].stat().st_size:
        raise ValueError('Empty extension or integration instructions')
    info = plistlib.loads(files['FindTheWayCore.xcframework/Info.plist'].read_bytes())
    variants = set()
    for entry in info['AvailableLibraries']:
        if entry['SupportedPlatform'] != 'ios' or entry['SupportedArchitectures'] != ['arm64']:
            raise ValueError('Only iOS device/simulator arm64 artifacts are supported')
        variant = entry.get('SupportedPlatformVariant', 'device')
        if variant not in {'device', 'simulator'} or variant in variants:
            raise ValueError('Unexpected or duplicate XCFramework platform slice')
        variants.add(variant)
        relative = PurePosixPath(entry['LibraryIdentifier']) / entry['LibraryPath']
        if relative.is_absolute() or '..' in relative.parts:
            raise ValueError('Invalid XCFramework library path')
        library = files.get('FindTheWayCore.xcframework/' + str(relative))
        if not library:
            raise ValueError('Missing static archive in XCFramework slice')
        with library.open('rb') as stream:
            if stream.read(8) != b'!<arch>\n':
                raise ValueError('Expected a static archive in each XCFramework slice')
    if variants != {'device', 'simulator'}:
        raise ValueError('Both device and simulator slices are required')
    return files


def verify(bundle: Path, root: Path) -> dict[str, Path]:
    manifest = json.loads((bundle / 'manifest.json').read_text(encoding='utf-8'))
    kind = manifest.get('kind', 'release')
    if kind not in {'native', 'release'}:
        raise ValueError('Unknown iOS artifact kind')
    files = payload_files(bundle, require_extension=kind == 'release')
    if manifest.get('schema') != 1:
        raise ValueError('Unsupported iOS artifact manifest')
    expected = source_hashes(root, include_runtime=kind != 'native')
    recorded = manifest.get('sources', {})
    matches = (all(recorded.get(name) == value for name, value in expected.items())
               if kind == 'native' and isinstance(recorded, dict) else recorded == expected)
    if not matches:
        raise ValueError('FindTheWay iOS artifacts are stale or from a different source checkout')
    recorded_files = manifest.get('files')
    actual_files = {name: sha(path) for name, path in files.items()}
    if recorded_files != actual_files:
        names = (sorted(name for name in set(recorded_files) | set(actual_files)
                        if recorded_files.get(name) != actual_files.get(name))
                 if isinstance(recorded_files, dict) else ['manifest.json files entry'])
        raise ValueError('iOS artifact file set or SHA-256 mismatch: ' + ', '.join(names))
    return files
