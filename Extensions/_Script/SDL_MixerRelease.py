"""Assemble and validate a complete Fusion release before publishing it."""
import os
from pathlib import Path
import plistlib
import shutil
import subprocess
import tempfile
import zipfile

from PackageExtension import extension_codec, make_zip
from NativeArtifacts import resolve

ROOT = Path(__file__).resolve().parents[1]
PLUGIN = ROOT / 'SDL_Mixer'
FILES = PLUGIN / 'ToInstall/Files'
RUNTIME = Path('Data/Runtime')
EDITOR = Path('Extensions/Unicode/SDL_Mixer.mfx')
WINDOWS = RUNTIME / 'Unicode/SDL_Mixer.mfx'
ANDROID = RUNTIME / 'Android/SDL_Mixer.zip'
APPLE = RUNTIME / 'iPhone/SDL_Mixer.ext'
CACHE = Path(os.environ.get('LOCALAPPDATA', Path.home()/'.cache'))/'OFE/native-artifacts'


def framework(folder, name, header):
    root = folder / (name + '.xcframework')
    entries = plistlib.loads((root/'Info.plist').read_bytes())['AvailableLibraries']
    variants = set()
    for entry in entries:
        variant = entry.get('SupportedPlatformVariant', 'device')
        if (entry['SupportedPlatform'] != 'ios' or 'arm64' not in entry['SupportedArchitectures']
                or variant in variants or entry['LibraryPath'] != name+'.framework'):
            raise ValueError(f'Unexpected {name} slice: {entry}')
        product = root / entry['LibraryIdentifier'] / entry['LibraryPath']
        for item in [name, 'Info.plist', 'Headers/'+header]:
            path = product/item
            if not path.is_file() or not path.stat().st_size:
                raise ValueError(f'Missing {path}')
        variants.add(variant)
    if variants != {'device', 'simulator'}:
        raise ValueError(f'Incomplete {name} XCFramework')
    return {'Frameworks/'+p.relative_to(folder).as_posix(): p.read_bytes()
            for p in root.rglob('*') if p.is_file()}


def ios(mixer, crypto, output):
    adapter = ROOT/'iOS/SDL_Mixer/Fusion'
    payload = framework(mixer,'OFEMixer','OFEMixer.h')
    payload.update(framework(crypto,'OFEEncryption','CAPI.h'))
    for p in [adapter/'CRunSDL_Mixer.h', adapter/'CRunSDL_Mixer.mm', ROOT/'iOS/Files/FusionFiles.h', ROOT/'_DeLib/FileSystem.h']:
        payload['Classes/Extensions/'+p.name] = p.read_bytes()
    payload['Classes/Extensions/CRunSDL_Mixer.m'] = b'#import "CRunSDL_Mixer.h"\n'
    notices = mixer/'Licenses'
    if not (notices/'AudioCodecs').is_dir():
        raise RuntimeError('Missing AudioCodecs notices')
    for notice in sorted(notices.rglob('*')):
        if notice.is_file():
            payload['OFEMixer/'+notice.relative_to(mixer).as_posix()] = notice.read_bytes()
    payload['OFEMixer/install.rb'] = (adapter/'install.rb').read_bytes()
    payload['OFEMixer/OpenSSL-LICENSE.txt'] = (crypto/'OpenSSL-LICENSE.txt').read_bytes()
    extension_codec().write_extension('SDL_Mixer',payload,output)


def atomic_copy(source, target):
    target.parent.mkdir(parents=True, exist_ok=True)
    if target.is_file() and source.read_bytes() == target.read_bytes():
        return
    with tempfile.NamedTemporaryFile(dir=target.parent, delete=False) as temp:
        path = Path(temp.name)
    try:
        shutil.copyfile(source,path)
        os.replace(path,target)
    finally:
        path.unlink(missing_ok=True)


def publish(args, build_android):
    mixer = resolve('mixer-ios',CACHE)
    crypto = resolve('encryption-ios',CACHE)
    binaries = {EDITOR:args.editor, WINDOWS:args.runtime}
    for folder, names in [(args.sdl,['SDL2.dll','SDL2_mixer_ext.dll']), (args.soundtouch,['SoundTouchDLL.dll'])]:
        for name in names:
            binaries[Path(name)] = binaries[RUNTIME/'Unicode'/name] = folder/name
    for source in set(binaries.values()):
        with source.open('rb') as file:
            if file.read(2) != b'MZ':
                raise ValueError(f'Invalid Windows binary: {source}')
            file.seek(0x3c)
            file.seek(int.from_bytes(file.read(4),'little'))
            if file.read(6) != b'PE\0\0\x4c\x01':
                raise ValueError(f'Expected Win32 PE: {source}')
    if args.editor.samefile(args.runtime):
        raise ValueError('Editor and RunOnly must be distinct outputs')
    with tempfile.TemporaryDirectory(dir=PLUGIN) as temp:
        stage = Path(temp)/'Files'
        # Only versioned examples/help ship. Do not pick up local Fusion exports.
        paths = subprocess.check_output(['git','ls-files','-z','--','Examples','Help'],cwd=FILES)
        for path in filter(None,paths.decode().split('\0')):
            atomic_copy(FILES/path,stage/path)
        for path,source in binaries.items():
            atomic_copy(source,stage/path)
        build_android(stage/ANDROID)
        ios(mixer,crypto,stage/APPLE)
        archive = Path(temp)/'SDL_Mixer_Release.zip'
        make_zip(stage,archive)
        outputs = [*binaries,ANDROID,APPLE]
        with zipfile.ZipFile(archive) as z:
            if z.testzip() or any(z.read(p.as_posix()) != (stage/p).read_bytes() for p in outputs):
                raise ValueError('Release validation failed')
        for p in outputs:
            atomic_copy(stage/p,FILES/p)
            atomic_copy(stage/p,args.fusion/p)
        destination = ROOT/archive.name
        os.replace(archive,destination)
        print('Verified SDL_Mixer release:',destination)
