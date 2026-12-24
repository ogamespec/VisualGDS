#include "gds.h"

#include <filesystem>
#include <iostream>
#include <string>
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
        std::string guessedType;
        int guessedLevel = 1;
        bool guessedAuxiliary = false;
        const auto fileNameU8 = args.input.filename().u8string();
        const std::string fileNameUtf8(fileNameU8.begin(), fileNameU8.end());
        const bool recognized = gds::guessMaskType(fileNameUtf8, guessedType, guessedLevel, guessedAuxiliary);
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
              << ", 45°-контуров: " << stats.angleCount << ", пропущено: " << stats.skipped << "\n";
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
    return 0;
}
