#pragma once

#include "app.h"

#include <filesystem>
#include <string>
#include <vector>

namespace gds {

struct PngInfo {
    int width = 0;
    int height = 0;
    uint32_t dominantColor = 0xFFFFFF;
    bool hasAlpha = false;
    int colorGroups = 0;
};

struct ConvertOptions {
    // Raster scale. The mask PNGs do not contain a physical scale, so this is
    // an explicit conversion parameter (database unit is always 1 nm).
    double micrometerPerPixel = 0.1;
    // RDP tolerance in source pixels. 0 keeps the traced pixel boundary and
    // preserves connectivity; larger values produce smaller GDS files but may
    // close narrow gaps or remove thin features.
    double simplifyPixels = 0.0;
    int alphaThreshold = 128;
    bool flipY = true;
};

struct LayerStat {
    std::string fileName;
    std::string type;
    int level = 0;
    int datatype = 0;
    int colorGroups = 0;
    int polygons = 0;
    long long vertices = 0;
    long long pixels = 0;
    bool auxiliary = false;
};

struct ConvertStats {
    int polygons = 0;
    int angleCount = 0;
    int layers = 0;
    int sources = 0;
    int colorGroups = 0;
    int skipped = 0;
    std::string error;
    std::vector<LayerStat> layerStats;
    std::vector<std::string> warnings;
};

std::filesystem::path pickPngFile();
std::vector<std::filesystem::path> pickPngFiles();
bool inspectPng(const std::filesystem::path& path, PngInfo& info);

// Recognize the naming convention used by the recovered Topo masks
// (diffusion, pockets/wells, poly, metal, vias, labels, modules, regions,
// latches). Returns false for an unknown name.
bool guessMaskType(const std::string& fileName, std::string& type, int& level, bool& auxiliary);

// Fill type/level/auxiliary flags and metadata from a file name and image header.
bool makeWizardSource(const std::filesystem::path& path, WizardSource& source, std::string& error);

// Add every recognized PNG from a directory, sorted by name. Auxiliary layers
// (labels, modules, regions, latches) are included only when requested.
bool scanMaskDirectory(const std::filesystem::path& directory,
                       std::vector<WizardSource>& sources,
                       bool includeAuxiliary,
                       std::vector<std::string>& skipped,
                       std::string& error);

// Convert PNG masks to a flat GDSII TOP cell. Each color group is traced
// separately, contours are unioned with the even-odd rule and holes are
// represented with GDSII keyhole cuts. Color groups are written to the layer
// and datatype of their source layer unless a caller supplies own sources.
bool convertSourcesToGds(const std::vector<WizardSource>& sources,
                         const std::filesystem::path& outputPath,
                         ConvertStats& stats,
                         const ConvertOptions& options = {});

} // namespace gds
