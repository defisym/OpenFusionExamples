"""Publish FFmpeg's Android JNI extension, using the FTW SDK/NDK discovery rules."""
from __future__ import annotations
import argparse
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import zipfile
import sys
sys.path.insert(0,str(Path(__file__).resolve().parent))
from AndroidNative import ABIS, check_elf, copy_audio_sources

EXTENSIONS = Path(__file__).resolve().parent.parent
ANDROID = EXTENSIONS / 'Android_Gradle'
PORT = EXTENSIONS / 'FFMpeg/Android'
JAVA = ANDROID / 'app/src/main/java'
SEEDS = ['Extensions/CRunFFMpeg.java', '_DeLib/FFMpegPlayer.java', '_DeLib/FFMpegTexture.java', '_DeLib/FFMpegSource.java', '_DeLib/FileAccess.java', '_DeLib/AndroidFiles.java', '_DeLib/MediaSource.java', '_DeLib/MediaCrypto.java', '_DeLib/SDLAudioRuntime.java', '_DeLib/FusionStorage.java', '_DeLib/FusionInput.java', '_DeLib/FusionFiles.java', '_DeLib/FFMpegStorage.java']
COMPONENTS = ('avformat', 'avcodec', 'avutil', 'swscale', 'swresample', 'avfilter')

def sdk_builder():
    spec = importlib.util.spec_from_file_location('ofe_ffmpeg_sdk', PORT/'build_sdk.py')
    builder = importlib.util.module_from_spec(spec); spec.loader.exec_module(builder)
    return builder


def ftw_tools():
    spec = importlib.util.spec_from_file_location('ofe_ftw_publisher', Path(__file__).with_name('FindTheWay.py'))
    module = importlib.util.module_from_spec(spec); spec.loader.exec_module(module)
    return module

def run(command):
    print('+', subprocess.list2cmdline(list(map(str,command))), flush=True)
    subprocess.run(list(map(str,command)), check=True)

def copy(source, destination):
    destination.parent.mkdir(parents=True, exist_ok=True); shutil.copy2(source, destination)


def package(sdk, ndk, cmake, output, abis, build_root, audio_sources, audio_cache, audio_builds, ninja=None):
    host = next((ndk/'toolchains/llvm/prebuilt').iterdir())
    suffix = '.exe' if os.name == 'nt' else ''
    readelf = host/'bin'/('llvm-readelf'+suffix)
    # SDKs must carry their source and license material alongside binary dependencies.
    manifest = sdk/'manifest.json'
    if not manifest.is_file(): raise FileNotFoundError('FFmpeg SDK manifest missing; use Android/build_sdk.py')
    metadata = json.loads(manifest.read_text())
    if not sdk_builder().sdk_matches(sdk, abis):
        raise ValueError('FFmpeg Android SDK does not match FFmpegVersion.cmake or requested ABIs; rebuild with Android/build_sdk.py')
    source = sdk/f"ffmpeg-n{metadata['version']}.tar.gz"
    if hashlib.sha256(source.read_bytes()).hexdigest() != metadata['source_sha256']:
        raise ValueError('FFmpeg corresponding source hash mismatch')
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='ffmpeg-package-', dir=output.parent) as temp:
        stage = Path(temp)/'stage'; stage.mkdir()
        for name in SEEDS: copy(JAVA/name, stage/'app/src/main/java'/name)
        vendor=audio_sources['SDL2']/'android-project/app/src/main/java/org/libsdl/app'
        for source_java in vendor.glob('*.java'):copy(source_java,stage/'app/src/main/java/org/libsdl/app'/source_java.name)
        copy_audio_sources(audio_sources,audio_cache,EXTENSIONS/'SDL_Mixer/Android',stage,audio_builds)
        copy(EXTENSIONS.parent/'LICENSE',stage/'Sources/SDL_Mixer/LICENSE')
        shutil.copytree(PORT/'cpp', stage/'Sources/FFMpeg/cpp')
        for name in ('FFMpeg.h', 'FFMpeg.cpp', 'FFMpegDefinition.h',
                     'FFMpegAdapter.h', 'FFMpegAdapter.cpp', 'FFMpegAdapterAndroid.h',
                     'FFMpegAdapterAndroid.cpp', 'PacketQueue.h', 'FFMpegAVIO.h', 'FFMpegPlayback.h',
                     'FFMpegMobileInput.h'):
            copy(EXTENSIONS/'_3rdLib'/name, stage/'Sources/_3rdLib'/name)
        for name in ('HoldHelper.h', 'ArithmeticTraits.h', 'ArithmeticUtilities.h',
                     'StringTraits.h', 'StringUtilities.h', 'StringConversion.h'):
            copy(EXTENSIONS/'_DeLib'/name, stage/'Sources/_DeLib'/name)
        for name in ('CopyAdapter.h', 'CopyAdapter.cpp', 'CopyAdapterAndroid.h', 'CopyAdapterAndroid.cpp'):
            copy(EXTENSIONS/'FFMpeg/CopyAdapter'/name, stage/'Sources/FFMpeg/CopyAdapter'/name)
        copy(PORT/'build_sdk.py', stage/'Sources/FFMpeg/build_sdk.py')
        (stage/'Sources/FFMpeg/FFmpegVersion.cmake').write_text(
            f"set(OFE_FFMPEG_VERSION \"{metadata['version']}\")\n"
            f"set(OFE_FFMPEG_SOURCE_SHA256 \"{metadata['source_sha256']}\")\n")
        # Use the repository's shared conversion dependency and build interface.
        module=stage/'Sources/cmake/DeLibHelpers.cmake'; module.parent.mkdir(parents=True,exist_ok=True)
        copy(ANDROID/'cmake/DeLibHelpers.cmake',module)
        ftw=ftw_tools(); ftw.source_archive()
        shutil.copytree(EXTENSIONS/'_3rdLib/iconv-android',stage/'Sources/_3rdLib/iconv-android')
        copy(PORT/'README.md', stage/'FFMpeg-JNI.md')
        copy(source, stage/'Sources/FFmpeg'/source.name)
        copy(manifest, stage/'Sources/FFmpeg/manifest.json')
        if not (sdk/'licenses/COPYING.LGPLv2.1').is_file(): raise FileNotFoundError('FFmpeg LGPL license missing')
        shutil.copytree(sdk/'licenses', stage/'Sources/FFmpeg/licenses')
        copy(EXTENSIONS.parent/'LICENSE', stage/'Sources/FFMpeg/LICENSE')
        for notice in ('NOTICE', 'NOTICE.toolchain'):
            copy(ndk/notice, stage/'Sources/Android-NDK'/notice)
        copy(ndk/'source.properties', stage/'Sources/Android-NDK/source.properties')
        rules = stage/'app/libs/FFMpeg-JNI-rules.jar'; rules.parent.mkdir(parents=True, exist_ok=True)
        with zipfile.ZipFile(rules, 'w', zipfile.ZIP_DEFLATED) as jar:
            jar.writestr('META-INF/proguard/FFMpeg.pro', '-keep class _DeLib.FFMpegPlayer { *; }\n-keep class _DeLib.FFMpegTexture { *; }\n-keep class org.libsdl.app.** { *; }\n-keep class _DeLib.SDLAudioRuntime { *; }\n-keep class _DeLib.MediaCrypto { *; }\n')
        for abi in abis:
            triple, machine = ABIS[abi]
            build = build_root/abi; lib = stage/'app/src/main/jniLibs'/abi
            command = [cmake, '-S', PORT/'cpp', '-B', build,
                '-DCMAKE_TOOLCHAIN_FILE='+str(ndk/'build/cmake/android.toolchain.cmake'),
                '-DANDROID_ABI='+abi, '-DANDROID_PLATFORM=android-21', '-DANDROID_STL=c++_shared',
                '-DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON', '-DOFE_FFMPEG_ROOT='+str(sdk), '-DOFE_AUDIO_ROOT='+str(audio_builds[abi]), '-DCMAKE_BUILD_TYPE=Release']
            if ninja: command += ['-G', 'Ninja', '-DCMAKE_MAKE_PROGRAM='+str(ninja)]
            run(command); run([cmake, '--build', build, '--parallel', '4'])
            copy(build/'libofe_ffmpeg.so', lib/'libofe_ffmpeg.so')
            for name in ['SDL2','SDL2_mixer_ext','ofe_audio','ofe_crypto']:copy(audio_builds[abi]/'lib'/('lib'+name+'.so'),lib/('lib'+name+'.so'))
            for component in COMPONENTS: copy(sdk/abi/'lib'/f'lib{component}.so', lib/f'lib{component}.so')
            copy(host/'sysroot/usr/lib'/triple/'libc++_shared.so', lib/'libc++_shared.so')
            for config in ('config.h', 'config.mak'): copy(sdk/abi/config, stage/'Sources/FFmpeg'/abi/config)
            system = {'libc.so','libm.so','libdl.so','liblog.so','libandroid.so','libmediandk.so','libz.so','libGLESv2.so','libOpenSLES.so','libGLESv1_CM.so','libEGL.so'}
            names = {p.name for p in lib.glob('*.so')}
            for binary in lib.glob('*.so'):
                run([host/'bin'/('llvm-strip'+suffix), '--strip-unneeded', binary])
                for dependency in check_elf(binary, readelf, machine):
                    if dependency not in system | names: raise ValueError(f'Unpackaged dependency {dependency}: {binary}')
        hashes = {str(p.relative_to(stage)).replace('\\','/'): hashlib.sha256(p.read_bytes()).hexdigest()
                  for p in sorted(stage.rglob('*')) if p.is_file()}
        (stage/'FFMpeg-package-manifest.json').write_text(json.dumps(hashes, indent=2)+'\n')
        archive = Path(temp)/'FFMpeg.zip'
        with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED) as zipped:
            for p in sorted(stage.rglob('*')):
                if p.is_file(): zipped.write(p, p.relative_to(stage))
        archive.replace(output)
    print('Published:', output)

if __name__ == '__main__':
    from NativeArtifacts import use_system_proxy
    use_system_proxy()
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--ffmpeg-sdk', type=Path, default=Path(os.environ.get('OFE_FFMPEG_ROOT', str(EXTENSIONS/'_3rdLib/FFmpeg-sdk-Android'))))
    parser.add_argument('--ndk', type=Path)
    parser.add_argument('--cmake', type=Path)
    parser.add_argument('--output', type=Path, default=EXTENSIONS/'FFMpeg/ToInstall/Files/Data/Runtime/Android/FFMpeg.zip')
    parser.add_argument('--audio-sources',type=Path,default=EXTENSIONS/'SDL_Mixer/Android/out/sources')
    parser.add_argument('--audio-build-root',type=Path,default=EXTENSIONS/'SDL_Mixer/Android/out/build')
    parser.add_argument('--build-root', type=Path, default=PORT/'out/jni')
    parser.add_argument('--abi', choices=list(ABIS), action='append', help='Subset for development; release packages need all four ABIs')
    parser.add_argument('--no-pause', action='store_true', help=argparse.SUPPRESS)
    parser.add_argument('--fetch-android-sdk', action='store_true', help='Resolve Windows publishing SDKs from GitHub Actions')
    parser.add_argument('--ios-only', action='store_true', help='Package the iOS Fusion runtime extension')
    parser.add_argument('--install-ios', action='store_true', help='Install the iOS extension into FusionRoot')
    parser.add_argument('--install-android', action='store_true', help='Install the Android extension into FusionRoot')
    args = parser.parse_args()
    if args.ios_only:
        from FFMpegIOS import publish
        publish(install=args.install_ios)
        sys.exit(0)
    android_destination = None
    if args.install_android:
        from FFMpegIOS import runtime_directory
        android_destination = runtime_directory('Android') / 'FFMpeg.zip'
    ninja = None
    if args.ndk and args.cmake: ndk, cmake = args.ndk, args.cmake
    else:
        ndk, cmake, ninja = ftw_tools().native_tools()
        ndk = args.ndk or ndk; cmake = args.cmake or cmake
    os.environ['OFE_CMAKE'] = str(cmake.resolve())
    sdk = args.ffmpeg_sdk.resolve()
    abis = args.abi or list(ABIS)
    if args.fetch_android_sdk:
        if abis != ['arm64-v8a']:
            parser.error('--fetch-android-sdk requires --abi arm64-v8a')
        # The CI artifact uses the repository's pinned Android source selection.
        os.environ['OFE_FFMPEG_PINNED_SOURCE'] = '1'
        crypto_spec = importlib.util.spec_from_file_location('ofe_crypto_sdk', EXTENSIONS/'SDL_Mixer/Android/build_crypto_sdk.py')
        crypto_builder = importlib.util.module_from_spec(crypto_spec)
        crypto_spec.loader.exec_module(crypto_builder)
        crypto = Path(os.environ.get('OFE_ENCRYPT_ROOT', str(EXTENSIONS/'_3rdLib/Encrypt-sdk-Android'))).resolve()
        media_matches = sdk_builder().sdk_matches(sdk, abis, require_tls=True)
        crypto_matches = crypto_builder.matches(crypto, abis)
        if not media_matches or not crypto_matches:
            from NativeArtifacts import resolve
            cache = Path(os.environ.get('LOCALAPPDATA', Path.home() / '.cache')) / 'OFE' / 'native-artifacts'
            native = resolve('ffmpeg-android', cache)
            if not media_matches:
                sdk = native/'ffmpeg-sdk'
            if not crypto_matches:
                crypto = native/'openssl-sdk'
        if not sdk_builder().sdk_matches(sdk, abis, require_tls=True) or not crypto_builder.matches(crypto, abis):
            raise ValueError('Android artifact does not match the pinned SDK configuration')
        os.environ['OFE_ENCRYPT_ROOT'] = str(crypto)
    elif not sdk_builder().sdk_matches(sdk, abis):
        command = [os.sys.executable, PORT/'build_sdk.py', '--ndk', ndk, '--output', sdk]
        for abi in abis:
            command += ['--abi', abi]
        run(command)
    audio_spec=importlib.util.spec_from_file_location('ofe_audio_builder',EXTENSIONS/'SDL_Mixer/Android/build_android.py')
    audio_builder=importlib.util.module_from_spec(audio_spec);audio_spec.loader.exec_module(audio_builder)
    audio_sources=audio_builder.prepare(args.audio_sources.resolve())
    audio_builds=audio_builder.build(audio_sources,args.audio_build_root.resolve(),cmake.resolve(),ndk.resolve(),args.abi or list(ABIS),ninja=ninja)
    package(sdk, ndk.resolve(), cmake.resolve(), args.output.resolve(), args.abi or list(ABIS), args.build_root.resolve(), audio_sources, args.audio_sources.resolve(), audio_builds, ninja)

    if android_destination is not None:
        from FFMpegIOS import copy_atomic
        copy_atomic(args.output, android_destination)
        print('Installed Android extension:', android_destination)
