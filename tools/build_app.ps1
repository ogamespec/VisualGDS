# Build the native VisualGDS application (SDL3 + Dear ImGui) with MSVC.
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$app = Join-Path $root "app"
$build = Join-Path $root "build"
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) {
  throw "vswhere.exe not found. Install Visual Studio 2022/2026 with the C++ workload."
}
$vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsPath) { throw "Visual Studio with C++ tools was not found." }
$vsdev = Join-Path $vsPath "Common7\Tools\VsDevCmd.bat"
$cmake = Join-Path $vsPath "Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
$ninja = Join-Path $vsPath "Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe"
if (-not (Test-Path $cmake)) { $cmake = "cmake" }
if (-not (Test-Path $ninja)) { $ninja = "ninja" }
New-Item -ItemType Directory -Force -Path $build | Out-Null
$cmd = "call `"$vsdev`" -arch=amd64 -host_arch=amd64 >nul && " +
       "`"$cmake`" -S `"$app`" -B `"$build`" -G Ninja -DCMAKE_MAKE_PROGRAM=`"$ninja`" -DCMAKE_BUILD_TYPE=Release && " +
       "`"$cmake`" --build `"$build`" -j 8"
cmd /c $cmd
if ($LASTEXITCODE -ne 0) { throw "Application build failed." }
Write-Host "Built $build\VisualGDS.exe"
