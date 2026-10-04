@echo off
setlocal
set "PRESET=%~1"
if "%PRESET%"=="" set "PRESET=windows-debug"
if not "%PRESET%"=="windows-debug" if not "%PRESET%"=="windows-release" (
    echo Unsupported preset: %PRESET%. Use windows-debug or windows-release.
    exit /b 2
)
if not "%~2"=="" if not "%~2"=="--build-only" if not "%~2"=="--gpu-tests" (
    echo Unsupported build option. Use --build-only or --gpu-tests.
    exit /b 2
)
set "GPU_TESTS=OFF"
if "%~2"=="--gpu-tests" set "GPU_TESTS=ON"
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
    echo Visual Studio Installer is missing. Install Build Tools with Desktop development with C++.
    exit /b 1
)
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%i"
if not defined VSROOT (
    echo MSVC x64 tools are missing. Add Desktop development with C++ in Visual Studio Installer.
    exit /b 1
)
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat"
if not "%errorlevel%"=="0" exit /b 1
set "PATH=%VSROOT%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%VSROOT%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
pushd "%~dp0.."
cmake --preset %PRESET% -DFPS_ENABLE_GPU_TESTS=%GPU_TESTS%
if not "%errorlevel%"=="0" goto failed
cmake --build --preset %PRESET%
if not "%errorlevel%"=="0" goto failed
if "%~2"=="--build-only" goto success
ctest --preset %PRESET%
if not "%errorlevel%"=="0" goto failed
:success
popd
exit /b 0
:failed
popd
exit /b 1
