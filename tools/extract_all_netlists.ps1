# Extract netlists and issue lists from the converted example GDS files.
# Usage:
#   powershell -ExecutionPolicy Bypass -File tools\extract_all_netlists.ps1

param(
  [string]$InputDirectory = "",
  [string]$OutputDirectory = "",
  [string]$Extractor = ""
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
if (-not $InputDirectory) { $InputDirectory = Join-Path $root "converted" }
if (-not $OutputDirectory) { $OutputDirectory = Join-Path $root "converted\netlists" }
if (-not $Extractor) {
  $candidates = @(
    (Join-Path $root "build\VisualGDSExtract.exe"),
    (Join-Path $root "dist\VisualGDS\VisualGDSExtract.exe")
  )
  $Extractor = $candidates | Where-Object { Test-Path $_ } | Select-Object -First 1
}
if (-not $Extractor -or -not (Test-Path $Extractor)) {
  throw "VisualGDSExtract.exe not found. Build it with tools\build_app.ps1 first."
}
New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null

$names = @("sm83", "2A03G", "2C02G", "6502")
foreach ($name in $names) {
  $gds = Join-Path $InputDirectory ($name + ".gds")
  if (-not (Test-Path $gds)) {
    Write-Warning "Skipped $name`: $gds not found"
    continue
  }
  Write-Host "Extracting $name ..."
  & $Extractor --input $gds --output-dir $OutputDirectory --print-issues 0
  if ($LASTEXITCODE -ne 0) {
    throw "Extraction failed for $name"
  }
}
