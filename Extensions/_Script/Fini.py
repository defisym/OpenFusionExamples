#!/usr/bin/env python3
"""Windows RunOnly and standalone development builds for Fini."""
import argparse,hashlib,io,json,os,tempfile,zipfile,sys
from pathlib import Path
REPO=Path(__file__).resolve().parents[2]
EXT=REPO/'Extensions';JAVA=EXT/'Android_Gradle/app/src/main/java'
sys.path.insert(0,str(Path(__file__).resolve().parent))
import FiniNativeTools
TOOLCHAIN=json.loads((EXT/'Android_Gradle/cmake/Fini/toolchain.json').read_text())
sys.path.insert(0,str(EXT/'Android_Gradle/cmake/Encryption'))
sys.path.insert(0,str(EXT/'iOS/Tools'))
import android_runtime as encryption_runtime
import apple_artifacts
import FiniIOS
ABIS=encryption_runtime.ABIS
validate_elf=encryption_runtime.validate_elf
OWNED_JAVA=['_DeLib/FusionStorage.java','_DeLib/FileAccess.java','_DeLib/AndroidFiles.java','_DeLib/FusionInput.java','Extensions/CRunFini.java','_DeLib/FiniNative.java']
RULES='-keep class Extensions.CRunFini { *; }\n-keep class _DeLib.FiniNative { *; }\n'


def source_files():
    changed=['iOS/Files/FusionFiles.h','_DeLib/EventFiles.h','_DeLib/FileAccess.h','Fini/IniCore.h','Fini/IniStorage.h','Fini/Main.h','Fini/Localization.h','Fini/Runtime.cpp','Fini/Func.h','Fini/Main.cpp','Android_Gradle/app/src/main/cpp/Fini/CMakeLists.txt','Android_Gradle/Fini-JNI.md','Android_Gradle/tests/fini/ACE.csv','Android_Gradle/cmake/Fini/toolchain.json','iOS/Fini/build.py','_Script/Encryption/prepare_openssl.py','Android_Gradle/app/src/main/cpp/Encryption/CMakeLists.txt','iOS/Encryption/build.py','Android_Gradle/cmake/Encryption/android_runtime.py','_Script/Encryption/README.md','Android_Gradle/cmake/Encryption/README.md','iOS/Encryption/README.md','iOS/Tools/apple_artifacts.py',
        '_DeLib/FileSystem.h','_3rdLib/Base64.h','_3rdLib/simpleini/SimpleIni.h','_3rdLib/nlohmann/single_include/nlohmann/json.hpp',
        '_DeLib/PathUtilities.h','_DeLib/GeneralMacros.h','_DeLib/StringTraits.h','_DeLib/StrNum.h','_DeLib/StringUtilities.h','_DeLib/ArithmeticTraits.h','_DeLib/UnicodeConversion.h','_DeLib/Encryption/Core.h','_DeLib/Encryption/KeyGen.h','_DeLib/Encryption/CAPI.h','_DeLib/Encryption/CAPI.cpp',
        'Android_Gradle/cmake/Fini/CMakeLists.txt','Android_Gradle/app/src/main/cpp/Fini/FiniJNI.cpp',
        'iOS/Fini/Runtime/CRunFini.h','iOS/Fini/Runtime/CRunFini.mm','_Script/Fini.py','_Script/FiniRelease.py','_Script/AndroidNative.py','_Script/PackageExtension.py','_Script/NativeArtifacts.py','_Script/NativeArtifacts.json','_Script/SourceDependencies.py','_Script/SourceDependencies.targets','_Script/Fini.bat','_Script/FiniNativeTools.py','_Script/FiniIOS.py','iOS/Tools/make_ext.py','iOS/Tools/xcode_project.py']
    tests = [p for p in (EXT/"Fini/tests").glob("*") if p.suffix in (".cpp", ".h", ".py")]
    return tests+[EXT/p for p in changed]+[JAVA/p for p in OWNED_JAVA]+[p for p in (EXT/'Android_Gradle/tests/fini').glob('*') if p.is_file() and p.suffix in ('.py','.cpp','.java')]+[p for p in (EXT/'iOS/Fini').rglob('*') if p.is_file() and 'xcuserdata' not in p.parts and '__pycache__' not in p.parts and p.name not in ('Local.xcconfig','.gitignore') and not any(name in p.parts for name in ('Prebuilt','Runtime','Dependencies','SDK')) and p.suffix in ('.py','.md','.xcconfig','.pbxproj','.xcscheme','.xcworkspacedata')]

def header_licenses():
    header = (EXT/'_3rdLib/simpleini/SimpleIni.h').read_bytes()
    start = header.index(b'Copyright (c)', header.index(b'@section licence'))
    return {
        'licenses/SimpleIni.txt': header[start:header.index(b'*/', start)],
        'licenses/nlohmann-json.txt': (EXT/'_3rdLib/nlohmann/LICENSE.MIT').read_bytes(),
    }


def package(destination, abi_dirs, include_sources=True, *, runtime=None):
    payload = {f'app/src/main/java/{p}': (JAVA/p).read_bytes() for p in OWNED_JAVA}
    for abi, directory in abi_dirs.items():
        path = directory/'libfini.so'
        validate_elf(path, abi)
        payload[f'app/src/main/jniLibs/{abi}/libfini.so'] = path.read_bytes()
    if abi_dirs:
        if runtime is None:
            raise ValueError('Fini.zip requires a matching encryption runtime')
        payload.update(encryption_runtime.runtime_files(runtime, abi_dirs))
        payload.update(header_licenses())
    rules=io.BytesIO()
    with zipfile.ZipFile(rules,'w',zipfile.ZIP_DEFLATED) as z:z.writestr('META-INF/proguard/Fini.pro',RULES)
    payload['app/libs/Fini-JNI-rules.jar']=rules.getvalue()
    if include_sources:
        for path in source_files():
            # Keep only the C API in the optional client sources.
            if abi_dirs and (EXT/'_DeLib/Encryption') in path.parents and path.name!='CAPI.h':continue
            payload['source/'+path.relative_to(REPO).as_posix()]=path.read_bytes()
        # Owned code and third-party license material only, never the exporter SDK.
        for relative in ('LICENSE','LICENSE.md','LICENSE.txt'):
            if (REPO/relative).is_file():payload['source/'+relative]=(REPO/relative).read_bytes()
        for folder in ('_3rdLib/simpleini','_3rdLib/nlohmann'):
            for path in (EXT/folder).glob('*'):
                if path.is_file() and ('license' in path.name.lower() or path.name=='README'):
                    payload['source/Extensions/'+path.relative_to(EXT).as_posix()]=path.read_bytes()
    payload['Fini-manifest.json']=json.dumps({'extension':'Fini','bundled':['OFEEncryption/1'] if abi_dirs else [],'artifactKind':'runtime' if abi_dirs else 'source-review','abis':list(abi_dirs),'nativeAPI':26,'format':'Win32 assets; UTF-8 INI; AES-128-CBC legacy KeyGen',
        'sha256':{name:hashlib.sha256(data).hexdigest() for name,data in payload.items()}},indent=2).encode()
    destination.parent.mkdir(parents=True,exist_ok=True)
    fd,temporary=tempfile.mkstemp(prefix='Fini-',suffix='.zip',dir=destination.parent);os.close(fd)
    try:
        with zipfile.ZipFile(temporary,'w',zipfile.ZIP_DEFLATED) as z:
            for name,data in sorted(payload.items()):z.writestr(name,data)
        os.replace(temporary,destination)
    finally:
        if Path(temporary).exists():Path(temporary).unlink()


def prepare_apple(fusion=None):
    plugin=apple_artifacts.validate(EXT/'iOS/Fini/Prebuilt','Fini')
    common=apple_artifacts.validate(EXT/'iOS/Encryption/Prebuilt','OFEEncryption')
    if plugin and not common:raise ValueError('Fini Apple handoff requires the separately committed common encryption artifact')
    if not plugin and not common:
        print('Apple libraries not staged yet; build/push on Mac, then pull and rebuild on Windows.')
        return {}
    if fusion and not (fusion/'Data/Runtime/iPhone').is_dir():raise ValueError('Fusion iPhone runtime directory is missing; set FusionRoot to the installed Fusion directory')
    scratch=REPO/'work';scratch.mkdir(exist_ok=True)
    prepared=[]
    # Validate/generate every result before replacing any known-good output.
    with tempfile.TemporaryDirectory(prefix='fini-apple-package-',dir=scratch) as temp:
        temp=Path(temp)
        if common:
            path=EXT/'iOS/Encryption/ToInstall/OFEEncryption-iOS.zip'
            staged=temp/path.name;apple_artifacts.package(common,staged);prepared.append((path,staged.read_bytes()))
        if plugin:
            path=EXT/'Fini/ToInstall/Files/Data/Runtime/iPhone/Fini-iOS.zip'
            staged=temp/path.name
            apple_artifacts.package(plugin,staged,{'FiniConsumer.xcconfig':EXT/'iOS/Fini/Config/FiniConsumer.xcconfig','README.md':EXT/'iOS/Fini/README.md'})
            prepared.append((path,staged.read_bytes()))
            extension=path.with_name('Fini.ext');staged=temp/extension.name
            FiniIOS.write(plugin,staged);prepared.append((extension,staged.read_bytes()))
    outputs = dict(prepared)
    if fusion:
        for path, data in prepared:
            outputs[fusion / 'Data/Runtime/iPhone' / path.name] = data
    return outputs


def stage_development(outputs):
    # Subset and manual handoff builds must never replace the RunOnly archive.
    for path, data in outputs.items():
        apple_artifacts.atomic_write(path, data)


def sync_apple(fusion=None):
    outputs = prepare_apple(fusion)
    if outputs:
        stage_development(outputs)


def publish_android(abi_dirs, common_stages, licenses, fusion, project):
    destination = EXT / 'Fini/ToInstall/Files/Data/Runtime/Android/Fini.zip'
    with tempfile.TemporaryDirectory(prefix='fini-packages-') as temp:
        plugin = Path(temp) / destination.name
        runtime = encryption_runtime.publish(common_stages, licenses, Path(temp)/'OFEEncryption.zip',
                                             include_sources=False)
        package(plugin, abi_dirs, include_sources=False, runtime=runtime)
        outputs = {destination: plugin.read_bytes()}
        if fusion:
            outputs[fusion / 'Data/Runtime/Android/Fini.zip'] = outputs[destination]
        if project:
            encryption_runtime.install_once(runtime, project)

        stage_development(outputs)
    print('Published:', destination)


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--sdk',type=Path);p.add_argument('--ndk',type=Path);p.add_argument('--openssl',type=Path,help='Target OpenSSL prefixes: <root>/<ABI>/{include,lib/libcrypto.a}')
    p.add_argument('--android-project',type=Path,help='Stage the common runtime once in this exported Android project; does not alter its Gradle files')
    p.add_argument('--openssl-license',type=Path,help='OpenSSL distribution license if not stored under its prefix')
    p.add_argument('--cmake');p.add_argument('--ninja');p.add_argument('--abis',nargs='+',choices=ABIS,default=list(ABIS));p.add_argument('--fusion',type=Path)
    p.add_argument('--source-bundle',type=Path,help='Write a review source bundle; not an installable runtime')
    p.add_argument('--editor', type=Path)
    p.add_argument('--runtime', type=Path)
    p.add_argument('--run-only',action='store_true',help='Resolve all hosted components and publish the full release')
    p.add_argument('--ios-only',action='store_true',help='Stage a legacy precompiled adapter without modifying the release ZIP')
    p.add_argument('--prepare-only',action='store_true',help='Discover/prepare SDK, NDK, CMake and Ninja without compiling or packaging')
    p.add_argument('--no-install-tools',action='store_true',help='Only use installed Android tools')
    p.add_argument('--build',type=Path,default=REPO/'work/fini-android');a=p.parse_args()
    if not a.prepare_only:
        import SourceDependencies
        SourceDependencies.prepare('Fini')
    if a.source_bundle:
        package(a.source_bundle,{});print('Source review bundle:',a.source_bundle);return
    fusion=a.fusion or Path(os.environ.get('FusionRoot',r'C:\Steam\steamapps\common\Clickteam Fusion 2.5'))
    if a.fusion and not fusion.is_dir() and not a.prepare_only:
        raise ValueError('Missing Fusion installation: ' + str(fusion))
    if a.run_only:
        if list(a.abis) != list(ABIS) or a.ios_only or a.prepare_only:
            raise ValueError('RunOnly requires both platforms and all release ABIs')
        from FiniRelease import release
        if not a.editor or not a.runtime:
            raise ValueError('Use the Run_Only Unicode project target to build both MFX inputs')
        release(fusion, a.editor, a.runtime)
        return
    if not fusion.is_dir():fusion=None
    if a.ios_only:
        sync_apple(fusion)
        return
    sys.path.insert(0, str(EXT/'Android_Gradle/cmake/Fini'))
    from build import compile_native
    result = compile_native(a)
    if result is None:
        return
    abi_dirs, common_stages, licenses = result
    publish_android(abi_dirs, common_stages, licenses, fusion, a.android_project)


if __name__=='__main__':
    try:main()
    except (RuntimeError,OSError,ValueError) as e:raise SystemExit('Fini publish failed: '+str(e))
