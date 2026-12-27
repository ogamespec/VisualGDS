#include "gds_reader.h"
#include "i18n.h"

#include "clipper2/clipper.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

#ifdef _WIN32
#include <windows.h>
#include <commdlg.h>
#endif

namespace gdsio {
namespace {

using namespace Clipper2Lib;

struct RawReference {
    std::string cellName;
    bool isArray = false;
    bool reflect = false;
    double magnification = 1.0;
    double angle = 0.0;
    int columns = 1;
    int rows = 1;
    std::vector<Point> xy;
};

struct RawCell {
    std::string name;
    std::vector<Polygon> polygons;
    std::vector<Text> texts;
    std::vector<RawReference> references;
};

enum class ElementKind {
    None,
    Boundary,
    Path,
    Box,
    Text,
    Sref,
    Aref,
    Node
};

struct PendingElement {
    ElementKind kind = ElementKind::None;
    int layer = 0;
    int datatype = 0;
    int texttype = 0;
    int pathType = 0;
    int width = 0;
    int beginExtension = 0;
    int endExtension = 0;
    bool hasColRow = false;
    int columns = 1;
    int rows = 1;
    bool reflect = false;
    double magnification = 1.0;
    double angle = 0.0;
    std::string name;
    std::string text;
    std::vector<Point> xy;
};

uint16_t readU16(const uint8_t* data) {
    return (uint16_t)(((uint16_t)data[0] << 8) | data[1]);
}

int16_t readI16(const uint8_t* data) {
    return (int16_t)readU16(data);
}

uint32_t readU32(const uint8_t* data) {
    return ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) |
           ((uint32_t)data[2] << 8) | (uint32_t)data[3];
}

int32_t readI32(const uint8_t* data) {
    return (int32_t)readU32(data);
}

double readReal8(const uint8_t* data) {
    const bool negative = (data[0] & 0x80) != 0;
    const int exponent = (int)(data[0] & 0x7F) - 64;
    uint64_t mantissa = 0;
    for (int i = 1; i < 8; ++i) mantissa = (mantissa << 8) | data[i];
    if (mantissa == 0) return 0.0;
    const double fraction = (double)mantissa / 72057594037927936.0; // 2^56
    const double value = std::ldexp(fraction, 4 * exponent);
    return negative ? -value : value;
}

std::string readString(const uint8_t* data, size_t length) {
    size_t size = length;
    while (size > 0 && (data[size - 1] == 0 || data[size - 1] == ' ')) --size;
    return std::string(reinterpret_cast<const char*>(data), size);
}

bool readRecord(std::ifstream& stream, uint16_t& length, uint8_t& type, uint8_t& dataType,
                std::vector<uint8_t>& payload) {
    uint8_t header[4];
    if (!stream.read(reinterpret_cast<char*>(header), 4)) return false;
    length = readU16(header);
    type = header[2];
    dataType = header[3];
    if (length < 4) return false;
    payload.resize((size_t)length - 4u);
    if (!payload.empty() && !stream.read(reinterpret_cast<char*>(payload.data()), (std::streamsize)payload.size())) {
        return false;
    }
    return true;
}

struct Affine {
    double a = 1.0, b = 0.0, c = 0.0, d = 1.0, tx = 0.0, ty = 0.0;

    Point apply(const Point& p) const {
        return {a * p.x + b * p.y + tx, c * p.x + d * p.y + ty};
    }
};

Affine compose(const Affine& parent, const Affine& child) {
    Affine result;
    result.a = parent.a * child.a + parent.b * child.c;
    result.b = parent.a * child.b + parent.b * child.d;
    result.c = parent.c * child.a + parent.d * child.c;
    result.d = parent.c * child.b + parent.d * child.d;
    result.tx = parent.a * child.tx + parent.b * child.ty + parent.tx;
    result.ty = parent.c * child.tx + parent.d * child.ty + parent.ty;
    return result;
}

Affine referenceTransform(const RawReference& ref, const Point& origin) {
    const double radians = ref.angle * 3.14159265358979323846 / 180.0;
    const double cs = std::cos(radians);
    const double sn = std::sin(radians);
    const double m = ref.magnification;
    Affine result;
    if (ref.reflect) {
        // Reflect about the X axis, then rotate counter-clockwise, then scale.
        result.a = m * cs;
        result.b = m * sn;
        result.c = m * sn;
        result.d = -m * cs;
    } else {
        result.a = m * cs;
        result.b = -m * sn;
        result.c = m * sn;
        result.d = m * cs;
    }
    result.tx = origin.x;
    result.ty = origin.y;
    return result;
}

bool vectorizePath(const PendingElement& element, int layer, int datatype, std::vector<Polygon>& out,
                   std::string& warning) {
    if (element.width == 0) {
        warning = tr("PATH с нулевой шириной пропущен");
        return false;
    }
    if (element.xy.size() < 2) {
        warning = tr("PATH содержит менее двух точек и пропущен");
        return false;
    }
    std::vector<Point> points = element.xy;
    EndType endType = EndType::Butt;
    switch (element.pathType) {
        case 0: endType = EndType::Butt; break;
        case 1: endType = EndType::Round; break;
        case 2: endType = EndType::Square; break;
        case 4: {
            const Point p0 = points.front();
            const Point p1 = points[1];
            const Point pn = points.back();
            const Point pn1 = points[points.size() - 2];
            auto unitFromTo = [](const Point& from, const Point& to, Point& dir) {
                const double dx = to.x - from.x;
                const double dy = to.y - from.y;
                const double length = std::hypot(dx, dy);
                if (length <= 1e-12) {
                    dir = {0.0, 0.0};
                    return false;
                }
                dir = {dx / length, dy / length};
                return true;
            };
            Point startDir, endDir;
            if (unitFromTo(p0, p1, startDir)) {
                points.front().x = p0.x - startDir.x * element.beginExtension;
                points.front().y = p0.y - startDir.y * element.beginExtension;
            }
            if (unitFromTo(pn1, pn, endDir)) {
                points.back().x = pn.x + endDir.x * element.endExtension;
                points.back().y = pn.y + endDir.y * element.endExtension;
            }
            endType = EndType::Butt;
            break;
        }
        default:
            endType = EndType::Butt;
            warning = tr("неизвестный PATHTYPE, использованы прямые концы");
            break;
    }

    Path64 path;
    path.reserve(points.size());
    for (const Point& p : points) {
        path.emplace_back((int64_t)std::llround(p.x), (int64_t)std::llround(p.y));
    }
    Paths64 result;
    try {
        result = InflatePaths(Paths64{path}, std::abs((double)element.width) * 0.5, JoinType::Miter, endType,
                              2.0, 0.25);
    } catch (...) {
        warning = tr("ошибка преобразования PATH");
        return false;
    }
    if (result.empty()) {
        warning = tr("PATH не дал геометрии");
        return false;
    }
    for (const Path64& outline : result) {
        Polygon polygon;
        polygon.layer = layer;
        polygon.datatype = datatype;
        polygon.points.reserve(outline.size());
        for (const Point64& p : outline) polygon.points.push_back({(double)p.x, (double)p.y});
        if (polygon.points.size() >= 3) out.push_back(std::move(polygon));
    }
    return true;
}

std::string lowerAscii(std::string value) {
    for (char& c : value) {
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    }
    return value;
}

} // namespace

std::string pathToUtf8(const std::filesystem::path& path) {
    const auto value = path.u8string();
    return std::string(reinterpret_cast<const char*>(value.data()), value.size());
}

bool load(const std::filesystem::path& path, Library& library, const LoadOptions& options,
          std::string& error) {
    library = Library{};
    error.clear();

    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        error = tr("не удалось открыть GDS-файл");
        return false;
    }
    stream.seekg(0, std::ios::end);
    const std::streamoff fileSize = stream.tellg();
    stream.seekg(0, std::ios::beg);
    if (fileSize <= 0) {
        error = tr("пустой GDS-файл");
        return false;
    }

    std::vector<RawCell> cells;
    size_t currentCell = std::numeric_limits<size_t>::max();
    PendingElement element;
    bool elementOpen = false;
    bool seenEndLib = false;
    bool seenUnits = false;
    std::string libraryName;
    double dbuMeters = 1e-9;
    std::map<std::string, size_t> cellByName;
    uint64_t totalPolygons = 0;
    size_t recordNumber = 0;

    auto addPolygon = [&](const Polygon& polygon) {
        if (currentCell == std::numeric_limits<size_t>::max()) return;
        if (polygon.points.size() < 3) return;
        cells[currentCell].polygons.push_back(polygon);
        ++totalPolygons;
    };

    uint16_t length = 0;
    uint8_t type = 0;
    uint8_t dataType = 0;
    std::vector<uint8_t> payload;
    while (readRecord(stream, length, type, dataType, payload)) {
        ++recordNumber;
        const uint8_t* data = payload.data();
        const size_t size = payload.size();
        auto need = [&](size_t bytes, const char* what) -> bool {
            if (size < bytes) {
                error = std::string(tr("обрыв записи GDS: ")) + what;
                return false;
            }
            return true;
        };

        switch (type) {
            case 0x02: // LIBNAME
                libraryName = readString(data, size);
                break;
            case 0x03: // UNITS
                if (need(16, "UNITS")) {
                    dbuMeters = readReal8(data + 8);
                    if (!(dbuMeters > 0.0)) dbuMeters = 1e-9;
                    seenUnits = true;
                }
                break;
            case 0x05: { // BGNSTR
                RawCell cell;
                cells.push_back(std::move(cell));
                currentCell = cells.size() - 1;
                element = PendingElement{};
                elementOpen = false;
                break;
            }
            case 0x06: // STRNAME
                if (currentCell == std::numeric_limits<size_t>::max()) {
                    error = tr("STRNAME вне структуры");
                    return false;
                }
                cells[currentCell].name = readString(data, size);
                break;
            case 0x07: // ENDSTR
                currentCell = std::numeric_limits<size_t>::max();
                element = PendingElement{};
                elementOpen = false;
                break;
            case 0x08:
            case 0x09:
            case 0x0A:
            case 0x0B:
            case 0x0C:
            case 0x2D:
            case 0x15: {
                if (currentCell == std::numeric_limits<size_t>::max()) {
                    error = tr("элемент GDS вне структуры");
                    return false;
                }
                if (elementOpen) {
                    error = tr("предыдущий элемент GDS не закрыт ENDEL");
                    return false;
                }
                element = PendingElement{};
                elementOpen = true;
                if (type == 0x08) element.kind = ElementKind::Boundary;
                else if (type == 0x09) element.kind = ElementKind::Path;
                else if (type == 0x0A) element.kind = ElementKind::Sref;
                else if (type == 0x0B) element.kind = ElementKind::Aref;
                else if (type == 0x0C) element.kind = ElementKind::Text;
                else if (type == 0x2D) element.kind = ElementKind::Box;
                else element.kind = ElementKind::Node;
                break;
            }
            case 0x0D: // LAYER
                if (elementOpen && need(2, "LAYER")) element.layer = (int)readU16(data);
                break;
            case 0x0E: // DATATYPE
                if (elementOpen && need(2, "DATATYPE")) element.datatype = (int)readU16(data);
                break;
            case 0x16: // TEXTTYPE
                if (elementOpen && need(2, "TEXTTYPE")) element.texttype = (int)readU16(data);
                break;
            case 0x2E: // BOXTYPE
                if (elementOpen && need(2, "BOXTYPE")) element.datatype = (int)readU16(data);
                break;
            case 0x0F: // WIDTH
                if (elementOpen && need(4, "WIDTH")) element.width = readI32(data);
                break;
            case 0x21: // PATHTYPE
                if (elementOpen && need(2, "PATHTYPE")) element.pathType = (int)readU16(data);
                break;
            case 0x30: // BGNEXTN
                if (elementOpen && need(4, "BGNEXTN")) element.beginExtension = readI32(data);
                break;
            case 0x31: // ENDEXTN
                if (elementOpen && need(4, "ENDEXTN")) element.endExtension = readI32(data);
                break;
            case 0x12: // SNAME
                if (elementOpen) element.name = readString(data, size);
                break;
            case 0x19: // STRING
                if (elementOpen) element.text = readString(data, size);
                break;
            case 0x1A: // STRANS
                if (elementOpen && need(2, "STRANS")) element.reflect = (readU16(data) & 0x8000u) != 0;
                break;
            case 0x1B: // MAG
                if (elementOpen && need(8, "MAG")) element.magnification = readReal8(data);
                break;
            case 0x1C: // ANGLE
                if (elementOpen && need(8, "ANGLE")) element.angle = readReal8(data);
                break;
            case 0x13: // COLROW
                if (elementOpen && need(4, "COLROW")) {
                    element.columns = (int)readI16(data);
                    element.rows = (int)readI16(data + 2);
                    element.hasColRow = true;
                }
                break;
            case 0x10: { // XY
                if (!elementOpen) break;
                if (size % 8 != 0) {
                    error = tr("неверная длина записи XY");
                    return false;
                }
                const size_t count = size / 8;
                element.xy.clear();
                element.xy.reserve(count);
                for (size_t i = 0; i < count; ++i) {
                    element.xy.push_back({(double)readI32(data + i * 8), (double)readI32(data + i * 8 + 4)});
                }
                break;
            }
            case 0x11: { // ENDEL
                if (!elementOpen) {
                    error = tr("ENDEL без открытого элемента");
                    return false;
                }
                RawCell& cell = cells[currentCell];
                if (element.kind == ElementKind::Boundary) {
                    if (element.xy.size() >= 3) {
                        Polygon polygon;
                        polygon.layer = element.layer;
                        polygon.datatype = element.datatype;
                        polygon.points = element.xy;
                        addPolygon(polygon);
                    } else {
                        library.warnings.push_back(tr("BOUNDARY с числом точек < 3 пропущен"));
                    }
                } else if (element.kind == ElementKind::Box) {
                    if (element.xy.size() >= 2) {
                        double minX = element.xy[0].x, maxX = element.xy[0].x;
                        double minY = element.xy[0].y, maxY = element.xy[0].y;
                        for (const Point& p : element.xy) {
                            minX = std::min(minX, p.x);
                            maxX = std::max(maxX, p.x);
                            minY = std::min(minY, p.y);
                            maxY = std::max(maxY, p.y);
                        }
                        Polygon polygon;
                        polygon.layer = element.layer;
                        polygon.datatype = element.datatype;
                        polygon.points = {{minX, minY}, {maxX, minY}, {maxX, maxY}, {minX, maxY}};
                        addPolygon(polygon);
                    } else {
                        library.warnings.push_back(tr("BOX без координат пропущен"));
                    }
                } else if (element.kind == ElementKind::Path) {
                    std::string warning;
                    if (!vectorizePath(element, element.layer, element.datatype, cell.polygons, warning)) {
                        if (!warning.empty()) library.warnings.push_back(warning);
                    }
                } else if (element.kind == ElementKind::Text) {
                    if (!element.xy.empty() && !element.text.empty()) {
                        Text text;
                        text.layer = element.layer;
                        text.texttype = element.texttype;
                        text.text = element.text;
                        text.x = element.xy[0].x;
                        text.y = element.xy[0].y;
                        cell.texts.push_back(std::move(text));
                    }
                } else if (element.kind == ElementKind::Sref || element.kind == ElementKind::Aref) {
                    if (element.name.empty() || element.xy.empty()) {
                        library.warnings.push_back(tr("SREF/AREF без имени структуры или координат пропущен"));
                    } else {
                        RawReference ref;
                        ref.cellName = element.name;
                        ref.isArray = element.kind == ElementKind::Aref;
                        ref.reflect = element.reflect;
                        ref.magnification = element.magnification;
                        ref.angle = element.angle;
                        ref.columns = element.columns;
                        ref.rows = element.rows;
                        ref.xy = element.xy;
                        if (ref.isArray && !element.hasColRow) {
                            library.warnings.push_back(tr("AREF без COLROW; использован массив 1×1"));
                            ref.columns = ref.rows = 1;
                        }
                        cell.references.push_back(std::move(ref));
                    }
                } else if (element.kind == ElementKind::Node) {
                    // Electrical NODE elements are not geometry; they are intentionally ignored.
                }
                elementOpen = false;
                element = PendingElement{};
                break;
            }
            case 0x04: // ENDLIB
                seenEndLib = true;
                break;
            default:
                // Comments, timestamps, properties, text presentation and other
                // metadata do not affect geometry extraction.
                break;
        }
        if (seenEndLib) break;
    }
    if (!seenEndLib) library.warnings.push_back(tr("ENDLIB не найден"));
    if (!seenUnits) library.warnings.push_back(tr("UNITS не найден; принята база 1 нм"));
    if (!error.empty()) return false;

    if (cells.empty()) {
        error = tr("в GDS-файле нет структур");
        return false;
    }
    for (const RawCell& cell : cells) {
        if (cell.name.empty()) {
            error = tr("структура GDS без имени");
            return false;
        }
        if (!cellByName.emplace(cell.name, &cell - cells.data()).second) {
            error = tr("повторяющееся имя структуры: ") + cell.name;
            return false;
        }
    }

    library.name = libraryName;
    library.dbuMeters = dbuMeters;

    // Reference names and top-level candidates.
    std::unordered_set<std::string> referenced;
    for (const RawCell& cell : cells) {
        for (const RawReference& ref : cell.references) {
            if (cellByName.find(ref.cellName) == cellByName.end()) {
                error = tr("ссылка на отсутствующую структуру: ") + ref.cellName + tr(" (в ") + cell.name + ")";
                return false;
            }
            referenced.insert(ref.cellName);
        }
    }
    std::vector<const RawCell*> topCandidates;
    for (const RawCell& cell : cells) {
        if (!referenced.count(cell.name)) topCandidates.push_back(&cell);
    }
    if (topCandidates.empty()) {
        error = tr("не найдена верхняя структура (возможен цикл ссылок)");
        return false;
    }
    const RawCell* top = nullptr;
    if (!options.cellName.empty()) {
        auto it = cellByName.find(options.cellName);
        if (it == cellByName.end()) {
            error = tr("структура не найдена: ") + options.cellName;
            return false;
        }
        top = &cells[it->second];
    } else if (topCandidates.size() == 1) {
        top = topCandidates.front();
    } else {
        auto topIt = cellByName.find("TOP");
        if (topIt != cellByName.end()) {
            top = &cells[topIt->second];
        } else {
            top = topCandidates.front();
            for (const RawCell* candidate : topCandidates) {
                if (candidate->polygons.size() > top->polygons.size()) top = candidate;
            }
        }
        library.warnings.push_back(tr("выбрана верхняя структура: ") + top->name);
    }
    library.topCell = top->name;

    std::unordered_set<std::string> stack;
    uint64_t instanceCount = 0;
    const uint64_t maxInstances = 2000000;
    std::vector<Polygon> outputPolygons;
    std::vector<Text> outputTexts;
    std::function<bool(const RawCell&, const Affine&)> flatten;
    flatten = [&](const RawCell& cell, const Affine& parent) -> bool {
        if (stack.size() > 64) {
            error = tr("слишком глубокая иерархия ссылок GDS");
            return false;
        }
        if (!stack.insert(cell.name).second) {
            error = tr("циклическая ссылка на структуру: ") + cell.name;
            return false;
        }
        for (const Polygon& polygon : cell.polygons) {
            Polygon transformed;
            transformed.layer = polygon.layer;
            transformed.datatype = polygon.datatype;
            transformed.points.reserve(polygon.points.size());
            for (const Point& p : polygon.points) transformed.points.push_back(parent.apply(p));
            outputPolygons.push_back(std::move(transformed));
        }
        for (const Text& text : cell.texts) {
            Text transformed = text;
            const Point p = parent.apply({text.x, text.y});
            transformed.x = p.x;
            transformed.y = p.y;
            outputTexts.push_back(std::move(transformed));
        }
        for (const RawReference& ref : cell.references) {
            auto it = cellByName.find(ref.cellName);
            if (it == cellByName.end()) {
                error = tr("ссылка на отсутствующую структуру: ") + ref.cellName;
                return false;
            }
            const RawCell& child = cells[it->second];
            if (ref.isArray) {
                if (ref.xy.size() < 3) {
                    error = tr("AREF должен содержать три координаты");
                    return false;
                }
                if (ref.columns < 1 || ref.rows < 1) {
                    error = tr("AREF с неверным COLROW");
                    return false;
                }
                const double cols = (double)ref.columns;
                const double rows = (double)ref.rows;
                const Point origin = ref.xy[0];
                const Point colStep{(ref.xy[1].x - origin.x) / cols, (ref.xy[1].y - origin.y) / cols};
                const Point rowStep{(ref.xy[2].x - origin.x) / rows, (ref.xy[2].y - origin.y) / rows};
                for (int row = 0; row < ref.rows; ++row) {
                    for (int col = 0; col < ref.columns; ++col) {
                        if (++instanceCount > maxInstances) {
                            error = tr("слишком много экземпляров AREF");
                            return false;
                        }
                        const Point thisOrigin{origin.x + colStep.x * col + rowStep.x * row,
                                               origin.y + colStep.y * col + rowStep.y * row};
                        const Affine childAffine = compose(parent, referenceTransform(ref, thisOrigin));
                        if (!flatten(child, childAffine)) return false;
                    }
                }
            } else {
                if (ref.xy.empty()) {
                    error = tr("SREF без координат");
                    return false;
                }
                if (++instanceCount > maxInstances) {
                    error = tr("слишком много экземпляров SREF");
                    return false;
                }
                const Affine childAffine = compose(parent, referenceTransform(ref, ref.xy[0]));
                if (!flatten(child, childAffine)) return false;
            }
        }
        stack.erase(cell.name);
        return true;
    };

    if (!flatten(*top, Affine{})) return false;
    library.polygons = std::move(outputPolygons);
    library.texts = std::move(outputTexts);

    // De-duplicate loader warnings while preserving order.
    std::vector<std::string> uniqueWarnings;
    std::unordered_set<std::string> seenWarnings;
    for (const std::string& warning : library.warnings) {
        if (seenWarnings.insert(warning).second) uniqueWarnings.push_back(warning);
    }
    library.warnings = std::move(uniqueWarnings);
    return true;
}

std::filesystem::path pickGdsFile() {
#ifdef _WIN32
    std::vector<wchar_t> buffer(32768, L'\0');
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.lpstrFilter = L"GDSII\0*.gds;*.GDS\0Все файлы\0*.*\0";
    dialog.lpstrFile = buffer.data();
    dialog.nMaxFile = (DWORD)buffer.size();
    dialog.lpstrTitle = L"Выберите GDS-файл";
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&dialog)) return {};
    return std::filesystem::path(buffer.data());
#else
    return {};
#endif
}

std::filesystem::path pickSpiceFile() {
#ifdef _WIN32
    std::vector<wchar_t> buffer(32768, L'\0');
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.lpstrFilter = L"SPICE-нетлисты\0*.sp;*.spi;*.cdl;*.spice;*.SP\0Все файлы\0*.*\0";
    dialog.lpstrFile = buffer.data();
    dialog.nMaxFile = (DWORD)buffer.size();
    dialog.lpstrTitle = L"Выберите SPICE-нетлист";
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&dialog)) return {};
    return std::filesystem::path(buffer.data());
#else
    return {};
#endif
}

std::filesystem::path pickStimulusFile() {
#ifdef _WIN32
    std::vector<wchar_t> buffer(32768, L'\0');
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.lpstrFilter = L"Модели воздействия *.stim;*.json Все файлы *.* ";
    dialog.lpstrFile = buffer.data();
    dialog.nMaxFile = (DWORD)buffer.size();
    dialog.lpstrTitle = L"Выберите файл модели воздействия";
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&dialog)) return {};
    return std::filesystem::path(buffer.data());
#else
    return {};
#endif
}

std::filesystem::path pickGdsSaveFile(const std::filesystem::path& suggested) {
#ifdef _WIN32
    std::vector<wchar_t> buffer(32768, L'\0');
    const std::wstring suggestedW = suggested.wstring();
    if (!suggestedW.empty() && suggestedW.size() < buffer.size() - 1) {
        std::copy(suggestedW.begin(), suggestedW.end(), buffer.begin());
    }
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.lpstrFilter = L"GDSII\0*.gds\0Все файлы\0*.*\0";
    dialog.lpstrFile = buffer.data();
    dialog.nMaxFile = (DWORD)buffer.size();
    dialog.lpstrTitle = L"Сохранить GDS как";
    dialog.lpstrDefExt = L"gds";
    dialog.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&dialog)) return {};
    return std::filesystem::path(buffer.data());
#else
    (void)suggested;
    return {};
#endif
}


std::filesystem::path pickStimulusSaveFile(const std::filesystem::path& suggested) {
#ifdef _WIN32
    std::vector<wchar_t> buffer(32768, L'\0');
    const std::wstring suggestedW = suggested.wstring();
    if (!suggestedW.empty() && suggestedW.size() < buffer.size() - 1) {
        std::copy(suggestedW.begin(), suggestedW.end(), buffer.begin());
    }
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.lpstrFilter = L"Модели воздействия *.stim Все файлы *.* ";
    dialog.lpstrFile = buffer.data();
    dialog.nMaxFile = (DWORD)buffer.size();
    dialog.lpstrTitle = L"Сохранить модель воздействия";
    dialog.lpstrDefExt = L"stim";
    dialog.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&dialog)) return {};
    return std::filesystem::path(buffer.data());
#else
    return {};
#endif
}

} // namespace gdsio
