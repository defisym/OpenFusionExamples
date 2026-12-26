"""Compile the packaged adapter and link both arm64 framework pairs."""
from pathlib import Path
import os
import plistlib
import subprocess
import sys

ext = Path(__file__).resolve().parents[3]
sys.path.insert(0,str(ext/'_Script'))
sys.path.insert(0,str(ext/'Android_Gradle/tests/sdl_mixer'))
from ci import native
from SDL_MixerRelease import ios
from PackageExtension import extension_codec

work = Path(os.environ['RUNNER_TEMP'])/'fusion'
package = work/'SDL_Mixer.ext'
ios(native('mixer-ios'),native('encryption-ios'),package)
payload = extension_codec().read_extension(package.read_bytes())
for name, data in payload.items():
    path = work/name
    path.parent.mkdir(exist_ok=True,parents=True)
    path.write_bytes(data)
assert b'CRunSDL_Mixer.mm in Sources' in payload['project.txt']
subprocess.run(['ruby','-c',work/'OFEMixer/install.rb'],check=True)
for sdk in ('iphoneos','iphonesimulator'):
    target = 'arm64-apple-ios17.0' + ('-simulator' if sdk=='iphonesimulator' else '')
    clang = ['xcrun','--sdk',sdk,'clang++','-target',target,'-std=c++20','-fno-objc-arc']
    for name in ('OFEMixer','OFEEncryption'):
        folder = work/'Frameworks'/(name+'.xcframework')
        slices = plistlib.loads((folder/'Info.plist').read_bytes())['AvailableLibraries']
        entry = next(s for s in slices if ('SupportedPlatformVariant' in s) == (sdk=='iphonesimulator'))
        clang += ['-F',folder/entry['LibraryIdentifier']]
    compiled = work/(sdk+'.o')
    subprocess.run(clang+['-I',ext/'iOS/tests/runtime_fixture','-include',Path(__file__).with_name('AdapterFixture.h'),
        '-c',work/'Classes/Extensions/CRunSDL_Mixer.mm','-o',compiled],check=True)
    # Only Fusion symbols are provided by a private exporter. Link the public
    # framework boundary independently, without allowing unresolved imports.
    probe = work/'probe.mm'
    probe.write_text('''#import <OFEMixer/OFEMixer.h>
#import <OFEEncryption/CAPI.h>
int main() {
    OFEMixer* mixer = [OFEMixer new];
    [mixer update];
    [mixer release];
    uint8_t key[16], iv[16];
    return Encryption_DeriveKeyAndIv(nullptr,0,key,iv);
}
''')
    subprocess.run(clang+[probe,'-framework','Foundation','-framework','OFEMixer',
        '-framework','OFEEncryption','-o',work/(sdk+'-probe')],check=True)
    print('Verified packaged adapter and framework link:',sdk)

