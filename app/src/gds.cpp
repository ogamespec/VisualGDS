#include "gds.h"
#include "gds_keyhole.h"

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>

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
};

bool loadRaster(const std::filesystem::path& path, bool splitColors, const ConvertOptions& options,
                Raster& out, std::string& error) {
    const std::string pathUtf8 = utf8Path(path);
    SDL_Surface* raw = IMG_Load(pathUtf8.c_str());
    if (!raw) {
        error = std::string("IMG_Load: ") + SDL_GetError();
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
        error = "пустое изображение";
        return false;
    }
    const SDL_PixelFormatDetails* format = SDL_GetPixelFormatDetails(image->format);
    if (!format) {
        SDL_DestroySurface(image);
        error = "неизвестный формат пикселей";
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
    Path64 path;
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
                std::string& error) {
    const int W = raster.width;
    const int H = raster.height;
    if (W <= 0 || H <= 0) return true;
    const int VW = W + 1;
    const int VH = H + 1;
    const size_t vertexCount = (size_t)VW * (size_t)VH;
    if (vertexCount > (size_t)std::numeric_limits<int>::max()) {
        error = "изображение слишком большое для трассировки контуров";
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

bool pathHasDiagonal(const Path64& path) {
    for (size_t i = 0; i < path.size(); ++i) {
        const Point64& a = path[i];
        const Point64& b = path[(i + 1) % path.size()];
        const double dx = std::fabs((double)(b.x - a.x));
        const double dy = std::fabs((double)(b.y - a.y));
        if (dx > 1.5 && dy > 1.5 && std::fabs(dx - dy) <= 0.22 * std::max(dx, dy)) return true;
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
            error = "не удалось открыть файл для записи";
            return false;
        }
        writeHeader();
        return ok_;
    }

    bool writeBoundary(const Path64& path, int layer, int datatype, bool flipY, int64_t flipHeight) {
        if (!ok_ || path.size() < 3 || path.size() > 8190) return false;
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
    SDL_Surface* raw = IMG_Load(utf8Path(path).c_str());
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

bool guessMaskType(const std::string& fileName, std::string& type, int& level, bool& auxiliary) {
    const std::string name = lowercaseAscii(fileName);
    auto set = [&](const char* newType, int newLevel, bool aux) {
        type = newType;
        level = newLevel;
        auxiliary = aux;
        return true;
    };
    if (name.find("diffusion") != std::string::npos) return set("Диффузия", 1, false);
    if (name.find("pocket") != std::string::npos || name.find("well") != std::string::npos) {
        return set("Карман (well)", 2, false);
    }
    if (name.find("poly") != std::string::npos) return set("Поликремний", 4, false);
    if (name.find("metal") != std::string::npos) return set("Металл 1", 5, false);
    if (name.find("via") != std::string::npos) return set("Виасы", 6, false);
    if (name.find("label") != std::string::npos) return set("Метки", 10, true);
    if (name.find("module") != std::string::npos || name.find("region") != std::string::npos ||
        name.find("latch") != std::string::npos) {
        return set("Модули", 11, true);
    }
    return false;
}

bool makeWizardSource(const std::filesystem::path& path, WizardSource& source, std::string& error) {
    source = WizardSource{};
    source.path = path;
    source.fileName = utf8Path(path.filename());
    source.fromPreset = false;
    source.layerKey = "custom";
    std::string guessedType;
    int guessedLevel = 1;
    bool guessAuxiliary = false;
    if (guessMaskType(source.fileName, guessedType, guessedLevel, guessAuxiliary)) {
        source.type = guessedType;
        source.level = guessedLevel;
        source.auxiliary = guessAuxiliary;
    } else {
        source.type = "Диффузия";
        source.level = 1;
        source.auxiliary = false;
    }
    source.splitColors = !source.auxiliary;
    PngInfo info;
    if (!inspectPng(path, info)) {
        error = "не удалось прочитать PNG: " + source.fileName;
        return false;
    }
    source.width = info.width;
    source.height = info.height;
    source.color = info.dominantColor;
    source.isPattern = source.type == "Виасы";
    return true;
}

bool scanMaskDirectory(const std::filesystem::path& directory, std::vector<WizardSource>& sources,
                       bool includeAuxiliary, std::vector<std::string>& skipped, std::string& error) {
    std::error_code ec;
    if (!std::filesystem::is_directory(directory, ec)) {
        error = "папка не найдена: " + utf8Path(directory);
        return false;
    }
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(directory, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        const std::string ext = lowercaseAscii(utf8Path(entry.path().extension()));
        if (ext == ".png") files.push_back(entry.path());
    }
    if (ec) {
        error = "не удалось прочитать папку: " + utf8Path(directory);
        return false;
    }
    std::sort(files.begin(), files.end());
    for (const auto& file : files) {
        std::string guessedType;
        int level = 0;
        bool auxiliary = false;
        if (!guessMaskType(utf8Path(file.filename()), guessedType, level, auxiliary)) {
            skipped.push_back("неизвестный тип слоя: " + utf8Path(file.filename()));
            continue;
        }
        if (auxiliary && !includeAuxiliary) {
            skipped.push_back("вспомогательный слой пропущен: " + utf8Path(file.filename()));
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
                         const ConvertOptions& options) {
    stats = ConvertStats{};
    if (sources.empty()) {
        stats.error = "нет PNG-источников";
        return false;
    }
    const double rawDbu = options.micrometerPerPixel * 1000.0;
    if (!(rawDbu >= 1.0) || rawDbu > 1.0e9) {
        stats.error = "недопустимый масштаб: мкм на пиксель";
        return false;
    }
    const int dbuPerPixel = (int)std::llround(rawDbu);
    if (dbuPerPixel < 1) {
        stats.error = "слишком малый масштаб";
        return false;
    }
    const double epsilon = std::max(0.05, options.simplifyPixels);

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

    for (const WizardSource& source : sources) {
        LayerStat layerStat;
        layerStat.fileName = source.fileName;
        layerStat.type = source.type;
        layerStat.level = source.level;
        layerStat.datatype = source.datatype;
        layerStat.auxiliary = source.auxiliary;

        Raster raster;
        std::string loadError;
        if (!loadRaster(source.path, source.splitColors, options, raster, loadError)) {
            stats.warnings.push_back(source.fileName + ": " + loadError);
            stats.layerStats.push_back(layerStat);
            continue;
        }
        if (!haveDimensions) {
            firstWidth = raster.width;
            firstHeight = raster.height;
            haveDimensions = true;
        } else if (raster.width != firstWidth || raster.height != firstHeight) {
            stats.warnings.push_back(source.fileName + ": размер " + std::to_string(raster.width) + "×" +
                                     std::to_string(raster.height) + " не совпадает с первым источником " +
                                     std::to_string(firstWidth) + "×" + std::to_string(firstHeight));
        }
        stats.sources++;
        layerStat.pixels = raster.foregroundPixels;
        layerStat.colorGroups = raster.groups;
        stats.colorGroups += raster.groups;
        if (raster.foregroundPixels == 0) {
            stats.warnings.push_back(source.fileName + ": нет непрозрачных пикселей");
            stats.layerStats.push_back(layerStat);
            continue;
        }

        for (int group = 0; group < raster.groups; ++group) {
            if (raster.groupPixels[(size_t)group] == 0) continue;
            Paths64 finalPaths;
            bool oversized = false;
            double attemptEpsilon = epsilon;
            for (int attempt = 0; attempt < 5; ++attempt) {
                Paths64 traced;
                std::string traceError;
                if (!traceGroup(raster, group, dbuPerPixel, attemptEpsilon, traced, traceError)) {
                    stats.warnings.push_back(source.fileName + ": " + traceError);
                    traced.clear();
                    break;
                }
                if (traced.empty()) {
                    finalPaths.clear();
                    break;
                }
                Clipper64 clipper;
                clipper.AddSubject(traced);
                PolyTree64 tree;
                if (!clipper.Execute(ClipType::Union, FillRule::EvenOdd, tree)) {
                    stats.warnings.push_back(source.fileName + ": ошибка объединения контуров");
                    break;
                }
                Paths64 solution;
                if (!keyholePolyTree(tree, solution)) {
                    stats.warnings.push_back(source.fileName + ": не удалось построить отверстия");
                    break;
                }
                oversized = false;
                for (Path64& path : solution) {
                    cleanPath(path);
                    if (path.size() > 8190) oversized = true;
                }
                finalPaths = std::move(solution);
                if (!oversized) break;
                if (attempt == 4) break;
                attemptEpsilon *= 1.7;
            }
            if (finalPaths.empty()) continue;
            for (Path64& path : finalPaths) {
                cleanPath(path);
                if (path.size() < 3) continue;
                if (path.size() > 8190) {
                    ++stats.skipped;
                    stats.warnings.push_back(source.fileName + ": контур длиннее лимита GDSII пропущен");
                    continue;
                }
                const int64_t maxCoordinate = (int64_t)raster.height * dbuPerPixel;
                bool coordinateValid = true;
                for (const Point64& p : path) {
                    if (p.x < 0 || p.y < 0 || p.x > 2147483647LL || p.y > maxCoordinate ||
                        (!options.flipY && p.y > 2147483647LL)) {
                        ++stats.skipped;
                        stats.warnings.push_back(source.fileName + ": координата вне диапазона GDSII");
                        coordinateValid = false;
                        break;
                    }
                }
                if (!coordinateValid) continue;
                if (!stream.writeBoundary(path, source.level, source.datatype, options.flipY,
                                          (int64_t)raster.height * dbuPerPixel)) {
                    stats.warnings.push_back(source.fileName + ": ошибка записи GDS");
                    continue;
                }
                ++stats.polygons;
                ++layerStat.polygons;
                layerStat.vertices += (long long)path.size();
                if (pathHasDiagonal(path)) ++stats.angleCount;
                usedLayers.insert(source.level);
            }
        }
        stats.layerStats.push_back(layerStat);
    }

    if (!stream.finish()) {
        if (stats.error.empty()) stats.error = "ошибка записи GDS";
    }
    stream.close();
    stats.layers = (int)usedLayers.size();
    if (stats.polygons == 0) {
        if (stats.error.empty()) stats.error = "в выбранных PNG не найдено фигур";
        std::error_code ec;
        std::filesystem::remove(outputPath, ec);
        return false;
    }
    return stats.error.empty();
}

} // namespace gds
