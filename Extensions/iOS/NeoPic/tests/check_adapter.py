"""Check the actual Apple SDK with only Fusion declarations substituted."""
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
runtime = root / "Runtime"
with tempfile.TemporaryDirectory() as tmp:
    headers = (runtime / "NeoPicAdapter.mm").read_text() + (runtime / "CRunNeoPic.h").read_text()
    for name in re.findall(r'#import "(C\w+\.h)"', headers):
        if name != "CRunNeoPic.h":
            (Path(tmp) / name).write_text('#import "FusionFixture.h"\n')
    for sdk, triple in (("iphoneos", "arm64-apple-ios17.0"),
                        ("iphonesimulator", "arm64-apple-ios17.0-simulator")):
        sysroot = subprocess.check_output(["xcrun", "--sdk", sdk, "--show-sdk-path"], text=True).strip()
        subprocess.run(["xcrun", "--sdk", sdk, "clang++", "-isysroot", sysroot, "-target", triple,
                        "-std=c++17", "-fno-objc-arc", "-fsyntax-only", "-I", tmp, "-I", root / "tests",
                        runtime / "NeoPicAdapter.mm"], check=True)
