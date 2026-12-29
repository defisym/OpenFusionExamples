"""NeoPic Run_Only publisher. Native builds are separate from Fusion Gradle exports."""
import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

import NativeArtifacts
import AndroidNative
import FiniNativeTools
import PackageExtension

EXT = Path(__file__).resolve().parents[1]
ANDROID = EXT / "Android_Gradle"
PROJECT = ANDROID / "cmake/NeoPic"
CONFIG = json.loads((PROJECT / "toolchain.json").read_text())
PACKAGE = EXT / "NeoPic/ToInstall/Files/Data/Runtime/Android/NeoPic.zip"


sys.path.insert(0, str(ANDROID / "cmake/Encryption"))
import android_runtime
import prebuilt

sys.path.insert(0, str(EXT / "iOS/Tools"))
import apple_artifacts

FILES = EXT / "NeoPic/ToInstall/Files"
IOS = EXT / "iOS/NeoPic"


def runtime(opts, tools):
    if opts.release and not opts.encryption:
        current = NativeArtifacts.resolve("encryption-android", opts.cache) / "OFEEncryption.zip"
        installed = opts.fusion / "Data/Runtime/Android" if opts.fusion else None
        return prebuilt.distribution(current, installed, CONFIG["abis"], "NeoPic", opts.build / "shared")
    package = opts.encryption or (opts.fusion and opts.fusion / "Data/Runtime/Android/OFEEncryption.zip")
    if opts.encryption or (package and package.is_file()):
        if not package.is_file():
            raise FileNotFoundError(package)
        return package.resolve()
    # A clean checkout uses the same pinned build and redistribution notices as Fini.
    work = EXT.parent / "work/mobile-encryption"
    openssl = work / "openssl/android"
    ndk = tools["ndk"]
    run([sys.executable, EXT / "_Script/Encryption/prepare_openssl.py", "--platform", "android",
         "--ndk", ndk, "--abis", *CONFIG["abis"], "--api", CONFIG["native_api"],
         "--output", openssl, "--work", work / "openssl-build"])
    license_path = next(openssl / name for name in ("LICENSE.txt", "LICENSE", "LICENSE.md")
                        if (openssl / name).is_file())
    licenses = {"licenses/OpenSSL.txt": license_path.read_bytes(),
                "licenses/NDK-NOTICE.txt": (ndk / "NOTICE").read_bytes()}
    if (ndk / "NOTICE.toolchain").is_file():
        licenses["licenses/NDK-TOOLCHAIN-NOTICE.txt"] = (ndk / "NOTICE.toolchain").read_bytes()
    stages = android_runtime.build(CONFIG["abis"], work / "android", openssl, ndk,
                                   tools["cmake"], tools["ninja"], CONFIG["native_api"], run)
    return android_runtime.publish(stages, licenses)


def run(cmd):
    subprocess.run([str(part) for part in cmd], check=True)


def publish(opts):
    if opts.fusion and not (opts.fusion / "Data/Runtime/Android").is_dir():
        raise ValueError("Missing Fusion Android runtime")
    tools = FiniNativeTools.prepare(EXT.parent, CONFIG, run, sdk=opts.sdk, ndk=opts.ndk,
                                    cmake=opts.cmake, ninja=opts.ninja, install=False)
    ndk, cmake = tools["ndk"], tools["cmake"]
    llvm = next((ndk / "toolchains/llvm/prebuilt").glob("*/bin"))
    readelf = next(llvm.glob("llvm-readelf*"))
    shared = runtime(opts, tools)
    project = opts.build.resolve() / "common" / hashlib.sha256(shared.read_bytes()).hexdigest()
    (project / "app").mkdir(parents=True, exist_ok=True)
    android_runtime.install_once(shared, project)
    builds = {}
    for abi in CONFIG["abis"]:
        encryption = project / "app/src/main/jniLibs" / abi / "libofe_encryption.so"
        android_runtime.validate_elf(encryption, abi)
        build = opts.build.resolve() / abi
        print("NeoPic Android", abi, "API", CONFIG["native_api"], "NDK", ndk, flush=True)
        run([cmake, "-S", PROJECT, "-B", build, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
             "-DCMAKE_MAKE_PROGRAM=" + str(tools["ninja"]),
             "-DCMAKE_TOOLCHAIN_FILE=" + str(ndk / "build/cmake/android.toolchain.cmake"),
             "-DANDROID_ABI=" + abi, "-DANDROID_PLATFORM=android-" + str(CONFIG["native_api"]),
             "-DANDROID_STL=c++_shared", "-DOFE_ENCRYPTION_LIBRARY=" + str(encryption), "-DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON",
             "-DNEOPIC_JSON_ROOT=" + str(opts.json_root.resolve())])
        run([cmake, "--build", build, "--parallel", "3"])
        so = build / "libneopic.so"
        libs = AndroidNative.check_elf(so, readelf, AndroidNative.ABIS[abi][1])
        required = {"libofe_encryption.so", "libc++_shared.so", "libjnigraphics.so"}
        if not required.issubset(libs) or set(libs) - required - {"libc.so", "libm.so", "libdl.so", "liblog.so", "libandroid.so"}:
            raise ValueError(f"Unpackaged dependencies for {abi}: {libs}")
        builds[abi] = so
    with tempfile.TemporaryDirectory(dir=opts.build) as tmp:
        stage = Path(tmp)
        main = stage / "app/src/main"
        for filename in CONFIG["java"]:
            target = main / "java" / filename
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(ANDROID / "app/src/main/java" / filename, target)
        for abi, library in builds.items():
            target = main / "jniLibs" / abi / library.name
            target.parent.mkdir(parents=True, exist_ok=True)
            strip = next(llvm.glob("llvm-strip*"))
            run([strip, "--strip-unneeded", "-o", target, library])
            AndroidNative.check_elf(target, readelf, AndroidNative.ABIS[abi][1])
            symbols = subprocess.check_output([readelf, "--dyn-syms", "--wide", target], text=True)
            for entry in ("Encryption_DecryptBuffer", "Encryption_DeriveKeyAndIv"):
                if not any(" UND " in line and entry in line for line in symbols.splitlines()):
                    raise ValueError(f"Missing shared encryption import {entry} on {abi}")
            for name in ("open", "create", "close", "action", "eventStep", "coordinate", "imageHandle",
                         "capture", "snapshot", "preserveCaptures", "publishList", "publishImage", "publishBitmap", "releaseHandle", "bitmap", "effectImage", "clearEffectImage", "tick", "frame", "upload", "condition", "number", "text"):
                if "Java__1DeLib_NeoPicNative_" + name not in symbols:
                    raise ValueError(f"Missing NeoPic JNI export for {abi}: {name}")
        rules = stage / "app/libs/NeoPic-JNI-rules.jar"
        rules.parent.mkdir(parents=True)
        with zipfile.ZipFile(rules, "w") as jar:
            jar.writestr(zipfile.ZipInfo("META-INF/proguard/NeoPic.pro"), "-keep class Extensions.CRunNeoPic { *; }\n"
                         "-keep class _DeLib.FusionFrameCapture { *; }\n"
                         "-keepclassmembers class OpenGL.GLRenderer { public void readFrameToTexture(...); public void renderScaledRotatedImageWrapAndFlip(...); }\n"
                         "-keep class _DeLib.NeoPicNative { *; }\n-keep class _DeLib.NeoPicStorage { *; }\n")
        license_file = next((opts.json_root / "nlohmann").glob("LICENSE*"))
        shutil.copyfile(license_file, stage / "nlohmann-LICENSE.txt")
        hashes = {p.relative_to(stage).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest()
                  for p in stage.rglob("*") if p.is_file()}
        (stage / "NeoPic-manifest.json").write_text(json.dumps({
            "requires": ["OFEEncryption/1"], "abis": list(builds), "nativeAPI": CONFIG["native_api"], "sha256": hashes}, indent=2))
        # Preflight every destination before installing the common dependency.
        destinations = [opts.output]
        if opts.fusion:
            destinations.append(opts.fusion / "Data/Runtime/Android/NeoPic.zip")
        for destination in destinations:
            dependency = destination.with_name("OFEEncryption.zip")
            if dependency == destination:
                raise ValueError("Choose a separate NeoPic package destination")
            if dependency.is_file() and dependency != shared and (
                    android_runtime.runtime_files(dependency, CONFIG["abis"]) !=
                    android_runtime.runtime_files(shared, CONFIG["abis"])):
                raise RuntimeError("Conflicting OFEEncryption installation: " + str(dependency))
        if opts.android_project:
            android_runtime.install_once(shared, opts.android_project)
        for destination in destinations:
            dependency = destination.with_name("OFEEncryption.zip")
            if not dependency.exists():
                dependency.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(shared, dependency)
            PackageExtension.make_zip(stage, destination)
        print("NeoPic Android package:", opts.output)


def write_ios(native, output):
    payload = {}
    for sdk in ("iphoneos", "iphonesimulator"):
        name = f"libNeoPic_{sdk}.a"
        data = (native / name).read_bytes()
        if not data.startswith((b"!<arch>\n", bytes.fromhex("cafebabe"), bytes.fromhex("cafebabf"))):
            raise ValueError("Invalid NeoPic archive for " + sdk)
        payload[name] = data
    header = (native / "OFENeoPic.h").read_bytes().replace(b"\r\n", b"\n")
    if header != (IOS / "Runtime/OFENeoPic.h").read_bytes().replace(b"\r\n", b"\n"):
        raise ValueError("NeoPic Apple ABI header mismatch")
    for name in ("CRunNeoPic.h", "CRunNeoPic.m", "NeoPicAdapter.mm", "OFENeoPic.h"):
        payload["Classes/Extensions/" + name] = (IOS / "Runtime" / name).read_bytes()
    payload["Helpers/StringListRef.h"] = (IOS.parent / "Helpers/StringListRef.h").read_bytes()
    payload["configure_neopic_export.py"] = (IOS / "configure_export.py").read_bytes()
    payload["configure_encrypted.py"] = (EXT / "iOS/Tools/configure_runtime.py").read_bytes()
    payload["xcode_project.py"] = (EXT / "iOS/Tools/xcode_project.py").read_bytes()
    payload["NeoPic-nlohmann-LICENSE.txt"] = (native / "nlohmann-LICENSE.txt").read_bytes()
    PackageExtension.extension_codec().write_extension("NeoPic", payload, output)


def release(opts):
    # Resolve and verify native inputs before replacing any installed package.
    for subdir in ("Extensions/Unicode", "Data/Runtime/Unicode"):
        if not (FILES / subdir / "NeoPic.mfx").is_file():
            raise ValueError("Build both Windows targets before publishing")
    native = NativeArtifacts.resolve("neopic-ios", opts.cache)
    shared = NativeArtifacts.resolve("encryption-ios", opts.cache)
    framework = apple_artifacts.shared_archive(shared)
    with tempfile.TemporaryDirectory() as folder:
        extension = Path(folder) / "NeoPic.ext"
        write_ios(native, extension)
        publish(opts)
        for base in [FILES] + ([opts.fusion] if opts.fusion else []):
            directory = base / "Data/Runtime/iPhone"
            apple_artifacts.atomic_write(directory / "NeoPic.ext", extension.read_bytes())
        # Distribute the dynamic dependency once, outside the plugin .ext.
        apple_artifacts.atomic_write(FILES / "Data/Runtime/iPhone/OFEEncryption.xcframework.zip", framework)
        # Provide the post-export installer and integration notes with the release.
        # The Fusion runtime directories themselves only hold the platform packages.
        staged = Path(folder) / "Files"
        shutil.copytree(FILES, staged, ignore=shutil.ignore_patterns(".gitignore"))
        docs = staged / "Help/NeoPic"
        docs.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(ANDROID / "cmake/Encryption/android_runtime.py", docs / "android_runtime.py")
        shutil.copyfile(ANDROID / "NeoPic-JNI.md", docs / "NeoPic-JNI.md")
        shutil.copyfile(IOS / "README.md", docs / "NeoPic-iOS.md")
        archive = EXT / "NeoPic_Release.zip"
        PackageExtension.make_zip(staged, archive)
    print("NeoPic release:", archive)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--encryption", type=Path, help="Existing OFEEncryption.zip")
    parser.add_argument("--android-project", type=Path, help="Install the shared runtime in a Fusion export")
    parser.add_argument("--sdk", type=Path)
    parser.add_argument("--ndk", type=Path)
    parser.add_argument("--cmake")
    parser.add_argument("--ninja")
    parser.add_argument("--json-root", type=Path, default=EXT / "_3rdLib")
    parser.add_argument("--build", type=Path, default=EXT.parent / "work/neopic-android")
    parser.add_argument("--output", type=Path, default=PACKAGE)
    parser.add_argument("--fusion", type=Path)
    cache = Path(os.environ.get("LOCALAPPDATA", Path.home() / ".cache")) / "OFE/native-artifacts"
    parser.add_argument("--cache", type=Path, default=cache)
    parser.add_argument("--release", action="store_true", help="Resolve Apple components and build the full release")
    options = parser.parse_args()
    if options.json_root == EXT / "_3rdLib":
        import SourceDependencies
        SourceDependencies.prepare("NeoPic")
    if options.release:
        release(options)
    else:
        publish(options)
