#include "gds.h"
#include "gds_reader.h"
#include "pixel_raster.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

namespace {

struct Arguments {
    std::filesystem::path input;
    std::filesystem::path output;
    double micrometerPerPixel = 0.1;
double simplifyPixels = 0.0;
    int alphaThreshold = 128;
    int layerOverride = -1;
    bool includeAuxiliary = false;
    bool mergeColors = false;
    bool flipY = true;
    bool verify = false;
    bool help = false;
};

void printHelp() {
    std::cout
        << "VisualGDSConvert — конвертер PNG-масок в GDSII\n"
        << "\n"
        << "Использование:\n"
        << "  VisualGDSConvert --input <папка|файл.png> --output <файл.gds> [опции]\n"
        << "\n"
        << "Опции:\n"
        << "  --include-aux         включить вспомогательные слои labels/modules/regions/latches\n"
        << "  --layer N             номер GDS-слоя для одного входного файла\n"
        << "  --merge-colors        не разделять цвета внутри одного PNG\n"
        << "  --um-per-px X         размер пикселя в микрометрах (по умолчанию 0.1)\n"
        << "  --simplify X          допуск RDP-упрощения контуров в пикселях (0 — без RDP)\n"
        << "  --alpha N             порог альфа-канала (128)\n"
        << "  --no-flip-y           не переворачивать изображение по вертикали\n"
        << "  --verify              растрировать GDS обратно и сверить с масками пиксель в пиксель\n"
        << "  --help                эта справка\n";
}

bool parseDouble(const std::string& text, double& value) {
    try {
        size_t used = 0;
        value = std::stod(text, &used);
        return used == text.size();
    } catch (...) {
        return false;
    }
}

bool parseArguments(int argc, char** argv, Arguments& args, std::string& error) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto next = [&]() -> std::string {
            if (i + 1 >= argc) return {};
            return argv[++i];
        };
        if (arg == "--help" || arg == "-h") {
            args.help = true;
        } else if (arg == "--input" || arg == "-i") {
            args.input = next();
        } else if (arg == "--output" || arg == "-o") {
            args.output = next();
        } else if (arg == "--include-aux") {
            args.includeAuxiliary = true;
        } else if (arg == "--merge-colors") {
            args.mergeColors = true;
        } else if (arg == "--layer") {
            try {
                args.layerOverride = std::stoi(next());
            } catch (...) {
                error = "неверный номер слоя";
                return false;
            }
        } else if (arg == "--um-per-px") {
            if (!parseDouble(next(), args.micrometerPerPixel)) {
                error = "неверное значение --um-per-px";
                return false;
            }
        } else if (arg == "--simplify") {
            if (!parseDouble(next(), args.simplifyPixels)) {
                error = "неверное значение --simplify";
                return false;
            }
        } else if (arg == "--alpha") {
            try {
                args.alphaThreshold = std::stoi(next());
            } catch (...) {
                error = "неверное значение --alpha";
                return false;
            }
        } else if (arg == "--no-flip-y") {
            args.flipY = false;
        } else if (arg == "--verify") {
            args.verify = true;
        } else {
            error = "неизвестный аргумент: " + arg;
            return false;
        }
    }
    if (args.layerOverride != -1 && (args.layerOverride < 0 || args.layerOverride > 65535)) {
        error = "номер слоя должен быть от 0 до 65535";
        return false;
    }
    if (args.alphaThreshold < 0 || args.alphaThreshold > 255) {
        error = "порог альфа-канала должен быть от 0 до 255";
        return false;
    }
    return true;
}

// Rasterizes the written GDS back on the pixel grid of every source and
// compares it with the PNG foreground: the conversion is exact when not a
// single pixel differs. Returns the number of layers with differences.
int verifyPixelExact(const std::filesystem::path& gdsPath, const std::vector<WizardSource>& sources,
                     const gds::ConvertOptions& options) {
    gdsio::Library library;
    gdsio::LoadOptions loadOptions;
    std::string loadError;
    if (!gdsio::load(gdsPath, library, loadOptions, loadError)) {
        std::cout << "Проверка: не удалось прочитать GDS: " << loadError << "\n";
        return -1;
    }
    const double dbuNm = library.dbuMeters * 1e9;
    const double pitchNm = (double)std::llround(options.micrometerPerPixel * 1000.0);
    // Every source owns a set of (layer, datatype) pairs: its own pair and, for
    // colored via patterns, datatypes 1 and 2 (red = VDD, green = GND). Sources
    // with the same set (auxiliary latches and regions both go to 11/0) share
    // the polygons, so their masks are verified together against the union.
    struct Group {
        std::vector<std::pair<int, int>> keys;
        std::vector<const WizardSource*> sources;
        bool ambiguous = false;
    };
    std::vector<Group> groups;
    for (const WizardSource& source : sources) {
        std::vector<std::pair<int, int>> keys;
        keys.emplace_back(source.level, source.datatype);
        if (source.isPattern) {
            keys.emplace_back(source.level, 1);
            keys.emplace_back(source.level, 2);
        }
        std::sort(keys.begin(), keys.end());
        keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
        auto it = std::find_if(groups.begin(), groups.end(),
                               [&](const Group& other) { return other.keys == keys; });
        if (it == groups.end()) {
            Group group;
            group.keys = std::move(keys);
            group.sources.push_back(&source);
            groups.push_back(std::move(group));
        } else {
            it->sources.push_back(&source);
        }
    }
    for (size_t i = 0; i < groups.size(); ++i) {
        for (size_t j = i + 1; j < groups.size(); ++j) {
            for (const auto& key : groups[i].keys) {
                if (std::find(groups[j].keys.begin(), groups[j].keys.end(), key) != groups[j].keys.end()) {
                    groups[i].ambiguous = groups[j].ambiguous = true;
                }
            }
        }
    }
    int failing = 0;
    const int patternGroups = (int)std::count_if(groups.begin(), groups.end(), [](const Group& g) {
        return std::any_of(g.sources.begin(), g.sources.end(),
                           [](const WizardSource* s) { return s->isPattern; });
    });
    for (const Group& group : groups) {
        std::string names;
        for (const WizardSource* source : group.sources) {
            if (!names.empty()) names += " + ";
            names += source->fileName;
        }
        // Via sources also own the buried-contact layer; with several via
        // sources the ownership is ambiguous, so only the single-via-source
        // case verifies it.
        const bool takeBuriedLayer = patternGroups == 1 &&
            std::any_of(group.sources.begin(), group.sources.end(),
                        [](const WizardSource* s) { return s->isPattern; });
        std::vector<gdsio::Polygon> polygons;
        for (const gdsio::Polygon& polygon : library.polygons) {
            const std::pair<int, int> key(polygon.layer, polygon.datatype);
            if (std::find(group.keys.begin(), group.keys.end(), key) != group.keys.end() ||
                (takeBuriedLayer && polygon.layer == gds::kBuriedContactLevel && polygon.datatype == 0)) {
                polygons.push_back(polygon);
            }
        }
        std::vector<uint8_t> mask;
        int width = 0, height = 0;
        bool loaded = true;
        for (const WizardSource* source : group.sources) {
            std::vector<uint8_t> sourceMask;
            int sourceWidth = 0, sourceHeight = 0;
            std::string maskError;
            if (!gds::loadMaskBinary(source->path, options, sourceMask, sourceWidth, sourceHeight, maskError)) {
                std::cout << "  " << names << ": проверка невозможна: " << maskError << "\n";
                ++failing;
                loaded = false;
                break;
            }
            if (mask.empty()) {
                width = sourceWidth;
                height = sourceHeight;
                mask = std::move(sourceMask);
            } else if (sourceWidth != width || sourceHeight != height) {
                std::cout << "  " << names << ": проверка невозможна: размеры масок различаются\n";
                ++failing;
                loaded = false;
                break;
            } else {
                for (size_t i = 0; i < mask.size(); ++i) mask[i] = (uint8_t)(mask[i] | sourceMask[i]);
            }
        }
        if (!loaded) continue;
        if (group.ambiguous) {
            std::cout << "  " << names << ": проверка невозможна: слой " << group.keys.front().first << "/"
                      << group.keys.front().second << " записывается источниками с разным набором datatype\n";
            ++failing;
            continue;
        }
        pixel::Scene scene;
        scene.setDbuToNm(dbuNm);
        scene.setLayer(0, std::move(polygons));
        // PNG row 0 is the top: y = height * pitch with the default flip.
        pixel::View view;
        view.topNm = (double)height * pitchNm;
        view.nmPerPixel = pitchNm;
        view.width = width;
        view.height = height;
        std::vector<uint8_t> coverage;
        scene.coverage(0, view, coverage);
        long long different = 0;
        for (int row = 0; row < height; ++row) {
            const int sourceRow = options.flipY ? row : height - 1 - row;
            const uint8_t* expected = mask.data() + (size_t)sourceRow * (size_t)width;
            const uint8_t* actual = coverage.data() + (size_t)row * (size_t)width;
            for (int col = 0; col < width; ++col) {
                if (actual[col] != expected[col] * 255u) ++different;
            }
        }
        std::cout << "  " << names << ": " << (different == 0 ? "пиксельная точность подтверждена" :
                  "ОТЛИЧАЕТСЯ пикселей") << " (" << different << " из " << (long long)width * height << ")\n";
        if (different != 0) ++failing;
    }
    return failing;
}

} // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif
    Arguments args;
    std::string error;
    if (!parseArguments(argc, argv, args, error)) {
        std::cerr << "Ошибка: " << error << "\n";
        return 2;
    }
    if (args.help) {
        printHelp();
        return 0;
    }
    if (args.input.empty()) {
        std::cerr << "Ошибка: не задан --input\n";
        printHelp();
        return 2;
    }
    std::error_code ec;
    args.input = std::filesystem::absolute(args.input, ec);
    if (!std::filesystem::exists(args.input, ec)) {
        std::cerr << "Ошибка: вход не найден: " << args.input.string() << "\n";
        return 3;
    }

    std::vector<WizardSource> sources;
    std::vector<std::string> skipped;
    const bool isDirectory = std::filesystem::is_directory(args.input, ec);
    if (isDirectory) {
        if (args.output.empty()) {
            std::cerr << "Ошибка: для папки нужно указать --output <файл.gds>\n";
            return 2;
        }
        std::string scanError;
        if (!gds::scanMaskDirectory(args.input, sources, args.includeAuxiliary, skipped, scanError)) {
            std::cerr << "Ошибка: " << scanError << "\n";
            return 3;
        }
        if (args.mergeColors) {
            for (auto& source : sources) source.splitColors = false;
        }
    } else {
        const auto fileNameU8 = args.input.filename().u8string();
        const std::string fileNameUtf8(fileNameU8.begin(), fileNameU8.end());
        const gds::MaskTypeSpec* recognized = gds::guessMaskType(fileNameUtf8);
        if (!recognized && args.layerOverride < 0) {
            std::cerr << "Ошибка: тип слоя не распознан по имени файла. Укажите --layer N.\n";
            return 2;
        }
        WizardSource source;
        std::string sourceError;
        if (!gds::makeWizardSource(args.input, source, sourceError)) {
            std::cerr << "Ошибка: " << sourceError << "\n";
            return 3;
        }
        if (args.layerOverride >= 0) source.level = args.layerOverride;
        if (args.mergeColors) source.splitColors = false;
        if (args.output.empty()) {
            args.output = args.input;
            args.output.replace_extension(".gds");
        }
        sources.push_back(std::move(source));
    }
    if (sources.empty()) {
        std::cerr << "Ошибка: не найдено ни одного PNG-слоя.\n";
        for (const auto& line : skipped) std::cerr << "  " << line << "\n";
        return 3;
    }

    gds::ConvertOptions options;
    options.micrometerPerPixel = args.micrometerPerPixel;
    options.simplifyPixels = args.simplifyPixels;
    options.alphaThreshold = args.alphaThreshold;
    options.flipY = args.flipY;
    gds::ConvertStats stats;
    const bool ok = gds::convertSourcesToGds(sources, args.output, stats, options);
    std::cout << "Источников: " << sources.size() << ", цветовых групп: " << stats.colorGroups
              << ", слоёв: " << stats.layers << ", полигонов: " << stats.polygons
              << ", диагональных рёбер: " << stats.angleCount << ", пропущено: " << stats.skipped << "\n";
    if (stats.vddVias > 0 || stats.gndVias > 0) {
        std::cout << "  Виасы по цвету: VDD " << stats.vddVias << " (красные, datatype 1), GND "
                  << stats.gndVias << " (зелёные, datatype 2)\n";
    }
    if (!skipped.empty()) {
        std::cout << "Пропущенные файлы:\n";
        for (const auto& line : skipped) std::cout << "  " << line << "\n";
    }
    for (const auto& layer : stats.layerStats) {
        if (layer.polygons == 0) continue;
        std::cout << "  " << layer.fileName << ": слой " << layer.level << "/" << layer.datatype
                  << " (" << layer.type << "), групп " << layer.colorGroups << ", полигонов " << layer.polygons
                  << ", вершин " << layer.vertices << "\n";
    }
    for (const auto& warning : stats.warnings) std::cout << "Предупреждение: " << warning << "\n";
    if (!ok) {
        std::cerr << "Ошибка: " << (stats.error.empty() ? "конвертация не удалась" : stats.error) << "\n";
        return 4;
    }
    std::error_code sizeError;
    const auto size = std::filesystem::file_size(args.output, sizeError);
    std::cout << "Готово: " << args.output.string();
    if (!sizeError) std::cout << " (" << ((size + 1023) / 1024) << " КБ)";
    std::cout << "\n";
    if (args.verify) {
        const int failing = verifyPixelExact(args.output, sources, options);
        std::cout << "Проверка пиксельной точности: "
                  << (failing == 0 ? "пройдена, GDS совпадает с масками пиксель в пиксель" : "НЕ пройдена")
                  << "\n";
        if (failing != 0) return 5;
    }
    return 0;
}
