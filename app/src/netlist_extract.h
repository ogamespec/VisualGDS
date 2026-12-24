#pragma once

#include "gds_reader.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace netlist {

struct LayerMap {
    int diffusion = 1;
    int pockets = 2;
    int poly = 4;
    int metal = 5;
    int via = 6;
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
    std::string sourcePath;
};

struct BBox {
    double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
    bool valid = false;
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
    int channelPixels = 0;
    BBox bboxUm;
};

struct Net {
    int id = 0;
    std::string name;
    int terminalCount = 0;   // source/drain terminals
    int gateCount = 0;
    int tapCount = 0;
    bool isolated = false;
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
