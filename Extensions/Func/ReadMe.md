# ReadMe

Call Functions via Expression or Action

for more information, please check the [Help File](https://github.com/defisym/OpenFusionExamples/blob/master/Extensions/Func/ToInstall/Files/Help/Func/Func.md)

## Build and install

From a Visual Studio developer shell at the repository root, run

```bat
msbuild Extensions\Func\Func.vcxproj /p:Configuration="Run_Only Unicode" /p:Platform=Win32
```

Use MSVC v143 with the Fusion Windows SDK and WinToast sources, Python 3.11+,
JDK 21, Android SDK with NDK r28c, CMake and Ninja. Set `ANDROID_HOME` or
`ANDROID_SDK_ROOT` to the installed SDK. Sign in with `gh` for a native cache
miss. Push any changes to iOS native inputs to the repository before building.
The default installation is `C:\Steam\steamapps\common\Clickteam Fusion 2.5`.
Use `/p:FusionRoot="D:\Fusion"` to select another installation with both exporters.

RunOnly builds the editor and runtime MFX, checks cached or hosted iOS archives,
builds Android for all four ABIs, and verifies the nested packages before installing.
The final `Extensions/Func_Release.zip` contains both Unicode MFX files,
`Data/Runtime/Android/Func.zip`, `Data/Runtime/iPhone/Func.ext`, the MFA example
and the help file. A standalone Release build only updates the editor MFX.

## Verification

`python Extensions/Func/tests/check_aces.py` compares the ACE tables. The
[mobile workflow](../../.github/workflows/func-mobile.yml) exercises JNI and
Objective-C++ with Runtime fixtures and links both Apple SDK targets. For a local
Windows comparison, build `Extensions/Func/tests/WindowsRuntime.cpp` using the
x86 MSVC tools with C++20, Unicode and the Fusion SDK include directory, then
pass the baseline and rebuilt RunOnly MFX paths in separate invocations.
Fusion export and on-device testing require the installed exporters and an app.
