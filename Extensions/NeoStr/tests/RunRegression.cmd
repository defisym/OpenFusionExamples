@echo off
setlocal
rem Use an x86 VS developer prompt and a Release Unicode build of this checkout.
if "%~1"=="" exit /b 2
for %%D in ("%~1") do set "build=%%~fD"
for %%D in ("%~dp0..\..\..") do set "root=%%~fD\Extensions"
set "sdk=%root%\.."
if not "%~2"=="" set "sdk=%~f2"
rem The core must also compile and run without any Fusion SDK include paths.
cl /nologo /std:c++latest /EHsc /MD /I"%root%\_DeLib" /I"%root%\_3rdLib" /I"%sdk%\Extensions\_3rdLib\Boost" ^
    /Fo"%build%\core.obj" /Fe"%build%\core.exe" "%root%\NeoStr\tests\NeoStrCoreRegression.cpp"
if errorlevel 1 exit /b 1
"%build%\core.exe"
if not "%errorlevel%"=="0" exit /b 1

set "gpuFlags="
set "gpuLibs="
if /I not "%NeoStrHarfBuzz%"=="true" goto Host
cl /nologo /std:c++latest /EHsc /utf-8 /MD /I"%root%\_DeLib" /I"%HarfBuzzInclude%" ^
    /Fo"%build%\batch.obj" /Fe"%build%\batch.exe" "%root%\NeoStr\tests\NeoStrHarfBuzzRegression.cpp" ^
    /link /LIBPATH:"%HarfBuzzLib%" harfbuzz-gpu.lib harfbuzz.lib dwrite.lib gdi32.lib user32.lib
if errorlevel 1 exit /b 1
"%build%\batch.exe" "%WINDIR%\Fonts\arial.ttf"
if not "%errorlevel%"=="0" exit /b 1
cl /nologo /std:c++latest /EHsc /utf-8 /MD /I"%root%\_DeLib" /I"%root%\_3rdLib" ^
    /I"%sdk%\Extensions\_3rdLib\Boost" /I"%HarfBuzzInclude%" ^
    /Fo"%build%\opentype.obj" /Fe"%build%\opentype.exe" "%root%\NeoStr\tests\NeoStrOpenTypeRegression.cpp" ^
    /link /LIBPATH:"%HarfBuzzLib%" harfbuzz-gpu.lib harfbuzz.lib dwrite.lib gdi32.lib user32.lib
if errorlevel 1 exit /b 1
"%build%\opentype.exe" "%WINDIR%\Fonts\arial.ttf" "%WINDIR%\Fonts\NotoSansJP-VF.ttf"
if not "%errorlevel%"=="0" exit /b 1
set "gpuFlags=/DNEOSTR_HARFBUZZ_GPU"
set "gpuLibs=/LIBPATH:"%HarfBuzzLib%" harfbuzz-gpu.lib harfbuzz.lib dwrite.lib"

:Host
rem Put the Unicode runtime directory containing mmfs2.dll on PATH.
cl /nologo /std:c++latest /EHsc /O2 /Gy /Zc:wchar_t- /MD /DNDEBUG /DWIN32 /D_WINDOWS /DSTRICT /DUNICODE /D_UNICODE /DHWABETA %gpuFlags% ^
    /I"%root%\NeoStr" ^
    /I"%root%\_3rdLib" ^
    /I"%root%\_DeLib" ^
    /I"%sdk%\Inc" ^
    /I"%sdk%\Extensions\_3rdLib\Boost" ^
    /I"%sdk%\Extensions\_3rdLib" ^
    /I"%sdk%\Extensions\_3rdLib\Encrypt-sdk\x86\include" ^
    /Fo"%build%\test.obj" /Fe"%build%\test.exe" "%root%\NeoStr\tests\NeoStrRegression.cpp" "%build%\NeoStr*.obj" "%build%\Encryption.obj" ^
    /link /OPT:REF /LTCG /LIBPATH:"%sdk%\Extensions\_3rdLib\Encrypt-sdk\x86\lib" libcrypto.lib crypt32.lib ws2_32.lib bcrypt.lib ^
    /LIBPATH:"%sdk%\Extensions\Lib" mmfs2.lib user32.lib gdi32.lib shell32.lib advapi32.lib comdlg32.lib ole32.lib %gpuLibs%
if errorlevel 1 exit /b 1
"%build%\test.exe" "%build%\NeoStr.mfx" "%root%\NeoStr\ToInstall\Files\Examples\NeoStr\font.ttf" > "%build%\results.txt"
if not "%errorlevel%"=="0" exit /b 1
type "%build%\results.txt"
