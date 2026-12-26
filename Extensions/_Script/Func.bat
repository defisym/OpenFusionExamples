@echo off
setlocal
msbuild "%~dp0..\Func\Func.vcxproj" /p:Configuration="Run_Only Unicode" /p:Platform=Win32 %*
exit /b %errorlevel%
