#!/usr/bin/env python3
"""Build a local arm64 test against an existing Fusion export and run it offscreen."""
import argparse
import os
from pathlib import Path
import secrets
import subprocess
import tempfile
from zipfile import ZipFile, ZIP_DEFLATED

HERE = Path(__file__).resolve().parent
ANDROID = HERE.parents[1]
EXT = ANDROID.parent


def run(*args):
    subprocess.run([str(arg) for arg in args], check=True)


def build(args, work):
    app = args.app
    classes = app / "build/intermediates/javac/debug/compileDebugJavaWithJavac/classes"
    abi = app / "src/main/jniLibs/arm64-v8a"
    sdk = Path(os.environ["ANDROID_HOME"])
    java = Path(os.environ["JAVA_HOME"]) / "bin"
    android = sdk / "platforms/android-36/android.jar"
    d8 = sdk / "build-tools/36.1.0/lib/d8.jar"
    llvm, = (args.ndk / "toolchains/llvm/prebuilt").glob("*/bin/clang++" + (".exe" if os.name == "nt" else ""))
    shared = llvm.parents[1] / "sysroot/usr/lib/aarch64-linux-android/libc++_shared.so"

    # Leave the game's activities, assets, extension classes and private
    # runtime binaries out of the repository and the output directory.
    output = work / "classes"
    output.mkdir()
    runtime = work / "MMFRuntime.java"
    runtime.write_text("""package Runtime;
public class MMFRuntime extends android.content.ContextWrapper {
    public static MMFRuntime inst = new MMFRuntime();
    public boolean texPremultiply;
    public MMFRuntime() { super(null); }
}
""", encoding="utf-8")
    surface = work / "SurfaceView.java"
    surface.write_text("package Runtime; public class SurfaceView { public static int ES = 3; }\n",
                       encoding="utf-8")
    run(java / "javac", "--release", "8", "-encoding", "UTF-8", "-Xlint:-options",
        "-classpath", os.pathsep.join(map(str, [android, classes])), "-d", output,
        runtime, surface, ANDROID / "app/src/main/java/_DeLib/NeoStrTexture.java", HERE / "Probe.java")
    archive = work / "inputs.jar"
    with ZipFile(archive, "w", ZIP_DEFLATED) as jar:
        for f in output.rglob("*.class"):
            jar.write(f, f.relative_to(output).as_posix())
        for group in ["OpenGL/*", "Banks/CImage*", "Runtime/Native*", "Runtime/Log*"]:
            for f in classes.glob(group + ".class"):
                jar.write(f, f.relative_to(classes).as_posix())
    run(java / "java", "-cp", d8, "com.android.tools.r8.D8", "--lib", android,
        "--min-api", "29", "--output", work, archive)
    probe = work / "probe.jar"
    with ZipFile(probe, "w", ZIP_DEFLATED) as jar:
        jar.write(work / "classes.dex", "classes.dex")
        for shader in (app / "src/main/res/raw").iterdir():
            if shader.suffix in {".vsh", ".fsh"}:
                jar.write(shader, "shaders/" + shader.stem)

    lib = work / "libprobe.so"
    run(llvm, "--target=aarch64-linux-android21", "-std=c++23", "-fPIC", "-O2", "-fvisibility=hidden",
        "-shared", "-Wl,--no-undefined,-z,max-page-size=16384", "-s",
        "-I", EXT / "_DeLib", "-I", EXT / "_3rdLib", "-I", args.boost, "-I", args.hb_source / "src",
        HERE / "Render.cpp", EXT / "_DeLib/NeoStrGLES3.cpp", args.hb_build / "libharfbuzz-gpu.a",
        args.hb_build / "libharfbuzz.a", "-lGLESv3", "-lm", "-o", lib)
    return [probe, lib, shared, abi / "libRuntimeNative.so", abi / "libESxRenderer.so", abi / "libgdx.so"]


def test(args, files):
    adb = [Path(os.environ["ANDROID_HOME"]) / "platform-tools/adb", "-s", args.serial]
    remote = "/data/local/tmp/neostr-" + secrets.token_hex(8)
    images = ["pixel-true.png", "pixel-false.png"]
    run(*adb, "shell", "mkdir", remote)
    try:
        run(*adb, "push", *files, remote + "/")
        run(*adb, "shell", "chmod", "444", remote + "/probe.jar")
        for mode in ["true", "false"]:
            run(*adb, "shell", f"cd {remote} && LD_LIBRARY_PATH={remote} TMPDIR={remote} "
                f"CLASSPATH={remote}/probe.jar app_process /system/bin Probe {mode}")
        args.output.mkdir(parents=True, exist_ok=True)
        for name in images:
            run(*adb, "pull", remote + "/" + name, args.output / name)
        if (args.output / images[0]).read_bytes() != (args.output / images[1]).read_bytes():
            raise RuntimeError("Premultiplied and straight screenshots differ. Inspect the two PNG files.")
        print("PASS. Both alpha modes produced identical previews.")
    finally:
        names = [f.name for f in files] + images
        run(*adb, "shell", "rm", "-f", *(remote + "/" + name for name in names))
        run(*adb, "shell", "rmdir", remote)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--app", type=Path, required=True, help="Built export's app directory")
    parser.add_argument("--serial", required=True, help="Target from adb devices")
    parser.add_argument("--ndk", type=Path, required=True)
    parser.add_argument("--hb-source", type=Path, required=True)
    parser.add_argument("--hb-build", type=Path, required=True)
    parser.add_argument("--boost", type=Path, default=EXT / "_3rdLib/Boost")
    parser.add_argument("--output", type=Path, required=True)
    options = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="neostr-") as temp:
        test(options, build(options, Path(temp)))
