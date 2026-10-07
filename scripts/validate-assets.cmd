@echo off
setlocal
if "%~1"=="" (
  echo Usage: scripts\validate-assets.cmd ^<project-assets-directory^>
  exit /b 2
)
set "BUILD_DIR=%~dp0..\build\windows-release"
if not exist "%BUILD_DIR%\fps_validate_assets.exe" (
  echo Missing %BUILD_DIR%\fps_validate_assets.exe. Run scripts\build.cmd windows-release first.
  exit /b 2
)
"%BUILD_DIR%\fps_validate_assets.exe" "%~1"
exit /b %ERRORLEVEL%
