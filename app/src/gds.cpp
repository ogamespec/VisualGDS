#include "gds.h"
#include "i18n.h"
#include "gds_keyhole.h"

#include <SDL3/SDL.h>

#include "clipper2/clipper.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <limits>
#include <set>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <commdlg.h>
#endif

namespace gds {
namespace {

using namespace Clipper2Lib;

std::string utf8Path(const std::filesystem::path& path) {
    const auto value = path.u8string();
    return std::string(reinterpret_cast<const char*>(value.data()), value.size());
}

std::string lowercaseAscii(std::string value) {
    for (char& c : value) {
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    }
    return value;
}

double distanceToSegment(const double px, const double py, const double ax, const double ay,
                         const double bx, const double by) {
    const double dx = bx - ax;
    const double dy = by - ay;
    if (dx == 0.0 && dy == 0.0) return std::hypot(px - ax, py - ay);
    double t = ((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy);
    t = std::clamp(t, 0.0, 1.0);
    return std::hypot(px - (ax + dx * t), py - (ay + dy * t));
}

struct Raster {
    int width = 0;
    int height = 0;
    bool hasAlpha = false;
    int groups = 0;
    long long foregroundPixels = 0;
    std::vector<uint8_t> groupMap;
    std::vector<long long> groupPixels;
    std::vector<std::array<int, 3>> groupColors; // per-group mean RGB
};

bool loadRaster(const std::filesystem::path& path, bool splitColors, const ConvertOptions& options,
                Raster& out, std::string& error) {
    const std::string pathUtf8 = utf8Path(path);
    SDL_Surface* raw = SDL_LoadPNG(pathUtf8.c_str());
    if (!raw) {
        error = std::string("SDL_LoadPNG: ") + SDL_GetError();
        return false;
    }
    SDL_Surface* image = SDL_ConvertSurface(raw, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(raw);
    if (!image) {
        error = std::string("SDL_ConvertSurface: ") + SDL_GetError();
        return false;
    }
    if (image->w <= 0 || image->h <= 0) {
        SDL_DestroySurface(image);
        error = tr("пустое изображение");
        return false;
    }
    const SDL_PixelFormatDetails* format = SDL_GetPixelFormatDetails(image->format);
    if (!format) {
        SDL_DestroySurface(image);
        error = tr("неизвестный формат пикселей");
        return false;
    }
    if (!SDL_LockSurface(image)) {
        SDL_DestroySurface(image);
        error = std::string("SDL_LockSurface: ") + SDL_GetError();
        return false;
    }

    out = Raster{};
    out.width = image->w;
    out.height = image->h;
    const size_t pixelCount = (size_t)out.width * (size_t)out.height;

    auto readPixel = [&](int x, int y, uint8_t& r, uint8_t& g, uint8_t& b, uint8_t& a) {
        const uint8_t* row = static_cast<const uint8_t*>(image->pixels) + (size_t)y * (size_t)image->pitch;
        uint32_t value = 0;
        std::memcpy(&value, row + (size_t)x * 4u, 4u);
        r = (uint8_t)((value >> format->Rshift) & 0xFFu);
        g = (uint8_t)((value >> format->Gshift) & 0xFFu);
        b = (uint8_t)((value >> format->Bshift) & 0xFFu);
        a = (uint8_t)((value >> format->Ashift) & 0xFFu);
    };

    bool anyTransparent = false;
    for (int y = 0; y < out.height && !anyTransparent; ++y) {
        for (int x = 0; x < out.width; ++x) {
            uint8_t r, g, b, a;
            readPixel(x, y, r, g, b, a);
            if (a < 250) {
                anyTransparent = true;
                break;
            }
        }
    }
    out.hasAlpha = anyTransparent;

    uint8_t bgR = 255, bgG = 255, bgB = 255;
    if (!out.hasAlpha) {
        uint8_t a = 255;
        readPixel(0, 0, bgR, bgG, bgB, a);
    }

    auto isForeground = [&](uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
        if (out.hasAlpha) return (int)a >= options.alphaThreshold;
        return std::max({std::abs((int)r - (int)bgR), std::abs((int)g - (int)bgG),
                         std::abs((int)b - (int)bgB)}) > 22;
    };

    std::array<uint64_t, 4096> binCount{};
    std::array<uint64_t, 4096> binR{};
    std::array<uint64_t, 4096> binG{};
    std::array<uint64_t, 4096> binB{};
    long long foreground = 0;
    if (splitColors) {
        for (int y = 0; y < out.height; ++y) {
            for (int x = 0; x < out.width; ++x) {
                uint8_t r, g, b, a;
                readPixel(x, y, r, g, b, a);
                if (!isForeground(r, g, b, a)) continue;
                const int bin = ((r >> 4) << 8) | ((g >> 4) << 4) | (b >> 4);
                ++binCount[(size_t)bin];
                binR[(size_t)bin] += r;
                binG[(size_t)bin] += g;
                binB[(size_t)bin] += b;
                ++foreground;
            }
        }
    }

    std::vector<std::array<int, 3>> centers;
    std::array<uint8_t, 4096> binGroup{};
    if (splitColors) {
        const int maxGroups = 8;
        const uint64_t minCount = std::max<uint64_t>(4, (uint64_t)foreground / 1000);
        std::vector<int> order(4096);
        for (int i = 0; i < 4096; ++i) order[(size_t)i] = i;
        std::sort(order.begin(), order.end(), [&](int a, int b) { return binCount[(size_t)a] > binCount[(size_t)b]; });
        for (int bin : order) {
            const uint64_t count = binCount[(size_t)bin];
            if (count == 0) break;
            if (count < minCount) break;
            std::array<int, 3> center = {
                (int)(binR[(size_t)bin] / count),
                (int)(binG[(size_t)bin] / count),
                (int)(binB[(size_t)bin] / count)
            };
            bool duplicate = false;
            for (const auto& existing : centers) {
                const int dr = center[0] - existing[0];
                const int dg = center[1] - existing[1];
                const int db = center[2] - existing[2];
                if (dr * dr + dg * dg + db * db < 72 * 72) {
                    duplicate = true;
                    break;
                }
            }
            if (!duplicate) {
                centers.push_back(center);
                if ((int)centers.size() >= maxGroups) break;
            }
        }
        if (centers.empty()) {
            // All color bins were tiny. Keep the dominant one explicitly.
            for (int bin : order) {
                if (binCount[(size_t)bin] == 0) continue;
                const uint64_t count = binCount[(size_t)bin];
                centers.push_back({(int)(binR[(size_t)bin] / count), (int)(binG[(size_t)bin] / count),
                                   (int)(binB[(size_t)bin] / count)});
                break;
            }
        }
        for (int bin = 0; bin < 4096; ++bin) {
            if (centers.empty()) {
                binGroup[(size_t)bin] = 0;
                continue;
            }
            const int r = ((bin >> 8) & 15) * 17 + 8;
            const int g = ((bin >> 4) & 15) * 17 + 8;
            const int b = (bin & 15) * 17 + 8;
            int best = 0;
            int bestDistance = std::numeric_limits<int>::max();
            for (int i = 0; i < (int)centers.size(); ++i) {
                const int dr = r - centers[(size_t)i][0];
                const int dg = g - centers[(size_t)i][1];
                const int db = b - centers[(size_t)i][2];
                const int distance = dr * dr + dg * dg + db * db;
                if (distance < bestDistance) {
                    bestDistance = distance;
                    best = i;
                }
            }
            binGroup[(size_t)bin] = (uint8_t)best;
        }
    } else {
        centers.push_back({0, 0, 0});
    }

    out.groups = std::max(1, (int)centers.size());
    out.groupPixels.assign((size_t)out.groups, 0);
    out.groupColors = centers;
    out.groupMap.assign(pixelCount, 255);
    if (!splitColors) foreground = 0;
    for (int y = 0; y < out.height; ++y) {
        for (int x = 0; x < out.width; ++x) {
            uint8_t r, g, b, a;
            readPixel(x, y, r, g, b, a);
            if (!isForeground(r, g, b, a)) continue;
            int group = 0;
            if (splitColors && !centers.empty()) {
                const int bin = ((r >> 4) << 8) | ((g >> 4) << 4) | (b >> 4);
                group = binGroup[(size_t)bin];
            }
            out.groupMap[(size_t)y * (size_t)out.width + (size_t)x] = (uint8_t)group;
            ++out.groupPixels[(size_t)group];
            if (!splitColors) ++foreground;
        }
    }
    out.foregroundPixels = foreground;

    SDL_UnlockSurface(image);
    SDL_DestroySurface(image);
    return true;
}

struct RawPoint {
    int x = 0;
    int y = 0;
};

Path64 simplifyAndScale(const std::vector<RawPoint>& raw, double epsilon, int dbuPerPixel) {
    const int count = (int)raw.size();
    if (count < 3) return {};
    Path64 path;
    path.reserve((size_t)count);
    if (epsilon <= 0.0) {
        // Exact mode: a traced pixel boundary is a chain of unit steps, so a
        // vertex is redundant only when the steps before and after it share a
        // direction. Nothing else moves; the GDS outline is the pixel outline.
        for (int i = 0; i < count; ++i) {
            const RawPoint& prev = raw[(size_t)(i + count - 1) % (size_t)count];
            const RawPoint& cur = raw[(size_t)i];
            const RawPoint& next = raw[(size_t)(i + 1) % (size_t)count];
            if (cur.x - prev.x == next.x - cur.x && cur.y - prev.y == next.y - cur.y) continue;
            path.emplace_back((int64_t)cur.x * dbuPerPixel, (int64_t)cur.y * dbuPerPixel);
        }
        return path;
    }
    std::vector<uint8_t> keep((size_t)count, 0);
    keep[0] = 1;
    keep[(size_t)count - 1] = 1;
    std::vector<std::pair<int, int>> stack;
    stack.emplace_back(0, count - 1);
    while (!stack.empty()) {
        const auto [first, last] = stack.back();
        stack.pop_back();
        if (last <= first + 1) continue;
        const double ax = raw[(size_t)first].x;
        const double ay = raw[(size_t)first].y;
        const double bx = raw[(size_t)last].x;
        const double by = raw[(size_t)last].y;
        int index = -1;
        double maxDistance = 0.0;
        for (int i = first + 1; i < last; ++i) {
            const double d = distanceToSegment(raw[(size_t)i].x, raw[(size_t)i].y, ax, ay, bx, by);
            if (d > maxDistance) {
                maxDistance = d;
                index = i;
            }
        }
        if (index >= 0 && maxDistance > epsilon) {
            keep[(size_t)index] = 1;
            stack.emplace_back(first, index);
            stack.emplace_back(index, last);
        }
    }
    path.reserve((size_t)count);
    for (int i = 0; i < count; ++i) {
        if (!keep[(size_t)i]) continue;
        const Point64 point((int64_t)raw[(size_t)i].x * dbuPerPixel,
                            (int64_t)raw[(size_t)i].y * dbuPerPixel);
        if (path.empty() || path.back() != point) path.push_back(point);
    }
    if (path.size() > 1 && path.front() == path.back()) path.pop_back();
    return path;
}

bool traceGroup(const Raster& raster, int group, int dbuPerPixel, double epsilon, Paths64& paths,
                std::string& error, const std::function<void(float)>* rowProgress = nullptr) {
    const int W = raster.width;
    const int H = raster.height;
    if (W <= 0 || H <= 0) return true;
    const int VW = W + 1;
    const int VH = H + 1;
    const size_t vertexCount = (size_t)VW * (size_t)VH;
    if (vertexCount > (size_t)std::numeric_limits<int>::max()) {
        error = tr("изображение слишком большое для трассировки контуров");
        return false;
    }
    std::vector<uint8_t> outgoing(vertexCount, 0);
    std::vector<uint8_t> used(vertexCount, 0);

    auto isForeground = [&](int x, int y) -> bool {
        return x >= 0 && y >= 0 && x < W && y < H &&
               raster.groupMap[(size_t)y * (size_t)W + (size_t)x] == (uint8_t)group;
    };
    auto addEdge = [&](int x, int y, int direction) {
        outgoing[(size_t)y * (size_t)VW + (size_t)x] |= (uint8_t)(1u << direction);
    };
    for (int y = 0; y < H; ++y) {
        if (rowProgress && (y & 31) == 0) (*rowProgress)((float)y / (float)H);
        for (int x = 0; x < W; ++x) {
            if (!isForeground(x, y)) continue;
            if (!isForeground(x, y - 1)) addEdge(x, y, 0);               // top edge, east
            if (!isForeground(x + 1, y)) addEdge(x + 1, y, 1);           // right edge, south
            if (!isForeground(x, y + 1)) addEdge(x + 1, y + 1, 2);       // bottom edge, west
            if (!isForeground(x - 1, y)) addEdge(x, y + 1, 3);           // left edge, north
        }
    }

    static const int dx[4] = {1, 0, -1, 0};
    static const int dy[4] = {0, 1, 0, -1};
    static const int turnOrder[4] = {1, 0, 3, 2};
    const size_t edgeLimit = (size_t)W * (size_t)H * 8u + 1024u;

    for (int vy = 0; vy < VH; ++vy) {
        for (int vx = 0; vx < VW; ++vx) {
            const size_t vertex = (size_t)vy * (size_t)VW + (size_t)vx;
            for (int initialDir = 0; initialDir < 4; ++initialDir) {
                const uint8_t bit = (uint8_t)(1u << initialDir);
                if (!(outgoing[vertex] & bit) || (used[vertex] & bit)) continue;
                size_t currentVertex = vertex;
                int currentDir = initialDir;
                std::vector<RawPoint> raw;
                raw.reserve(128);
                size_t guard = 0;
                while (guard++ < edgeLimit) {
                    used[currentVertex] |= (uint8_t)(1u << currentDir);
                    const int cy = (int)(currentVertex / (size_t)VW);
                    const int cx = (int)(currentVertex % (size_t)VW);
                    raw.push_back({cx, cy});
                    const int nx = cx + dx[currentDir];
                    const int ny = cy + dy[currentDir];
                    if (nx < 0 || ny < 0 || nx >= VW || ny >= VH) break;
                    const size_t nextVertex = (size_t)ny * (size_t)VW + (size_t)nx;
                    if (nextVertex == vertex) break;
                    const uint8_t available =
                        (uint8_t)(outgoing[nextVertex] & (uint8_t)~used[nextVertex]);
                    if (!available) break;
                    int nextDir = -1;
                    for (int k = 0; k < 4; ++k) {
                        const int candidate = (currentDir + turnOrder[k]) & 3;
                        if (available & (uint8_t)(1u << candidate)) {
                            nextDir = candidate;
                            break;
                        }
                    }
                    if (nextDir < 0) break;
                    currentVertex = nextVertex;
                    currentDir = nextDir;
                }
                if (raw.size() < 3) continue;
                Path64 simplified = simplifyAndScale(raw, epsilon, dbuPerPixel);
                if (simplified.size() >= 3) paths.push_back(std::move(simplified));
            }
        }
    }
    return true;
}

std::size_t cleanPath(Path64& path) {
    if (path.empty()) return 0;
    Path64 cleaned;
    cleaned.reserve(path.size());
    for (const Point64& p : path) {
        if (cleaned.empty() || cleaned.back() != p) cleaned.push_back(p);
    }
    if (cleaned.size() > 1 && cleaned.front() == cleaned.back()) cleaned.pop_back();
    path.swap(cleaned);
    return path.size();
}

size_t countDiagonalEdges(const Path64& path) {
    size_t count = 0;
    for (size_t i = 0; i < path.size(); ++i) {
        const Point64& a = path[i];
        const Point64& b = path[(i + 1) % path.size()];
        if (a.x != b.x && a.y != b.y) ++count;
    }
    return count;
}

// The XY record of a BOUNDARY holds at most 8190 coordinate pairs including
// the closing point.
constexpr size_t kMaxBoundaryVertices = 8189;

// A GDSII BOUNDARY holds at most 8190 vertices; long power rails traced from
// masks easily exceed that. Split such a contour with axis-aligned cut lines:
// every piece is the exact intersection of the shape with a part of its
// bounding box, so the union of the pieces is the original shape.
bool clipPathBox(const Path64& path, const Rect64& box, int64_t gridStep, Paths64& result) {
    if (box.left >= box.right || box.top >= box.bottom) return false;
    Path64 clip;
    clip.reserve(4);
    clip.emplace_back(box.left, box.top);
    clip.emplace_back(box.right, box.top);
    clip.emplace_back(box.right, box.bottom);
    clip.emplace_back(box.left, box.bottom);
    Paths64 subject{path}, window{clip};
    Clipper64 clipper;
    clipper.AddSubject(subject);
    clipper.AddClip(window);
    PolyTree64 tree;
    if (!clipper.Execute(ClipType::Intersection, FillRule::EvenOdd, tree)) return false;
    return keyholePolyTree(tree, result, gridStep);
}

bool splitPathLimited(const Path64& path, size_t maxVertices, int64_t gridStep, Paths64& out, int depth = 0) {
    if (path.size() <= maxVertices) {
        out.push_back(path);
        return true;
    }
    if (depth >= 48 || path.size() < 8) return false;
    const Rect64 box = GetBounds(path);
    std::vector<int64_t> xs, ys;
    xs.reserve(path.size());
    ys.reserve(path.size());
    for (const Point64& p : path) {
        xs.push_back(p.x);
        ys.push_back(p.y);
    }
    std::sort(xs.begin(), xs.end());
    std::sort(ys.begin(), ys.end());
    const int64_t medianX = xs[xs.size() / 2];
    const int64_t medianY = ys[ys.size() / 2];
    const int64_t middleX = box.left + (box.right - box.left) / 2;
    const int64_t middleY = box.top + (box.bottom - box.top) / 2;
    const bool wide = (box.right - box.left) >= (box.bottom - box.top);
    struct Cut {
        bool vertical;
        int64_t at;
    };
    // The median cut halves the vertices, the middle cut halves the extent.
    const Cut cuts[4] = {{wide, wide ? medianX : medianY},
                         {wide, wide ? middleX : middleY},
                         {!wide, wide ? medianY : medianX},
                         {!wide, wide ? middleY : middleX}};
    for (const Cut& cut : cuts) {
        const int64_t lo = cut.vertical ? box.left : box.top;
        const int64_t hi = cut.vertical ? box.right : box.bottom;
        // Cut on the layout grid so no off-grid vertices appear.
        const int64_t at = cut.at / gridStep * gridStep;
        if (at <= lo || at >= hi) continue;
        Paths64 low, high;
        const bool ok = cut.vertical
                            ? clipPathBox(path, Rect64(box.left, box.top, at, box.bottom), gridStep, low) &&
                                  clipPathBox(path, Rect64(at, box.top, box.right, box.bottom), gridStep, high)
                            : clipPathBox(path, Rect64(box.left, box.top, box.right, at), gridStep, low) &&
                                  clipPathBox(path, Rect64(box.left, at, box.right, box.bottom), gridStep, high);
        if (!ok) continue;
        size_t largest = 0;
        for (const Path64& piece : low) largest = std::max(largest, piece.size());
        for (const Path64& piece : high) largest = std::max(largest, piece.size());
        if (largest >= path.size()) continue; // the cut made no progress
        Paths64 expanded;
        bool all = true;
        for (const Path64& piece : low) {
            if (piece.size() < 3) continue;
            if (!splitPathLimited(piece, maxVertices, gridStep, expanded, depth + 1)) {
                all = false;
                break;
            }
        }
        for (const Path64& piece : high) {
            if (!all) break;
            if (piece.size() < 3) continue;
            if (!splitPathLimited(piece, maxVertices, gridStep, expanded, depth + 1)) all = false;
        }
        if (all) {
            out.insert(out.end(), expanded.begin(), expanded.end());
            return true;
        }
    }
    return false;
}

class GdsStream {
public:
    bool open(const std::filesystem::path& path, std::string& error) {
        std::error_code ec;
        if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ec);
        out_.open(path, std::ios::binary);
        if (!out_) {
            error = tr("не удалось открыть файл для записи");
            return false;
        }
        writeHeader();
        return ok_;
    }

    bool writeBoundary(const Path64& path, int layer, int datatype, bool flipY, int64_t flipHeight) {
        if (!ok_ || path.size() < 3 || path.size() > kMaxBoundaryVertices) return false;
        writeRecordEmpty(0x08, 0x00);  // BOUNDARY
        const uint16_t layerValue = (uint16_t)std::clamp(layer, 0, 65535);
        const uint16_t dataType = (uint16_t)std::clamp(datatype, 0, 65535);
        writeRecordU16(0x0D, 0x02, layerValue);  // LAYER
        writeRecordU16(0x0E, 0x02, dataType);    // DATATYPE
        const uint16_t length = (uint16_t)(4u + (path.size() + 1u) * 8u);
        writeU16(length);
        writeU8(0x10);
        writeU8(0x03);
        auto writePoint = [&](const Point64& point) {
            int64_t y = point.y;
            if (flipY) y = flipHeight - y;
            const int32_t x32 = (int32_t)point.x;
            const int32_t y32 = (int32_t)y;
            writeI32(x32);
            writeI32(y32);
        };
        for (const Point64& point : path) writePoint(point);
        writePoint(path.front());
        writeRecordEmpty(0x11, 0x00);  // ENDEL
        return ok_;
    }

    bool finish() {
        writeRecordEmpty(0x07, 0x00);  // ENDSTR
        writeRecordEmpty(0x04, 0x00);  // ENDLIB
        out_.flush();
        return ok_ && out_.good();
    }

    void close() {
        out_.close();
    }

private:
    std::ofstream out_;
    bool ok_ = true;

    void writeU8(uint8_t value) {
        out_.put((char)value);
        if (!out_) ok_ = false;
    }
    void writeU16(uint16_t value) {
        writeU8((uint8_t)(value >> 8));
        writeU8((uint8_t)(value & 0xFF));
    }
    void writeI32(int32_t value) {
        const uint32_t v = (uint32_t)value;
        writeU8((uint8_t)(v >> 24));
        writeU8((uint8_t)((v >> 16) & 0xFF));
        writeU8((uint8_t)((v >> 8) & 0xFF));
        writeU8((uint8_t)(v & 0xFF));
    }
    void writeRecordHeader(uint8_t type, uint8_t dataType, uint16_t length) {
        writeU16(length);
        writeU8(type);
        writeU8(dataType);
    }
    void writeRecordEmpty(uint8_t type, uint8_t dataType) {
        writeRecordHeader(type, dataType, 4);
    }
    void writeRecordU16(uint8_t type, uint8_t dataType, uint16_t value) {
        writeRecordHeader(type, dataType, 6);
        writeU16(value);
    }
    static std::vector<uint8_t> stringData(const std::string& value) {
        std::vector<uint8_t> data(value.begin(), value.end());
        if (data.size() & 1u) data.push_back(0);
        return data;
    }
    static std::vector<uint8_t> real8(double value) {
        std::vector<uint8_t> data(8, 0);
        if (value == 0.0) return data;
        const bool negative = value < 0.0;
        if (negative) value = -value;
        int exponent = 0;
        while (value >= 1.0) {
            value /= 16.0;
            ++exponent;
        }
        while (value < 1.0 / 16.0) {
            value *= 16.0;
            --exponent;
        }
        const uint64_t mantissa = (uint64_t)std::llround(value * (double)(1ULL << 56));
        data[0] = (uint8_t)((negative ? 0x80 : 0) | (uint8_t)(exponent + 64));
        for (int i = 0; i < 7; ++i) {
            data[(size_t)1 + (size_t)i] = (uint8_t)((mantissa >> (8 * (6 - i))) & 0xFF);
        }
        return data;
    }
    void writeBytes(const std::vector<uint8_t>& bytes) {
        if (!bytes.empty()) {
            out_.write(reinterpret_cast<const char*>(bytes.data()), (std::streamsize)bytes.size());
            if (!out_) ok_ = false;
        }
    }
    void writeTimestamp() {
        const std::time_t now = std::time(nullptr);
        std::tm tm{};
        localtime_s(&tm, &now);
        for (int copy = 0; copy < 2; ++copy) {
            for (int value : {tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec}) {
                writeU16((uint16_t)value);
            }
        }
    }
    void writeRecordBytes(uint8_t type, uint8_t dataType, const std::vector<uint8_t>& data) {
        writeRecordHeader(type, dataType, (uint16_t)(4u + data.size()));
        writeBytes(data);
    }
    void writeHeader() {
        writeRecordU16(0x00, 0x02, 600);  // HEADER
        writeRecordHeader(0x01, 0x02, 4 + 24);  // BGNLIB
        writeTimestamp();
        writeRecordBytes(0x02, 0x06, stringData("VISUALGDS"));  // LIBNAME
        std::vector<uint8_t> units = real8(1e-3);
        const std::vector<uint8_t> meters = real8(1e-9);
        units.insert(units.end(), meters.begin(), meters.end());
        writeRecordBytes(0x03, 0x05, units);  // UNITS
        writeRecordHeader(0x05, 0x02, 4 + 24);  // BGNSTR
        writeTimestamp();
        writeRecordBytes(0x06, 0x06, stringData("TOP"));  // STRNAME
    }
};

} // namespace

std::filesystem::path pickPngFile() {
    const std::vector<std::filesystem::path> files = pickPngFiles();
    return files.empty() ? std::filesystem::path{} : files.front();
}

std::vector<std::filesystem::path> pickPngFiles() {
    std::vector<std::filesystem::path> result;
#ifdef _WIN32
    std::vector<wchar_t> buffer(32768, L'\0');
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.lpstrFilter = L"Изображения PNG\0*.png\0Все файлы\0*.*\0";
    dialog.lpstrFile = buffer.data();
    dialog.nMaxFile = (DWORD)buffer.size();
    dialog.lpstrTitle = L"Выберите PNG-маски";
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR |
                   OFN_ALLOWMULTISELECT | OFN_EXPLORER;
    if (!GetOpenFileNameW(&dialog)) return result;
    const wchar_t* cursor = buffer.data();
    const std::wstring first(cursor);
    cursor += first.size() + 1;
    if (*cursor == L'\0') {
        result.emplace_back(first);
        return result;
    }
    const std::filesystem::path directory(first);
    while (*cursor != L'\0') {
        const std::wstring name(cursor);
        result.emplace_back(directory / name);
        cursor += name.size() + 1;
    }
#endif
    return result;
}

bool inspectPng(const std::filesystem::path& path, PngInfo& info) {
    SDL_Surface* raw = SDL_LoadPNG(utf8Path(path).c_str());
    if (!raw) return false;
    SDL_Surface* image = SDL_ConvertSurface(raw, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(raw);
    if (!image) return false;
    const SDL_PixelFormatDetails* format = SDL_GetPixelFormatDetails(image->format);
    if (!format || !SDL_LockSurface(image)) {
        SDL_DestroySurface(image);
        return false;
    }
    info = PngInfo{};
    info.width = image->w;
    info.height = image->h;
    auto readPixel = [&](int x, int y, uint8_t& r, uint8_t& g, uint8_t& b, uint8_t& a) {
        const uint8_t* row = static_cast<const uint8_t*>(image->pixels) + (size_t)y * (size_t)image->pitch;
        uint32_t value = 0;
        std::memcpy(&value, row + (size_t)x * 4u, 4u);
        r = (uint8_t)((value >> format->Rshift) & 0xFFu);
        g = (uint8_t)((value >> format->Gshift) & 0xFFu);
        b = (uint8_t)((value >> format->Bshift) & 0xFFu);
        a = (uint8_t)((value >> format->Ashift) & 0xFFu);
    };
    for (int y = 0; y < image->h && !info.hasAlpha; ++y) {
        for (int x = 0; x < image->w; ++x) {
            uint8_t r, g, b, a;
            readPixel(x, y, r, g, b, a);
            if (a < 250) {
                info.hasAlpha = true;
                break;
            }
        }
    }
    uint8_t bgR = 255, bgG = 255, bgB = 255;
    if (!info.hasAlpha) {
        uint8_t a = 255;
        readPixel(0, 0, bgR, bgG, bgB, a);
    }
    uint64_t sumR = 0, sumG = 0, sumB = 0, count = 0;
    for (int y = 0; y < image->h; ++y) {
        for (int x = 0; x < image->w; ++x) {
            uint8_t r, g, b, a;
            readPixel(x, y, r, g, b, a);
            bool foreground = info.hasAlpha
                ? a >= 128
                : (std::max({std::abs((int)r - (int)bgR), std::abs((int)g - (int)bgG),
                             std::abs((int)b - (int)bgB)}) > 22);
            if (foreground) {
                sumR += r;
                sumG += g;
                sumB += b;
                ++count;
            }
        }
    }
    SDL_UnlockSurface(image);
    SDL_DestroySurface(image);
    if (count > 0) {
        info.dominantColor = ((uint32_t)(sumR / count) << 16) | ((uint32_t)(sumG / count) << 8) |
                             (uint32_t)(sumB / count);
    }
    return true;
}

// Stack order, bottom → top. `guessMaskType` iterates the table in reverse so
// the specific m2/m3/via2 keywords win before the generic "metal"/"via" ones.
const std::array<MaskTypeSpec, 12> kMaskTypes = {{
    {tr("Диффузия"),      1, 0, false, "diffusion"},
    {tr("Карман (well)"), 2, 0, false, "pocket well"},
    {tr("Поликремний"),   4, 0, false, "poly"},
    {tr("Металл 1"),      5, 0, false, "metal1 m1 metal"},
    {tr("Питание (VDD)"), 5, 1, false, "vdd power"},
    {tr("Земля (GND)"),   5, 2, false, "gnd ground vss"},
    {tr("Виасы"),         6, 0, false, "via"},
    {tr("Металл 2"),      7, 0, false, "metal2 m2"},
    {tr("Виасы 2"),       8, 0, false, "vias2 via2"},
    {tr("Металл 3"),      9, 0, false, "metal3 m3"},
    {tr("Метки"),        10, 0, true,  "label"},
    {tr("Модули"),       11, 0, true,  "module region latch"},
}};

const MaskTypeSpec* maskTypeByTitle(const std::string& title) {
    for (const MaskTypeSpec& spec : kMaskTypes) {
        if (title == spec.title) return &spec;
    }
    return nullptr;
}

const MaskTypeSpec* guessMaskType(const std::string& fileName) {
    const std::string name = lowercaseAscii(fileName);
    for (int i = (int)kMaskTypes.size() - 1; i >= 0; --i) {
        const MaskTypeSpec& spec = kMaskTypes[(size_t)i];
        const std::string keywords = spec.keywords;
        size_t begin = 0;
        while (begin <= keywords.size()) {
            const size_t end = keywords.find(' ', begin);
            const std::string token =
                keywords.substr(begin, end == std::string::npos ? std::string::npos : end - begin);
            if (!token.empty() && name.find(token) != std::string::npos) return &spec;
            if (end == std::string::npos) break;
            begin = end + 1;
        }
    }
    return nullptr;
}

bool makeWizardSource(const std::filesystem::path& path, WizardSource& source, std::string& error) {
    source = WizardSource{};
    source.path = path;
    source.fileName = utf8Path(path.filename());
    source.fromPreset = false;
    source.layerKey = "custom";
    const MaskTypeSpec* spec = guessMaskType(source.fileName);
    if (spec) {
        source.type = spec->title;
        source.level = spec->level;
        source.datatype = spec->datatype;
        source.auxiliary = spec->auxiliary;
    } else {
        const MaskTypeSpec* fallback = maskTypeByTitle(tr("Диффузия"));
        source.type = fallback->title;
        source.level = fallback->level;
        source.datatype = fallback->datatype;
        source.auxiliary = fallback->auxiliary;
    }
    source.splitColors = !source.auxiliary;
    PngInfo info;
    if (!inspectPng(path, info)) {
        error = tr("не удалось прочитать PNG: ") + source.fileName;
        return false;
    }
    source.width = info.width;
    source.height = info.height;
    source.color = info.dominantColor;
    source.isPattern = std::strncmp(source.type.c_str(), tr("Виас"), 8) == 0;
    // A buried-contact mask (poly to diffusion) is a via layer too, but its
    // colors are the drawing convention of the recovered masks, not power.
    source.buriedContacts =
        source.isPattern && lowercaseAscii(source.fileName).find("buried") != std::string::npos;
    return true;
}

bool scanMaskDirectory(const std::filesystem::path& directory, std::vector<WizardSource>& sources,
                       bool includeAuxiliary, std::vector<std::string>& skipped, std::string& error) {
    std::error_code ec;
    if (!std::filesystem::is_directory(directory, ec)) {
        error = tr("папка не найдена: ") + utf8Path(directory);
        return false;
    }
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(directory, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        const std::string ext = lowercaseAscii(utf8Path(entry.path().extension()));
        if (ext == ".png") files.push_back(entry.path());
    }
    if (ec) {
        error = tr("не удалось прочитать папку: ") + utf8Path(directory);
        return false;
    }
    std::sort(files.begin(), files.end());
    for (const auto& file : files) {
        const MaskTypeSpec* spec = guessMaskType(utf8Path(file.filename()));
        if (!spec) {
            skipped.push_back(tr("неизвестный тип слоя: ") + utf8Path(file.filename()));
            continue;
        }
        if (spec->auxiliary && !includeAuxiliary) {
            skipped.push_back(tr("вспомогательный слой пропущен: ") + utf8Path(file.filename()));
            continue;
        }
        WizardSource source;
        std::string sourceError;
        if (!makeWizardSource(file, source, sourceError)) {
            skipped.push_back(sourceError);
            continue;
        }
        sources.push_back(std::move(source));
    }
    return true;
}

bool convertSourcesToGds(const std::vector<WizardSource>& sources,
                         const std::filesystem::path& outputPath,
                         ConvertStats& stats,
                         const ConvertOptions& options,
                         const std::function<void(float)>* progress) {
    stats = ConvertStats{};
    if (sources.empty()) {
        stats.error = tr("нет PNG-источников");
        return false;
    }
    const double rawDbu = options.micrometerPerPixel * 1000.0;
    if (!(rawDbu >= 1.0) || rawDbu > 1.0e9) {
        stats.error = tr("недопустимый масштаб: мкм на пиксель");
        return false;
    }
    const int dbuPerPixel = (int)std::llround(rawDbu);
    if (dbuPerPixel < 1) {
        stats.error = tr("слишком малый масштаб");
        return false;
    }
    // 0 = exact: the GDS outlines follow the pixel boundaries of the masks.
    const double epsilon = std::max(0.0, options.simplifyPixels);
    const int totalSources = (int)sources.size();
    auto report = [&](float sourceFraction) {
        if (progress) (*progress)(std::clamp((sourceFraction) / (float)totalSources, 0.0f, 1.0f));
    };

    GdsStream stream;
    std::string streamError;
    if (!stream.open(outputPath, streamError)) {
        stats.error = streamError;
        return false;
    }

    std::set<int> usedLayers;
    bool haveDimensions = false;
    int firstWidth = 0;
    int firstHeight = 0;

    int sourceIndex = 0;
    for (const WizardSource& source : sources) {
        LayerStat layerStat;
        layerStat.fileName = source.fileName;
        layerStat.type = source.type;
        layerStat.level = source.level;
        layerStat.datatype = source.datatype;
        layerStat.auxiliary = source.auxiliary;
        report((float)sourceIndex);

        Raster raster;
        std::string loadError;
        if (!loadRaster(source.path, source.splitColors, options, raster, loadError)) {
            stats.warnings.push_back(source.fileName + ": " + loadError);
            stats.layerStats.push_back(layerStat);
            ++sourceIndex;
            continue;
        }
        report((float)sourceIndex + 0.25f);
        if (!haveDimensions) {
            firstWidth = raster.width;
            firstHeight = raster.height;
            haveDimensions = true;
        } else if (raster.width != firstWidth || raster.height != firstHeight) {
            stats.warnings.push_back(source.fileName + tr(": размер ") + std::to_string(raster.width) + "×" +
                                     std::to_string(raster.height) + tr(" не совпадает с первым источником ") +
                                     std::to_string(firstWidth) + "×" + std::to_string(firstHeight));
        }
        stats.sources++;
        layerStat.pixels = raster.foregroundPixels;
        layerStat.colorGroups = raster.groups;
        stats.colorGroups += raster.groups;
        if (raster.foregroundPixels == 0) {
            stats.warnings.push_back(source.fileName + tr(": нет непрозрачных пикселей"));
            stats.layerStats.push_back(layerStat);
            ++sourceIndex;
            continue;
        }

        // Colored via patterns carry power semantics: the original Topo masks
        // mark power vias red (VDD) and ground vias green (GND); every other
        // color stays on the source datatype.
        auto groupDatatype = [&](int group) {
            if (!source.isPattern || source.buriedContacts) return source.datatype;
            const std::array<int, 3>& c = raster.groupColors[(size_t)group];
            if (c[0] > c[1] + 45 && c[0] > c[2] + 45) return 1;  // red → VDD
            if (c[1] > c[0] + 45 && c[1] > c[2] + 45) return 2;  // green → GND
            return source.datatype;
        };
        auto reportGroup = [&](float groupFraction, float traceFraction) {
            if (!progress) return;
            const float span = 0.75f / (float)raster.groups;
            (*progress)(std::clamp(((float)sourceIndex + 0.25f +
                                    0.75f * groupFraction + span * traceFraction) /
                                       (float)totalSources,
                                   0.0f, 1.0f));
        };

        int buriedPolygons = 0;
        long long buriedVertices = 0;
        for (int group = 0; group < raster.groups; ++group) {
            if (raster.groupPixels[(size_t)group] == 0) continue;
            reportGroup((float)group / (float)raster.groups, 0.0f);
            std::function<void(float)> traceProgress = [&](float traceFraction) {
                reportGroup((float)group / (float)raster.groups, traceFraction * 0.5f);
            };
            Paths64 finalPaths;
            {
                Paths64 traced;
                std::string traceError;
                if (!traceGroup(raster, group, dbuPerPixel, epsilon, traced, traceError,
                                &traceProgress)) {
                    stats.warnings.push_back(source.fileName + ": " + traceError);
                } else if (!traced.empty()) {
                    Clipper64 clipper;
                    clipper.AddSubject(traced);
                    PolyTree64 tree;
                    if (!clipper.Execute(ClipType::Union, FillRule::EvenOdd, tree)) {
                        stats.warnings.push_back(source.fileName + tr(": ошибка объединения контуров"));
                    } else if (!keyholePolyTree(tree, finalPaths, dbuPerPixel)) {
                        stats.warnings.push_back(source.fileName + tr(": не удалось построить отверстия"));
                        finalPaths.clear();
                    } else {
                        for (Path64& path : finalPaths) cleanPath(path);
                    }
                }
            }
            if (finalPaths.empty()) continue;
            // Orange marks in via masks are buried contacts (poly to
            // diffusion), the Topo convention: regular vias are black, buried
            // contacts orange. They go to their own GDS layer.
            const std::array<int, 3>& groupColor = raster.groupColors[(size_t)group];
            // orange (255,101,20) and the salmon shade (242,73,65); real red
            // power vias (237,28,36) have blue above green and stay power.
            const bool buriedGroup = source.isPattern && groupColor[0] > groupColor[1] + 40 &&
                                     groupColor[1] > groupColor[2];
            const int datatype = buriedGroup ? 0 : groupDatatype(group);
            const int outLevel = buriedGroup ? kBuriedContactLevel : source.level;
            for (Path64& path : finalPaths) {
                if (path.size() < 3) continue;
                // GDSII limits one BOUNDARY to 8190 vertices; contours beyond
                // it (long power rails) are cut into pieces with the same union.
                Paths64 pieces;
                if (path.size() > kMaxBoundaryVertices) {
                    const size_t oversized = path.size();
                    if (!splitPathLimited(path, kMaxBoundaryVertices, dbuPerPixel, pieces)) pieces.clear();
                    if (pieces.empty()) {
                        ++stats.skipped;
                        stats.warnings.push_back(source.fileName +
                                                 tr(": не удалось разделить контур длиннее лимита GDSII"));
                        continue;
                    }
                    stats.warnings.push_back(source.fileName + tr(": контур из ") +
                                             std::to_string(oversized) + tr(" вершин разделён на ") +
                                             std::to_string(pieces.size()) + tr(" границ GDSII"));
                } else {
                    pieces.push_back(std::move(path));
                }
                for (const Path64& piece : pieces) {
                    if (piece.size() < 3 || piece.size() > kMaxBoundaryVertices) {
                        ++stats.skipped;
                        stats.warnings.push_back(source.fileName + tr(": контур длиннее лимита GDSII пропущен"));
                        continue;
                    }
                    const int64_t maxCoordinate = (int64_t)raster.height * dbuPerPixel;
                    bool coordinateValid = true;
                    for (const Point64& p : piece) {
                        if (p.x < 0 || p.y < 0 || p.x > 2147483647LL || p.y > maxCoordinate ||
                            (!options.flipY && p.y > 2147483647LL)) {
                            ++stats.skipped;
                            stats.warnings.push_back(source.fileName + tr(": координата вне диапазона GDSII"));
                            coordinateValid = false;
                            break;
                        }
                    }
                    if (!coordinateValid) continue;
                    if (!stream.writeBoundary(piece, outLevel, datatype, options.flipY,
                                              (int64_t)raster.height * dbuPerPixel)) {
                        stats.warnings.push_back(source.fileName + tr(": ошибка записи GDS"));
                        continue;
                    }
                    ++stats.polygons;
                    if (!buriedGroup) {
                        ++layerStat.polygons;
                        layerStat.vertices += (long long)piece.size();
                    }
                    stats.angleCount += (int)countDiagonalEdges(piece);
                    if (!buriedGroup && source.isPattern && datatype == 1) ++stats.vddVias;
                    if (!buriedGroup && source.isPattern && datatype == 2) ++stats.gndVias;
                    usedLayers.insert(outLevel);
                    if (buriedGroup) {
                        ++buriedPolygons;
                        buriedVertices += (long long)piece.size();
                    }
                }
            }
            reportGroup((float)(group + 1) / (float)raster.groups, 1.0f);
        }
        if (buriedPolygons > 0) {
            LayerStat buriedStat;
            buriedStat.fileName = source.fileName;
            buriedStat.type = tr("Buried-контакты");
            buriedStat.level = kBuriedContactLevel;
            buriedStat.datatype = 0;
            buriedStat.colorGroups = 1;
            buriedStat.polygons = buriedPolygons;
            buriedStat.vertices = buriedVertices;
            stats.layerStats.push_back(buriedStat);
        }
        stats.layerStats.push_back(layerStat);
        ++sourceIndex;
    }

    if (!stream.finish()) {
        if (stats.error.empty()) stats.error = tr("ошибка записи GDS");
    }
    stream.close();
    stats.layers = (int)usedLayers.size();
    if (stats.polygons == 0) {
        if (stats.error.empty()) stats.error = tr("в выбранных PNG не найдено фигур");
        std::error_code ec;
        std::filesystem::remove(outputPath, ec);
        return false;
    }
    return stats.error.empty();
}

bool composePreviewRaster(const std::vector<WizardSource>& sources, int maxDimension,
                          uint32_t backgroundRgb, std::vector<uint32_t>& pixelsRgba, int& width,
                          int& height) {
    pixelsRgba.clear();
    width = 0;
    height = 0;
    if (sources.empty()) return false;

    struct LayerImage {
        SDL_Surface* surface; // RGBA32
        int level;
        int datatype;
    };
    std::vector<LayerImage> images;
    for (const WizardSource& source : sources) {
        SDL_Surface* raw = SDL_LoadPNG(utf8Path(source.path).c_str());
        if (!raw) continue;
        SDL_Surface* image = SDL_ConvertSurface(raw, SDL_PIXELFORMAT_RGBA32);
        SDL_DestroySurface(raw);
        if (!image || image->w <= 0 || image->h <= 0) {
            if (image) SDL_DestroySurface(image);
            continue;
        }
        images.push_back({image, source.level, source.datatype});
    }
    if (images.empty()) return false;

    std::stable_sort(images.begin(), images.end(), [](const LayerImage& a, const LayerImage& b) {
        if (a.level != b.level) return a.level < b.level;
        return a.datatype < b.datatype;
    });

    int sourceW = 0;
    int sourceH = 0;
    for (const LayerImage& image : images) {
        sourceW = std::max(sourceW, image.surface->w);
        sourceH = std::max(sourceH, image.surface->h);
    }
    double scale = 1.0;
    const int largest = std::max(sourceW, sourceH);
    if (largest > maxDimension) scale = (double)maxDimension / (double)largest;
    width = std::clamp((int)std::lround((double)sourceW * scale), 1, maxDimension);
    height = std::clamp((int)std::lround((double)sourceH * scale), 1, maxDimension);

    pixelsRgba.assign((size_t)width * (size_t)height, 0xFF000000u | (backgroundRgb & 0x00FFFFFFu));

    for (const LayerImage& image : images) {
        SDL_Surface* surface = image.surface;
        const SDL_PixelFormatDetails* format = SDL_GetPixelFormatDetails(surface->format);
        if (!format || !SDL_LockSurface(surface)) {
            SDL_DestroySurface(surface);
            continue;
        }
        auto readPixel = [&](int x, int y, uint8_t& r, uint8_t& g, uint8_t& b, uint8_t& a) {
            const uint8_t* row =
                static_cast<const uint8_t*>(surface->pixels) + (size_t)y * (size_t)surface->pitch;
            uint32_t value = 0;
            std::memcpy(&value, row + (size_t)x * 4u, 4u);
            r = (uint8_t)((value >> format->Rshift) & 0xFFu);
            g = (uint8_t)((value >> format->Gshift) & 0xFFu);
            b = (uint8_t)((value >> format->Bshift) & 0xFFu);
            a = (uint8_t)((value >> format->Ashift) & 0xFFu);
        };
        const int drawW = std::clamp((int)std::lround((double)surface->w * scale), 1, width);
        const int drawH = std::clamp((int)std::lround((double)surface->h * scale), 1, height);
        const int offsetX = (width - drawW) / 2;
        const int offsetY = (height - drawH) / 2;
        for (int y = 0; y < drawH; ++y) {
            const int canvasY = offsetY + y;
            const int sy = std::clamp((int)std::floor((double)y / scale), 0, surface->h - 1);
            for (int x = 0; x < drawW; ++x) {
                const int canvasX = offsetX + x;
                const int sx = std::clamp((int)std::floor((double)x / scale), 0, surface->w - 1);
                uint8_t r, g, b, a;
                readPixel(sx, sy, r, g, b, a);
                if (a == 0) continue;
                uint32_t& dst = pixelsRgba[(size_t)canvasY * (size_t)width + (size_t)canvasX];
                const int dr = (int)(dst & 0xFFu);
                const int dg = (int)((dst >> 8) & 0xFFu);
                const int db = (int)((dst >> 16) & 0xFFu);
                const int da = (int)((dst >> 24) & 0xFFu);
                const int alpha = (int)a;
                const int inv = 255 - alpha;
                const int outR = (r * alpha + dr * inv) / 255;
                const int outG = (g * alpha + dg * inv) / 255;
                const int outB = (b * alpha + db * inv) / 255;
                const int outA = alpha + da * inv / 255;
                dst = (uint32_t)(outR | (outG << 8) | (outB << 16) | (outA << 24));
            }
        }
        SDL_UnlockSurface(surface);
        SDL_DestroySurface(surface);
    }
    return true;
}

bool loadMaskBinary(const std::filesystem::path& path, const ConvertOptions& options,
                    std::vector<uint8_t>& mask, int& width, int& height, std::string& error) {
    mask.clear();
    width = 0;
    height = 0;
    Raster raster;
    if (!loadRaster(path, false, options, raster, error)) return false;
    width = raster.width;
    height = raster.height;
    mask.assign(raster.groupMap.size(), 0);
    for (size_t i = 0; i < mask.size(); ++i) mask[i] = raster.groupMap[i] == 0 ? 1 : 0;
    return true;
}

} // namespace gds
