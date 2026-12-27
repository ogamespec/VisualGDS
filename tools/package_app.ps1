# Collect the ready-to-run Windows application in dist\VisualGDS.
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$build = Join-Path $root "build"
$dist = Join-Path $root "dist\VisualGDS"
$third = Join-Path $root "third_party"

if (-not (Test-Path (Join-Path $build "VisualGDS.exe"))) {
  & (Join-Path $PSScriptRoot "build_app.ps1")
}
if (Test-Path $dist) { Remove-Item -LiteralPath $dist -Recurse -Force }
New-Item -ItemType Directory -Force -Path $dist | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $dist "assets") | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $dist "licenses") | Out-Null

Copy-Item -LiteralPath (Join-Path $build "VisualGDS.exe") -Destination $dist
if (Test-Path (Join-Path $build "VisualGDSConvert.exe")) {
  Copy-Item -LiteralPath (Join-Path $build "VisualGDSConvert.exe") -Destination $dist
}
if (Test-Path (Join-Path $build "VisualGDSExtract.exe")) {
  Copy-Item -LiteralPath (Join-Path $build "VisualGDSExtract.exe") -Destination $dist
}
Copy-Item -LiteralPath (Join-Path $build "assets\app") -Destination (Join-Path $dist "assets") -Recurse
$screens = Join-Path $root "app-screens"
if (Test-Path $screens) {
  Copy-Item -LiteralPath $screens -Destination (Join-Path $dist "screenshots") -Recurse
}

$licenses = @(
  @("$third\SDL3\SDL3-3.4.22\LICENSE.txt", "SDL3.txt"),
  @("$third\imgui\LICENSE.txt", "imgui.txt"),
  @("$third\clipper2\LICENSE", "clipper2.txt")
)
foreach ($entry in $licenses) {
  if (Test-Path $entry[0]) { Copy-Item -LiteralPath $entry[0] -Destination (Join-Path $dist "licenses\$($entry[1])") }
}

$readme = @"
VisualGDS 0.6.3 - GDSII viewer, PNG -> GDSII converter and netlist simulator
=============================================================================

Run: VisualGDS.exe
Platform: Windows x64. SDL3 and Dear ImGui are compiled into the exe
statically; no DLLs are needed next to it.
The app creates a "data" folder next to the exe for settings, the agent queue
and exports. UI labels are sized for laptop screens; stock ImGui fields use
a 13 px font.

UI language: English is the default; Russian, German, Chinese and Kazakh are
available in Settings ("UI language" row). The choice is stored in
data/settings.ini. The command line accepts --lang en|ru|de|zh|kk.

First run: pick "Open GDS..." (view a GDSII file) or use the
"PNG -> GDS wizard" button in the header.

GDS viewer: "Open GDS..." on the start screen. The viewer offers 13 layer
slots with checkboxes (including a separate buried-contacts layer 3/0),
zoom (wheel zooms to the cursor, up to a single mask pixel; right button
pans), a Fit button, file/cell/database info and "Extract netlist" for the
opened file. The "Pixels" toggle snaps deep zoom to the topology grid, so a
GDS produced from PNG masks is shown pixel-for-pixel without smoothing.
Clicking the VisualGDS logo in the header returns to the project selection.

After the netlist is extracted:
  - "Show" next to an issue zooms to it and highlights the spot;
  - "To topology" closes the report window and enables markers;
  - the selected issue gets a large contrasting frame with a label;
  - "To simulator" opens the netlist simulation screen (the GDS is opened in
    the viewer automatically if needed);
  - the "Issues" block on the left filters categories, toggles markers,
    steps through located issues and reopens the full list.
Clicking a net highlights it: the rest of the die dims and the whole wiring
of the selected net glows.

Netlist simulation: the "Simulation" button in the viewer header (after
extraction) or "To simulator" in the results window. The dedicated screen has
Reset, Step, Run/Pause, Stop and speed controls; "Connections" maps
VDD/VSS and the CLK/RESET/NMI/PA[7:0] inputs (auto-match, candidate arrows
or a node number); the "Stimulus scenario" editor builds the stimulus model
for the chip: add or remove rules, tune period/step/value, save the model to
a .stim file and load it back. An empty model shows a prompt to add rules or
load them from a file. Waves are 0/1/High-Z with VCD export. Errors, breaks and dangling elements do not block the run; when
the geometry has no port names, power and inputs are mapped heuristically
(some nodes may stay High-Z). If the GDS contains power rails (metal
datatype 1 = VDD, 2 = GND) or colored vias (red = VDD, green = GND), power
nets are recognized from geometry: diffusion under a rail becomes the
transistor source and nets are named VDD/GND in the JSON and SPICE output.

Themes: "Settings" in the header -> "Engineer's cockpit", "Flow" or
"Signal studio" switches the interface theme (also applied to the project
and GDS screens). The "Simulator" tab changes speed, multiplier and wave
auto-scroll. The language switcher lives on the "Interface" tab.

"Extract netlist" in the viewer extracts transistors and nets, shows the
issues and writes the netlist and reports to data\exports. The "Agents"
button opens the local note queue. VCD export is in the "Waves" panel.

Keyboard: Space = simulation step, F11 = fullscreen, Esc = close a dialog.

Converter: the "Masks -> GDS" button in the app, or VisualGDSConvert.exe.
The wizard recognizes 12 layer types (metals 1-3, vias 1-2,
power/ground via the metal sub-type, diffusion, wells, poly, labels,
modules), converts in the background with a progress bar, writes the result
wherever "Save as..." points, and builds the preview from the loaded masks.
Large PNGs are supported, layer types are detected from file names, colors
inside a mask are grouped, and holes are preserved as keyhole cuts.
Batch mode:
  VisualGDSConvert.exe --input <folder> --output file.gds [--include-aux]
By default contours are pixel-exact (RDP off); --simplify enables RDP for a
more compact GDS, and --verify rasterizes the produced GDS back and compares
it with the masks. See README.md in the repository for details.

Netlist extraction is also available from the command line:
  VisualGDSExtract.exe --input file.gds [--output-dir folder] [--no-power]
It writes .netlist.json, .netlist.sp, .issues.txt and .issues.json. Errors,
warnings and notes are listed with GDS bboxes and hints; power rails are
recognized from datatype 1/2 and via colors, diffusion under a rail becomes
the transistor source; without rails, VDD/VSS and external ports are left
unassigned and the GDS simulator maps them heuristically or manually.

Viewer from the command line:
  VisualGDS.exe --open-gds file.gds   viewer only
  VisualGDS.exe --gds file.gds        viewer + netlist extraction
  VisualGDS.exe --gds file.gds --sim  extraction + simulation right away
Extra keys: --stim model.stim loads a stimulus model at startup;
--focus-net N125 / --focus-device M123 / --focus-issue 3 select
and zoom to an element; --modal netlist|settings|agents|... opens a window;
--lang en|ru|de|zh|kk overrides the UI language (not persisted).

Note: the GDS geometry opens in a dedicated viewer; netlist issues are
highlighted on the topology. The netlist simulator is a separate screen of a
GDS project (switch-level 0/1/High-Z); it runs even with errors and breaks,
but without port names power and inputs are set heuristically or in the
"Connections" dialog. The HTTP API for external agents is planned for the
next milestone; the queue is already stored locally in datagent_queue.txt.
"@
Set-Content -LiteralPath (Join-Path $dist "README.txt") -Value $readme -Encoding UTF8

$zip = Join-Path $root "dist\VisualGDS-0.6.3-win64.zip"
if (Test-Path $zip) { Remove-Item -LiteralPath $zip -Force }
Compress-Archive -Path (Join-Path $dist "*") -DestinationPath $zip -CompressionLevel Optimal
Write-Host "Packaged $dist and $zip"
