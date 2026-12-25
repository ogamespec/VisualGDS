#pragma once

#include "app.h"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace gds {

// Orange marks in via masks are buried contacts (poly to diffusion); the
// converter writes them to this dedicated GDS layer, regular vias stay on
// the via layer (6/0).
constexpr int kBuriedContactLevel = 3;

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
    // RDP tolerance in source pixels (default 0 = exact: the outlines follow
    // the pixel boundaries of the masks). Larger values produce smaller GDS
    // files but cut staircase corners and may close narrow gaps or remove
    // thin features.
    double simplifyPixels = 0.0;
    int alphaThreshold = 128;
    bool flipY = true;
};

// One mask layer type: canonical title (WizardSource.type), default GDS
// layer/datatype and filename keywords for auto-detection. Power layers share
// the metal layer number and differ by datatype (VDD = metal/1, GND =
// metal/2); via masks keep the same convention for color-coded power vias
// (red = via/1 VDD, green = via/2 GND).
struct MaskTypeSpec {
    const char* title;
    int level;
    int datatype;
    bool auxiliary;
    const char* keywords; // space-separated lowercase substrings
};

// Stack order, bottom → top. Detection iterates the table in reverse so the
// specific m2/m3/via2 keywords win before the generic "metal"/"via" ones.
extern const std::array<MaskTypeSpec, 12> kMaskTypes;

const MaskTypeSpec* maskTypeByTitle(const std::string& title);

// Recognize the naming convention used by the recovered Topo masks
// (diffusion, pockets/wells, poly, metal 1-3, vias 1-2, vdd, gnd, labels,
// modules, regions, latches). Returns nullptr for an unknown name.
const MaskTypeSpec* guessMaskType(const std::string& fileName);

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
    int angleCount = 0; // written edges that are neither horizontal nor vertical
    int layers = 0;
    int sources = 0;
    int colorGroups = 0;
    int skipped = 0;
    int vddVias = 0;
    int gndVias = 0;
    std::string error;
    std::vector<LayerStat> layerStats;
    std::vector<std::string> warnings;
};

std::filesystem::path pickPngFile();
std::vector<std::filesystem::path> pickPngFiles();
bool inspectPng(const std::filesystem::path& path, PngInfo& info);

// Fill type/level/datatype/auxiliary flags and metadata from a file name and
// image header.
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
// Via-pattern sources classify their color groups: red → datatype 1 (VDD),
// green → datatype 2 (GND). `progress` (optional) receives a 0..1 fraction.
// Foreground map of one mask PNG by the converter's threshold rules (1 =
// foreground), row-major from the top. Lets callers check that a converted
// GDS reproduces the mask pixel for pixel.
bool loadMaskBinary(const std::filesystem::path& path, const ConvertOptions& options,
                    std::vector<uint8_t>& mask, int& width, int& height, std::string& error);

bool convertSourcesToGds(const std::vector<WizardSource>& sources,
                         const std::filesystem::path& outputPath,
                         ConvertStats& stats,
                         const ConvertOptions& options = {},
                         const std::function<void(float)>* progress = nullptr);

// Decode the mask PNGs and alpha-composite their original pixels (bottom →
// top by level/datatype) into one RGBA buffer for the wizard live preview.
bool composePreviewRaster(const std::vector<WizardSource>& sources, int maxDimension,
                          uint32_t backgroundRgb, std::vector<uint32_t>& pixelsRgba, int& width,
                          int& height);

} // namespace gds
