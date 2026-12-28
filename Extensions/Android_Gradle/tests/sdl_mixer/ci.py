"""Exercise the production publishers without a private Fusion SDK."""
from pathlib import Path
import os
import subprocess
import sys
import shutil
import zipfile

ext = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ext/'_Script'))
import NativeArtifacts as artifacts

work = Path(os.environ['RUNNER_TEMP'])

def native(component):
    key = artifacts.fingerprint(component)
    name = artifacts.artifact_name(component,key)
    output = work/name
    if output.exists():
        artifacts.verify(output,component,key)
        return output
    found = artifacts.remote_artifact(name)
    if found:
        artifacts.run('gh','run','download',str(found['workflow_run']['id']),
                      '--repo',artifacts.CONFIG['repository'],'--name',name,'--dir',str(output))
    else:
        artifacts.build(component,output,key,artifacts.CONFIG['components'][component]['host'])
    artifacts.verify(output,component,key)
    return output

def android():
    os.environ['OFE_ENCRYPT_ROOT'] = str(native('mixer-crypto')/'openssl-sdk')
    ndk = Path(os.environ['ANDROID_HOME'])/'ndk/28.2.13676358'
    package = work/'SDL_Mixer.zip'
    subprocess.run([sys.executable,ext/'_Script/SDL_Mixer.py','--ndk',ndk,
                    '--cmake',shutil.which('cmake'),'--output',package],check=True)
    with zipfile.ZipFile(package) as z:
        java = 'app/src/main/java/Extensions/CRunSDL_Mixer.java'
        assert z.read(java) == (ext/'Android_Gradle'/java).read_bytes()
        assert not any(p.startswith('Sources/') or p.endswith('.tar.gz') for p in z.namelist())
        for abi in ['arm64-v8a','armeabi-v7a','x86','x86_64']:
            library = z.read('app/src/main/jniLibs/'+abi+'/libofe_sdl_mixer.so')
            for method in ('nCreate','nPlay','nAction','nNumber','nCondition','nUpdate','nDestroy'):
                assert ('Java__1DeLib_SDLMixer_'+method).encode() in library
    print('Verified four packaged JNI variants')

if __name__ == '__main__':
    if sys.argv[1] == 'android':
        android()
    elif sys.argv[1] == 'mixer-ios':
        folder = native('mixer-ios')
        with open(os.environ['GITHUB_OUTPUT'],'a') as output:
            print('name='+folder.name,file=output)
            print('path='+str(folder),file=output)
    else:
        raise ValueError(sys.argv[1])
