# VisualGDS 0.6.3 — first public preview

**VisualGDS** is a native Windows desktop workbench for reverse-engineering small
MOS chips: it views GDSII layouts, converts PNG mask images into GDSII, extracts
MOSFET transistors and nets from a layout into a netlist, shows extraction
issues right on the topology, and runs a switch-level (0 / 1 / High-Z)
simulation of the extracted netlist with VCD export.

Everything is a single offline app — SDL3 and Dear ImGui are compiled in
statically, no installer, no DLLs, no network access. This is the first
release we consider presentable enough to show publicly; expect rough edges
and read the short "known limitations" below.

![Project start](app-screens/app-start.png)

## What already works

### GDSII viewer

- Open any GDSII file and browse it on a dedicated canvas: 13 layer slots with
  visibility checkboxes (metals 1–3, poly, diffusion, wells, vias 1–2,
  power/ground rails, labels, modules, buried contacts), fit button, file/cell/
  database info and a list of unsupported layers.
- Analytic rendering: the visible window is rasterized with exact per-pixel
  area coverage and blitted 1:1 to screen pixels — no resampling at any zoom.
  Zoom goes up to 1024 screen pixels per layout grid cell, so a single pixel
  of a mask produced from PNG can be inspected directly. A "Pixels" toggle
  snaps deep zoom to whole grid cells for pixel-perfect, unscaled viewing of
  PNG-derived GDS.
- Wheel zooms to the cursor, right button pans.

![GDS viewer with a highlighted net](app-screens/app-gds-viewer.png)

The same viewer in the light theme:

![GDS viewer, light theme](app-screens/app-gds-viewer-light.png)

### PNG → GDSII converter

- A guided wizard that turns PNG mask images into a GDSII file: 12 known layer
  types (diffusion, wells, poly, metals 1–3, vias 1–2, power, ground, labels,
  modules), automatic layer detection by file name, color grouping inside a
  mask, holes preserved as keyhole cuts, background conversion with a progress
  bar, preview assembled from the loaded masks and "Save as…" for the result.
- Contours are pixel-exact by default; RDP simplification and a rasterize-back
  verification mode (`--verify`) are available in the CLI converter.
- Batch mode: `VisualGDSConvert.exe --input <folder> --output file.gds`.

![Conversion wizard](app-screens/app-wizard.png)

### Netlist extraction (GDS → transistors and nets)

- One click ("Extract netlist") extracts MOSFET transistors, nets and
  power-rail semantics from the opened GDS. Output: a JSON netlist, a SPICE
  fragment, and text/JSON issue reports — written to `data\exports`.
- Power rails are recognized from geometry (metal datatype 1 = VDD,
  datatype 2 = GND, or red/green colored vias); diffusion under a rail becomes
  the transistor source and nets get VDD/GND names.
- Extraction issues (unconnected vias, wrong diffusion region counts,
  VDD–GND shorts, source/drain ties, missing layers, …) are listed with
  coordinates, filters by severity/category, one-click zoom to the problem
  and markers drawn on the topology.

![Issue focused on the topology](app-screens/app-issue-focus.png)

### Netlist on the topology

- Extracted transistors are drawn over the GDS as labeled boxes; clicking one
  selects it and shows a device card.
- Clicking a net highlights it: the rest of the die dims and the whole wiring
  of the selected net glows, which makes thin traces easy to follow.
- Sidebar search by net/device name, binding of an external SPICE netlist by
  `M<id>` names, and "to agent" buttons that create queue tasks with element
  references.

![Netlist panel and highlighted net](app-screens/app-netlist.png)

### Netlist simulation

- Switch-level simulation (0 / 1 / High-Z) of the extracted netlist on a
  dedicated screen: step, run/pause, stop, reset, speed control.
- **User-defined stimulus model**: after extraction you build the stimulus for
  the chip yourself — add or remove rules (clock source, reset level, data
  bus value, pulse), tune period/step/value per rule, clear the whole model
  and save it to a `.stim` file to reuse or share; load it back any time.
  An empty model shows a prompt to add rules or load them from a file, and
  the simulation will not pretend to run an implicit program.
- Power and input roles are resolved in the "Connections" dialog: cycle
  candidates or type a node number for VDD/VSS, CLK, RESET, NMI and PA[7:0]
  (auto-match is available as a starting point), pull undefined gate-only
  inputs to 0 and model gate-tied NMOS as depletion loads. Wave probes are
  picked automatically by activity.
- 0/1/High-Z waveform monitor with VCD export; errors, breaks and dangling
  nodes do not block the run.

![Netlist simulation](app-screens/app-sim.png)

![Power/input mapping](app-screens/app-sim-mapping.png)

### Agent queue (local)

- User notes become tasks in a local queue (`data\agent_queue.txt`) with
  "queued / running / done" statuses; tasks can carry references to netlist
  elements. The queue is already decoupled from the UI and stored on disk,
  ready for external tooling.

![Agent queue](app-screens/app-agents.png)

### Interface

- Three themes/layouts for the bundled SM83 demo project (dark dense cockpit,
  light flow, timeline-first signal studio); the chosen theme also styles the
  GDS viewer and project screens.
- **Five UI languages**: English (default), Russian, German, Chinese and
  Kazakh — switchable in Settings, applied instantly, persisted across runs.
  All flags are drawn procedurally, no image assets.

![Settings with the language switcher](app-screens/app-settings.png)

![Demo project, timeline layout](app-screens/app-v3.png)

- Scriptable: `VisualGDS.exe --gds file.gds [--sim] [--stim model.stim]
  [--focus-net N125] [--focus-device M123] [--focus-issue 3] [--modal netlist]
  [--lang de] …` lets external tools open a project in a specific state,
  which is what we use for the screenshots above.

## Known limitations (read before trying)

- The GDS simulator is a digital 0/1/High-Z model — no analog voltages, exact
  delays or parasitics. Power/input mapping is heuristic; with a broken netlist
  a significant part of the die can stay High-Z.
- The viewer supports a fixed layer set and does not draw GDSII TEXT records.
- Automatic SPICE binding works by `M<id>` names only; everything else is
  bound manually on the topology.
- The converter keeps holes but does not split colored VDD/GND metal into
  separate GDS layers.

## What is planned next

- **HTTP/WebSocket API for external agents** — the queue and notes are already
  separated from the UI and stored on disk; the server is the next milestone.
- **Text-label layer support** to name nets and ports automatically from GDS
  TEXT records instead of `N1, N2, …` heuristics.
- **Implant/threshold layer support** so depletion/enhancement type is read
  from the mask instead of geometry heuristics.
- **Simulation quality**: better handling of missing power nets and dangling
  nodes, per-node reporting, waveform compare.
- **More formats and layers**: arbitrary layer/datatype mapping in the viewer,
  TEXT rendering, colored metal separation in the converter.

## Running it

Unzip, start `VisualGDS.exe`. No installation; the app creates a `data`
folder next to the exe for settings, agent queue and exports.
Keyboard: Space = simulation step, F11 = fullscreen, Esc = close a dialog.

Sources, build instructions (CMake + Visual Studio) and the full Russian
documentation are in the repository: `README.md`.
