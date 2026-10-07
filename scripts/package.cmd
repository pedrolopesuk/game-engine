@echo off
setlocal
set "PRESET=%~1"
if "%PRESET%"=="" set "PRESET=windows-release"
if not "%PRESET%"=="windows-debug" if not "%PRESET%"=="windows-release" (
    echo Usage: scripts\package.cmd [windows-debug^|windows-release] [output-directory]
    exit /b 2
)
set "OUTPUT=%~2"
if "%OUTPUT%"=="" set "OUTPUT=%~dp0..\dist\fps-sandbox"
for %%I in ("%~dp0..") do set "ROOT=%%~fI"
python "%ROOT%\scripts\package.py" --build-dir "%ROOT%\build\%PRESET%" --output "%OUTPUT%"
exit /b %errorlevel%
