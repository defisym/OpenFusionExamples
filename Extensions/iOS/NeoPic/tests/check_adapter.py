"""Compile Fusion glue and optionally link the packaged runtime with Apple SDKs."""
import argparse
import io
from pathlib import Path
import plistlib
import re
import subprocess
import sys
import tempfile
import zipfile

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root.parents[1] / "_Script"))
import NeoPic


def unpack(directory, native):
    # Exercise the Windows publisher with the actual native archives.
    output = directory / "NeoPic.ext"
    NeoPic.write_ios(native / "neopic-ios", output)
    payload = NeoPic.PackageExtension.extension_codec().read_extension(output.read_bytes())
    for name, data in payload.items():
        dest = directory / name
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(data)
    shared = NeoPic.apple_artifacts.validate(native / "encryption-ios", "OFEEncryption")
    with zipfile.ZipFile(io.BytesIO(shared[1])) as archive:
        archive.extractall(directory)
    xc = directory / "OFEEncryption.xcframework"
    platforms = plistlib.loads((xc / "Info.plist").read_bytes())["AvailableLibraries"]
    return {lib.get("SupportedPlatformVariant", "device"): xc / lib["LibraryIdentifier"]
            for lib in platforms}


def check(tmp, native):
    runtime = root / "Runtime"
    if native:
        frameworks = unpack(tmp, native)
        runtime = tmp / "Classes/Extensions"
    headers = (runtime / "NeoPicAdapter.mm").read_text() + (runtime / "CRunNeoPic.h").read_text()
    for name in re.findall(r'#import "(C\w+\.h)"', headers):
        if name != "CRunNeoPic.h":
            (tmp / name).write_text('#import "FusionFixture.h"\n')
    if not native:
        host = tmp / "effect-test"
        subprocess.run(["xcrun", "--sdk", "macosx", "clang++", "-std=c++17", "-fno-objc-arc",
                        "-DNEOPIC_HOST_TEST", "-I", tmp, "-I", root / "tests", "-I", runtime,
                        runtime / "NeoPicAdapter.mm", root / "tests/FusionLink.mm",
                        root / "tests/EffectTest.mm", "-framework", "Foundation", "-o", host], check=True)
        subprocess.run([host], check=True)
    for sdk, arch in (("iphoneos", "arm64"), ("iphonesimulator", "arm64"), ("iphonesimulator", "x86_64")):
        target = f"{arch}-apple-ios17.0" + ("-simulator" if sdk == "iphonesimulator" else "")
        sysroot = subprocess.check_output(["xcrun", "--sdk", sdk, "--show-sdk-path"], text=True).strip()
        flags = ["xcrun", "--sdk", sdk, "clang++", "-isysroot", sysroot, "-target", target,
                 "-std=c++17", "-fno-objc-arc", "-I", tmp, "-I", root / "tests", runtime / "NeoPicAdapter.mm"]
        if not native:
            subprocess.run([*flags, "-fsyntax-only"], check=True)
            continue
        binary = tmp / target
        framework = frameworks["device" if sdk == "iphoneos" else "simulator"]
        subprocess.run([*flags, root / "tests/FusionLink.mm", tmp / f"libNeoPic_{sdk}.a",
                        "-Wl,-ObjC", "-lobjc", "-framework", "Foundation", "-framework", "CoreGraphics",
                        "-framework", "UIKit", "-F", framework, "-framework", "OFEEncryption",
                        "-Wl,-rpath,@executable_path/Frameworks", "-o", binary], check=True)
        linked = subprocess.check_output(["xcrun", "otool", "-L", binary], text=True)
        if linked.count("@rpath/OFEEncryption.framework/OFEEncryption") != 1:
            raise RuntimeError(f"Incorrect shared runtime linkage on {target}")
        print("Linked packaged NeoPic and OFEEncryption:", target, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, help="Root containing verified native component directories")
    with tempfile.TemporaryDirectory() as work:
        check(Path(work), parser.parse_args().native)
