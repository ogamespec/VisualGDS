#include "netlist_extract.h"
#include "polygon_raster.h"
#include "i18n.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <locale>
#include <limits>
#include <map>
#include <numeric>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace netlist {
namespace {

using RasterGrid = raster::Grid;
using raster::rasterizeLayer;

struct ComponentInfo {
    int x0 = 0;
    int y0 = 0;
    int x1 = -1;
    int y1 = -1;
    int area = 0;
};

struct LabelMap {
    std::vector<uint16_t> labels;
    std::vector<ComponentInfo> info; // index 0 is unused/background

    int count() const { return (int)info.size() - 1; }
};

struct UnionFind {
    std::vector<int> parent;
    std::vector<int> rank;

    explicit UnionFind(int count) : parent((size_t)count), rank((size_t)count, 0) {
        std::iota(parent.begin(), parent.end(), 0);
    }
    int find(int value) {
        while (parent[(size_t)value] != value) {
            parent[(size_t)value] = parent[(size_t)parent[(size_t)value]];
            value = parent[(size_t)value];
        }
        return value;
    }
    void unite(int a, int b) {
        a = find(a);
        b = find(b);
        if (a == b) return;
        if (rank[(size_t)a] < rank[(size_t)b]) std::swap(a, b);
        parent[(size_t)b] = a;
        if (rank[(size_t)a] == rank[(size_t)b]) ++rank[(size_t)a];
    }
};

bool labelComponents(const std::vector<uint8_t>& mask, int width, int height, LabelMap& out,
                     std::string& error) {
    const size_t pixelCount = (size_t)width * (size_t)height;
    out.labels.assign(pixelCount, 0);
    out.info.clear();
    out.info.push_back(ComponentInfo{});
    if (pixelCount == 0) return true;
    std::vector<uint32_t> queue;
    queue.reserve(4096);
    uint32_t nextId = 1;
    for (uint32_t start = 0; start < (uint32_t)pixelCount; ++start) {
        if (!mask[start] || out.labels[start] != 0) continue;
        if (nextId > 65535u) {
            error = tr("слишком много связных областей для 16-битных меток; увеличьте шаг растра");
            return false;
        }
        queue.clear();
        queue.push_back(start);
        out.labels[start] = (uint16_t)nextId;
        ComponentInfo info;
        info.x0 = width;
        info.y0 = height;
        info.x1 = -1;
        info.y1 = -1;
        size_t head = 0;
        while (head < queue.size()) {
            const uint32_t index = queue[head++];
            const int x = (int)(index % (uint32_t)width);
            const int y = (int)(index / (uint32_t)width);
            info.x0 = std::min(info.x0, x);
            info.y0 = std::min(info.y0, y);
            info.x1 = std::max(info.x1, x);
            info.y1 = std::max(info.y1, y);
            ++info.area;
            for (int dy = -1; dy <= 1; ++dy) {
                const int ny = y + dy;
                if (ny < 0 || ny >= height) continue;
                for (int dx = -1; dx <= 1; ++dx) {
                    if (dx == 0 && dy == 0) continue;
                    const int nx = x + dx;
                    if (nx < 0 || nx >= width) continue;
                    const uint32_t neighbor = (uint32_t)(ny * width + nx);
                    if (mask[neighbor] && out.labels[neighbor] == 0) {
                        out.labels[neighbor] = (uint16_t)nextId;
                        queue.push_back(neighbor);
                    }
                }
            }
        }
        out.info.push_back(info);
        ++nextId;
    }
    return true;
}

BBox rasterToGds(const ComponentInfo& info, const RasterGrid& grid) {
    BBox bbox;
    if (info.x1 < info.x0 || info.y1 < info.y0) return bbox;
    const double scale = grid.nmPerPixel;
    bbox.x0 = (grid.originXnm + (double)info.x0 * scale) * 1e-3;
    bbox.x1 = (grid.originXnm + (double)(info.x1 + 1) * scale) * 1e-3;
    bbox.y0 = (grid.originYnm - (double)(info.y1 + 1) * scale) * 1e-3;
    bbox.y1 = (grid.originYnm - (double)info.y0 * scale) * 1e-3;
    bbox.valid = true;
    return bbox;
}

BBox rasterBBox(const ComponentInfo& info) {
    BBox bbox;
    if (info.x1 < info.x0 || info.y1 < info.y0) return bbox;
    bbox.x0 = info.x0;
    bbox.y0 = info.y0;
    bbox.x1 = info.x1;
    bbox.y1 = info.y1;
    bbox.valid = true;
    return bbox;
}

struct ViaInfo {
    std::vector<uint16_t> activeLabels;
    std::vector<uint16_t> polyLabels;
    std::vector<uint16_t> metalLabels;
    std::vector<uint16_t> channelLabels;
    int channelPixels = 0;
    int pixels = 0;
    int vddRailPixels = 0;
    int gndRailPixels = 0;
    int vddViaPixels = 0;
    int gndViaPixels = 0;
    int buriedLayerPixels = 0; // contact marks drawn on the dedicated buried layer
};

struct DeviceTemp {
    int channel = 0;
    int gateComponent = 0;
    int sourceComponent = 0;
    int drainComponent = 0;
    int gateNode = 0;
    int sourceNode = 0;
    int drainNode = 0;
    bool pmos = false;
    bool gateTied = false;
    bool sourceDrainTied = false;
    bool depletionCandidate = false;
    bool pullupLoad = false;
    PowerRole sourcePower = PowerRole::None;
    ComponentInfo info;
};

void sortUnique(std::vector<uint16_t>& values) {
    std::sort(values.begin(), values.end());
    values.erase(std::unique(values.begin(), values.end()), values.end());
}

void addAssumption(Extraction& extraction, const std::string& text) {
    extraction.assumptions.push_back(tr(text.c_str()));
}

} // namespace

bool extract(const gdsio::Library& library, const Options& options, Extraction& extraction,
             std::string& error) {
    extraction = Extraction{};
    extraction.sourcePath = options.sourcePath;
    extraction.cellName = library.topCell;
    extraction.libraryName = library.name;
    extraction.dbuMeters = library.dbuMeters;
    extraction.layers = options.layers;
    extraction.nmPerPixel = options.nmPerPixel;
    if (!(options.nmPerPixel > 0.0)) {
        error = tr("недопустимый шаг растра");
        return false;
    }
    if (!(library.dbuMeters > 0.0)) {
        error = tr("не удалось определить базу данных GDS (UNITS)");
        return false;
    }
    const double dbuToNm = library.dbuMeters * 1e9;

    extraction.issues.clear();
    extraction.assumptions.clear();
    auto addIssue = [&](Issue::Severity severity, const std::string& category, const std::string& message,
                        const std::string& hint, int layerA, int layerB, const std::string& location,
                        bool hasLocation, BBox gds, BBox raster, int channel = 0, int via = 0,
                        int device = 0, int net = 0) {
        Issue issue;
        issue.severity = severity;
        issue.category = category;
        (void)location;
        issue.message = tr(message.c_str());
        issue.hint = tr(hint.c_str());
        issue.layerA = layerA;
        issue.layerB = layerB;
        issue.gdsUm = gds;
        issue.raster = raster;
        issue.channel = channel;
        issue.via = via;
        issue.device = device;
        issue.net = net;
        (void)hasLocation;
        extraction.issues.push_back(std::move(issue));
        if (severity == Issue::Severity::Error) ++extraction.counts.errors;
        else if (severity == Issue::Severity::Warning) ++extraction.counts.warnings;
        else ++extraction.counts.infos;
    };
    auto addIssueNoLocation = [&](Issue::Severity severity, const std::string& category,
                                  const std::string& message, const std::string& hint,
                                  int layerA = -1, int layerB = -1) {
        addIssue(severity, category, message, hint, layerA, layerB, "", false, BBox{}, BBox{});
    };

    for (const std::string& warning : library.warnings) {
        addIssueNoLocation(Issue::Severity::Warning, "gds_loader", warning,
                           "Проверьте исходный GDS и повторите импорт.");
    }
    if (!library.texts.empty()) {
        addIssueNoLocation(Issue::Severity::Info, "text_labels_unmapped",
                           trf("В GDS найдено TEXT-элементов: %d; они пока не используются для имён цепей и портов.",
                               (int)library.texts.size()),
                           "Для автоматического именования цепей потребуется слой текстовых меток.");
    }

    const LayerMap& layers = options.layers;
    const bool powerAware = options.powerAware;
    std::array<int, 6> relevant = {layers.diffusion, layers.pockets, layers.poly, layers.metal, layers.via,
                                   layers.buriedLayer};
    std::unordered_map<int, std::vector<const gdsio::Polygon*>> byLayer;
    std::vector<const gdsio::Polygon*> vddRailPolygons;
    std::vector<const gdsio::Polygon*> gndRailPolygons;
    std::vector<const gdsio::Polygon*> vddViaPolygons;
    std::vector<const gdsio::Polygon*> gndViaPolygons;
    std::set<int> allLayers;
    std::array<int, 6> layerPolygonCounts{};
    for (const gdsio::Polygon& polygon : library.polygons) {
        allLayers.insert(polygon.layer);
        if (powerAware) {
            // Power rails share the metal layer number and differ by datatype;
            // color-coded power vias carry the same datatypes on the via layer.
            if (polygon.layer == layers.metal && polygon.datatype == layers.vddDatatype) {
                vddRailPolygons.push_back(&polygon);
            } else if (polygon.layer == layers.metal && polygon.datatype == layers.gndDatatype) {
                gndRailPolygons.push_back(&polygon);
            }
            if (polygon.layer == layers.via && polygon.datatype == layers.vddDatatype) {
                vddViaPolygons.push_back(&polygon);
            } else if (polygon.layer == layers.via && polygon.datatype == layers.gndDatatype) {
                gndViaPolygons.push_back(&polygon);
            }
        }
        for (int i = 0; i < (int)relevant.size(); ++i) {
            if (polygon.layer == relevant[(size_t)i]) {
                byLayer[polygon.layer].push_back(&polygon);
                ++layerPolygonCounts[(size_t)i];
                break;
            }
        }
    }
    extraction.counts.polygons = (int)library.polygons.size();
    extraction.counts.layers = (int)allLayers.size();
    auto polygonsOn = [&](int layer) -> const std::vector<const gdsio::Polygon*>* {
        auto it = byLayer.find(layer);
        return it == byLayer.end() ? nullptr : &it->second;
    };

    const bool hasDiffusion = layerPolygonCounts[0] > 0 && polygonsOn(layers.diffusion);
    const bool hasPoly = layerPolygonCounts[2] > 0 && polygonsOn(layers.poly);
    const bool hasMetal = layerPolygonCounts[3] > 0 && polygonsOn(layers.metal);
    const bool hasVias = (layerPolygonCounts[4] > 0 || layerPolygonCounts[5] > 0) &&
                         (polygonsOn(layers.via) || polygonsOn(layers.buriedLayer));
    const bool hasPockets = layerPolygonCounts[1] > 0 && polygonsOn(layers.pockets) != nullptr;

    if (!hasDiffusion || !hasPoly) {
        error = tr("не найдены обязательные слои: ");
        if (!hasDiffusion) error += trf("diffusion (слой %d) ", layers.diffusion);
        if (!hasPoly) error += trf("poly (слой %d)", layers.poly);
        return false;
    }
    if (!hasMetal) {
        addIssueNoLocation(Issue::Severity::Error, "layer_missing",
                           trf("Не найдены полигоны metal (слой %d). Межсоединения через металл не будут извлечены.",
                               layers.metal),
                           "Проверьте соответствие номеров слоёв в GDS.", layers.metal);
    }
    if (!hasVias) {
        addIssueNoLocation(Issue::Severity::Error, "layer_missing",
                           trf("Не найдены полигоны vias (слой %d). Связи между слоями не будут извлечены.",
                               layers.via),
                           "Проверьте соответствие номеров слоёв в GDS.", layers.via);
    }

    addAssumption(extraction, trf("Шаг растра при извлечении: %g нм/пиксель.", options.nmPerPixel));
    addAssumption(extraction,
                  hasPockets ? (options.wellMode == WellMode::PmosInside
                                    ? "Диффузия внутри pockets считается pMOS, снаружи — nMOS."
                                    : "Диффузия внутри pockets считается nMOS, снаружи — pMOS.")
                             : "Слой pockets отсутствует; все транзисторы считаются nMOS.");
    addAssumption(extraction, "Bulk nMOS подключён к внешнему узлу VSS, bulk pMOS — к VDD.");
    addAssumption(extraction,
                  "Тип обогащённый/обеднённый по геометрии не определяется: устройства с затвором, "
                  "соединённым с истоком/стоком, помечены флагом depletionCandidate.");
    if (powerAware) {
        addAssumption(extraction,
                      "Семантика питания: datatype 1 = VDD, datatype 2 = GND на слоях metal и via "
                      "(красные виасы = VDD, зелёные = GND). Диффузия под шиной/виасом питания "
                      "становится истоком (Source) транзистора.");
    } else {
        addAssumption(extraction,
                      "VDD/VSS и внешние порты по геометрии не назначаются; имена цепей — N1, N2, ... "
                      "по убыванию числа подключений.");
    }
    addAssumption(extraction,
                  "Каналы, полностью перекрытые buried-контактом, считаются контактом poly-diffusion, "
                  "а не транзисторами.");

    double minXnm = std::numeric_limits<double>::max();
    double minYnm = std::numeric_limits<double>::max();
    double maxXnm = std::numeric_limits<double>::lowest();
    double maxYnm = std::numeric_limits<double>::lowest();
    for (const auto& entry : byLayer) {
        for (const gdsio::Polygon* polygon : entry.second) {
            for (const gdsio::Point& p : polygon->points) {
                const double xnm = p.x * dbuToNm;
                const double ynm = p.y * dbuToNm;
                minXnm = std::min(minXnm, xnm);
                minYnm = std::min(minYnm, ynm);
                maxXnm = std::max(maxXnm, xnm);
                maxYnm = std::max(maxYnm, ynm);
            }
        }
    }
    if (!(maxXnm >= minXnm) || !(maxYnm >= minYnm)) {
        error = tr("не удалось вычислить границы слоёв");
        return false;
    }
    const double scale = options.nmPerPixel;
    RasterGrid grid;
    grid.nmPerPixel = scale;
    grid.originXnm = std::floor(minXnm / scale) * scale - scale;
    grid.originYnm = std::ceil(maxYnm / scale) * scale + scale;
    const double widthValue = std::ceil((maxXnm - grid.originXnm) / scale) + 1.0;
    const double heightValue = std::ceil((grid.originYnm - minYnm) / scale) + 1.0;
    if (!(widthValue > 0.0) || !(heightValue > 0.0) || widthValue > 200000.0 || heightValue > 200000.0) {
        error = tr("слишком большой растровый холст; увеличьте шаг растра");
        return false;
    }
    grid.width = (int)widthValue;
    grid.height = (int)heightValue;
    const size_t pixelCount = (size_t)grid.width * (size_t)grid.height;
    if (pixelCount > options.maxRasterPixels) {
        error = trf("растровый холст %d×%d превышает лимит; увеличьте шаг растра (--nm-per-px)", grid.width,
                    grid.height);
        return false;
    }
    extraction.rasterWidth = grid.width;
    extraction.rasterHeight = grid.height;
    extraction.originXnm = grid.originXnm;
    extraction.originYnm = grid.originYnm;

    const std::vector<const gdsio::Polygon*>* polyPolygons = polygonsOn(layers.poly);
    const std::vector<const gdsio::Polygon*>* diffusionPolygons = polygonsOn(layers.diffusion);
    const std::vector<const gdsio::Polygon*> noPolygons;
    const std::vector<const gdsio::Polygon*>* metalPolygons = polygonsOn(layers.metal);
    const std::vector<const gdsio::Polygon*>* viaPolygons = polygonsOn(layers.via);
    const std::vector<const gdsio::Polygon*>* pocketPolygons = polygonsOn(layers.pockets);
    if (!metalPolygons) metalPolygons = &noPolygons;
    if (!viaPolygons) viaPolygons = &noPolygons;
    // Buried contacts live on their own layer: their polygons join the via
    // mask so the components are found, a separate mask records the origin.
    std::vector<const gdsio::Polygon*> mergedViaPolygons(*viaPolygons);
    if (const std::vector<const gdsio::Polygon*>* buriedPolygons = polygonsOn(layers.buriedLayer)) {
        mergedViaPolygons.insert(mergedViaPolygons.end(), buriedPolygons->begin(), buriedPolygons->end());
    }

    std::vector<uint8_t> diffusionMask;
    std::vector<uint8_t> polyMask;
    if (!rasterizeLayer(*diffusionPolygons, dbuToNm, grid, diffusionMask, error)) return false;
    if (!rasterizeLayer(*polyPolygons, dbuToNm, grid, polyMask, error)) return false;
    std::vector<uint8_t> activeMask(pixelCount, 0);
    std::vector<uint8_t> channelMask(pixelCount, 0);
    for (size_t i = 0; i < pixelCount; ++i) {
        const bool diff = diffusionMask[i] != 0;
        const bool poly = polyMask[i] != 0;
        activeMask[i] = diff && !poly ? 1 : 0;
        channelMask[i] = diff && poly ? 1 : 0;
    }
    std::vector<uint8_t>().swap(diffusionMask);
    LabelMap polyLabels;
    LabelMap activeLabels;
    LabelMap channelLabels;
    LabelMap metalLabels;
    LabelMap viaLabels;
    if (!labelComponents(polyMask, grid.width, grid.height, polyLabels, error)) return false;
    std::vector<uint8_t>().swap(polyMask);
    if (!labelComponents(activeMask, grid.width, grid.height, activeLabels, error)) return false;
    std::vector<uint8_t>().swap(activeMask);
    if (!labelComponents(channelMask, grid.width, grid.height, channelLabels, error)) return false;
    std::vector<uint8_t>().swap(channelMask);

    std::vector<uint8_t> emptyMask;
    if (!rasterizeLayer(*metalPolygons, dbuToNm, grid, emptyMask, error)) return false;
    if (!labelComponents(emptyMask, grid.width, grid.height, metalLabels, error)) return false;
    std::vector<uint8_t>().swap(emptyMask);
    if (!rasterizeLayer(mergedViaPolygons, dbuToNm, grid, emptyMask, error)) return false;
    if (!labelComponents(emptyMask, grid.width, grid.height, viaLabels, error)) return false;
    std::vector<uint8_t>().swap(emptyMask);
    std::vector<uint8_t> buriedMask(pixelCount, 0);
    if (const std::vector<const gdsio::Polygon*>* buriedPolygons = polygonsOn(layers.buriedLayer)) {
        if (!rasterizeLayer(*buriedPolygons, dbuToNm, grid, buriedMask, error)) return false;
    }

    std::vector<uint8_t> pocketMask(pixelCount, 0);
    if (pocketPolygons) {
        if (!rasterizeLayer(*pocketPolygons, dbuToNm, grid, pocketMask, error)) return false;
    }

    // Thin power masks on top of the shared conductor masks: rails mark which
    // metal pixels belong to VDD/GND, colored via masks mark power vias drawn
    // without explicit rails.
    std::vector<uint8_t> vddRailMask(pixelCount, 0);
    std::vector<uint8_t> gndRailMask(pixelCount, 0);
    std::vector<uint8_t> vddViaMask(pixelCount, 0);
    std::vector<uint8_t> gndViaMask(pixelCount, 0);
    const bool hasPowerMasks = powerAware &&
        (!vddRailPolygons.empty() || !gndRailPolygons.empty() ||
         !vddViaPolygons.empty() || !gndViaPolygons.empty());
    if (powerAware) {
        if (!vddRailPolygons.empty() &&
            !rasterizeLayer(vddRailPolygons, dbuToNm, grid, vddRailMask, error)) return false;
        if (!gndRailPolygons.empty() &&
            !rasterizeLayer(gndRailPolygons, dbuToNm, grid, gndRailMask, error)) return false;
        if (!vddViaPolygons.empty() &&
            !rasterizeLayer(vddViaPolygons, dbuToNm, grid, vddViaMask, error)) return false;
        if (!gndViaPolygons.empty() &&
            !rasterizeLayer(gndViaPolygons, dbuToNm, grid, gndViaMask, error)) return false;
    }

    extraction.counts.activeComponents = activeLabels.count();
    extraction.counts.polyComponents = polyLabels.count();
    extraction.counts.metalComponents = metalLabels.count();
    extraction.counts.viaComponents = viaLabels.count();
    extraction.counts.channelComponents = channelLabels.count();

    const int channelCount = channelLabels.count();
    std::vector<uint16_t> channelPoly((size_t)channelCount + 1u, 0);
    std::vector<uint8_t> channelInPocket((size_t)channelCount + 1u, 0);
    std::vector<int> channelPixels((size_t)channelCount + 1u, 0);
    std::vector<int> channelPocketPixels((size_t)channelCount + 1u, 0);
    for (size_t i = 0; i < pixelCount; ++i) {
        const uint16_t c = channelLabels.labels[i];
        if (c == 0) continue;
        if (channelPoly[c] == 0) {
            channelPoly[c] = polyLabels.labels[i];
        }
        ++channelPixels[c];
        if (pocketMask[i]) ++channelPocketPixels[c];
    }
    for (int c = 1; c <= channelCount; ++c) {
        channelInPocket[(size_t)c] = (channelPixels[(size_t)c] > 0 &&
                                     channelPocketPixels[(size_t)c] * 2 >= channelPixels[(size_t)c]) ? 1 : 0;
    }
    std::vector<uint8_t>().swap(pocketMask);

    std::vector<std::vector<uint16_t>> channelActive((size_t)channelCount + 1u);
    for (int y = 0; y < grid.height; ++y) {
        for (int x = 0; x < grid.width; ++x) {
            const size_t index = (size_t)y * (size_t)grid.width + (size_t)x;
            const uint16_t c = channelLabels.labels[index];
            if (c == 0) continue;
            auto addActive = [&](int nx, int ny) {
                if (nx < 0 || ny < 0 || nx >= grid.width || ny >= grid.height) return;
                const uint16_t a = activeLabels.labels[(size_t)ny * (size_t)grid.width + (size_t)nx];
                if (a == 0) return;
                auto& list = channelActive[(size_t)c];
                if (std::find(list.begin(), list.end(), a) == list.end()) list.push_back(a);
            };
            addActive(x - 1, y);
            addActive(x + 1, y);
            addActive(x, y - 1);
            addActive(x, y + 1);
        }
    }

    const int metalComponentCount = metalLabels.count();
    std::vector<uint8_t> metalVddRole((size_t)metalComponentCount + 1u, 0);
    std::vector<uint8_t> metalGndRole((size_t)metalComponentCount + 1u, 0);
    std::vector<ViaInfo> viaInfo((size_t)viaLabels.count() + 1u);
    for (size_t i = 0; i < pixelCount; ++i) {
        const uint16_t m = metalLabels.labels[i];
        if (m != 0) {
            if (vddRailMask[i]) metalVddRole[(size_t)m] = 1;
            if (gndRailMask[i]) metalGndRole[(size_t)m] = 1;
        }
        const uint16_t v = viaLabels.labels[i];
        if (v == 0) continue;
        ViaInfo& info = viaInfo[v];
        ++info.pixels;
        if (buriedMask[i]) ++info.buriedLayerPixels;
        if (vddRailMask[i]) ++info.vddRailPixels;
        if (gndRailMask[i]) ++info.gndRailPixels;
        if (vddViaMask[i]) ++info.vddViaPixels;
        if (gndViaMask[i]) ++info.gndViaPixels;
        const uint16_t a = activeLabels.labels[i];
        if (a != 0) info.activeLabels.push_back(a);
        const uint16_t p = polyLabels.labels[i];
        if (p != 0) info.polyLabels.push_back(p);
        if (m != 0) info.metalLabels.push_back(m);
        const uint16_t c = channelLabels.labels[i];
        if (c != 0) {
            info.channelLabels.push_back(c);
            ++info.channelPixels;
        }
    }

    const int activeCount = activeLabels.count();
    const int polyCount = polyLabels.count();
    const int metalCount = metalLabels.count();
    const int nodeCount = activeCount + polyCount + metalCount;
    auto activeNode = [&](uint16_t label) { return (int)label - 1; };
    auto polyNode = [&](uint16_t label) { return activeCount + (int)label - 1; };
    auto metalNode = [&](uint16_t label) { return activeCount + polyCount + (int)label - 1; };
    UnionFind unionFind(nodeCount);
    // Power seeds: per-node flags that later propagate to union-find roots.
    std::vector<uint8_t> nodeVddSeed((size_t)nodeCount, 0);
    std::vector<uint8_t> nodeGndSeed((size_t)nodeCount, 0);
    // Color-via membership (datatype on the via layer) — roots seeded this way
    // merge into one virtual rail when the set draws no explicit vdd/gnd.
    std::vector<uint8_t> nodeColorVddSeed((size_t)nodeCount, 0);
    std::vector<uint8_t> nodeColorGndSeed((size_t)nodeCount, 0);
    // Poly components tied to diffusion by a buried contact: their channels at
    // a diffusion end are depletion pull-ups, not layout errors.
    std::vector<uint8_t> polyBuriedTie((size_t)polyCount + 1u, 0);
    auto seedNode = [&](int node, bool vdd, bool gnd, bool colorVdd = false, bool colorGnd = false) {
        if (vdd) nodeVddSeed[(size_t)node] = 1;
        if (gnd) nodeGndSeed[(size_t)node] = 1;
        if (colorVdd) nodeColorVddSeed[(size_t)node] = 1;
        if (colorGnd) nodeColorGndSeed[(size_t)node] = 1;
    };
    auto seedNodeColor = [&](int node, bool vdd, bool gnd) {
        if (vdd) nodeColorVddSeed[(size_t)node] = 1;
        if (gnd) nodeColorGndSeed[(size_t)node] = 1;
    };
    // Metal components carrying rail pixels seed their node directly: an
    // explicit vdd/gnd rail is a supply net by definition.
    for (int m = 1; m <= metalComponentCount; ++m) {
        if (metalVddRole[(size_t)m]) nodeVddSeed[(size_t)metalNode((uint16_t)m)] = 1;
        if (metalGndRole[(size_t)m]) nodeGndSeed[(size_t)metalNode((uint16_t)m)] = 1;
    }
    std::vector<uint8_t> buriedChannel((size_t)channelCount + 1u, 0);
    std::vector<uint16_t> buriedChannelList;
    std::vector<uint16_t> tapActiveLabels;
    int buriedViaCount = 0;
    int metalContactCount = 0;
    int tapDiffusionCount = 0;
    int powerTapCount = 0;
    int polyDiffContactCount = 0;

    for (int v = 1; v <= viaLabels.count(); ++v) {
        ViaInfo& info = viaInfo[(size_t)v];
        sortUnique(info.activeLabels);
        sortUnique(info.polyLabels);
        sortUnique(info.metalLabels);
        sortUnique(info.channelLabels);
        const bool hasActive = !info.activeLabels.empty();
        const bool hasPoly = !info.polyLabels.empty();
        const bool hasMetal = !info.metalLabels.empty();
        const bool hasChannel = !info.channelLabels.empty();
        // A contact drawn on the buried layer is a buried contact by
        // origin; for plain via marks keep the channel-overlap heuristic.
        const bool buried = info.pixels > 0 && ((info.buriedLayerPixels * 2 >= info.pixels) ||
                                                info.channelPixels * 2 >= info.pixels);
        const ComponentInfo& viaStats = viaLabels.info[(size_t)v];
        auto issueLocation = [&]() {
            char buffer[160];
            const BBox gds = rasterToGds(viaStats, grid);
            std::snprintf(buffer, sizeof(buffer), trFmt("via #%d, GDS bbox %.3f..%.3f × %.3f..%.3f мкм"),
                          v, gds.x0, gds.x1, gds.y0, gds.y1);
            return std::string(buffer);
        };
        // Power role of a metal contact: its own color datatype (red = VDD,
        // green = GND) or a rail pixel under it (explicit vdd/gnd metal layers).
        const bool railVdd = powerAware && info.vddRailPixels > 0;
        const bool railGnd = powerAware && info.gndRailPixels > 0;
        const bool colorVdd = powerAware && info.vddViaPixels > 0;
        const bool colorGnd = powerAware && info.gndViaPixels > 0;
        const bool seedVdd = railVdd || colorVdd;
        const bool seedGnd = railGnd || colorGnd;
        // A contact mark lying under a VDD and a GND rail at once cannot be a
        // metal contact: it would short the supplies. It is read as a buried
        // contact then (the 2C02G word-line straps are long buried contacts
        // crossing several rails).
        const bool railConflict = railVdd && railGnd && info.buriedLayerPixels * 2 < info.pixels;
        if (railConflict) {
            addIssue(Issue::Severity::Warning, "via_rail_conflict",
                     "Контакт лежит под шинами VDD и GND одновременно: считан buried-контактом (poly с диффузией), металл над ним игнорируется.",
                     "Проверьте маски vdd/gnd и контактов в этом месте.", layers.via, -1,
                     issueLocation(), true, rasterToGds(viaStats, grid), rasterBBox(viaStats), 0, v);
        }
        if (buried || railConflict) {
            ++buriedViaCount;
            for (uint16_t c : info.channelLabels) {
                if (!buriedChannel[c]) {
                    buriedChannel[c] = 1;
                    buriedChannelList.push_back(c);
                }
            }
            // Buried contacts connect poly with the diffusion on both sides of
            // the contact. Metal drawn above the contact is ignored, rails
            // included: a buried contact is not a via, so it ties neither its
            // poly nor its diffusion to VDD/GND. (The 2C02G word lines end in
            // one long buried contact running under a VDD and three GND
            // rails; seeding from them shorted the supplies through poly.)
            continue;
        }

        if (info.pixels == 0) continue;
        if (!hasActive && !hasPoly && !hasMetal) {
            addIssue(Issue::Severity::Error, "via_unconnected",
                     "Via не касается ни одного проводящего слоя.",
                     "Проверьте положение via относительно diffusion/poly/metal.", layers.via, -1,
                     issueLocation(), true, rasterToGds(viaStats, grid), rasterBBox(viaStats), 0, v);
        } else if (hasMetal && (hasActive || hasPoly)) {
            ++metalContactCount;
            if (hasChannel && info.channelPixels * 2 < info.pixels) {
                addIssue(Issue::Severity::Warning, "via_channel_overlap",
                         "Metal-via частично пересекает канал diffusion/poly.",
                         "Проверьте, не должен ли этот контакт быть buried-контактом.", layers.via, -1,
                         issueLocation(), true, rasterToGds(viaStats, grid), rasterBBox(viaStats), 0, v);
            }
            if (hasMetal) {
                // Use the first metal component as the anchor; all overlapping
                // metal/poly/active components are connected by this via.
                const int anchor = metalNode(info.metalLabels.front());
                for (uint16_t a : info.activeLabels) unionFind.unite(anchor, activeNode(a));
                for (uint16_t p : info.polyLabels) unionFind.unite(anchor, polyNode(p));
                for (uint16_t m : info.metalLabels) unionFind.unite(anchor, metalNode(m));
                if (seedVdd || seedGnd) {
                    seedNode(anchor, seedVdd, seedGnd, colorVdd, colorGnd);
                    for (uint16_t a : info.activeLabels) seedNode(activeNode(a), seedVdd, seedGnd, colorVdd, colorGnd);
                    for (uint16_t p : info.polyLabels) seedNode(polyNode(p), seedVdd, seedGnd, colorVdd, colorGnd);
                    for (uint16_t m : info.metalLabels) seedNode(metalNode(m), seedVdd, seedGnd, colorVdd, colorGnd);
                }
            }
        } else if (hasActive && hasPoly && !hasMetal) {
            // Poly to diffusion without metal is a buried contact: a normal
            // connection, not a defect. Counted in the poly_diffusion_contacts
            // note.
            ++polyDiffContactCount;
            const int anchor = activeNode(info.activeLabels.front());
            for (uint16_t a : info.activeLabels) unionFind.unite(anchor, activeNode(a));
            for (uint16_t p : info.polyLabels) unionFind.unite(anchor, polyNode(p));
            if (seedVdd || seedGnd) {
                seedNode(anchor, seedVdd, seedGnd, colorVdd, colorGnd);
                for (uint16_t a : info.activeLabels) seedNode(activeNode(a), seedVdd, seedGnd, colorVdd, colorGnd);
                for (uint16_t p : info.polyLabels) seedNode(polyNode(p), seedVdd, seedGnd, colorVdd, colorGnd);
            }
        } else if (hasActive && !hasMetal && !hasPoly) {
            ++tapDiffusionCount;
            if (seedVdd || seedGnd) {
                // A power via landing directly on diffusion ties that region
                // (and the transistor source it becomes) to its rail.
                ++powerTapCount;
                for (uint16_t a : info.activeLabels) {
                    tapActiveLabels.push_back(a);
                    seedNode(activeNode(a), seedVdd, seedGnd, colorVdd, colorGnd);
                }
            } else {
                for (uint16_t a : info.activeLabels) tapActiveLabels.push_back(a);
            }
        } else if (hasPoly && !hasMetal && !hasActive) {
            addIssue(Issue::Severity::Error, "via_poly_only",
                     "Via касается только poly; metal или diffusion отсутствуют.",
                     "Проверьте маску vias и перекрытие metal/poly.", layers.via, -1,
                     issueLocation(), true, rasterToGds(viaStats, grid), rasterBBox(viaStats), 0, v);
        } else if (hasMetal && !hasActive && !hasPoly) {
            if (seedVdd || seedGnd) {
                for (uint16_t m : info.metalLabels) seedNode(metalNode(m), seedVdd, seedGnd, colorVdd, colorGnd);
            } else {
                addIssue(Issue::Severity::Error, "via_metal_only",
                         "Via касается только metal; нижний слой отсутствует.",
                         "Проверьте маску vias и перекрытие diffusion/poly.", layers.via, -1,
                         issueLocation(), true, rasterToGds(viaStats, grid), rasterBBox(viaStats), 0, v);
            }
        } else {
            addIssue(Issue::Severity::Warning, "via_ambiguous",
                     "Контакт via не удалось однозначно классифицировать.",
                     "Проверьте слои в районе via.", layers.via, -1, issueLocation(), true,
                     rasterToGds(viaStats, grid), rasterBBox(viaStats), 0, v);
        }
    }

    for (uint16_t c : buriedChannelList) {
        const uint16_t p = channelPoly[c];
        if (p == 0) continue;
        const int polyComponent = polyNode(p);
        polyBuriedTie[(size_t)p] = 1;
        for (uint16_t a : channelActive[c]) {
            unionFind.unite(polyComponent, activeNode(a));
        }
    }

    // Undrawn rails ("too lazy to draw vdd/gnd"): when the set carries no
    // explicit vdd/gnd metal, every island seeded by the same via color sits
    // on one virtual rail — merge those roots. With explicit rails drawn,
    // geometry alone defines connectivity.
    std::vector<uint8_t>().swap(buriedMask);
    const bool explicitRails = !vddRailPolygons.empty() || !gndRailPolygons.empty();
    if (powerAware && !explicitRails) {
        std::vector<uint8_t> colorRootVdd((size_t)nodeCount, 0);
        std::vector<uint8_t> colorRootGnd((size_t)nodeCount, 0);
        for (int i = 0; i < nodeCount; ++i) {
            if (nodeColorVddSeed[(size_t)i]) colorRootVdd[(size_t)unionFind.find(i)] = 1;
            if (nodeColorGndSeed[(size_t)i]) colorRootGnd[(size_t)unionFind.find(i)] = 1;
        }
        int vddAnchor = -1;
        int gndAnchor = -1;
        for (int i = 0; i < nodeCount; ++i) {
            const int root = unionFind.find(i);
            if (colorRootVdd[(size_t)root]) {
                if (vddAnchor < 0) vddAnchor = root;
                else unionFind.unite(vddAnchor, root);
            }
            if (colorRootGnd[(size_t)root]) {
                if (gndAnchor < 0) gndAnchor = root;
                else unionFind.unite(gndAnchor, root);
            }
        }
    }
    // Connect active components that are touched by substrate/well taps so
    // their nets can carry a tap count; neutral taps stay unconnected — only
    // power vias seed a supply node.
    sortUnique(tapActiveLabels);

    // Propagate power seeds to union-find roots so merged conductors inherit
    // the rail/power-via role.
    std::vector<uint8_t> rootVdd((size_t)nodeCount, 0);
    std::vector<uint8_t> rootGnd((size_t)nodeCount, 0);
    if (powerAware) {
        for (int i = 0; i < nodeCount; ++i) {
            if (nodeVddSeed[(size_t)i]) rootVdd[(size_t)unionFind.find(i)] = 1;
            if (nodeGndSeed[(size_t)i]) rootGnd[(size_t)unionFind.find(i)] = 1;
        }
    }
    auto rootPowerRole = [&](int root) {
        if (rootVdd[(size_t)root]) return PowerRole::Vdd;
        if (rootGnd[(size_t)root]) return PowerRole::Gnd;
        return PowerRole::None;
    };

    const bool pocketsPresent = hasPockets;
    std::vector<DeviceTemp> tempDevices;
    for (int c = 1; c <= channelCount; ++c) {
        if (buriedChannel[(size_t)c]) continue;
        const std::vector<uint16_t>& neighbors = channelActive[(size_t)c];
        const ComponentInfo& stats = channelLabels.info[(size_t)c];
        auto channelLocation = [&]() {
            char buffer[160];
            const BBox gds = rasterToGds(stats, grid);
            std::snprintf(buffer, sizeof(buffer), trFmt("канал #%d, GDS bbox %.3f..%.3f × %.3f..%.3f мкм"),
                          c, gds.x0, gds.x1, gds.y0, gds.y1);
            return std::string(buffer);
        };
        if (neighbors.size() == 1 && channelPoly[(size_t)c] != 0 &&
            polyBuriedTie[(size_t)channelPoly[(size_t)c]]) {
            // Depletion pull-up corner: the gate crosses the diffusion at its
            // end and ties to the drain side through a buried contact, so the
            // channel has a single diffusion region. Source sits on that
            // region, gate and drain share the poly net — a pull-up resistor.
            DeviceTemp device;
            device.channel = c;
            device.gateComponent = channelPoly[(size_t)c];
            device.sourceComponent = neighbors[0];
            device.gateNode = polyNode(device.gateComponent);
            device.sourceNode = activeNode(device.sourceComponent);
            device.drainNode = device.gateNode;
            device.pullupLoad = true;
            if (powerAware) device.sourcePower = rootPowerRole(unionFind.find(device.sourceNode));
            const bool insideWell = pocketsPresent && channelInPocket[(size_t)c];
            device.pmos = pocketsPresent
                ? (options.wellMode == WellMode::PmosInside ? insideWell : !insideWell)
                : false;
            device.info = stats;
            tempDevices.push_back(device);
            continue;
        }
        if (neighbors.size() != 2) {
            addIssue(Issue::Severity::Error, "channel_terminal_count",
                     trf("Поликремний пересекает diffusion, но число областей diffusion по сторонам канала = %d вместо 2.",
                         (int)neighbors.size()),
                     "Проверьте, что poly полностью пересекает diffusion и образует два независимых "
                     "истока/стока; возможны лишние пересечения или разрыв маски.",
                     layers.diffusion, layers.poly, channelLocation(), true,
                     rasterToGds(stats, grid), rasterBBox(stats), c);
            continue;
        }
        if (channelPoly[(size_t)c] == 0) {
            addIssue(Issue::Severity::Error, "channel_without_poly",
                     "Канал diffusion/poly не принадлежит компоненте poly.",
                     "Проверьте маску poly.", layers.poly, -1, channelLocation(), true,
                     rasterToGds(stats, grid), rasterBBox(stats), c);
            continue;
        }
        DeviceTemp device;
        device.channel = c;
        device.gateComponent = channelPoly[(size_t)c];
        device.sourceComponent = neighbors[0];
        device.drainComponent = neighbors[1];
        device.gateNode = polyNode(device.gateComponent);
        device.sourceNode = activeNode(device.sourceComponent);
        device.drainNode = activeNode(device.drainComponent);
        if (powerAware) {
            // Orient the device so that its source is the power-connected
            // side: a via/rail tying diffusion to VDD or GND marks the Source.
            const PowerRole sourceRole = rootPowerRole(unionFind.find(device.sourceNode));
            const PowerRole drainRole = rootPowerRole(unionFind.find(device.drainNode));
            bool swapSides = false;
            if (sourceRole == PowerRole::None && drainRole != PowerRole::None) swapSides = true;
            else if (sourceRole == PowerRole::Gnd && drainRole == PowerRole::Vdd) swapSides = true;
            if (swapSides) {
                std::swap(device.sourceComponent, device.drainComponent);
                std::swap(device.sourceNode, device.drainNode);
            }
            device.sourcePower = rootPowerRole(unionFind.find(device.sourceNode));
        }
        const bool insideWell = pocketsPresent && channelInPocket[(size_t)c];
        device.pmos = pocketsPresent
            ? (options.wellMode == WellMode::PmosInside ? insideWell : !insideWell)
            : false;
        device.info = stats;
        tempDevices.push_back(device);
    }

    // Assign net roots and gather usage statistics.
    std::vector<int> gateCounts((size_t)nodeCount, 0);
    std::vector<int> terminalCounts((size_t)nodeCount, 0);
    std::vector<int> tapCounts((size_t)nodeCount, 0);
    for (DeviceTemp& device : tempDevices) {
        const int gateRoot = unionFind.find(device.gateNode);
        const int sourceRoot = unionFind.find(device.sourceNode);
        const int drainRoot = unionFind.find(device.drainNode);
        ++gateCounts[(size_t)gateRoot];
        ++terminalCounts[(size_t)sourceRoot];
        ++terminalCounts[(size_t)drainRoot];
        if (gateRoot == sourceRoot || gateRoot == drainRoot) device.gateTied = true;
        if (sourceRoot == drainRoot) device.sourceDrainTied = true;
        if (device.gateTied && !pocketsPresent) device.depletionCandidate = true;
    }
    for (uint16_t a : tapActiveLabels) {
        const int root = unionFind.find(activeNode(a));
        ++tapCounts[(size_t)root];
    }
    // Mark all roots including currently unused conductive components.
    std::vector<uint8_t> rootSeen((size_t)nodeCount, 0);
    std::vector<int> roots;
    for (int i = 0; i < nodeCount; ++i) {
        const int root = unionFind.find(i);
        if (!rootSeen[(size_t)root]) {
            rootSeen[(size_t)root] = 1;
            roots.push_back(root);
        }
    }
    std::sort(roots.begin(), roots.end(), [&](int a, int b) {
        const int scoreA = terminalCounts[(size_t)a] + gateCounts[(size_t)a] + tapCounts[(size_t)a];
        const int scoreB = terminalCounts[(size_t)b] + gateCounts[(size_t)b] + tapCounts[(size_t)b];
        if (scoreA != scoreB) return scoreA > scoreB;
        return a < b;
    });
    std::vector<int> rootToNet((size_t)nodeCount, 0);
    extraction.nets.reserve(roots.size());
    int nextNetId = 1;
    int vddNamed = 0;
    int gndNamed = 0;
    for (int root : roots) {
        rootToNet[(size_t)root] = nextNetId;
        Net net;
        net.id = nextNetId;
        const PowerRole role = powerAware ? rootPowerRole(root) : PowerRole::None;
        net.power = role;
        if (role == PowerRole::Vdd) {
            ++vddNamed;
            net.name = vddNamed == 1 ? "VDD" : "VDD" + std::to_string(vddNamed);
        } else if (role == PowerRole::Gnd) {
            ++gndNamed;
            net.name = gndNamed == 1 ? "GND" : "GND" + std::to_string(gndNamed);
        } else {
            net.name = "N" + std::to_string(nextNetId);
        }
        net.terminalCount = terminalCounts[(size_t)root];
        net.gateCount = gateCounts[(size_t)root];
        net.tapCount = tapCounts[(size_t)root];
        net.isolated = net.terminalCount == 0 && net.gateCount == 0 && net.tapCount == 0;
        if (powerAware && rootVdd[(size_t)root] && rootGnd[(size_t)root]) {
            addIssueNoLocation(Issue::Severity::Error, "vdd_gnd_short",
                               trf("Цепь %s одновременно соединена с шинами VDD и GND "
                                   "(рельсы datatype 1/2 или цветные vias обоих цветов).",
                                   net.name.c_str()),
                               "Проверьте металл и vias: перекрытие шин питания замыкает питание.",
                               layers.metal, layers.via);
        }
        extraction.nets.push_back(std::move(net));
        ++nextNetId;
    }

    extraction.counts.nets = (int)extraction.nets.size();

    // Per-net raster runs for the topology overlay. The label maps are still
    // alive here; channels are skipped (transistor bodies are drawn as device
    // boxes, conductors are tinted). Past the pixel budget the capture is
    // skipped entirely so memory stays bounded.
    if (pixelCount <= options.maxGeometryPixels) {
        std::vector<int> activeNetMap((size_t)activeCount + 1u, 0);
        std::vector<int> polyNetMap((size_t)polyCount + 1u, 0);
        std::vector<int> metalNetMap((size_t)metalCount + 1u, 0);
        for (int a = 1; a <= activeCount; ++a) {
            activeNetMap[(size_t)a] = rootToNet[(size_t)unionFind.find(activeNode((uint16_t)a))];
        }
        for (int p = 1; p <= polyCount; ++p) {
            polyNetMap[(size_t)p] = rootToNet[(size_t)unionFind.find(polyNode((uint16_t)p))];
        }
        for (int m = 1; m <= metalCount; ++m) {
            metalNetMap[(size_t)m] = rootToNet[(size_t)unionFind.find(metalNode((uint16_t)m))];
        }
        std::vector<int> viaNetMap(viaLabels.count() + 1u, 0);
        for (int v = 1; v <= viaLabels.count(); ++v) {
            const ViaInfo& info = viaInfo[(size_t)v];
            int node = -1;
            if (!info.metalLabels.empty()) node = metalNode(info.metalLabels.front());
            else if (!info.polyLabels.empty()) node = polyNode(info.polyLabels.front());
            else if (!info.activeLabels.empty()) node = activeNode(info.activeLabels.front());
            if (node >= 0) viaNetMap[(size_t)v] = rootToNet[(size_t)unionFind.find(node)];
        }
        std::vector<std::vector<NetRun>> netRuns(extraction.nets.size() + 1u);
        auto addPixel = [&](int netId, int y, int x) {
            if (netId <= 0) return;
            std::vector<NetRun>& runs = netRuns[(size_t)netId];
            if (!runs.empty() && runs.back().y == y && runs.back().x1 + 1 == x) {
                runs.back().x1 = x;
            } else {
                runs.push_back(NetRun{y, x, x});
            }
        };
        for (int y = 0; y < grid.height; ++y) {
            const size_t row = (size_t)y * (size_t)grid.width;
            for (int x = 0; x < grid.width; ++x) {
                const size_t index = row + (size_t)x;
                const uint16_t a = activeLabels.labels[index];
                if (a != 0) {
                    addPixel(activeNetMap[a], y, x);
                    continue;
                }
                const uint16_t p = polyLabels.labels[index];
                if (p != 0) {
                    addPixel(polyNetMap[p], y, x);
                    continue;
                }
                const uint16_t m = metalLabels.labels[index];
                if (m != 0) {
                    addPixel(metalNetMap[m], y, x);
                    continue;
                }
                const uint16_t v = viaLabels.labels[index];
                if (v != 0) addPixel(viaNetMap[v], y, x);
            }
        }
        for (size_t i = 0; i < extraction.nets.size(); ++i) {
            Net& net = extraction.nets[i];
            std::vector<NetRun>& runs = netRuns[i + 1u];
            if (runs.empty()) continue;
            BBox bbox;
            bbox.x0 = runs.front().x0;
            bbox.y0 = runs.front().y;
            bbox.x1 = runs.front().x1;
            bbox.y1 = runs.front().y;
            for (const NetRun& run : runs) {
                bbox.x0 = std::min(bbox.x0, (double)run.x0);
                bbox.y0 = std::min(bbox.y0, (double)run.y);
                bbox.x1 = std::max(bbox.x1, (double)run.x1);
                bbox.y1 = std::max(bbox.y1, (double)run.y);
            }
            bbox.valid = true;
            net.bboxPx = bbox;
            net.runs = std::move(runs);
        }
        extraction.netGeometryCaptured = true;
    }

    extraction.devices.reserve(tempDevices.size());
    int nextDeviceId = 1;
    int gateTieCount = 0;
    int sourceDrainTieCount = 0;
    int depletionCandidateCount = 0;
    int depletionPullupCount = 0;
    for (DeviceTemp& temp : tempDevices) {
        Device device;
        device.id = nextDeviceId++;
        device.type = temp.pmos ? "pmos" : "nmos";
        device.gateComponent = temp.gateComponent;
        device.sourceComponent = temp.sourceComponent;
        device.drainComponent = temp.drainComponent;
        device.channelComponent = temp.channel;
        const int gateRoot = unionFind.find(temp.gateNode);
        const int sourceRoot = unionFind.find(temp.sourceNode);
        const int drainRoot = unionFind.find(temp.drainNode);
        device.gate = rootToNet[(size_t)gateRoot];
        device.source = rootToNet[(size_t)sourceRoot];
        device.drain = rootToNet[(size_t)drainRoot];
        device.bulk = temp.pmos ? "VDD" : "VSS";
        device.gateTied = temp.gateTied;
        device.sourceDrainTied = temp.sourceDrainTied;
        device.depletionCandidate = temp.depletionCandidate;
        device.pullupLoad = temp.pullupLoad;
        device.channelPixels = temp.info.area;
        device.sourcePower = temp.sourcePower;
        if (temp.sourcePower != PowerRole::None) ++extraction.counts.powerSources;
        device.bboxUm = rasterToGds(temp.info, grid);
        if (temp.gateTied) ++gateTieCount;
        if (temp.sourceDrainTied) {
            ++sourceDrainTieCount;
            char buffer[160];
            std::snprintf(buffer, sizeof(buffer), trFmt("устройство #%d, канал #%d, bbox %.3f..%.3f × %.3f..%.3f мкм"),
                          device.id, temp.channel, device.bboxUm.x0, device.bboxUm.x1,
                          device.bboxUm.y0, device.bboxUm.y1);
            addIssue(Issue::Severity::Warning, "device_source_drain_tied",
                     "Исток и сток транзистора оказались в одной цепи (замыкание).",
                     "Если это не намеренный MOS-конденсатор, проверьте metal/vias, соединяющие обе "
                     "стороны канала.", layers.metal, layers.via, std::string(buffer), true,
                     device.bboxUm, rasterBBox(temp.info), temp.channel, 0, device.id, device.source);
        }
        if (temp.depletionCandidate) ++depletionCandidateCount;
        if (temp.pullupLoad) ++depletionPullupCount;
        if (temp.pmos) ++extraction.counts.pmos; else ++extraction.counts.nmos;
        extraction.devices.push_back(std::move(device));
    }
    extraction.counts.transistors = (int)extraction.devices.size();
    extraction.counts.buriedContacts = (int)buriedChannelList.size();
    extraction.counts.depletionPullups = depletionPullupCount;

    sortUnique(tapActiveLabels);
    if (buriedViaCount > 0) {
        addIssueNoLocation(Issue::Severity::Info, "buried_contacts",
                           trf("Распознано buried-контактов: %d (затронуто каналов: %d). Они трактуются как "
                               "соединение poly-diffusion, а не как транзисторы.",
                               buriedViaCount, (int)buriedChannelList.size()),
                           "Если логика схемы требует наоборот, проверьте слой vias и геометрию канала.");
    }
    if (metalContactCount > 0) {
        addIssueNoLocation(Issue::Severity::Info, "metal_contacts",
                           trf("Metal-контактов: %d.", metalContactCount),
                           "");
    }
    if (tapDiffusionCount > 0) {
        addIssueNoLocation(Issue::Severity::Info, "diffusion_taps",
                           powerTapCount > 0
                               ? trf("Контактов только к diffusion: %d (из них питание по цвету/рельсу: %d). "
                                     "Нейтральные считаются substrate/well-ties и цепи не меняют.",
                                     tapDiffusionCount, powerTapCount)
                               : trf("Контактов только к diffusion: %d. Они считаются substrate/well-ties и не "
                                     "подключаются к цепи.",
                                     tapDiffusionCount),
                           "Проверьте, не отсутствуют ли metal/poly на этих контактах.");
    }
    if (polyDiffContactCount > 0) {
        addIssueNoLocation(Issue::Severity::Info, "poly_diffusion_contacts",
                           trf("Контактов poly-diffusion без metal: %d.", polyDiffContactCount),
                           "Они включены в нетлист как соединение poly-diffusion.");
    }
    if (gateTieCount > 0) {
        addIssueNoLocation(Issue::Severity::Info, "gate_tied_devices",
                           trf("Транзисторов с затвором, соединённым с истоком или стоком: %d. Они помечены в "
                               "нетлисте как depletionCandidate и могут быть обеднёнными нагрузками или "
                               "MOS-конденсаторами.",
                               gateTieCount),
                           "Для точного моделирования нужен слой имплантации/порогов.");
    }
    if (depletionCandidateCount > 0) {
        addIssueNoLocation(Issue::Severity::Info, "depletion_candidates",
                           trf("Кандидатов в depletion-транзисторы: %d.", depletionCandidateCount),
                           "Тип транзистора по геометрии не определяется; проверьте слой имплантации.");
    }
    if (depletionPullupCount > 0) {
        addIssueNoLocation(Issue::Severity::Info, "depletion_pullups",
                           trf("Depletion-подтяжек: %d — каналы у конца диффузии, где затвор связан со стоком "
                               "через buried-контакт. Исток на области diffusion, сток на сети затвора; "
                               "работают как резисторы подтяжки.",
                               depletionPullupCount),
                           "Записаны как gate-tied устройства (NMOS_DEP в SPICE).");
    }
    int powerNetCount = 0;
    for (const Net& net : extraction.nets) if (net.power != PowerRole::None) ++powerNetCount;
    if (powerNetCount > 0) {
        addIssueNoLocation(Issue::Severity::Info, "power_nets",
                           trf("Цепей питания: %d (VDD: %d, GND: %d); транзисторов с истоком на шине: %d. "
                               "Источник ориентирован на сторону питания.",
                               powerNetCount, vddNamed, gndNamed, extraction.counts.powerSources),
                           "Имена назначены по datatype 1/2 (рельсы metal) и цвету виасов "
                           "(красный = VDD, зелёный = GND).");
    } else {
        addIssueNoLocation(Issue::Severity::Info, "supplies_and_ports",
                           "VDD/VSS и внешние порты не определены по геометрии. В SPICE для bulk "
                           "используются глобальные шины VDD/VSS; все сигнальные цепи имеют имена N1, N2, ...",
                           "Для симуляции назначьте VDD/VSS и порты вручную или добавьте текстовые метки в GDS.");
    }

    int isolatedNetCount = 0;
    for (const Net& net : extraction.nets) if (net.isolated) ++isolatedNetCount;
    if (isolatedNetCount > 0) {
        addIssueNoLocation(Issue::Severity::Warning, "isolated_nets",
                           trf("Изолированных проводящих компонент без транзисторов: %d.", isolatedNetCount),
                           "Это могут быть dummy-fill, шины питания или незавершённые соединения; "
                           "проверьте нетлист.");
    }
    return true;
}

namespace {

std::string escapeJson(const std::string& value) {
    std::string result;
    result.reserve(value.size() + 8u);
    for (unsigned char c : value) {
        switch (c) {
            case '"': result += "\\\""; break;
            case '\\': result += "\\\\"; break;
            case '\b': result += "\\b"; break;
            case '\f': result += "\\f"; break;
            case '\n': result += "\\n"; break;
            case '\r': result += "\\r"; break;
            case '\t': result += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buffer[8];
                    std::snprintf(buffer, sizeof(buffer), "\\u%04x", (unsigned)c);
                    result += buffer;
                } else {
                    result += (char)c;
                }
                break;
        }
    }
    return result;
}

std::string formatFixed(double value, int precision = 3) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out.setf(std::ios::fixed, std::ios::floatfield);
    out << std::setprecision(precision) << value;
    return out.str();
}

const char* severityJson(Issue::Severity severity) {
    switch (severity) {
        case Issue::Severity::Error: return "error";
        case Issue::Severity::Warning: return "warning";
        default: return "info";
    }
}

const char* severityRussian(Issue::Severity severity) {
    switch (severity) {
        case Issue::Severity::Error: return tr("ОШИБКА");
        case Issue::Severity::Warning: return tr("ПРЕДУПРЕЖДЕНИЕ");
        default: return tr("ПРИМЕЧАНИЕ");
    }
}

std::string layerLabel(int layer, const LayerMap& layers) {
    if (layer < 0) return {};
    std::vector<std::string> names;
    if (layer == layers.diffusion) names.emplace_back("diffusion");
    if (layer == layers.pockets) names.emplace_back("pockets/well");
    if (layer == layers.poly) names.emplace_back("poly");
    if (layer == layers.metal) names.emplace_back("metal");
    if (layer == layers.via) names.emplace_back("vias");
    std::ostringstream out;
    if (names.empty()) {
        out << "слой " << layer;
    } else {
        for (size_t i = 0; i < names.size(); ++i) {
            if (i) out << "/";
            out << names[i];
        }
        out << " (" << layer << ")";
    }
    return out.str();
}

std::vector<size_t> orderedIssueIndices(const Extraction& extraction) {
    std::vector<size_t> order(extraction.issues.size());
    std::iota(order.begin(), order.end(), (size_t)0);
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        const Issue& ia = extraction.issues[a];
        const Issue& ib = extraction.issues[b];
        if (ia.severity != ib.severity) return (int)ia.severity > (int)ib.severity;
        if (ia.category != ib.category) return ia.category < ib.category;
        return a < b;
    });
    return order;
}

std::vector<const Net*> largestNets(const Extraction& extraction, size_t limit = 5) {
    std::vector<const Net*> result;
    for (const Net& net : extraction.nets) {
        if (net.terminalCount > 0) result.push_back(&net);
    }
    std::stable_sort(result.begin(), result.end(), [](const Net* a, const Net* b) {
        if (a->terminalCount != b->terminalCount) return a->terminalCount > b->terminalCount;
        return a->gateCount > b->gateCount;
    });
    if (result.size() > limit) result.resize(limit);
    return result;
}

bool writeNetlistJson(const Extraction& extraction, const std::filesystem::path& path,
                      std::string& error) {
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        error = trf("не удалось открыть для записи %s", path.string().c_str());
        return false;
    }
    const std::vector<const Net*> candidates = largestNets(extraction);
    out << "{\n";
    out << "  \"schema\": \"visualgds.netlist.v1\",\n";
    out << "  \"source\": \"" << escapeJson(extraction.sourcePath) << "\",\n";
    out << "  \"cell\": \"" << escapeJson(extraction.cellName) << "\",\n";
    out << "  \"library\": \"" << escapeJson(extraction.libraryName) << "\",\n";
    out << "  \"units\": {\"dbu_meters\": " << std::setprecision(12) << extraction.dbuMeters
        << ", \"nm_per_raster_pixel\": " << formatFixed(extraction.nmPerPixel, 3) << "},\n";
    out << "  \"raster\": {\"width\": " << extraction.rasterWidth
        << ", \"height\": " << extraction.rasterHeight
        << ", \"origin_x_nm\": " << formatFixed(extraction.originXnm, 3)
        << ", \"origin_y_nm\": " << formatFixed(extraction.originYnm, 3) << "},\n";
    out << "  \"layers\": {\"diffusion\": " << extraction.layers.diffusion
        << ", \"pockets\": " << extraction.layers.pockets
        << ", \"poly\": " << extraction.layers.poly
        << ", \"metal\": " << extraction.layers.metal
        << ", \"via\": " << extraction.layers.via << "},\n";
    out << "  \"counts\": {\n";
    out << "    \"polygons\": " << extraction.counts.polygons << ",\n";
    out << "    \"layers\": " << extraction.counts.layers << ",\n";
    out << "    \"active_components\": " << extraction.counts.activeComponents << ",\n";
    out << "    \"poly_components\": " << extraction.counts.polyComponents << ",\n";
    out << "    \"metal_components\": " << extraction.counts.metalComponents << ",\n";
    out << "    \"via_components\": " << extraction.counts.viaComponents << ",\n";
    out << "    \"channel_components\": " << extraction.counts.channelComponents << ",\n";
    out << "    \"buried_contacts\": " << extraction.counts.buriedContacts << ",\n";
    out << "    \"transistors\": " << extraction.counts.transistors << ",\n";
    out << "    \"nmos\": " << extraction.counts.nmos << ",\n";
    out << "    \"pmos\": " << extraction.counts.pmos << ",\n";
    out << "    \"nets\": " << extraction.counts.nets << ",\n";
    out << "    \"errors\": " << extraction.counts.errors << ",\n";
    out << "    \"warnings\": " << extraction.counts.warnings << ",\n";
    out << "    \"infos\": " << extraction.counts.infos << ",\n";
    out << "    \"power_sources\": " << extraction.counts.powerSources << "\n";
    out << "  },\n";
    out << "  \"bulk_nodes\": [\"VSS\", \"VDD\"],\n";
    out << "  \"ports\": [],\n";
    out << "  \"largest_nets\": [";
    for (size_t i = 0; i < candidates.size(); ++i) {
        const Net& net = *candidates[i];
        if (i) out << ", ";
        out << "{\"id\": " << net.id << ", \"name\": \"" << escapeJson(net.name)
            << "\", \"terminal_count\": " << net.terminalCount
            << ", \"gate_count\": " << net.gateCount
            << ", \"tap_count\": " << net.tapCount << "}";
    }
    out << "],\n";
    out << "  \"assumptions\": [";
    for (size_t i = 0; i < extraction.assumptions.size(); ++i) {
        if (i) out << ", ";
        out << "\"" << escapeJson(extraction.assumptions[i]) << "\"";
    }
    out << "],\n";
    out << "  \"nets\": [\n";
    for (size_t i = 0; i < extraction.nets.size(); ++i) {
        const Net& net = extraction.nets[i];
        out << "    {\"id\": " << net.id << ", \"name\": \"" << escapeJson(net.name)
            << "\", \"terminal_count\": " << net.terminalCount
            << ", \"gate_count\": " << net.gateCount
            << ", \"tap_count\": " << net.tapCount
            << ", \"isolated\": " << (net.isolated ? "true" : "false");
        if (net.power != PowerRole::None) {
            out << ", \"power\": \"" << (net.power == PowerRole::Vdd ? "vdd" : "gnd") << "\"";
        }
        out << "}";
        out << (i + 1 == extraction.nets.size() ? "\n" : ",\n");
    }
    out << "  ],\n";
    out << "  \"devices\": [\n";
    for (size_t i = 0; i < extraction.devices.size(); ++i) {
        const Device& device = extraction.devices[i];
        out << "    {\"id\": " << device.id << ", \"type\": \"" << escapeJson(device.type)
            << "\", \"gate\": " << device.gate
            << ", \"source\": " << device.source
            << ", \"drain\": " << device.drain
            << ", \"bulk\": \"" << escapeJson(device.bulk) << "\"";
        if (device.sourcePower != PowerRole::None) {
            out << ", \"source_power\": \"" << (device.sourcePower == PowerRole::Vdd ? "vdd" : "gnd") << "\"";
        }
        out << ", \"gate_tied\": " << (device.gateTied ? "true" : "false")
            << ", \"pullup\": " << (device.pullupLoad ? "true" : "false")
            << ", \"source_drain_tied\": " << (device.sourceDrainTied ? "true" : "false")
            << ", \"depletion_candidate\": " << (device.depletionCandidate ? "true" : "false")
            << ", \"channel_pixels\": " << device.channelPixels
            << ", \"channel_component\": " << device.channelComponent
            << ", \"gate_component\": " << device.gateComponent
            << ", \"source_component\": " << device.sourceComponent
            << ", \"drain_component\": " << device.drainComponent
            << ", \"bbox_um\": [" << formatFixed(device.bboxUm.x0) << ", "
            << formatFixed(device.bboxUm.y0) << ", " << formatFixed(device.bboxUm.x1) << ", "
            << formatFixed(device.bboxUm.y1) << "]}";
        out << (i + 1 == extraction.devices.size() ? "\n" : ",\n");
    }
    out << "  ]\n";
    out << "}\n";
    if (!out) {
        error = trf("ошибка записи %s", path.string().c_str());
        return false;
    }
    return true;
}

bool writeSpice(const Extraction& extraction, const std::filesystem::path& path, std::string& error) {
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        error = trf("не удалось открыть для записи %s", path.string().c_str());
        return false;
    }
    int gateTied = 0;
    int sourceDrainTied = 0;
    for (const Device& device : extraction.devices) {
        if (device.gateTied) ++gateTied;
        if (device.sourceDrainTied) ++sourceDrainTied;
    }
    out << "* VisualGDS extracted transistor netlist\n";
    out << "* Source: " << extraction.sourcePath << "\n";
    out << "* Cell: " << extraction.cellName << "\n";
    out << "* Raster resolution: " << formatFixed(extraction.nmPerPixel) << " nm/pixel\n";
    out << "* Devices: " << extraction.devices.size()
        << " (nMOS " << extraction.counts.nmos << ", pMOS " << extraction.counts.pmos << ")\n";
    out << "* Nets: " << extraction.counts.nets << "\n";
    out << "* Gate-tied devices: " << gateTied << ", source-drain tied: " << sourceDrainTied << "\n";
    out << "* NOTE: this is a flat structural netlist fragment. Add technology models,\n";
    out << "*       sources/ports and analyses before simulation.\n";
    out << "* Bulk nodes VDD/VSS are extraction assumptions, not layout-derived supplies.\n";
    out << "* Gate-tied nMOS devices in an NMOS-only process are emitted as NMOS_DEP;\n";
    out << "*       verify whether each is a depletion load or a diode-connected device.\n";
    out << "* The extraction issue list is stored next to this file.\n";
    out << ".GLOBAL VDD VSS\n";
    auto netNameById = [&](int id) {
        if (id > 0 && id <= (int)extraction.nets.size()) return extraction.nets[(size_t)id - 1].name;
        return std::string("N" + std::to_string(id));
    };
    for (const Device& device : extraction.devices) {
        const std::string model = device.depletionCandidate
            ? "NMOS_DEP"
            : (device.type == "pmos" ? "PMOS" : "NMOS");
        out << "M" << device.id << " " << netNameById(device.drain) << " " << netNameById(device.gate)
            << " " << netNameById(device.source) << " " << device.bulk << " " << model << "\n";
    }
    if (!out) {
        error = trf("ошибка записи %s", path.string().c_str());
        return false;
    }
    return true;
}

bool writeIssuesText(const Extraction& extraction, const std::filesystem::path& path,
                     std::string& error) {
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        error = trf("не удалось открыть для записи %s", path.string().c_str());
        return false;
    }
    const std::vector<size_t> order = orderedIssueIndices(extraction);
    out << tr("VisualGDS — проблемные места извлечения нетлиста\n");
    out << tr("Исходный GDS: ") << (extraction.sourcePath.empty() ? tr("<не указан>") : extraction.sourcePath) << "\n";
    out << tr("Ячейка: ") << extraction.cellName << "\n";
    out << tr("Сетка растра: ") << formatFixed(extraction.nmPerPixel) << tr(" нм/пиксель; размер ")
        << extraction.rasterWidth << "×" << extraction.rasterHeight << " px\n";
    out << tr("Слои: ") << layerLabel(extraction.layers.diffusion, extraction.layers)
        << ", " << layerLabel(extraction.layers.pockets, extraction.layers)
        << ", " << layerLabel(extraction.layers.poly, extraction.layers)
        << ", " << layerLabel(extraction.layers.metal, extraction.layers)
        << ", " << layerLabel(extraction.layers.via, extraction.layers) << "\n";
    out << tr("Исходные PNG по соглашению имён: *_diffusion.png → 1, *_pockets.png → 2, "
           "*_poly.png → 4, *_metal.png → 5, *_vias.png/*_vias_buried.png → 6.\n");
    out << tr("Транзисторы: ") << extraction.counts.transistors
        << " (nMOS " << extraction.counts.nmos << ", pMOS " << extraction.counts.pmos
        << tr("); цепи: ") << extraction.counts.nets << "\n";
    out << tr("Ошибки: ") << extraction.counts.errors
        << tr("; предупреждения: ") << extraction.counts.warnings
        << tr("; примечания: ") << extraction.counts.infos << "\n\n";
    out << tr("Координаты ниже — в GDS, мкм (bbox: x0..x1, y0..y1).\n");
    out << tr("Растровые координаты, px — пиксели сетки извлечения, а не исходного PNG.\n");
    out << tr("Для GDS из VisualGDSConvert с 1 px = 0.1 мкм: x_px = x_мкм × 10, строка PNG = H − y_мкм × 10.\n");
    out << tr("Для исправления: поправьте указанные области на исходных масках и заново\n");
    out << tr("сконвертируйте их в GDS (например, VisualGDSConvert).\n\n");

    const std::vector<const Net*> candidates = largestNets(extraction);
    if (!candidates.empty()) {
        out << tr("Крупнейшие цепи (для ручного назначения VDD/VSS/портов):\n");
        for (const Net* net : candidates) {
            out << "  " << net->name << tr(": терминалов ") << net->terminalCount
                << tr(", затворов ") << net->gateCount << tr(", taps ") << net->tapCount << "\n";
        }
        out << "\n";
    }
    for (int severity = 2; severity >= 0; --severity) {
        const Issue::Severity wanted = (Issue::Severity)severity;
        int count = 0;
        for (const Issue& issue : extraction.issues) if ((int)issue.severity == severity) ++count;
        out << severityRussian(wanted) << " (" << count << ")\n";
        int index = 0;
        char prefix = severity == 2 ? 'E' : (severity == 1 ? 'W' : 'I');
        for (size_t issueIndex : order) {
            const Issue& issue = extraction.issues[issueIndex];
            if (issue.severity != wanted) continue;
            ++index;
            out << "[" << prefix << index << "] " << issue.category << "\n";
            out << "    " << issue.message << "\n";
            if (!issue.hint.empty()) out << tr("    Подсказка: ") << issue.hint << "\n";
            if (issue.layerA >= 0 || issue.layerB >= 0) {
                out << tr("    Слои: ");
                if (issue.layerA >= 0) out << layerLabel(issue.layerA, extraction.layers);
                if (issue.layerA >= 0 && issue.layerB >= 0) out << " / ";
                if (issue.layerB >= 0) out << layerLabel(issue.layerB, extraction.layers);
                out << "\n";
            }
            if (issue.gdsUm.valid) {
                out << "    GDS bbox, мкм: x=" << formatFixed(issue.gdsUm.x0) << ".."
                    << formatFixed(issue.gdsUm.x1) << ", y=" << formatFixed(issue.gdsUm.y0)
                    << ".." << formatFixed(issue.gdsUm.y1) << "\n";
            }
            if (issue.raster.valid) {
                out << "    Растр, px: x=" << (long long)std::llround(issue.raster.x0) << ".."
                    << (long long)std::llround(issue.raster.x1) << ", y="
                    << (long long)std::llround(issue.raster.y0) << ".."
                    << (long long)std::llround(issue.raster.y1) << "\n";
            }
            if (issue.channel > 0) out << "    Канал: " << issue.channel << "\n";
            if (issue.via > 0) out << "    Via: " << issue.via << "\n";
            if (issue.device > 0) out << "    Устройство: " << issue.device << "\n";
            if (issue.net > 0) out << "    Цепь: " << issue.net << "\n";
            out << "\n";
        }
        if (count == 0) out << "    нет\n\n";
    }
    if (!extraction.assumptions.empty()) {
        out << "Допущения извлечения:\n";
        for (const std::string& assumption : extraction.assumptions) out << "  - " << assumption << "\n";
        out << "\n";
    }
    if (!out) {
        error = trf("ошибка записи %s", path.string().c_str());
        return false;
    }
    return true;
}

bool writeIssuesJson(const Extraction& extraction, const std::filesystem::path& path,
                     std::string& error) {
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        error = trf("не удалось открыть для записи %s", path.string().c_str());
        return false;
    }
    const std::vector<size_t> order = orderedIssueIndices(extraction);
    out << "{\n";
    out << "  \"schema\": \"visualgds.issues.v1\",\n";
    out << "  \"source\": \"" << escapeJson(extraction.sourcePath) << "\",\n";
    out << "  \"cell\": \"" << escapeJson(extraction.cellName) << "\",\n";
    out << "  \"counts\": {\"errors\": " << extraction.counts.errors
        << ", \"warnings\": " << extraction.counts.warnings
        << ", \"infos\": " << extraction.counts.infos << "},\n";
    out << "  \"issues\": [\n";
    for (size_t position = 0; position < order.size(); ++position) {
        const Issue& issue = extraction.issues[order[position]];
        const size_t id = position + 1;
        out << "    {\"id\": " << id << ", \"severity\": \"" << severityJson(issue.severity)
            << "\", \"category\": \"" << escapeJson(issue.category) << "\", \"message\": \""
            << escapeJson(issue.message) << "\", \"hint\": \"" << escapeJson(issue.hint) << "\"";
        out << ", \"layers\": [";
        bool firstLayer = true;
        if (issue.layerA >= 0) {
            out << issue.layerA;
            firstLayer = false;
        }
        if (issue.layerB >= 0 && issue.layerB != issue.layerA) {
            if (!firstLayer) out << ", ";
            out << issue.layerB;
        }
        out << "]";
        if (issue.gdsUm.valid) {
            out << ", \"gds_bbox_um\": [" << formatFixed(issue.gdsUm.x0) << ", "
                << formatFixed(issue.gdsUm.y0) << ", " << formatFixed(issue.gdsUm.x1) << ", "
                << formatFixed(issue.gdsUm.y1) << "]";
        } else {
            out << ", \"gds_bbox_um\": null";
        }
        if (issue.raster.valid) {
            out << ", \"raster_bbox_px\": [" << (long long)std::llround(issue.raster.x0) << ", "
                << (long long)std::llround(issue.raster.y0) << ", "
                << (long long)std::llround(issue.raster.x1) << ", "
                << (long long)std::llround(issue.raster.y1) << "]";
        } else {
            out << ", \"raster_bbox_px\": null";
        }
        out << ", \"channel\": " << issue.channel << ", \"via\": " << issue.via
            << ", \"device\": " << issue.device << ", \"net\": " << issue.net << "}";
        out << (position + 1 == order.size() ? "\n" : ",\n");
    }
    out << "  ]\n";
    out << "}\n";
    if (!out) {
        error = trf("ошибка записи %s", path.string().c_str());
        return false;
    }
    return true;
}

} // namespace

bool writeOutputs(const Extraction& extraction, const std::filesystem::path& basePath,
                  OutputPaths& paths, std::string& error) {
    error.clear();
    paths = OutputPaths{};
    if (basePath.empty()) {
        error = tr("не задан путь для выходных файлов");
        return false;
    }
    const std::filesystem::path parent = basePath.parent_path();
    if (!parent.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(parent, ec);
        if (ec) {
            error = trf("не удалось создать каталог %s", parent.string().c_str());
            return false;
        }
    }
    paths.netlistJson = basePath;
    paths.netlistJson += ".netlist.json";
    paths.spice = basePath;
    paths.spice += ".netlist.sp";
    paths.issuesText = basePath;
    paths.issuesText += ".issues.txt";
    paths.issuesJson = basePath;
    paths.issuesJson += ".issues.json";
    if (!writeNetlistJson(extraction, paths.netlistJson, error)) return false;
    if (!writeSpice(extraction, paths.spice, error)) return false;
    if (!writeIssuesText(extraction, paths.issuesText, error)) return false;
    if (!writeIssuesJson(extraction, paths.issuesJson, error)) return false;
    return true;
}

} // namespace netlist
