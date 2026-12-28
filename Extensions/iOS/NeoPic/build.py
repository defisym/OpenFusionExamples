"""Build the SDK-independent NeoPic archive on hosted macOS."""
import argparse
from pathlib import Path
import shutil
import subprocess

HERE = Path(__file__).resolve().parent
EXT = HERE.parents[1]
SRC = EXT / "_DeLib/NeoPic"


def run(*cmd):
    subprocess.run([str(x) for x in cmd], check=True)


def build(work, output):
    output.mkdir(parents=True, exist_ok=True)
    if not (EXT / "_3rdLib/nlohmann/single_include/nlohmann/json.hpp").is_file():
        run("git", "-C", EXT.parent, "submodule", "update", "--init", "--", "Extensions/_3rdLib/nlohmann")
    slices = {}
    for sdk, arch in [("iphoneos", "arm64"), ("iphonesimulator", "arm64"), ("iphonesimulator", "x86_64")]:
        folder = work / (sdk + "-" + arch)
        folder.mkdir(parents=True, exist_ok=True)
        root = subprocess.check_output(["xcrun", "--sdk", sdk, "--show-sdk-path"], text=True).strip()
        triple = arch + "-apple-ios17.0" + ("-simulator" if sdk == "iphonesimulator" else "")
        flags = ["xcrun", "--sdk", sdk, "clang++", "-isysroot", root, "-target", triple,
                 "-std=c++20", "-O2", "-DOFE_RASTER_ENABLE_SIMD=1", "-fexceptions", "-fvisibility=hidden", "-I", SRC,
                 "-I", EXT / "_DeLib", "-I", EXT / "_3rdLib"]
        objects = []
        for unit in [SRC / "NeoPicRuntime.cpp", SRC / "NeoPicAssets.cpp", SRC / "NeoPicRaster.cpp",
                     EXT / "_DeLib/Graphics/Raster.cpp", HERE / "OFENeoPic.mm"]:
            obj = folder / (unit.stem + ".o")
            run(*flags, *(["-fobjc-arc", "-fobjc-exceptions"] if unit.suffix == ".mm" else []),
                "-c", unit, "-o", obj)
            objects.append(obj)
        archive = folder / "libNeoPic.a"
        run("xcrun", "libtool", "-static", "-o", archive, *objects)
        symbols = subprocess.check_output(["xcrun", "nm", "-u", archive], text=True)
        if not all("_Encryption_" + name in symbols for name in ("DecryptBuffer", "DeriveKeyAndIv")):
            raise ValueError("Missing shared OFEEncryption imports")
        slices[sdk, arch] = archive
    shutil.copyfile(slices["iphoneos", "arm64"], output / "libNeoPic_iphoneos.a")
    run("xcrun", "lipo", "-create", slices["iphonesimulator", "arm64"],
        slices["iphonesimulator", "x86_64"], "-output", output / "libNeoPic_iphonesimulator.a")
    shutil.copyfile(HERE / "Runtime/OFENeoPic.h", output / "OFENeoPic.h")
    shutil.copyfile(EXT / "_3rdLib/nlohmann/LICENSE.MIT", output / "nlohmann-LICENSE.txt")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    options = parser.parse_args()
    build(options.work.resolve(), options.output.resolve())
