#pragma once

#include "gds_reader.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace pixel {

// Viewport window in layout units. Screen pixel (x, y) covers
// [left + x*s, left + (x+1)*s] by [top - (y+1)*s, top - y*s] nm (y grows down).
struct View {
    double leftNm = 0.0;
    double topNm = 0.0;
    double nmPerPixel = 1.0;
    int width = 0;
    int height = 0;
};

struct LayerStyle {
    uint32_t color = 0xFFFFFF; // 0xRRGGBB
    float opacity = 1.0f;
    bool operator==(const LayerStyle&) const = default;
};

// Exact-area rasterizer for the viewer. Every pixel gets the true fraction of
// its area covered by a slot's polygons (non-zero winding, keyhole holes
// preserved), so the picture is the mathematically exact box-filtered
// geometry at any zoom and reproduces a PNG-derived mask pixel for pixel at
// 1:1. Thin sub-pixel outlines turn into proportionally faint pixels instead
// of dropping out. Not thread-safe against setLayer/clear.
class Scene {
public:
    Scene();
    ~Scene();
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;

    void clear();
    // Size of the database unit of the polygons in nm; call before setLayer().
    void setDbuToNm(double nm);
    // Replaces slot `slot` with the flattened GDS polygons (coordinates in DBU).
    void setLayer(int slot, std::vector<gdsio::Polygon> polygons);

    bool empty() const;
    int slotCount() const;
    int polygonCount(int slot) const;
    // Layout grid pitch: GCD of the vertex offsets of all polygons, in nm.
    // 0 when it cannot be determined (non-integer coordinates or no polygons).
    double unitNm() const;

    // Exact coverage of one slot, 0..255 per pixel; `outAlpha` is resized to
    // width*height. Slots without geometry give an all-zero image. Returns
    // false when every pixel is empty.
    bool coverage(int slot, const View& view, std::vector<uint8_t>& outAlpha) const;
    // The same coverage as floats in [0, 1] (tests).
    bool coverageF(int slot, const View& view, std::vector<float>& out) const;

    // Composites the slots listed bottom-to-top in `order` (`styles` is
    // indexed by slot) into a straight-alpha RGBA image: bytes R, G, B, A.
    void render(const View& view, const std::vector<int>& order, const LayerStyle* styles,
                std::vector<uint32_t>& outRgba) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace pixel
