# Convert the recovered mask sets used during development.
# Usage:
#   powershell -ExecutionPolicy Bypass -File tools\convert_all_masks.ps1
#   powershell -ExecutionPolicy Bypass -File tools\convert_all_masks.ps1 -PhysicalOnly
param(
  [string]$OutputDirectory = "",
  [switch]$PhysicalOnly,
  [string]$Converter = ""
)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
if (-not $OutputDirectory) { $OutputDirectory = Join-Path $root "converted" }
if (-not $Converter) {
  $candidates = @(
    (Join-Path $root "build\VisualGDSConvert.exe"),
    (Join-Path $root "dist\VisualGDS\VisualGDSConvert.exe")
  )
  $Converter = $candidates | Where-Object { Test-Path $_ } | Select-Object -First 1
}
if (-not $Converter -or -not (Test-Path $Converter)) {
  throw "VisualGDSConvert.exe not found. Build it with tools\build_app.ps1 first."
}
New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
$sets = @(
  @{ Name = "sm83";  Input = "C:\Work\dmgcpu\imgstore\topo" },
  @{ Name = "2A03G"; Input = "C:\Work\breaks\Topo\2A03G" },
  @{ Name = "2C02G"; Input = "C:\Work\breaks\Topo\2C02G" },
  @{ Name = "6502";  Input = "C:\Work\breaks\Topo\6502" }
)
foreach ($set in $sets) {
  if (-not (Test-Path $set.Input)) {
    Write-Warning "Skipped $($set.Name): $($set.Input) not found"
    continue
  }
  $output = Join-Path $OutputDirectory ($set.Name + ".gds")
  $arguments = @("--input", $set.Input, "--output", $output, "--verify")
  if (-not $PhysicalOnly) { $arguments += "--include-aux" }
  Write-Host "Converting $($set.Name) ..."
  & $Converter @arguments
  if ($LASTEXITCODE -ne 0) { throw "Conversion or pixel verification failed for $($set.Name) (exit code $LASTEXITCODE)" }
}
