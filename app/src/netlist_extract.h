#pragma once

#include "gds_reader.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace netlist {

// Power roles share one convention across metal and via layers: datatype 1
// means VDD, datatype 2 means GND. Rails are polygons on the metal layer with
// a power datatype; color-coded vias (red = VDD, green = GND) carry the same
// datatypes on the via layer.
enum class PowerRole : int { None = 0, Vdd = 1, Gnd = 2 };

struct LayerMap {
    int diffusion = 1;
    int pockets = 2;
    int buriedLayer = 3;  // buried contacts split out of via masks (GDS 3/0)
    int poly = 4;
    int metal = 5;
    int via = 6;
    int vddDatatype = 1;  // metal datatype of the VDD rail, via datatype of red vias
    int gndDatatype = 2;  // metal datatype of the GND rail, via datatype of green vias
};

enum class WellMode {
    PmosInside, // diffusion inside a well/pocket is PMOS
    NmosInside  // diffusion inside a well/pocket is NMOS
};

struct Options {
    LayerMap layers;
    WellMode wellMode = WellMode::PmosInside;
    double nmPerPixel = 100.0;
    std::size_t maxRasterPixels = 220000000;
    // Per-net raster runs are captured while the label maps are alive; past
    // this pixel budget the capture is skipped and nets keep empty runs.
    std::size_t maxGeometryPixels = 90000000;
    bool powerAware = true; // use rails/power vias to seed nets and orient sources
    std::string sourcePath;
};

struct BBox {
    double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
    bool valid = false;
};

// Horizontal raster run of a net on any conductor layer (active/poly/metal/
// via). Rows are in extraction-raster pixels; x1 is inclusive. The runs feed
// the topology overlay: a selected net is tinted pixel-exactly on the GDS.
struct NetRun {
    int32_t y = 0;
    int32_t x0 = 0;
    int32_t x1 = 0;
};

struct Issue {
    enum class Severity { Info = 0, Warning = 1, Error = 2 };
    Severity severity = Severity::Warning;
    std::string category;
    std::string message;
    std::string hint;
    int layerA = -1;
    int layerB = -1;
    int channel = 0;
    int via = 0;
    int device = 0;
    int net = 0;
    BBox gdsUm;
    BBox raster;
};

struct Device {
    int id = 0;
    std::string type;          // "nmos" or "pmos"
    int gate = 0;
    int source = 0;
    int drain = 0;
    int gateComponent = 0;
    int sourceComponent = 0;
    int drainComponent = 0;
    int channelComponent = 0;
    std::string bulk = "VSS";  // VSS for NMOS, VDD for PMOS (assumption)
    bool gateTied = false;
    bool sourceDrainTied = false;
    bool depletionCandidate = false;
    bool pullupLoad = false; // gate tied to the drain through a buried contact: a pull-up resistor
    int channelPixels = 0;
    PowerRole sourcePower = PowerRole::None; // rail/power-via role of the source node
    BBox bboxUm;
};

struct Net {
    int id = 0;
    std::string name;
    int terminalCount = 0;   // source/drain terminals
    int gateCount = 0;
    int tapCount = 0;
    bool isolated = false;
    PowerRole power = PowerRole::None; // seeded by a rail or power vias
    // Raster geometry of the conductor pixels assigned to this net. Empty when
    // the raster is too large to capture (see Options::maxGeometryPixels).
    std::vector<NetRun> runs;
    BBox bboxPx; // raster-pixel bounds of the runs, valid when runs is non-empty
};

struct Counts {
    int polygons = 0;
    int layers = 0;
    int activeComponents = 0;
    int polyComponents = 0;
    int metalComponents = 0;
    int viaComponents = 0;
    int channelComponents = 0;
    int buriedContacts = 0;
    int transistors = 0;
    int nmos = 0;
    int pmos = 0;
    int nets = 0;
    int errors = 0;
    int warnings = 0;
    int infos = 0;
    int powerSources = 0; // devices whose source sits on a power rail
    int depletionPullups = 0; // gate-tied loads: source on diffusion, drain on the gate net
};

struct Extraction {
    std::string sourcePath;
    std::string cellName;
    std::string libraryName;
    double dbuMeters = 1e-9;
    LayerMap layers;
    double nmPerPixel = 100.0;
    int rasterWidth = 0;
    int rasterHeight = 0;
    double originXnm = 0.0;
    double originYnm = 0.0;
    Counts counts;
    bool netGeometryCaptured = false; // net runs/bboxes are available for the overlay
    std::vector<Device> devices;
    std::vector<Net> nets;
    std::vector<Issue> issues;
    std::vector<std::string> assumptions;
};

struct OutputPaths {
    std::filesystem::path netlistJson;
    std::filesystem::path spice;
    std::filesystem::path issuesText;
    std::filesystem::path issuesJson;
};

bool extract(const gdsio::Library& library, const Options& options, Extraction& extraction,
             std::string& error);

bool writeOutputs(const Extraction& extraction, const std::filesystem::path& basePath,
                  OutputPaths& paths, std::string& error);

} // namespace netlist
