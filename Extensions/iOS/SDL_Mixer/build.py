"""Build the two iOS arm64 slices with the same pinned audio inputs as Android."""
from pathlib import Path
import argparse
from concurrent.futures import ThreadPoolExecutor
import subprocess
import sys

port = Path(__file__).resolve().parent
sys.path.insert(0, str(port.parents[1]/'SDL_Mixer/Android'))
import build_android

def run(*command):
    print('+', *command, flush=True)
    subprocess.run(list(map(str, command)), check=True)

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('work', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    src = build_android.prepare(args.work/'sources')
    def build_slice(sdk):
        build = args.work/sdk
        run('cmake','-G','Xcode','-S',port,'-B',build,'-DCMAKE_SYSTEM_NAME=iOS',
            '-DCMAKE_OSX_SYSROOT='+sdk,'-DCMAKE_OSX_ARCHITECTURES=arm64',
            '-DCMAKE_OSX_DEPLOYMENT_TARGET=17.0','-DCMAKE_POLICY_VERSION_MINIMUM=3.5',
            '-DCMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED=NO',
            '-DOFE_SDL_SOURCE='+str(src['SDL2']),'-DOFE_MIXERX_SOURCE='+str(src['MixerX']),
            '-DOFE_SOUNDTOUCH_SOURCE='+str(src['SoundTouch']))
        run('cmake','--build',build,'--config','Release','--target','OFEMixer','--parallel','4',
            '--','-sdk',sdk,'ARCHS=arm64','CODE_SIGNING_ALLOWED=NO')
        framework = next(p for p in build.rglob('OFEMixer.framework') if (p/'OFEMixer').is_file())
        if not (framework/'Headers/OFEMixer.h').is_file():
            raise RuntimeError('Missing public OFEMixer header')
        run('xcrun','otool','-L',framework/'OFEMixer')
        run('xcrun','lipo','-verify_arch','arm64',framework/'OFEMixer')
        return framework

    with ThreadPoolExecutor(max_workers=2) as pool:
        device, simulator = pool.map(build_slice, ('iphoneos','iphonesimulator'))
    frameworks = ['-framework',device,'-framework',simulator]
    run('xcodebuild','-create-xcframework',*frameworks,'-output',args.output/'OFEMixer.xcframework')

if __name__ == '__main__':
    main()
