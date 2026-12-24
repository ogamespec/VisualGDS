#include "gds_view.h"

#include "polygon_raster.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <string>

namespace gdsview {
namespace {

constexpr int kMaxPreviewDimension = 2000;

bool containsLayer(const std::array<int, 7>& layers, int layer) {
    for (int value : layers) {
        if (value == layer) return true;
    }
    return false;
}

} // namespace

bool loadPreview(const std::filesystem::path& path, Preview& preview, std::string& error) {
    preview = Preview{};
    error.clear();

    gdsio::Library library;
    gdsio::LoadOptions loadOptions;
    if (!gdsio::load(path, library, loadOptions, error)) return false;

    preview.cellName = library.topCell;
    preview.dbuMeters = library.dbuMeters;
    preview.warnings = library.warnings;
    preview.totalPolygons = (int)library.polygons.size();
    const double dbuToNm = library.dbuMeters * 1e9;
    if (!(dbuToNm > 0.0)) {
        error = "не удалось определить базу данных GDS";
        return false;
    }

    std::array<std::vector<const gdsio::Polygon*>, 7> bySlot;
    std::set<int> allLayers;
    for (const gdsio::Polygon& polygon : library.polygons) {
        allLayers.insert(polygon.layer);
        for (int slot = 0; slot < 7; ++slot) {
            if (polygon.layer == kLayerNumbers[(size_t)slot]) {
                bySlot[(size_t)slot].push_back(&polygon);
                break;
            }
        }
    }
    preview.totalLayers = (int)allLayers.size();
    std::set<int> ignored;
    for (int layer : allLayers) {
        if (!containsLayer(kLayerNumbers, layer)) ignored.insert(layer);
    }
    preview.ignoredLayerCount = (int)ignored.size();
    for (int layer : ignored) {
        if (!preview.ignoredLayers.empty()) preview.ignoredLayers += ", ";
        preview.ignoredLayers += std::to_string(layer);
    }
    for (int slot = 0; slot < 7; ++slot) {
        preview.polygonCounts[(size_t)slot] = (int)bySlot[(size_t)slot].size();
    }

    double minX = 0.0, minY = 0.0, maxX = 0.0, maxY = 0.0;
    bool haveBounds = false;
    for (const auto& polygons : bySlot) {
        for (const gdsio::Polygon* polygon : polygons) {
            for (const gdsio::Point& p : polygon->points) {
                const double xnm = p.x * dbuToNm;
                const double ynm = p.y * dbuToNm;
                if (!haveBounds) {
                    minX = maxX = xnm;
                    minY = maxY = ynm;
                    haveBounds = true;
                } else {
                    minX = std::min(minX, xnm);
                    minY = std::min(minY, ynm);
                    maxX = std::max(maxX, xnm);
                    maxY = std::max(maxY, ynm);
                }
            }
        }
    }
    if (!haveBounds) {
        error = "в GDS нет слоёв, поддерживаемых просмотрщиком (1, 2, 4, 5, 6, 10, 11)";
        return false;
    }

    const double extentX = maxX - minX;
    const double extentY = maxY - minY;
    const double maxExtent = std::max(extentX, extentY);
    if (!(maxExtent > 0.0)) {
        error = "GDS не содержит геометрии для отображения";
        return false;
    }
    double nmPerPixel = maxExtent / (double)kMaxPreviewDimension;
    if (!(nmPerPixel > 0.0)) nmPerPixel = 1.0;

    preview.width = (int)std::ceil(extentX / nmPerPixel) + 1;
    preview.height = (int)std::ceil(extentY / nmPerPixel) + 1;
    preview.widthUm = extentX * 1e-3;
    preview.heightUm = extentY * 1e-3;
    preview.originXnm = minX;
    preview.topYnm = maxY;
    preview.nmPerPixel = nmPerPixel;
    if (preview.width <= 0 || preview.height <= 0 || preview.width > 10000 || preview.height > 10000) {
        error = "не удалось подобрать размер превью GDS";
        return false;
    }

    raster::Grid grid;
    grid.width = preview.width;
    grid.height = preview.height;
    grid.originXnm = minX;
    grid.originYnm = maxY;
    grid.nmPerPixel = nmPerPixel;
    for (int slot = 0; slot < 7; ++slot) {
        if (bySlot[(size_t)slot].empty()) {
            preview.masks[(size_t)slot].clear();
            continue;
        }
        if (!raster::rasterizeLayer(bySlot[(size_t)slot], dbuToNm, grid, preview.masks[(size_t)slot], error)) {
            return false;
        }
    }
    return true;
}

} // namespace gdsview
