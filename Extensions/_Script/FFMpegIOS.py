"""Package a validated FFmpeg Apple framework for the Fusion iOS exporter."""
from __future__ import annotations

import os
from pathlib import Path, PurePosixPath
import plistlib
import shutil
import tempfile
import zipfile

from PackageExtension import extension_codec
from NativeArtifacts import resolve

EXTENSIONS = Path(__file__).resolve().parent.parent
PORT = EXTENSIONS / "FFMpeg/iOS"
FRAMEWORK = "Frameworks/OFEVideo.xcframework/"


def contents(native: Path) -> dict[str, bytes]:
    runtime = PORT / "Fusion"
    adapter = {
        name: (runtime / name).read_bytes()
        for name in ("CRunFFMpeg.h", "CRunFFMpeg.mm")
    }
    adapter["FusionFiles.h"] = (EXTENSIONS / "iOS/Files/FusionFiles.h").read_bytes()
    adapter["FileSystem.h"] = (EXTENSIONS / "_DeLib/FileSystem.h").read_bytes()
    payload = {
        "Classes/Extensions/" + name: data for name, data in adapter.items()
    }
    # Fusion expects its conventional .h/.m pair. The implementation is registered
    # as an Objective-C++ source separately by the existing packager.
    payload["Classes/Extensions/CRunFFMpeg.m"] = b'#import "CRunFFMpeg.h"\n'
    # The export configurator works both with the generated source references and
    # with older exports that still require the adapter files to be copied in.
    payload.update({"OFEFFMpeg/" + name: data for name, data in adapter.items()})
    payload["OFEFFMpeg/install.rb"] = (runtime / "install.rb").read_bytes()
    with zipfile.ZipFile(native / "FFMpeg-iOS-Fusion.zip") as archive:
        prefix = "Fusion-iOS/OFEVideo.xcframework/"
        for item in archive.infolist():
            if item.is_dir() or not item.filename.startswith(prefix):
                continue
            path = PurePosixPath(item.filename[len(prefix):])
            if ".." in path.parts or path.is_absolute() or FRAMEWORK + str(path) in payload:
                raise ValueError(f"Invalid or duplicate XCFramework entry: {item.filename}")
            payload[FRAMEWORK + str(path)] = archive.read(item)

    slices = plistlib.loads(payload[FRAMEWORK + "Info.plist"])["AvailableLibraries"]
    variants = set()
    for entry in slices:
        variant = entry.get("SupportedPlatformVariant", "device")
        if (entry["SupportedPlatform"] != "ios" or entry["SupportedArchitectures"] != ["arm64"]
                or variant not in ("device", "simulator") or variant in variants):
            raise ValueError("Expected one iOS arm64 slice and one simulator arm64 slice")
        folder = FRAMEWORK + entry["LibraryIdentifier"] + "/" + entry["LibraryPath"] + "/"
        for name in ("OFEVideo", "Info.plist", "Headers/OFEVideoPlayer.h", "Modules/module.modulemap"):
            if not payload.get(folder + name):
                raise ValueError(f"Missing framework entry: {folder + name}")
        variants.add(variant)
    if variants != {"device", "simulator"}:
        raise ValueError("Missing iOS device or simulator slice")
    return payload


def copy_atomic(source: Path, destination: Path) -> None:
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=destination.parent, suffix=".partial", delete=False) as stream:
        temporary = Path(stream.name)
    try:
        shutil.copyfile(source, temporary)
        os.replace(temporary, destination)
    finally:
        temporary.unlink(missing_ok=True)


def runtime_directory(platform: str) -> Path:
    fusion = Path(os.environ.get("FusionRoot") or r"C:\Steam\steamapps\common\Clickteam Fusion 2.5")
    destination = fusion / "Data/Runtime" / platform
    if not destination.is_dir():
        raise FileNotFoundError(f"Fusion {platform} runtime directory is missing: {destination}")
    return destination


def publish(install: bool = False) -> None:
    cache = Path(os.environ.get("LOCALAPPDATA", Path.home() / ".cache")) / "OFE" / "native-artifacts"
    native = resolve("ffmpeg", cache)
    files = EXTENSIONS / "FFMpeg/ToInstall/Files"
    output = files / "Data/Runtime/iPhone/FFMpeg.ext"
    destination = runtime_directory("iPhone") if install else None
    print("Reading the verified iOS XCFramework and Fusion runtime files", flush=True)
    payload = contents(native)
    print(f"Generating and verifying {output.name} (this can take a minute)", flush=True)
    extension_codec().write_extension("FFMpeg", payload, output)
    if destination is not None:
        print(f"Installing {output.name} to {destination}", flush=True)
        copy_atomic(output, destination / output.name)
        print(f"Installed iOS extension: {destination / output.name}")
    print(f"Created and verified iOS extension: {output}")
