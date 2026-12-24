#pragma once

#include "gds_reader.h"

#include <cstdint>
#include <string>
#include <vector>

namespace raster {

struct Grid {
    int width = 0;
    int height = 0;
    double originXnm = 0.0;
    double originYnm = 0.0;
    double nmPerPixel = 100.0;
};

// Fills all polygons of one GDS layer into a binary mask using the non-zero
// winding rule. GDSII keyholes are preserved by the orientation of their loops.
bool rasterizeLayer(const std::vector<const gdsio::Polygon*>& polygons, double dbuToNm,
                    const Grid& grid, std::vector<uint8_t>& mask, std::string& error);

} // namespace raster
