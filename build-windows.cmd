@echo off
rem Build VisualGDS with Visual Studio 2026 (MSVC x64) via tools\build_app.ps1.

setlocal
pushd "%~dp0" >nul

echo Building VisualGDS with Visual Studio 2026...
powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\build_app.ps1"
set "BUILD_RC=%ERRORLEVEL%"

if not "%BUILD_RC%"=="0" (
  echo.
  echo VisualGDS build failed with exit code %BUILD_RC%.
  popd >nul
  exit /b %BUILD_RC%
)

if not exist "%~dp0build\VisualGDS.exe" (
  echo.
  echo Build finished, but build\VisualGDS.exe was not found.
  popd >nul
  exit /b 1
)

echo.
echo Built: "%~dp0build\VisualGDS.exe"
popd >nul
exit /b 0
