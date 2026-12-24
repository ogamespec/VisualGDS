#pragma once

#include "gds_reader.h"

#include <array>
#include <filesystem>
#include <string>
#include <vector>

namespace gdsview {

// Order matches kLayers in app.cpp: labels, modules, vias, metal, poly,
// pockets, diffusion.
inline constexpr std::array<int, 7> kLayerNumbers = {10, 11, 6, 5, 4, 2, 1};

struct Preview {
    int width = 0;
    int height = 0;
    std::array<std::vector<uint8_t>, 7> masks;
    std::array<int, 7> polygonCounts{};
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
