#include "polygon_raster.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace raster {
namespace {

struct Edge {
    double xBase = 0.0;
    double slope = 0.0;
    int startRow = 0;
    int endRowExclusive = 0;
    int direction = 1;
};

} // namespace

bool rasterizeLayer(const std::vector<const gdsio::Polygon*>& polygons, double dbuToNm,
                    const Grid& grid, std::vector<uint8_t>& mask, std::string& error) {
    (void)error;
    const int width = grid.width;
    const int height = grid.height;
    const size_t pixelCount = (size_t)width * (size_t)height;
    mask.assign(pixelCount, 0);
    if (polygons.empty()) return true;
    std::vector<std::vector<Edge>> starts((size_t)height + 1u);
    struct PixelPoint {
        double x;
        double y;
    };
    std::vector<PixelPoint> points;

    for (const gdsio::Polygon* polygon : polygons) {
        if (!polygon || polygon->points.size() < 3) continue;
        points.clear();
        points.reserve(polygon->points.size());
        for (const gdsio::Point& p : polygon->points) {
            const double xnm = p.x * dbuToNm;
            const double ynm = p.y * dbuToNm;
            points.push_back({(xnm - grid.originXnm) / grid.nmPerPixel,
                              (grid.originYnm - ynm) / grid.nmPerPixel});
        }
        double area = 0.0;
        for (size_t i = 0; i < points.size(); ++i) {
            const PixelPoint& a = points[i];
            const PixelPoint& b = points[(i + 1) % points.size()];
            area += a.x * b.y - b.x * a.y;
        }
        if (std::fabs(area) < 1e-12) continue;
        if (area < 0.0) std::reverse(points.begin(), points.end());
        for (size_t i = 0; i < points.size(); ++i) {
            const PixelPoint& a = points[i];
            const PixelPoint& b = points[(i + 1) % points.size()];
            if (std::fabs(a.y - b.y) < 1e-12) continue;
            const double slope = (b.x - a.x) / (b.y - a.y);
            const double yMin = std::min(a.y, b.y);
            const double yMax = std::max(a.y, b.y);
            int startRow = (int)std::ceil(yMin - 0.5);
            int endRowExclusive = (int)std::ceil(yMax - 0.5);
            startRow = std::max(0, std::min(height, startRow));
            endRowExclusive = std::max(0, std::min(height, endRowExclusive));
            if (startRow >= endRowExclusive) continue;
            Edge edge;
            edge.xBase = a.x + (startRow + 0.5 - a.y) * slope;
            edge.slope = slope;
            edge.startRow = startRow;
            edge.endRowExclusive = endRowExclusive;
            edge.direction = (b.y > a.y) ? 1 : -1;
            starts[(size_t)startRow].push_back(edge);
        }
    }

    std::vector<Edge> active;
    std::vector<std::pair<double, int>> events;
    for (int row = 0; row < height; ++row) {
        if (!starts[(size_t)row].empty()) {
            active.insert(active.end(), starts[(size_t)row].begin(), starts[(size_t)row].end());
            std::vector<Edge>().swap(starts[(size_t)row]);
        }
        active.erase(std::remove_if(active.begin(), active.end(),
                                    [row](const Edge& e) { return row >= e.endRowExclusive; }),
                     active.end());
        if (active.empty()) continue;
        events.clear();
        events.reserve(active.size());
        for (const Edge& edge : active) {
            const double x = edge.xBase + (row - edge.startRow) * edge.slope;
            events.emplace_back(x, edge.direction);
        }
        std::sort(events.begin(), events.end(), [](const auto& a, const auto& b) {
            if (a.first != b.first) return a.first < b.first;
            return a.second < b.second;
        });
        int winding = 0;
        double previousX = events.front().first;
        uint8_t* rowData = mask.data() + (size_t)row * (size_t)width;
        auto fillSpan = [&](double fromX, double toX) {
            if (winding == 0 || !(toX > fromX)) return;
            int startColumn = (int)std::ceil(fromX - 0.5);
            int endColumnExclusive = (int)std::ceil(toX - 0.5);
            startColumn = std::max(0, std::min(width, startColumn));
            endColumnExclusive = std::max(0, std::min(width, endColumnExclusive));
            if (startColumn < endColumnExclusive) {
                std::fill(rowData + startColumn, rowData + endColumnExclusive, (uint8_t)1);
            }
        };
        for (const auto& event : events) {
            if (winding != 0 && event.first > previousX) fillSpan(previousX, event.first);
            winding += event.second;
            previousX = event.first;
        }
    }
    return true;
}

} // namespace raster
