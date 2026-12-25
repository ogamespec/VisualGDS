#pragma once

#include "gds_reader.h"

#include <array>
#include <filesystem>
#include <string>
#include <vector>

namespace gdsview {

// Order matches kLayers in app.cpp: labels, modules, vias, metal, poly,
// pockets, diffusion, metal2, metal3, vias2, vdd, gnd. A polygon lands in a
// slot only when both its layer and datatype match (power rails share the
// metal layer number and differ by datatype). The via slots also take the
// color-coded power vias the converter writes with datatype 1 (VDD) and 2
// (GND): they have no slots of their own. Slot 12 holds the buried contacts
// the converter splits out of via masks onto GDS 3/0.
inline constexpr std::array<int, 13> kLayerNumbers = {10, 11, 6, 5, 4, 2, 1, 7, 9, 8, 5, 5, 3};
inline constexpr std::array<int, 13> kLayerDatatypes = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 0};

inline bool slotTakes(int slot, int layer, int datatype) {
    if (layer != kLayerNumbers[(size_t)slot]) return false;
    if (datatype == kLayerDatatypes[(size_t)slot]) return true;
    return (layer == 6 || layer == 8) && (datatype == 1 || datatype == 2);
}

struct Preview {
    int width = 0;
    int height = 0;
    std::array<std::vector<uint8_t>, 13> masks;
    std::array<int, 13> polygonCounts{};
    // When keepPolygons is set, the flattened polygons of every slot are
    // copied here so the viewer can re-rasterize arbitrary windows at screen
    // resolution.
    std::array<std::vector<gdsio::Polygon>, 13> slotPolygons;
    bool keepPolygons = false;
    // false leaves `masks` empty: callers that rasterize the visible window
    // themselves skip the whole-die preview raster.
    bool rasterizeMasks = true;
    std::string cellName;
    int totalPolygons = 0;
    int totalLayers = 0;
    int ignoredLayerCount = 0;
    std::string ignoredLayers;
    double dbuMeters = 1e-9;
    double widthUm = 0.0;
    double heightUm = 0.0;
    double originXnm = 0.0;
    double topYnm = 0.0;
    double nmPerPixel = 100.0;
    std::vector<std::string> warnings;
};

bool loadPreview(const std::filesystem::path& path, Preview& preview, std::string& error);

} // namespace gdsview
