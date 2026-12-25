#include "gds_reader.h"
#include "netlist_extract.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <map>
#include <string>
#include <vector>

namespace {

void printUsage() {
    std::cout
        << "VisualGDSExtract — извлечение транзисторов и связей из GDSII\n\n"
        << "Использование:\n"
        << "  VisualGDSExtract --input FILE.gds [options]\n\n"
        << "Опции:\n"
        << "  --input FILE.gds          входной GDSII\n"
        << "  --output-dir DIR          каталог для .netlist.json/.netlist.sp/.issues.txt/.issues.json\n"
        << "  --name NAME               базовое имя выходных файлов (по умолчанию имя GDS)\n"
        << "  --cell NAME               верхняя структура GDS (по умолчанию определяется автоматически)\n"
        << "  --nm-per-px X             шаг растра в нанометрах (по умолчанию 100)\n"
        << "  --well-mode MODE          pmos_inside | nmos_inside (по умолчанию pmos_inside)\n"
        << "  --diffusion-layer N       номер слоя diffusion (по умолчанию 1)\n"
        << "  --pockets-layer N         номер слоя pockets/well, -1 отключить (по умолчанию 2)\n"
        << "  --poly-layer N            номер слоя poly (по умолчанию 4)\n"
        << "  --metal-layer N           номер слоя metal (по умолчанию 5)\n"
        << "  --via-layer N             номер слоя vias (по умолчанию 6)\n"
        << "  --buried-layer N          номер слоя buried-контактов, -1 отключить (по умолчанию 3)\n"
        << "  --no-power                не использовать рельсы/цветные vias как VDD/GND\n"
        << "  --print-issues N          вывести в консоль первые N проблем (по умолчанию 20, 0 — не выводить)\n"
        << "  --strict                  вернуть ненулевой код, если найдены ошибки (не предупреждения)\n"
        << "  --help                    показать эту справку\n";
}

bool parseInt(const std::string& text, int& value) {
    try {
        size_t consumed = 0;
        const int parsed = std::stoi(text, &consumed);
        if (consumed != text.size()) return false;
        value = parsed;
        return true;
    } catch (...) {
        return false;
    }
}

bool parseDouble(const std::string& text, double& value) {
    try {
        size_t consumed = 0;
        const double parsed = std::stod(text, &consumed);
        if (consumed != text.size()) return false;
        value = parsed;
        return true;
    } catch (...) {
        return false;
    }
}

std::string severityName(netlist::Issue::Severity severity) {
    switch (severity) {
        case netlist::Issue::Severity::Error: return "ошибка";
        case netlist::Issue::Severity::Warning: return "предупреждение";
        default: return "примечание";
    }
}

} // namespace

int main(int argc, char** argv) {
    std::string inputPath;
    std::filesystem::path outputDir;
    std::string baseName;
    std::string cellName;
    netlist::Options options;
    int printIssues = 20;
    bool strict = false;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto next = [&](const char* what) -> std::string {
            if (i + 1 >= argc) {
                std::cerr << "Не указано значение для " << what << "\n";
                std::exit(2);
            }
            return argv[++i];
        };
        if (arg == "--help" || arg == "-h") {
            printUsage();
            return 0;
        } else if (arg == "--input") {
            inputPath = next("--input");
        } else if (arg == "--output-dir") {
            outputDir = next("--output-dir");
        } else if (arg == "--name") {
            baseName = next("--name");
        } else if (arg == "--cell") {
            cellName = next("--cell");
        } else if (arg == "--nm-per-px") {
            const std::string text = next("--nm-per-px");
            if (!parseDouble(text, options.nmPerPixel) || !(options.nmPerPixel > 0.0)) {
                std::cerr << "Неверное значение --nm-per-px: " << text << "\n";
                return 2;
            }
        } else if (arg == "--well-mode") {
            const std::string mode = next("--well-mode");
            if (mode == "pmos_inside" || mode == "pmos" || mode == "pmos-in-well") {
                options.wellMode = netlist::WellMode::PmosInside;
            } else if (mode == "nmos_inside" || mode == "nmos" || mode == "nmos-in-well") {
                options.wellMode = netlist::WellMode::NmosInside;
            } else {
                std::cerr << "Неизвестный --well-mode: " << mode << "\n";
                return 2;
            }
        } else if (arg == "--no-power") {
            options.powerAware = false;
        } else if (arg == "--diffusion-layer") {
            if (!parseInt(next("--diffusion-layer"), options.layers.diffusion)) {
                std::cerr << "Неверный номер слоя diffusion\n";
                return 2;
            }
        } else if (arg == "--pockets-layer") {
            if (!parseInt(next("--pockets-layer"), options.layers.pockets)) {
                std::cerr << "Неверный номер слоя pockets\n";
                return 2;
            }
        } else if (arg == "--poly-layer") {
            if (!parseInt(next("--poly-layer"), options.layers.poly)) {
                std::cerr << "Неверный номер слоя poly\n";
                return 2;
            }
        } else if (arg == "--metal-layer") {
            if (!parseInt(next("--metal-layer"), options.layers.metal)) {
                std::cerr << "Неверный номер слоя metal\n";
                return 2;
            }
        } else if (arg == "--buried-layer") {
            if (!parseInt(next("--buried-layer"), options.layers.buriedLayer)) {
                return false;
            }
        } else if (arg == "--via-layer") {
            if (!parseInt(next("--via-layer"), options.layers.via)) {
                std::cerr << "Неверный номер слоя via\n";
                return 2;
            }
        } else if (arg == "--print-issues") {
            if (!parseInt(next("--print-issues"), printIssues) || printIssues < 0) {
                std::cerr << "Неверное значение --print-issues\n";
                return 2;
            }
        } else if (arg == "--strict") {
            strict = true;
        } else if (!arg.empty() && arg[0] != '-') {
            if (!inputPath.empty()) {
                std::cerr << "Лишний аргумент: " << arg << "\n";
                return 2;
            }
            inputPath = arg;
        } else {
            std::cerr << "Неизвестная опция: " << arg << "\n";
            return 2;
        }
    }
    if (inputPath.empty()) {
        printUsage();
        return 2;
    }

    const std::filesystem::path input = std::filesystem::absolute(inputPath);
    const std::string inputUtf8 = gdsio::pathToUtf8(input);
    gdsio::Library library;
    gdsio::LoadOptions loadOptions;
    loadOptions.cellName = cellName;
    std::string error;
    if (!gdsio::load(input, library, loadOptions, error)) {
        std::cerr << "Ошибка загрузки GDS: " << error << "\n";
        return 1;
    }

    options.sourcePath = inputUtf8;
    netlist::Extraction extraction;
    if (!netlist::extract(library, options, extraction, error)) {
        std::cerr << "Ошибка извлечения: " << error << "\n";
        for (const netlist::Issue& issue : extraction.issues) {
            std::cerr << "  [" << severityName(issue.severity) << "] " << issue.message << "\n";
        }
        return 1;
    }

    if (outputDir.empty()) outputDir = input.parent_path();
    if (baseName.empty()) baseName = input.stem().string();
    const std::filesystem::path basePath = outputDir / baseName;
    netlist::OutputPaths paths;
    if (!netlist::writeOutputs(extraction, basePath, paths, error)) {
        std::cerr << "Ошибка записи результатов: " << error << "\n";
        return 1;
    }

    std::cout << "GDS: " << inputUtf8 << "\n";
    std::cout << "Ячейка: " << extraction.cellName;
    if (!extraction.libraryName.empty()) std::cout << " (библиотека " << extraction.libraryName << ")";
    std::cout << "; база: " << extraction.dbuMeters << " м\n";
    std::cout << "Слои: diffusion=" << options.layers.diffusion
              << ", pockets=" << options.layers.pockets
              << ", poly=" << options.layers.poly
              << ", metal=" << options.layers.metal
              << ", vias=" << options.layers.via << "\n";
    std::cout << "Растр: " << extraction.rasterWidth << "×" << extraction.rasterHeight << " px, "
              << options.nmPerPixel << " нм/px\n";
    std::cout << "Компоненты: active=" << extraction.counts.activeComponents
              << ", poly=" << extraction.counts.polyComponents
              << ", metal=" << extraction.counts.metalComponents
              << ", vias=" << extraction.counts.viaComponents
              << ", channels=" << extraction.counts.channelComponents << "\n";
    std::cout << "Транзисторы: " << extraction.counts.transistors
              << " (nMOS " << extraction.counts.nmos << ", pMOS " << extraction.counts.pmos << ")\n";
    std::cout << "Цепи: " << extraction.counts.nets
              << "; buried-контакты: " << extraction.counts.buriedContacts << "\n";
    std::cout << "Проблемы: ошибки " << extraction.counts.errors
              << ", предупреждения " << extraction.counts.warnings
              << ", примечания " << extraction.counts.infos << "\n";

    std::map<std::pair<int, std::string>, int> categories;
    for (const netlist::Issue& issue : extraction.issues) {
        ++categories[{(int)issue.severity, issue.category}];
    }
    for (const auto& entry : categories) {
        std::cout << "  [" << (entry.first.first == 2 ? "ошибка" :
                               entry.first.first == 1 ? "предупреждение" : "примечание")
                  << "] " << entry.first.second << ": " << entry.second << "\n";
    }

    if (printIssues > 0) {
        std::vector<const netlist::Issue*> sorted;
        for (const netlist::Issue& issue : extraction.issues) sorted.push_back(&issue);
        std::stable_sort(sorted.begin(), sorted.end(), [](const netlist::Issue* a, const netlist::Issue* b) {
            if (a->severity != b->severity) return (int)a->severity > (int)b->severity;
            return a->category < b->category;
        });
        const int show = std::min<int>(printIssues, (int)sorted.size());
        for (int i = 0; i < show; ++i) {
            const netlist::Issue& issue = *sorted[(size_t)i];
            std::cout << "  #" << (i + 1) << " [" << severityName(issue.severity) << "] "
                      << issue.category << " — " << issue.message;
            if (issue.gdsUm.valid) {
                std::cout << " | bbox " << issue.gdsUm.x0 << ".." << issue.gdsUm.x1 << " × "
                          << issue.gdsUm.y0 << ".." << issue.gdsUm.y1 << " мкм";
            }
            std::cout << "\n";
        }
        if ((int)sorted.size() > show) {
            std::cout << "  ... показано " << show << " из " << sorted.size()
                      << " (полный список — в .issues.txt/.issues.json)\n";
        }
    }
    std::cout << "Файлы:\n";
    std::cout << "  " << gdsio::pathToUtf8(paths.netlistJson) << "\n";
    std::cout << "  " << gdsio::pathToUtf8(paths.spice) << "\n";
    std::cout << "  " << gdsio::pathToUtf8(paths.issuesText) << "\n";
    std::cout << "  " << gdsio::pathToUtf8(paths.issuesJson) << "\n";
    if (strict && extraction.counts.errors > 0) return 3;
    return 0;
}
