"""Package the export-time Objective-C++ adapter and verified shared framework."""
import json
from pathlib import Path
import plistlib
import sys

HERE = Path(__file__).resolve().parent
IOS = HERE.parent
sys.path[:0] = [str(IOS/'Tools'), str(IOS.parent/'_Script')]
from xcode_project import payload_digest
import PackageExtension


def package(folder, common, config):
    framework = common/'OFEEncryption.xcframework'
    info = plistlib.loads((framework/'Info.plist').read_bytes())
    license_file = common/'OpenSSL-LICENSE.txt'
    header = IOS.parent/'_DeLib/Encryption/CAPI.h'
    variants = {}
    required = {'Info.plist'}
    for entry in info['AvailableLibraries']:
        variant = entry.get('SupportedPlatformVariant', 'device')
        name = entry['LibraryIdentifier']
        if (entry['SupportedPlatform'] != 'ios' or variant in variants or not name
                or name in ('.', '..') or Path(name).name != name
                or entry['LibraryPath'] != 'OFEEncryption.framework'):
            raise ValueError('Invalid OFEEncryption slice')
        variants[variant] = sorted(entry['SupportedArchitectures'])
        base = framework/name/entry['LibraryPath']
        for part in ('Info.plist', 'Headers/CAPI.h', 'Modules/module.modulemap', 'OFEEncryption'):
            path = base/part
            if not path.is_file() or not path.stat().st_size:
                raise ValueError('Missing Apple runtime file: ' + str(path))
            required.add(path.relative_to(framework).as_posix())
        metadata = plistlib.loads((base/'Info.plist').read_bytes())
        if (metadata['CFBundleVersion'] != '1' or metadata['MinimumOSVersion'] != config['minimum']
                or payload_digest(base/'Headers/CAPI.h') != payload_digest(header)):
            raise ValueError('Incompatible OFEEncryption framework: ' + name)
        binary = (base/'OFEEncryption').read_bytes()
        for symbol in (b'@rpath/OFEEncryption.framework/OFEEncryption', b'_Encryption_DeriveKeyAndIv',
                       b'_Encryption_EncryptReader', b'_Encryption_DecryptReader'):
            if symbol not in binary:
                raise ValueError(f'Missing {symbol!r} in {name}')
    if variants != config['architectures'] or not license_file.stat().st_size:
        raise ValueError('Invalid OFEEncryption targets or license')
    if required != {f.relative_to(framework).as_posix() for f in framework.rglob('*') if f.is_file()}:
        raise ValueError('Unexpected Apple runtime contents')

    payload = {
        'Classes/Extensions/CRunEncrypter.h': (HERE/'CRunEncrypter.h').read_bytes(),
        'Classes/Extensions/CRunEncrypter.m': b'// See CRunEncrypter.mm.\n',
        'Classes/Extensions/CRunEncrypter.mm': (HERE/'CRunEncrypter.mm').read_bytes(),
        'OFEEncrypter/FileSystem.h': (IOS.parent/'_DeLib/FileSystem.h').read_bytes(),
        'OFEEncrypter/FusionFiles.h': (IOS/'Files/FusionFiles.h').read_bytes(),
        'OFEEncrypter/CAPI.h': header.read_bytes(),
        'configure_encrypter_export.py': (HERE/'configure_export.py').read_bytes(),
        'xcode_project.py': (IOS/'Tools/xcode_project.py').read_bytes(),
        'Frameworks/Licenses/OpenSSL-LICENSE.txt': license_file.read_bytes(),
    }
    hashes = {}
    for name in sorted(required):
        payload['Frameworks/OFEEncryption.xcframework/'+name] = (framework/name).read_bytes()
        hashes[name] = payload_digest(framework/name)
    payload['OFEEncrypter/framework.json'] = json.dumps(hashes, indent=2).encode()
    output = folder/'Encrypter.ext'
    codec = PackageExtension.extension_codec()
    codec.write_extension('Encrypter', payload, output)
    return output
