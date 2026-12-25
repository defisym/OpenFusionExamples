"""Package and install FindTheWay iOS from a verified native core."""
from __future__ import annotations
import argparse
import importlib.util
import json
import os
from pathlib import Path
import plistlib
import tempfile

EXTENSIONS = Path(__file__).resolve().parent.parent

spec = importlib.util.spec_from_file_location('findtheway_ios_core',
                                              Path(__file__).with_name('FindTheWayIOSCore.py'))
core = importlib.util.module_from_spec(spec)
spec.loader.exec_module(core)
payload_files, sha, source_hashes, verify = core.payload_files, core.sha, core.source_hashes, core.verify


def extension_codec():
    script = Path(__file__).resolve().parents[1] / 'iOS/Tools/make_ext.py'
    spec = importlib.util.spec_from_file_location('ftw_ext_codec', script)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def package_contents(files: dict[str, Path], root: Path) -> dict[str, bytes]:
    payload = {}
    payload['configure_findtheway_export.py'] = (root / 'iOS/FindTheWay/configure_export.py').read_bytes()
    runtime = root / 'iOS/FindTheWay/Runtime'
    for name in ('CRunFindTheWay.h', 'CRunFindTheWay.m', 'FTWObjectAdapter.mm', 'FTWPlatformAdapter.mm'):
        payload['Classes/Extensions/' + name] = (runtime / name).read_bytes()
    for name in ('ObjectBase.h', 'ObjectSelection.h', 'ObjectCreation.h'):
        payload['Helpers/' + name] = (root / 'iOS/Helpers' / name).read_bytes()
    info = plistlib.loads(files['FindTheWayCore.xcframework/Info.plist'].read_bytes())
    for entry in info['AvailableLibraries']:
        folder = 'FindTheWayCore.xcframework/' + entry['LibraryIdentifier'] + '/'
        platform = 'iphonesimulator' if entry.get('SupportedPlatformVariant') == 'simulator' else 'iphoneos'
        payload['libFindTheWayCore_' + platform + '.a'] = files[folder + entry['LibraryPath']].read_bytes()
        header = files.get(folder + entry.get('HeadersPath', 'Headers') + '/FindTheWayCore.h')
        if not header:
            raise ValueError('Native bundle is missing the compiled public ABI header')
        data = header.read_bytes().replace(b'\r\n', b'\n')
        previous = payload.get('Classes/Extensions/FindTheWayCore.h', data)
        if previous != data:
            raise ValueError('Device and simulator public ABI headers differ')
        payload['Classes/Extensions/FindTheWayCore.h'] = data
    for name, path in files.items():
        if name.startswith('FindTheWayCore.xcframework/'):
            payload['Frameworks/' + name] = path.read_bytes()
    license_file = root.parent / 'LICENSE'
    if license_file.is_file():
        payload['FindTheWay-LICENSE.txt'] = license_file.read_bytes()
    return payload


def stage(bundle: Path, root: Path, fusion_root: Path | None = None) -> None:
    files = verify(bundle, root)
    destination = fusion_root / 'Data/Runtime/iPhone' if fusion_root else None
    if destination and not destination.is_dir():
        raise ValueError('Fusion iPhone runtime directory is missing; set FusionRoot to the installed Fusion directory')
    install = root / 'FindTheWay/ToInstall/Files'
    extension = install / 'Data/Runtime/iPhone/FindTheWay.ext'
    print(f'Generating and verifying {extension.name}', flush=True)
    extension_codec().write_extension('FindTheWay', package_contents(files, root), extension)
    if destination:
        with tempfile.NamedTemporaryFile(dir=destination, prefix='FindTheWay-', suffix='.partial', delete=False) as stream:
            temporary = Path(stream.name)
            stream.write(extension.read_bytes())
        try:
            os.replace(temporary, destination / 'FindTheWay.ext')
        finally:
            temporary.unlink(missing_ok=True)
        print(f'Installed iOS extension: {destination / "FindTheWay.ext"}')
    print(f'Created and verified iOS extension: {extension}')
    (install / 'Tools/FindTheWay-iOS.zip').unlink(missing_ok=True)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--artifacts', type=Path,
                        help='Use an explicit native bundle for local testing')
    parser.add_argument('--install', action='store_true', help='Install into FusionRoot/Data/Runtime/iPhone')
    actions = parser.add_mutually_exclusive_group()
    actions.add_argument('--verify-only', action='store_true',
                         help='Verify transferred native/release artifacts without publishing')
    actions.add_argument('--record-manifest', action='store_true',
                        help='Record hashes after completing Mac build/export/Runtime validation')
    args = parser.parse_args()
    if args.artifacts:
        bundle = args.artifacts.resolve()
    elif args.record_manifest:
        parser.error('--record-manifest requires --artifacts')
    else:
        from NativeArtifacts import resolve

        cache = Path(os.environ.get('LOCALAPPDATA', Path.home() / '.cache')) / 'OFE' / 'native-artifacts'
        bundle = resolve('ftw', cache) / 'core'
    if args.verify_only:
        files = verify(bundle, EXTENSIONS)
        kind = json.loads((bundle / 'manifest.json').read_text(encoding='utf-8')).get('kind', 'release')
        print(f'Verified {kind} artifacts: {len(files)} payload files')
        if kind == 'native':
            print('Core verified; Windows can package the current Runtime adapter.')
    elif args.record_manifest:
        files = payload_files(bundle)
        manifest = {'schema': 1, 'sources': source_hashes(EXTENSIONS),
                    'files': {name: sha(path) for name, path in files.items()}}
        (bundle / 'manifest.json').write_text(json.dumps(manifest, indent=2, sort_keys=True), encoding='utf-8')
    else:
        fusion = Path(os.environ.get('FusionRoot') or r'C:\Steam\steamapps\common\Clickteam Fusion 2.5') if args.install else None
        stage(bundle, EXTENSIONS, fusion)


if __name__ == '__main__':
    main()
