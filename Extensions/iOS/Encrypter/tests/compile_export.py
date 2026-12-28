"""Compile and link the decoded extension for each Apple target with the owned Runtime model."""
from pathlib import Path
import plistlib
import subprocess
import sys
import tempfile

IOS = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(IOS/'Tools'))
import make_ext


def output(*args):
    return subprocess.check_output(args, text=True).strip()


def compile_export(archive, root):
    payload = make_ext.read_extension(archive.read_bytes())
    if payload['project.txt'] != make_ext.project_metadata('Encrypter', payload):
        raise ValueError('Invalid project metadata')
    for name, data in payload.items():
        path = root/name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    if payload['project.txt'].count(b'\0') != 6:
        raise ValueError('Expected six project insertion blocks')
    api = root/'AdapterAPI.h'
    api.write_text('''#import "RuntimeAPI.h"
@interface CActExtension (EncrypterFixture)
- (NSString*)getParamFilename2:(CRun*)run withNum:(int)index;
@end
@interface CRunApp (EncrypterFixture)
- (NSString*)getPathForWriting:(NSString*)name;
@end
''')
    model = root/'Runtime.mm'
    model.write_text('@implementation CRunExtension\n@end\n@implementation CRun\n@end\n')
    runtime = root/'Classes/Extensions'
    framework = root/'Frameworks/OFEEncryption.xcframework'
    info = plistlib.loads((framework/'Info.plist').read_bytes())
    targets = set()
    for entry in info['AvailableLibraries']:
        simulator = entry.get('SupportedPlatformVariant') == 'simulator'
        sdk = 'iphonesimulator' if simulator else 'iphoneos'
        sysroot = output('xcrun', '--sdk', sdk, '--show-sdk-path')
        directory = framework/entry['LibraryIdentifier']
        for arch in entry['SupportedArchitectures']:
            target = arch+'-apple-ios17.0'+('-simulator' if simulator else '')
            library = root/(target+'.dylib')
            output('xcrun', '--sdk', sdk, 'clang++', '-std=c++17', '-fno-objc-arc',
                   '-fobjc-exceptions', '-target', target, '-isysroot', sysroot,
                   '-I', IOS/'tests/runtime_fixture', '-include', api,
                   '-Wno-incomplete-implementation', '-dynamiclib', model, runtime/'CRunEncrypter.mm',
                   '-framework', 'Foundation', '-F', directory, '-framework', 'OFEEncryption',
                   '-o', library)
            imports = output('xcrun', 'nm', '-u', library)
            for symbol in ('Encryption_DeriveKeyAndIv', 'Encryption_EncryptReader', 'Encryption_DecryptReader'):
                if '_'+symbol not in imports:
                    raise ValueError('Missing reference to '+symbol)
            if '@rpath/OFEEncryption.framework/OFEEncryption' not in output('xcrun', 'otool', '-L', library):
                raise ValueError('Wrong framework install name')
            targets.add((sdk, arch))
            print('Compiled and linked:', target)
    if targets != {('iphoneos', 'arm64'), ('iphonesimulator', 'arm64'), ('iphonesimulator', 'x86_64')}:
        raise ValueError('Missing Apple target')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as directory:
        compile_export(Path(sys.argv[1]), Path(directory))
