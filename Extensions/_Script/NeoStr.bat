@echo off
setlocal
python -B "%~dp0NeoStr.py" --release %*
exit /b %errorlevel%
