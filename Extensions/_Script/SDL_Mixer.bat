@echo off
setlocal
rem Run from a Visual Studio developer prompt. Keep a single publishing path.
msbuild "%~dp0..\SDL_Mixer\SDL_Mixer.sln" /p:Configuration="Run_Only Unicode" /p:Platform=Win32 %*
exit /b %errorlevel%
