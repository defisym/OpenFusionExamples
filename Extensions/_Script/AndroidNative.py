"""Shared Android ABI checks and SDK/NDK discovery for native extension publishers."""
from pathlib import Path
import importlib.util
import re
import shutil
import subprocess

ABIS = {'arm64-v8a': ('aarch64-linux-android', 'AArch64'),
        'armeabi-v7a': ('arm-linux-androideabi', 'ARM'),
        'x86': ('i686-linux-android', 'Intel 80386'), 'x86_64': ('x86_64-linux-android', 'Advanced Micro Devices X86-64')}

def check_elf(path, readelf, machine):
    result = subprocess.run([str(readelf), '-h', '-l', '-d', str(path)], check=True, capture_output=True, text=True).stdout
    match = re.search(r'Machine:\s*(.*)', result)
    if not match or match.group(1).strip() != machine: raise ValueError(f'Wrong ABI: {path}')
    loads = [line.split()[-1] for line in result.splitlines() if line.strip().startswith('LOAD ')]
    # Android's 16 KB page-size requirement applies to 64-bit ABIs. NDK's 32-bit libc++ uses 4 KB.
    alignment = 16384 if machine in ('AArch64', 'Advanced Micro Devices X86-64') else 4096
    if not loads or any(int(value, 16) < alignment for value in loads): raise ValueError(f'Invalid ELF load alignment ({alignment} required): {path}')
    return re.findall(r'\(NEEDED\).*?\[(.*?)\]', result)

def native_tools():
    # Reuse FTW's established SDK discovery/installation behavior.
    spec=importlib.util.spec_from_file_location('ofe_ftw_tools',Path(__file__).with_name('FindTheWay.py'))
    module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
    return module.native_tools()


def audio_crypto_sdk(builds):
    roots = set()
    for build in builds.values():
        cache = (build / 'CMakeCache.txt').read_text()
        found = re.search(r'^OFE_ENCRYPT_ROOT:PATH=(.+)$', cache, re.M)
        if not found:
            raise ValueError(f'Missing shared OpenSSL SDK in {build}')
        roots.add(Path(found.group(1)))
    if len(roots) != 1:
        raise ValueError('All packaged ABIs must share the same OpenSSL SDK')
    return roots.pop()


def copy_audio_licenses(sources, destination):
    for name, source in sources.items():
        entries = source.rglob('*') if name == 'AudioCodecs' else source.iterdir()
        for license_file in entries:
            if license_file.is_file() and license_file.name.upper().startswith(('LICENSE', 'COPYING')):
                target = destination / name / license_file.relative_to(source)
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(license_file, target)


def copy_audio_sources(sources, source_cache, port, stage, builds):
    """Identical shared runtime sources/notices in either standalone extension ZIP."""
    import hashlib
    import json
    guide=port.parents[1]/'Android_Gradle/Media-JNI.md'
    if guide.is_file():shutil.copy2(guide,stage/'Android-Media.md')
    shutil.copytree(port/'cpp', stage/'Sources/SDL_Mixer/cpp')
    for name in ['build_android.py','build_crypto_sdk.py','dependencies.json','README.md']:
        target=stage/'Sources/SDL_Mixer'/name;target.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(port/name,target)
    # The original C++ implementation and the Windows dependency selection are
    # included once in each standalone export, alongside verified OpenSSL sources.
    extensions=port.parents[1]
    shared=stage/'Sources/_DeLib'
    shared.mkdir(parents=True,exist_ok=True)
    shutil.copy2(extensions/'_DeLib/PCMBuffer.h',shared/'PCMBuffer.h')
    shutil.copy2(extensions/'_3rdLib/Encrypt-build/EncryptVersion.cmake',stage/'Sources/SDL_Mixer/EncryptVersion.cmake')
    encryption=stage/'Sources/_DeLib/Encryption';encryption.mkdir(parents=True,exist_ok=True)
    for name in ['Core.h','KeyGen.h','CAPI.h','CAPI.cpp','CMakeLists.txt','README.md']:
        shutil.copy2(extensions/'_DeLib/Encryption'/name,encryption/name)
    for name in ['Encryption.h','Encryption.cpp','EncryptionStream.h','FileAccess.h','UnicodeConversion.h']:
        shutil.copy2(extensions/'_DeLib'/name,encryption.parent/name)
    sdk = audio_crypto_sdk(builds)
    metadata = json.loads((sdk/'manifest.json').read_text())
    archive=sdk/('openssl-'+metadata['version']+'.tar.gz')
    if hashlib.sha512(archive.read_bytes()).hexdigest()!=metadata['source_sha512']:raise ValueError('OpenSSL source hash mismatch')
    openssl=stage/'Sources/third_party/OpenSSL';openssl.mkdir(parents=True,exist_ok=True)
    for name in [archive.name,'manifest.json','LICENSE.txt','openssl-port-'+metadata['vcpkg_commit']+'.cmake']:
        shutil.copy2(sdk/name,openssl/name)
    for name,item in json.loads((port/'dependencies.json').read_text()).items():
        archive=source_cache/(name+'-'+item['revision']+'.tar.gz')
        if hashlib.sha256(archive.read_bytes()).hexdigest()!=item['sha256']:raise ValueError('Source archive hash mismatch: '+name)
        target=stage/'Sources/third_party'/archive.name;target.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(archive,target)
    copy_audio_licenses(sources, stage/'Sources/third_party')
