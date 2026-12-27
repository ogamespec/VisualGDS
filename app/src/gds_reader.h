#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace gdsio {

struct Point {
    double x = 0.0;
    double y = 0.0;
};

struct Polygon {
    int layer = 0;
    int datatype = 0;
    std::vector<Point> points;
};

struct Text {
    int layer = 0;
    int texttype = 0;
    std::string text;
    double x = 0.0;
    double y = 0.0;
};

struct LoadOptions {
    // Empty means: choose the only unreferenced cell, or a cell named TOP
    // when several top-level cells exist.
    std::string cellName;
};

struct Library {
    std::string name;
    double dbuMeters = 1e-9;
    std::string topCell;
    std::vector<Polygon> polygons;
    std::vector<Text> texts;
    std::vector<std::string> warnings;
};

// Reads and flattens a GDSII stream. Coordinates remain in database units;
// use dbuMeters to convert them to metres. BOUNDARY, BOX, PATH, TEXT, SREF,
// AREF and the usual transforms are supported. Unsupported records are
// ignored with warnings when they may affect geometry.
bool load(const std::filesystem::path& path, Library& library, const LoadOptions& options,
          std::string& error);

// UTF-8 representation for reports and JSON, independent of the process code page.
std::string pathToUtf8(const std::filesystem::path& path);

std::filesystem::path pickGdsFile();

// Native "Open" dialog for SPICE netlists (.sp/.spi/.cdl/.spice).
std::filesystem::path pickSpiceFile();

// Native "Save As" dialog for GDS results. `suggested` pre-fills the name.
std::filesystem::path pickGdsSaveFile(const std::filesystem::path& suggested);

// Native "Open" dialog for stimulus models (.stim/.json).
std::filesystem::path pickStimulusFile();

// Native "Save As" dialog for stimulus models. `suggested` pre-fills the name.
std::filesystem::path pickStimulusSaveFile(const std::filesystem::path& suggested);

} // namespace gdsio
