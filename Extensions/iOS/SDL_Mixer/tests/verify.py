"""Compile the packaged adapter and link both arm64 framework pairs."""
from pathlib import Path
import json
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
    paths = []
    for name in ('OFEMixer','OFEEncryption'):
        folder = work/'Frameworks'/(name+'.xcframework')
        slices = plistlib.loads((folder/'Info.plist').read_bytes())['AvailableLibraries']
        entry = next(s for s in slices if ('SupportedPlatformVariant' in s) == (sdk=='iphonesimulator'))
        paths.append(str(folder/entry['LibraryIdentifier']))
        clang += ['-F',paths[-1]]
    compiled = work/(sdk+'.o')
    subprocess.run(clang+['-I',ext/'iOS/tests/runtime_fixture','-include',Path(__file__).with_name('AdapterFixture.h'),
        '-c',work/'Classes/Extensions/CRunSDL_Mixer.mm','-o',compiled],check=True)
    # Only Fusion symbols are provided by a private exporter. Link the public
    # framework boundary independently, without allowing unresolved imports.
    probe = work/'probe.mm'
    probe.write_text('''#import <OFEMixer/OFEMixer.h>
#import <OFEEncryption/CAPI.h>
int main(int argc, char **argv) {
  @autoreleasepool {
    OFEMixer* mixer = [OFEMixer new];
    if (!mixer) return 1;
    for (int i=1; i<argc; ++i) {
        NSString *path = [NSString stringWithUTF8String:argv[i]];
        [mixer action:0 channel:0 exclusive:YES first:1 second:-1 text:path path:path];
        [NSThread sleepForTimeInterval:0.5];
        [mixer update];
        double position = [mixer number:2 channel:0 exclusive:YES name:nil];
        NSLog(@"%@ position %f", path, position);
        if (![mixer condition:0 channel:0 exclusive:YES name:nil] || !(position > 0)) return 2;
    }
    [mixer release];
    uint8_t key[16], iv[16];
    Encryption_DeriveKeyAndIv(nullptr,0,key,iv);
    return 0;
  }
}
''')
    subprocess.run(clang+[probe,'-framework','Foundation','-framework','OFEMixer',
        '-framework','OFEEncryption','-o',work/(sdk+'-probe')],check=True)
    print('Verified packaged adapter and framework link:',sdk)

# Run the packaged simulator binary with SDL dummy audio, without a signed app.
from imageio_ffmpeg import get_ffmpeg_exe
tones = []
for suffix, encoder in [('opus','libopus'),('wv','wavpack')]:
    tone = work/('tone.'+suffix)
    subprocess.run([get_ffmpeg_exe(),'-v','error','-y','-f','lavfi','-i',
                    'sine=frequency=440:duration=3','-c:a',encoder,tone],check=True)
    tones.append(tone)
simctl = ['xcrun','simctl']
devices = json.loads(subprocess.check_output(simctl+['list','devices','available','-j']))['devices']
phone = next(d for runtime in sorted(devices,reverse=True) if '.iOS-' in runtime
             for d in devices[runtime] if d['name'].startswith('iPhone'))
udid = phone['udid']
subprocess.run(simctl+['bootstatus',udid,'-b'],check=True,timeout=300)
try:
    env = dict(os.environ, SIMCTL_CHILD_SDL_AUDIODRIVER='dummy',
               SIMCTL_CHILD_DYLD_FRAMEWORK_PATH=os.pathsep.join(paths))
    subprocess.run(simctl+['spawn',udid,work/'iphonesimulator-probe',*tones],
                   check=True,env=env,timeout=60)
finally:
    if phone['state']=='Shutdown':
        subprocess.run(simctl+['shutdown',udid],check=True)
