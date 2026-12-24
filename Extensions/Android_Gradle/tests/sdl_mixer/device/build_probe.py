#!/usr/bin/env python3
"""Build a standalone Android smoke APK against the real Java bridge and native libraries."""
import argparse
import os
from pathlib import Path
import subprocess
import zipfile
import shutil
import sys

parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--abi', choices=['arm64-v8a','x86_64'], default='x86_64')
parser.add_argument('--video-player', action='store_true', help='Launch the interactive FFmpeg viewer')
parser.add_argument('--android-jar',type=Path,required=True)
parser.add_argument('--build-tools',type=Path,required=True)
parser.add_argument('--sdl-source',type=Path,required=True)
parser.add_argument('--native-build',type=Path,required=True)
parser.add_argument('--ffmpeg-build',type=Path,required=True)
parser.add_argument('--ffmpeg-sdk',type=Path,required=True)
parser.add_argument('--ndk',type=Path,required=True)
parser.add_argument('--output',type=Path,required=True)
args=parser.parse_args()
repo=Path(__file__).resolve().parents[5]
java=repo/'Extensions/Android_Gradle/app/src/main/java'
root=args.output.resolve();root.mkdir(parents=True,exist_ok=True)
classes=root/'classes';classes.mkdir(exist_ok=True)
jdk=Path(os.environ['JAVA_HOME'])/'bin'
def run(command):
    print('+',' '.join(map(str,command)),flush=True);subprocess.run(list(map(str,command)),check=True)
manifest=root/'AndroidManifest.xml'
if args.video_player:
    application, launcher, label, target = 'ofe.ffmpegprobe', 'PlaybackActivity', 'FFMpeg ARM64 Test' if args.abi == 'arm64-v8a' else 'FFMpeg Test', 34
    provider = ''
else:
    application, launcher, label, target = 'ofe.sdlprobe', 'ProbeActivity', 'OFE SDL Mixer Probe', 23
    provider = '<provider android:name=".ProbeProvider" android:authorities="ofe.sdlprobe.files" android:exported="false"/>'
manifest.write_text(f'''<manifest xmlns:android="http://schemas.android.com/apk/res/android" package="{application}">
<uses-sdk android:minSdkVersion="21" android:targetSdkVersion="{target}"/>
<uses-permission android:name="android.permission.INTERNET"/>
<application android:label="{label}" android:debuggable="true" android:extractNativeLibs="true">
{provider}
<activity android:name="ofe.sdlprobe.{launcher}" android:exported="true"><intent-filter><action android:name="android.intent.action.MAIN"/><category android:name="android.intent.category.LAUNCHER"/></intent-filter></activity>
</application></manifest>''')
owned=[java/'_DeLib'/name for name in ['SDLMixer.java','SDLMixerStorage.java','FusionStorage.java','FusionInput.java', 'FusionFiles.java','FFMpegStorage.java','FFMpegPlayer.java','FFMpegTexture.java','SDLAudioRuntime.java','FileAccess.java', 'AndroidFiles.java', 'MediaSource.java','MediaCrypto.java']]
vendor=list((args.sdl_source/'android-project/app/src/main/java/org/libsdl/app').glob('*.java'))
sys.path.insert(0,str(Path(__file__).resolve().parents[2]))
from fusion_compile_fixture import FIXTURES
fusion=[]
for name in ['Application/CRunApp','RunLoop/CRun','Extensions/CExtStorage','OpenGL/ITexture','OpenGL/GLRenderer','Runtime/MMFRuntime']:
    path=root/'fusion-fixtures'/(name+'.java');path.parent.mkdir(parents=True,exist_ok=True)
    package,cls=name.split('/');path.write_text('package '+package+';\n'+FIXTURES[name]);fusion.append(path)
run([jdk/'javac','--release','8','-Xlint:-options','-cp',args.android_jar,'-d',classes,*owned,*vendor,*fusion,*[Path(__file__).with_name(name) for name in ['StorageProbe.java','FilesProbe.java','VideoProbe.java','ProbeProvider.java','ProbeActivity.java','PlaybackActivity.java']]])
jar=root/'classes.jar'
run([jdk/'jar','--create','--file',jar,'-C',classes,'.'])
dex=root/'dex';dex.mkdir(exist_ok=True)
run([args.build_tools/'d8','--min-api','21','--lib',args.android_jar,'--output',dex,jar])
base=root/'probe-base.apk'
run([args.build_tools/'aapt','package','-f','-M',manifest,'-I',args.android_jar,'-F',base])
fixtures=root/'assets';fixtures.mkdir(exist_ok=True)
if args.video_player:
    run(['ffmpeg','-v','error','-y','-f','lavfi','-i','testsrc2=size=640x360:rate=30:duration=10',
         '-f','lavfi','-i','sine=frequency=440:sample_rate=48000:duration=10',
         '-c:v','libx264','-pix_fmt','yuv420p','-profile:v','baseline','-c:a','aac','-shortest',fixtures/'video.mp4'])
else:
    wave=fixtures/'tone.wav'
    run(['ffmpeg','-v','error','-y','-f','lavfi','-i','sine=frequency=440:sample_rate=44100:duration=2','-ac','2',wave])
    for extension in ['mp3','ogg','flac','opus','wv']:run(['ffmpeg','-v','error','-y','-i',wave,fixtures/('tone.'+extension)])
    (fixtures/'mmf').mkdir(exist_ok=True);shutil.copy2(wave,fixtures/'mmf/extra.wav')
    video=fixtures/'video.mp4'
    run(['ffmpeg','-v','error','-y','-f','lavfi','-i','testsrc2=size=64x48:rate=10:duration=1.2','-f','lavfi','-i','sine=frequency=1000:sample_rate=48000:duration=1.2','-c:v','libx264','-pix_fmt','yuv420p','-profile:v','baseline','-c:a','aac','-shortest',video])
    run(['ffmpeg','-v','error','-y','-i',video,'-frames:v','1','-f','rawvideo','-pix_fmt','rgba',fixtures/'video.rgba'])
    material='1234567890abcdef'.encode('utf-16le')
    run(['openssl','enc','-aes-128-cbc','-K',material[:16].hex(),'-iv',material[16:].hex(),'-in',wave,'-out',fixtures/'tone.enc'])
host=next((args.ndk/'toolchains/llvm/prebuilt').iterdir())
triple = {'arm64-v8a':'aarch64-linux-android', 'x86_64':'x86_64-linux-android'}[args.abi]
libdir = 'lib/' + args.abi + '/'
with zipfile.ZipFile(base,'a',zipfile.ZIP_DEFLATED) as apk:
    apk.write(dex/'classes.dex','classes.dex')
    for name in ['SDL2','SDL2_mixer_ext','ofe_audio','ofe_sdl_mixer','ofe_crypto']:apk.write(args.native_build/'lib'/('lib'+name+'.so'),libdir+'lib'+name+'.so')
    apk.write(host/'sysroot/usr/lib'/triple/'libc++_shared.so',libdir+'libc++_shared.so')
    apk.write(args.ffmpeg_build/'libofe_ffmpeg.so',libdir+'libofe_ffmpeg.so')
    for component in ['avcodec','avformat','avutil','swscale','swresample','avfilter']:apk.write(args.ffmpeg_sdk/args.abi/'lib'/('lib'+component+'.so'),libdir+'lib'+component+'.so')
    for source in fixtures.rglob('*'):
        if source.is_file():apk.write(source,'assets/'+source.relative_to(fixtures).as_posix(),compress_type=zipfile.ZIP_STORED)
aligned=root/'probe-aligned.apk';run([args.build_tools/'zipalign','-f','4',base,aligned])
key=root/'probe.keystore'
if not key.exists():run([jdk/'keytool','-genkeypair','-keystore',key,'-storepass','android','-keypass','android','-alias','probe','-keyalg','RSA','-validity','3650','-dname','CN=OFE Android Test'])
output=root/(f'FFMpeg-{args.abi}.apk' if args.video_player else 'SDL-Mixer-Probe.apk')
run([args.build_tools/'apksigner','sign','--ks',key,'--ks-pass','pass:android','--key-pass','pass:android','--out',output,aligned])
print('Probe APK:',output)
