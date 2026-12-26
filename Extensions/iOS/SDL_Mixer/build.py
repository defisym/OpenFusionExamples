"""Build the two iOS arm64 slices with the same pinned audio inputs as Android."""
from pathlib import Path
import argparse
from concurrent.futures import ThreadPoolExecutor
import shutil
import subprocess
import sys

port = Path(__file__).resolve().parent
sys.path.insert(0, str(port.parents[1]/'SDL_Mixer/Android'))
import build_android
sys.path.insert(0, str(port.parents[1]/'_Script'))
from AndroidNative import copy_audio_licenses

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
        stage = build/'codecs-sdk'
        platform = ['-DCMAKE_SYSTEM_NAME=iOS','-DCMAKE_OSX_SYSROOT='+sdk,
                    '-DCMAKE_OSX_ARCHITECTURES=arm64','-DCMAKE_OSX_DEPLOYMENT_TARGET=17.0']
        # Static codecs need only headers. The framework links one copy of SDL.
        shutil.copytree(src['SDL2']/'include',stage/'include/SDL2',dirs_exist_ok=True)
        run(*build_android.audio_codecs_command('cmake',src,build,stage),'-G','Ninja',*platform)
        run('cmake','--build',build/'codecs-build','--parallel','3')
        run('cmake','--install',build/'codecs-build')
        run('cmake','-G','Xcode','-S',port,'-B',build,*platform,'-DCMAKE_POLICY_VERSION_MINIMUM=3.5',
            '-DOFE_AUDIOCODECS_ROOT='+str(stage),'-DOFE_AUDIOCODECS_SOURCE='+str(src['AudioCodecs']),
            '-DCMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED=NO',
            '-DOFE_SDL_SOURCE='+str(src['SDL2']),'-DOFE_MIXERX_SOURCE='+str(src['MixerX']),
            '-DOFE_SOUNDTOUCH_SOURCE='+str(src['SoundTouch']))
        run('cmake','--build',build,'--config','Release','--target','OFEMixer','--parallel','4',
            '--','-sdk',sdk,'ARCHS=arm64','CODE_SIGNING_ALLOWED=NO')
        framework = next(p for p in build.rglob('OFEMixer.framework') if (p/'OFEMixer').is_file())
        if not (framework/'Headers/OFEMixer.h').is_file():
            raise RuntimeError('Missing public OFEMixer header')
        run('xcrun','otool','-L',framework/'OFEMixer')
        run('xcrun','lipo',framework/'OFEMixer','-verify_arch','arm64')
        link_map = (build/'OFEMixer.map').read_bytes()
        for codec in ('opusfile','opus','wavpack','modplug','xmp','gme','EDMIDI','fluidlite'):
            archive = stage/'lib'/f'lib{codec}.a'
            if str(archive).encode() not in link_map:
                raise RuntimeError(f'{sdk}: no objects linked from {archive}')
            print(sdk, 'linked', archive)
        return framework

    with ThreadPoolExecutor(max_workers=2) as pool:
        device, simulator = pool.map(build_slice, ('iphoneos','iphonesimulator'))
    frameworks = ['-framework',device,'-framework',simulator]
    run('xcodebuild','-create-xcframework',*frameworks,'-output',args.output/'OFEMixer.xcframework')
    copy_audio_licenses(src,args.output/'Licenses')

if __name__ == '__main__':
    main()
