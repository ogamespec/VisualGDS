#include "app.h"
#include "gds.h"
#include "gds_keyhole.h"
#include "gds_view.h"
#include "netlist_sim.h"
#include "pixel_raster.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <random>
#include <string>
#include <vector>

namespace {

using Pt = std::pair<double, double>;
using Poly = std::vector<Pt>;

// ---- reference: exact area of polygon ∩ pixel by convex clipping ----------

Poly clipHalf(const Poly& poly, int axis, double limit, bool keepGreater) {
    Poly out;
    const size_t n = poly.size();
    if (n == 0) return out;
    auto coord = [&](const Pt& p) { return axis == 0 ? p.first : p.second; };
    auto inside = [&](const Pt& p) { return keepGreater ? coord(p) >= limit : coord(p) <= limit; };
    for (size_t i = 0; i < n; ++i) {
        const Pt& a = poly[i];
        const Pt& b = poly[(i + 1) % n];
        const bool ina = inside(a);
        const bool inb = inside(b);
        if (ina) out.push_back(a);
        if (ina != inb) {
            const double t = (limit - coord(a)) / (coord(b) - coord(a));
            out.emplace_back(a.first + (b.first - a.first) * t, a.second + (b.second - a.second) * t);
        }
    }
    return out;
}

double shoelace(const Poly& poly) {
    double area = 0.0;
    for (size_t i = 0; i < poly.size(); ++i) {
        const Pt& a = poly[i];
        const Pt& b = poly[(i + 1) % poly.size()];
        area += a.first * b.second - b.first * a.second;
    }
    return area * 0.5;
}

double oraclePixel(const std::vector<Poly>& polys, int x, int y) {
    double total = 0.0;
    for (const Poly& source : polys) {
        Poly p = clipHalf(source, 0, (double)x, true);
        p = clipHalf(p, 0, (double)x + 1.0, false);
        p = clipHalf(p, 1, (double)y, true);
        p = clipHalf(p, 1, (double)y + 1.0, false);
        total += std::fabs(shoelace(p));
    }
    return std::min(1.0, total);
}

// Polygons are given in view pixels; the scene gets them in nm.
std::vector<gdsio::Polygon> toScene(const std::vector<Poly>& polys, const pixel::View& view) {
    std::vector<gdsio::Polygon> out;
    for (const Poly& poly : polys) {
        gdsio::Polygon polygon;
        polygon.layer = 1;
        for (const Pt& p : poly) {
            polygon.points.push_back({view.leftNm + p.first * view.nmPerPixel,
                                      view.topNm - p.second * view.nmPerPixel});
        }
        out.push_back(polygon);
    }
    return out;
}

// Returns the number of pixels whose coverage differs from the reference.
int checkCoverage(const pixel::Scene& scene, const std::vector<Poly>& polys, const pixel::View& view,
                  double tolerance, int& failures, const char* label, bool verbose) {
    std::vector<float> coverage;
    scene.coverageF(0, view, coverage);
    int bad = 0;
    double worst = 0.0;
    for (int y = 0; y < view.height; ++y) {
        for (int x = 0; x < view.width; ++x) {
            const double expected = oraclePixel(polys, x, y);
            const double diff = std::fabs((double)coverage[(size_t)y * (size_t)view.width + (size_t)x] - expected);
            worst = std::max(worst, diff);
            if (diff > tolerance) {
                if (bad < 5 && verbose) {
                    std::fprintf(stderr, "  %s pixel (%d,%d): got %.9f expected %.9f\n", label, x, y,
                                 (double)coverage[(size_t)y * (size_t)view.width + (size_t)x], expected);
                }
                ++bad;
            }
        }
    }
    if (bad) {
        ++failures;
        std::fprintf(stderr, "coverage mismatch in %s: %d pixels, worst %.3g\n", label, bad, worst);
    }
    return bad;
}

int testPixelRaster() {
    int failures = 0;
    pixel::Scene scene;
    scene.setDbuToNm(1.0);

    const std::vector<std::vector<Poly>> cases = {
        {{{0, 0}, {1, 0}, {1, 1}, {0, 1}}},                                   // unit square
        {{{0.5, 0.25}, {1.5, 0.25}, {1.5, 1.75}, {0.5, 1.75}}},               // shifted square
        {{{0, 0}, {3, 0}, {0, 3}}},                                           // right triangle
        {{{2, 0}, {4, 2}, {2, 4}, {0, 2}}},                                   // diamond
        {{{0.2, 0.1}, {9.3, 2.7}, {9.1, 3.0}, {0.0, 0.4}}},                   // thin sliver
        {{{0, 0}, {2, 0}, {2, 1}, {1, 1}, {1, 3}, {3, 3}, {3, 1}, {2, 1}, {2, 0}, {4, 0}, {4, 4}, {0, 4}}}, // keyhole
        {{{0, 0}, {2, 0}, {2, 2}, {0, 2}}, {{1, 1}, {3, 1}, {3, 3}, {1, 3}}}, // overlap
        {{{0, 0}, {2, 0}, {2, 2}, {0, 2}}, {{3, 3}, {1, 3}, {1, 5}, {3, 5}}}, // reversed loop
    };
    const pixel::View views[] = {
        {0, 0, 1.0, 6, 6}, {0.37, 0.21, 1.0, 6, 6}, {0, 0, 0.5, 12, 12}, {0, 0, 2.0, 3, 3},
        {-7.3, 4.4, 0.31, 9, 9}, {1.13, 1.87, 0.013, 8, 8},
    };
    int checked = 0;
    for (const auto& polys : cases) {
        for (const pixel::View& view : views) {
            scene.setLayer(0, toScene(polys, view));
            checked += checkCoverage(scene, polys, view, 2e-7, failures, "analytic", true);
            std::vector<Poly> reversed = polys;
            for (Poly& poly : reversed) std::reverse(poly.begin(), poly.end());
            scene.setLayer(0, toScene(reversed, view));
            checked += checkCoverage(scene, reversed, view, 2e-7, failures, "analytic reversed", true);
        }
    }
    std::fprintf(stderr, "pixel raster: analytic cases %d mismatching pixels\n", checked);

    // Random star-shaped polygons at random views: diagonals of every slope.
    std::mt19937 rng(20261225u);
    std::uniform_real_distribution<double> unit(0.0, 1.0);
    for (int trial = 0; trial < 80; ++trial) {
        std::vector<Poly> polys;
        const int shapeCount = 1 + (int)(unit(rng) * 3.0);
        for (int s = 0; s < shapeCount; ++s) {
            const double cx = unit(rng) * 12.0 - 1.0;
            const double cy = unit(rng) * 12.0 - 1.0;
            const int n = 5 + (int)(unit(rng) * 10.0);
            Poly poly;
            for (int i = 0; i < n; ++i) {
                const double angle = 6.283185307179586 * (double)i / (double)n + unit(rng) * 0.4;
                const double radius = 0.3 + unit(rng) * 5.0;
                poly.emplace_back(cx + std::cos(angle) * radius, cy + std::sin(angle) * radius);
            }
            polys.push_back(poly);
        }
        pixel::View view;
        view.nmPerPixel = std::pow(2.0, -2.0 + unit(rng) * 4.0);
        view.leftNm = -unit(rng) * 3.0 * view.nmPerPixel;
        view.topNm = -unit(rng) * 3.0 * view.nmPerPixel;
        view.width = 12;
        view.height = 12;
        scene.setLayer(0, toScene(polys, view));
        checkCoverage(scene, polys, view, 2e-7, failures, "random", true);
    }
    std::fprintf(stderr, "pixel raster: 80 random polygon sets checked, failures so far %d\n", failures);

    // Edge index: a partial view (bucket lists) must equal the matching crop
    // of the full view (plain edge order) on the same pixel grid.
    {
        std::vector<Poly> polys;
        for (int i = 0; i < 400; ++i) {
            const double x = unit(rng) * 990.0, y = unit(rng) * 990.0;
            const double w = 1.0 + unit(rng) * 40.0, h = 1.0 + unit(rng) * 40.0;
            const double cut = unit(rng) * std::min(w, h);
            polys.push_back({{{x, y}, {x + w, y}, {x + w, y + h - cut}, {x + w - cut, y + h}, {x, y + h}}});
        }
        pixel::View full;
        full.nmPerPixel = 2.0;
        full.width = 500;
        full.height = 500;
        scene.setLayer(0, toScene(polys, full));
        std::vector<float> fullCoverage;
        scene.coverageF(0, full, fullCoverage);
        int bad = 0;
        for (int t = 0; t < 60; ++t) {
            const int sx = 2 * (int)(unit(rng) * 230.0), sy = 2 * (int)(unit(rng) * 230.0);
            pixel::View part;
            part.leftNm = full.leftNm + (double)sx * full.nmPerPixel;
            part.topNm = full.topNm - (double)sy * full.nmPerPixel;
            part.nmPerPixel = full.nmPerPixel;
            part.width = 8 + (int)(unit(rng) * 40.0);
            part.height = 8 + (int)(unit(rng) * 40.0);
            std::vector<float> partCoverage;
            scene.coverageF(0, part, partCoverage);
            for (int y = 0; y < part.height; ++y) {
                for (int x = 0; x < part.width; ++x) {
                    const float a = partCoverage[(size_t)y * (size_t)part.width + (size_t)x];
                    const float b = fullCoverage[(size_t)(sy + y) * (size_t)full.width + (size_t)(sx + x)];
                    if (std::fabs(a - b) > 1e-6) ++bad;
                }
            }
        }
        if (bad) {
            ++failures;
            std::fprintf(stderr, "edge index mismatch: %d pixels\n", bad);
        } else {
            std::fprintf(stderr, "pixel raster: edge index partial views match the full view\n");
        }
    }

    // Composite: one opaque layer is its tint, stacked layers blend like the GPU did.
    {
        const std::vector<Poly> polys = {{{0, 0}, {4, 0}, {4, 4}, {0, 4}}, {{2, 2}, {6, 2}, {6, 6}, {2, 6}}};
        const pixel::View view{0, 0, 1.0, 8, 8};
        scene.setLayer(0, toScene({polys[0]}, view));
        scene.setLayer(1, toScene({polys[1]}, view));
        std::vector<pixel::LayerStyle> styles(2);
        styles[0] = {0xC85066, 1.0f};
        styles[1] = {0x40E39C, 0.6f};
        std::vector<uint32_t> rgba;
        scene.render(view, {0, 1}, styles.data(), rgba);
        int bad = 0;
        for (int y = 0; y < view.height; ++y) {
            for (int x = 0; x < view.width; ++x) {
                const uint32_t value = rgba[(size_t)y * (size_t)view.width + (size_t)x];
                const bool inA = x >= 0 && x < 4 && y >= 0 && y < 4;
                const bool inB = x >= 2 && x < 6 && y >= 2 && y < 6;
                uint32_t expected = 0;
                // uint32 value of the little-endian R, G, B, A bytes.
                if (inA) expected = 0xFF6650C8u;
                if (inB) {
                    // 0.6 * 0x40E39C + 0.4 * 0xC85066
                    if (inA) expected = 0xFF86A876u;
                    else expected = 0x999CE340u;
                }
                if (value != expected) {
                    if (bad < 8) {
                        std::fprintf(stderr, "  composite (%d,%d): got %08X expected %08X\n", x, y, value, expected);
                    }
                    ++bad;
                }
            }
        }
        if (bad) {
            ++failures;
            std::fprintf(stderr, "composite mismatch: %d pixels\n", bad);
        } else {
            std::fprintf(stderr, "pixel raster: composite matches the blended reference\n");
        }
    }
    return failures;
}

// ---- keyhole cuts on pixel outlines ----------------------------------------

// A mask of axis-aligned rectangles goes through the Clipper tree and the
// keyhole join in the units of the converter (one mask pixel = 100 dbu, the
// 6502 and T34VG1 pitch), so a 1 dbu sliver is representable. Every vertex
// must stay on the pixel grid and no edge may be diagonal: a diagonal cut has
// zero width, so the area stays exact, but polygon viewers draw it as a bevel
// across the shape (the chamfers seen on the 6502 diffusion). Area and pixel
// coverage are checked as well, so a cut that opens a sliver fails too.
int checkKeyholeMask(const std::vector<uint8_t>& mask, int width, int height, const char* label, int& failures) {
    constexpr int64_t kStep = 100;
    Clipper2Lib::Paths64 squares;
    long long inside = 0;
    for (int row = 0; row < height; ++row) {
        for (int col = 0; col < width; ++col) {
            if (!mask[(size_t)row * (size_t)width + (size_t)col]) continue;
            ++inside;
            const int64_t y = (int64_t)(height - 1 - row) * kStep; // Clipper is y-up, mask rows run downwards
            const int64_t x = (int64_t)col * kStep;
            squares.push_back(Clipper2Lib::MakePath({x, y, x + kStep, y, x + kStep, y + kStep, x, y + kStep}));
        }
    }
    Clipper2Lib::Clipper64 clipper;
    clipper.AddSubject(squares);
    Clipper2Lib::PolyTree64 tree;
    clipper.Execute(Clipper2Lib::ClipType::Union, Clipper2Lib::FillRule::NonZero, tree);
    Clipper2Lib::Paths64 solution;
    if (!gds::keyholePolyTree(tree, solution, kStep)) {
        ++failures;
        std::fprintf(stderr, "keyhole %s: keyholePolyTree failed\n", label);
        return 1;
    }
    int bad = 0;
    long long area = 0;
    for (const Clipper2Lib::Path64& path : solution) {
        long long twice = 0;
        for (size_t i = 0; i < path.size(); ++i) {
            const Clipper2Lib::Point64& a = path[i];
            const Clipper2Lib::Point64& b = path[(i + 1) % path.size()];
            if (a.x % kStep != 0 || a.y % kStep != 0) {
                if (bad < 5) {
                    std::fprintf(stderr, "  keyhole %s: vertex (%lld,%lld) is off the pixel grid\n", label,
                                 (long long)a.x, (long long)a.y);
                }
                ++bad;
            }
            if (a.x != b.x && a.y != b.y) {
                if (bad < 5) {
                    std::fprintf(stderr, "  keyhole %s: diagonal edge (%lld,%lld)-(%lld,%lld)\n", label,
                                 (long long)a.x, (long long)a.y, (long long)b.x, (long long)b.y);
                }
                ++bad;
            }
            twice += a.x * b.y - b.x * a.y;
        }
        area += ((twice < 0 ? -twice : twice) + 1) / 2;
    }
    // Every outer contour, islands inside holes included, becomes a boundary.
    int outers = 0;
    std::function<void(const Clipper2Lib::PolyPath64&)> countOuters =
        [&](const Clipper2Lib::PolyPath64& parent) {
            for (const auto& child : parent) {
                if (!child->IsHole()) ++outers;
                countOuters(*child);
            }
        };
    countOuters(tree);
    if ((int)solution.size() != outers) {
        std::fprintf(stderr, "  keyhole %s: %d boundaries for %d outer contours\n", label, (int)solution.size(), outers);
        ++bad;
    }
    if (area != inside * kStep * kStep) {
        std::fprintf(stderr, "  keyhole %s: area %lld dbu^2, mask has %lld\n", label, area, inside * kStep * kStep);
        ++bad;
    }
    std::vector<gdsio::Polygon> polygons;
    for (const Clipper2Lib::Path64& path : solution) {
        gdsio::Polygon polygon;
        polygon.layer = 1;
        for (const Clipper2Lib::Point64& p : path) polygon.points.push_back({(double)p.x, (double)p.y});
        polygons.push_back(std::move(polygon));
    }
    pixel::Scene scene;
    scene.setDbuToNm(1.0);
    scene.setLayer(0, std::move(polygons));
    const pixel::View view{0.0, (double)height * (double)kStep, (double)kStep, width, height};
    std::vector<uint8_t> coverage;
    scene.coverage(0, view, coverage);
    long long badPixels = 0;
    for (size_t i = 0; i < mask.size(); ++i) {
        if (coverage[i] != mask[i] * 255u) ++badPixels;
    }
    if (badPixels != 0) {
        std::fprintf(stderr, "  keyhole %s: coverage differs in %lld pixels\n", label, badPixels);
        ++bad;
    }
    if (bad != 0) ++failures;
    return bad;
}

int testKeyholeGeometry() {
    int failures = 0;
    // The 6502 diffusion motif: slots inside a block, notches in its bottom edge.
    {
        const char* rows[] = {
            "11111111111111111111",
            "11100011110001111111",
            "11111111111111111111",
            "11100011110001111001",
            "11101110111000111101",
        };
        const int width = 20, height = 5;
        std::vector<uint8_t> mask;
        for (int row = 0; row < height; ++row) {
            for (int col = 0; col < width; ++col) mask.push_back(rows[row][col] == '1' ? 1 : 0);
        }
        checkKeyholeMask(mask, width, height, "6502 motif", failures);
    }
    std::mt19937 rng(20261225u);
    for (int test = 0; test < 150; ++test) {
        const int width = 12 + (int)(rng() % 30);
        const int height = 10 + (int)(rng() % 24);
        std::vector<uint8_t> mask((size_t)width * (size_t)height, 0);
        auto rectangle = [&](bool fill) {
            int x0 = (int)(rng() % (unsigned)width), x1 = (int)(rng() % (unsigned)width);
            int y0 = (int)(rng() % (unsigned)height), y1 = (int)(rng() % (unsigned)height);
            if (x0 > x1) std::swap(x0, x1);
            if (y0 > y1) std::swap(y0, y1);
            for (int y = y0; y <= y1; ++y) {
                for (int x = x0; x <= x1; ++x) mask[(size_t)y * (size_t)width + (size_t)x] = fill ? 1 : 0;
            }
        };
        // A body to punch holes into, then random fills and clears.
        if (test % 3 != 2) {
            for (auto& cell : mask) cell = 1;
            mask[0] = 0; // keep the border open so the body is not the whole image
        }
        const int shapes = 6 + (int)(rng() % 16);
        for (int s = 0; s < shapes; ++s) rectangle((s % 4) != 1);
        checkKeyholeMask(mask, width, height, "random", failures);
    }
    if (failures == 0) std::fprintf(stderr, "keyhole: 6502 motif + 150 random Manhattan masks: cuts axis-aligned, area and coverage exact\n");
    return failures;
}

} // namespace

int main() {
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL init failed: %s\n", SDL_GetError());
        return 1;
    }
    App app;
    app.assetDir = std::filesystem::path("C:/Work/VisualGDS/assets/app");
    app.init(std::filesystem::path("C:/Work/VisualGDS/build/testdata"));
    std::fprintf(stderr, "step=%d pc=%u acc=%u clk=%s db0=%s d0=%s\n", app.step, app.pc, app.acc,
                 logicLabel(app.value("clk")), logicLabel(app.value("db0")), logicLabel(app.value("d0")));
    if (app.step != 42) {
        std::fprintf(stderr, "unexpected startup step\n");
        return 2;
    }
    app.resetSim(true);
    if (app.step != 42 || app.value("clk") != LogicVal::One || app.value("db0") != LogicVal::HighZ) {
        std::fprintf(stderr, "unexpected pre-roll result\n");
        return 3;
    }
    app.stepSim();
    std::fprintf(stderr, "after step 43: nmi=%s clk=%s db0=%s\n", logicLabel(app.value("nmi")), logicLabel(app.value("clk")), logicLabel(app.value("db0")));
    app.resetSim(true);
    if (!app.exportVCD(app.exportDir / "test_waves.vcd")) {
        std::fprintf(stderr, "VCD export failed\n");
        return 4;
    }
    // The wizard no longer auto-loads the SM83 preset at startup; the test
    // fills the source list the same way a user would via "Добавить PNG".
    // Layers without a sample asset (vdd, gnd, metal2/3, vias2) are skipped.
    for (const LayerMeta& layer : kLayers) {
        const std::filesystem::path png = app.assetDir / "sources" / ("sm83_" + std::string(layer.key) + ".png");
        std::error_code existsError;
        if (!std::filesystem::exists(png, existsError)) continue;
        WizardSource src;
        src.path = png;
        src.fileName = "sm83_" + std::string(layer.key) + ".png";
        src.type = layer.type;
        src.level = layer.level;
        src.datatype = layer.datatype;
        src.color = layer.colorV1;
        src.isPattern = std::string(layer.key) == "vias";
        src.auxiliary = std::string(layer.key) == "labels" || std::string(layer.key) == "modules";
        src.splitColors = !src.auxiliary;
        src.layerKey = layer.key;
        app.wizardSources.push_back(std::move(src));
    }
    const bool ok = app.runWizardConversion();
    std::fprintf(stderr, "conversion ok=%d polygons=%d angles=%d vdd_vias=%d gnd_vias=%d output=%s\n",
                 ok ? 1 : 0, app.wizardPolygons, app.wizardAngleCount, app.wizardVddVias,
                 app.wizardGndVias, app.wizardOutput.c_str());
    if (!ok) return 5;
    if (!app.extractGds(app.wizardOutput)) {
        std::fprintf(stderr, "GDS extraction failed: %s\n", app.gdsExtractionError.c_str());
        return 6;
    }
    int powerNets = 0;
    std::string powerNames;
    for (const netlist::Net& net : app.gdsExtraction.nets) {
        if (net.power == netlist::PowerRole::None) continue;
        ++powerNets;
        if (powerNames.size() < 40) {
            if (!powerNames.empty()) powerNames += " ";
            powerNames += net.name;
        }
    }
    std::fprintf(stderr, "extraction transistors=%d nmos=%d pmos=%d nets=%d errors=%d warnings=%d "
                 "power_sources=%d power_nets=%d [%s]\n",
                 app.gdsExtraction.counts.transistors, app.gdsExtraction.counts.nmos,
                 app.gdsExtraction.counts.pmos, app.gdsExtraction.counts.nets,
                 app.gdsExtraction.counts.errors, app.gdsExtraction.counts.warnings,
                 app.gdsExtraction.counts.powerSources, powerNets, powerNames.c_str());
    if (app.gdsExtraction.counts.transistors <= 0) return 7;

    // Stimulus model round trip: save the default four rules, clear the model,
    // save the empty state, load both files back and verify the fields.
    const std::filesystem::path stimPath = app.dataDir / "test_scenario.stim";
    const int rulesBefore = (int)app.rules.size();
    if (!app.saveScenario(stimPath)) {
        std::fprintf(stderr, "scenario save failed\n");
        return 21;
    }
    app.rules.clear();
    app.refreshScenarioDescriptions();
    if (!app.rules.empty()) {
        std::fprintf(stderr, "scenario clear failed\n");
        return 22;
    }
    {
        std::string skipped;
        if (!app.loadScenario(stimPath, skipped) || (int)app.rules.size() != rulesBefore) {
            std::fprintf(stderr, "scenario load failed\n");
            return 23;
        }
    }
    const ScenarioRule* loadedClk = app.rule("clk");
    const ScenarioRule* loadedPa = app.rule("pa");
    if (!loadedClk || !loadedPa || loadedClk->period != 2 || loadedPa->step != 12 || loadedPa->value != 0x42) {
        std::fprintf(stderr, "scenario round trip mismatch\n");
        return 24;
    }
    app.removeScenarioRule("nmi");
    app.removeScenarioRule("pa");
    app.removeScenarioRule("reset");
    if (!app.addScenarioRule() || app.rules.size() != 2) {
        std::fprintf(stderr, "scenario add/remove failed\n");
        return 25;
    }
    std::fprintf(stderr, "scenario save/load/clear/add/remove ok (%d rules, file=%s)\n",
                 (int)app.rules.size(), app.scenarioFile.filename().string().c_str());
    if (app.wizardVddVias > 0 || app.wizardGndVias > 0) {
        if (powerNets <= 0 || app.gdsExtraction.counts.powerSources <= 0) {
            std::fprintf(stderr, "power vias were written but no power nets/sources extracted\n");
            return 20;
        }
    }
    gdsview::Preview preview;
    std::string previewError;
    if (!gdsview::loadPreview(app.wizardOutput, preview, previewError)) {
        std::fprintf(stderr, "GDS preview failed: %s\n", previewError.c_str());
        return 8;
    }
    int renderedLayers = 0;
    for (const auto& mask : preview.masks) {
        if (!mask.empty()) ++renderedLayers;
    }
    std::fprintf(stderr, "preview=%dx%d layers=%d/%d polygons=%d\n", preview.width, preview.height,
                 renderedLayers, preview.totalLayers, preview.totalPolygons);
    if (preview.width <= 0 || preview.height <= 0 || renderedLayers <= 0) return 9;

    const std::filesystem::path example = "C:/Work/VisualGDS/converted/sm83.gds";
    if (std::filesystem::exists(example)) {
        if (!app.extractGds(example)) {
            std::fprintf(stderr, "example extraction failed: %s\n", app.gdsExtractionError.c_str());
            return 10;
        }
        // Per-net raster runs must exist for the topology overlay and stay
        // inside the raster: rows in order, x0 <= x1, bounds valid.
        if (!app.gdsExtraction.netGeometryCaptured) {
            std::fprintf(stderr, "net geometry was not captured for the overlay\n");
            return 26;
        }
        {
            int netsWithRuns = 0;
            for (const netlist::Net& net : app.gdsExtraction.nets) {
                if (!net.runs.empty()) ++netsWithRuns;
            }
            std::fprintf(stderr, "net geometry: captured=%d raster=%dx%d nets_with_runs=%d/%d\n",
                         app.gdsExtraction.netGeometryCaptured ? 1 : 0, app.gdsExtraction.rasterWidth,
                         app.gdsExtraction.rasterHeight, netsWithRuns, (int)app.gdsExtraction.nets.size());
        }
        const netlist::Net* groundNet = nullptr;
        long long groundRunPixels = 0;
        for (const netlist::Net& net : app.gdsExtraction.nets) {
            if (net.power == netlist::PowerRole::None) continue;
            if (!net.runs.empty() && net.bboxPx.valid) {
                groundNet = &net;
                break;
            }
        }
        if (!groundNet) {
            // No power nets in this file: fall back to the largest net.
            size_t best = 0;
            for (size_t i = 0; i < app.gdsExtraction.nets.size(); ++i) {
                if (app.gdsExtraction.nets[i].runs.size() > app.gdsExtraction.nets[best].runs.size()) best = i;
            }
            if (!app.gdsExtraction.nets[best].runs.empty()) groundNet = &app.gdsExtraction.nets[best];
        }
        if (!groundNet) {
            std::fprintf(stderr, "no net with raster runs for the overlay\n");
            return 26;
        }
        int lastRow = -1;
        for (const netlist::NetRun& run : groundNet->runs) {
            if (run.y < lastRow || run.y >= app.gdsExtraction.rasterHeight || run.x0 > run.x1 ||
                run.x1 >= app.gdsExtraction.rasterWidth) {
                std::fprintf(stderr, "GND net run out of order or out of the raster\n");
                return 26;
            }
            lastRow = run.y;
            groundRunPixels += run.x1 - run.x0 + 1;
        }
        std::fprintf(stderr, "net geometry: %s runs=%d pixels=%lld bbox %.0f..%.0f x %.0f..%.0f px\n",
                     groundNet->name.c_str(), (int)groundNet->runs.size(), groundRunPixels,
                     groundNet->bboxPx.x0, groundNet->bboxPx.x1, groundNet->bboxPx.y0, groundNet->bboxPx.y1);
        // SPICE round trip: every extracted device serialized to M-cards binds
        // back by id with zero mismatches; a broken gate name is flagged.
        {
            std::vector<std::string> names(app.gdsExtraction.nets.size() + 1u);
            for (const netlist::Net& net : app.gdsExtraction.nets) {
                if (net.id >= 1 && (size_t)net.id < names.size()) names[(size_t)net.id] = net.name;
            }
            auto emitSpice = [&](bool corrupt) {
                std::string text = "* round trip\n";
                for (const netlist::Device& device : app.gdsExtraction.devices) {
                    std::string type = device.type;
                    for (char& c : type) c = (char)std::toupper((unsigned char)c);
                    std::string gate = device.gate >= 0 && (size_t)device.gate < names.size()
                                           ? names[(size_t)device.gate]
                                           : std::string("N0");
                    if (corrupt && device.id == 1) gate = "BOGUS_NET";
                    text += "M" + std::to_string(device.id) + " " +
                            (device.drain >= 0 && (size_t)device.drain < names.size() ? names[(size_t)device.drain]
                                                                                      : std::string("N0")) +
                            " " + gate + " " +
                            (device.source >= 0 && (size_t)device.source < names.size() ? names[(size_t)device.source]
                                                                                        : std::string("N0")) +
                            " " + device.bulk + " " + type + "\n";
                }
                return text;
            };
            spice::Netlist roundTrip;
            std::string spiceParseError;
            if (!roundTrip.parse(emitSpice(false), spiceParseError) ||
                (int)roundTrip.devices.size() != (int)app.gdsExtraction.devices.size()) {
                std::fprintf(stderr, "spice round trip parse failed: %s\n", spiceParseError.c_str());
                return 27;
            }
            spice::Binding binding;
            binding.reset(app.gdsExtraction, roundTrip);
            const int boundCount = binding.autoBindById();
            const spice::Comparison& comparison = binding.comparison();
            std::fprintf(stderr,
                         "spice round trip: devices=%d bound=%d adopted=%d conflicts=%d wiring=%d types=%d\n",
                         (int)roundTrip.devices.size(), boundCount, comparison.adoptedNets,
                         (int)comparison.conflicts.size(), comparison.wiringMismatches, comparison.typeMismatches);
            if (boundCount != (int)app.gdsExtraction.devices.size() || comparison.matched != boundCount ||
                comparison.wiringMismatches != 0 || comparison.typeMismatches != 0 ||
                !comparison.conflicts.empty()) {
                std::fprintf(stderr, "spice round trip binding is inconsistent\n");
                return 27;
            }
            spice::Netlist broken;
            if (!broken.parse(emitSpice(true), spiceParseError)) {
                std::fprintf(stderr, "spice broken parse failed: %s\n", spiceParseError.c_str());
                return 27;
            }
            spice::Binding brokenBinding;
            brokenBinding.reset(app.gdsExtraction, broken);
            brokenBinding.autoBindById();
            if (brokenBinding.comparison().wiringMismatches < 1) {
                std::fprintf(stderr, "spice comparison missed the corrupted gate\n");
                return 27;
            }
            std::fprintf(stderr, "spice comparison: corrupted gate detected (%d mismatch)\n",
                         brokenBinding.comparison().wiringMismatches);
            // Manual binding moves a device onto another external card.
            if (!binding.bind(2, "M1") || binding.deviceForExternal(0) != 2 ||
                binding.externalForDevice(1) != -1 || binding.externalForDevice(2) != 0) {
                std::fprintf(stderr, "spice manual bind failed\n");
                return 27;
            }
            if (!binding.unbind(2) || binding.externalForDevice(2) != -1) {
                std::fprintf(stderr, "spice manual unbind failed\n");
                return 27;
            }
            std::fprintf(stderr, "spice manual bind/unbind ok\n");
        }
        netsim::Mapping mapping = netsim::autoMapping(app.gdsExtraction);
        netsim::Simulator sim;
        std::string simError;
        if (!sim.configure(app.gdsExtraction, mapping, simError)) {
            std::fprintf(stderr, "sim configure failed: %s\n", simError.c_str());
            return 11;
        }
        sim.reset();
        std::fprintf(stderr, "sim mapping: vdd=%d vss=%d clk=%d reset=%d nmi=%d probe0=%d\n",
                     mapping.vddNet, mapping.vssNet, mapping.clkNet, mapping.resetNet,
                     mapping.nmiNet, mapping.probeNets[0]);
        for (int s = 0; s < 12; ++s) {
            sim.setInputs((s % 2) == 0, s < 2, true, s >= 4 ? 0x42 : 0);
            sim.step();
            const netsim::Stats& st = sim.stats();
            std::fprintf(stderr,
                         "sim step %d: h=%d l=%d z=%d on=%d iter=%d settled=%d conflicts=%d changes=%d\n",
                         s, st.high, st.low, st.highZ, st.onDevices, st.iterations, st.settled ? 1 : 0,
                         st.conflicts, st.changes);
        }
        const int probe = mapping.probeNets[0];
        std::fprintf(stderr, "sim final probe %d=%d\n", probe, sim.netValue(probe));
    }

    app.setGdsProject(app.wizardOutput, "TOP", 0, 0, {}, 0, {}, 1e-9, 0.0, 0.0, 0.0, 0.0, 100.0);
    if (!app.extractGds(app.wizardOutput)) {
        std::fprintf(stderr, "app-level extraction failed: %s\n", app.gdsExtractionError.c_str());
        return 12;
    }
    // Geometry-derived power: auto mapping must pick the merged VDD/GND nets.
    const netsim::Mapping wizardMapping = netsim::autoMapping(app.gdsExtraction);
    int vddPowerId = 0;
    int gndPowerId = 0;
    for (const netlist::Net& net : app.gdsExtraction.nets) {
        if (net.power == netlist::PowerRole::Vdd) vddPowerId = net.id;
        if (net.power == netlist::PowerRole::Gnd) gndPowerId = net.id;
    }
    std::fprintf(stderr, "wizard mapping: vdd=%d vss=%d (power net ids %d/%d)\n",
                 wizardMapping.vddNet, wizardMapping.vssNet, vddPowerId, gndPowerId);
    if (vddPowerId > 0 && gndPowerId > 0 &&
        (wizardMapping.vddNet != vddPowerId || wizardMapping.vssNet != gndPowerId)) {
        std::fprintf(stderr, "auto mapping did not pick the geometry-derived power nets\n");
        return 21;
    }
    if (!app.netlistSimulationReady()) {
        std::fprintf(stderr, "netlist simulation is not ready after extraction\n");
        return 13;
    }
    std::string simStartError;
    if (!app.startNetlistSimulation(simStartError)) {
        std::fprintf(stderr, "app-level simulation failed to start: %s\n", simStartError.c_str());
        return 14;
    }
    if (!app.netSimActive || app.step != 42 || app.signals.empty()) {
        std::fprintf(stderr, "app-level simulation state is invalid\n");
        return 15;
    }
    std::string applyError;
    if (!app.applyNetlistMapping(app.netMapping, applyError)) {
        std::fprintf(stderr, "app-level mapping apply failed: %s\n", applyError.c_str());
        return 16;
    }
    if (!app.netSimActive || app.step != 42) {
        std::fprintf(stderr, "app-level mapping apply did not restart the simulation\n");
        return 17;
    }
    app.setRunning(false);
    app.stepSim();
    if (app.step != 43) {
        std::fprintf(stderr, "app-level simulation did not step\n");
        return 18;
    }
    app.stopNetlistSimulation();
    if (app.netSimActive || !app.findSignal("a15") || !app.findSignal("clk")) {
        std::fprintf(stderr, "demo simulation state was not restored\n");
        return 19;
    }
    std::fprintf(stderr, "app-level netlist simulation and demo restore ok\n");

    // Pixel-exact rasterizer against an independent area reference.
    {
        const int failures = testPixelRaster();
        if (failures != 0) return 22;
    }
    {
        const int failures = testKeyholeGeometry();
        if (failures != 0) return 25;
    }

    // Pixel-exact conversion: every source mask rasterized back from the GDS
    // on its own pixel grid must equal the PNG foreground pixel for pixel.
    {
        gdsio::Library library;
        gdsio::LoadOptions loadOptions;
        std::string loadError;
        if (!gdsio::load(app.wizardOutput, library, loadOptions, loadError)) {
            std::fprintf(stderr, "pixel check: cannot load converted GDS: %s\n", loadError.c_str());
            return 23;
        }
        const gds::ConvertOptions convertOptions;
        const double dbuNm = library.dbuMeters * 1e9;
        const double pitchNm = convertOptions.micrometerPerPixel * 1000.0;
        std::string report;
        int checked = 0;
        for (const WizardSource& source : app.wizardSources) {
            std::vector<uint8_t> mask;
            int width = 0, height = 0;
            std::string maskError;
            if (!gds::loadMaskBinary(source.path, convertOptions, mask, width, height, maskError)) {
                std::fprintf(stderr, "pixel check: %s\n", maskError.c_str());
                return 23;
            }
            std::vector<gdsio::Polygon> polygons;
            for (const gdsio::Polygon& polygon : library.polygons) {
                if (polygon.layer == source.level) polygons.push_back(polygon);
            }
            pixel::Scene scene;
            scene.setDbuToNm(dbuNm);
            scene.setLayer(0, std::move(polygons));
            // flipY: PNG row 0 is the top, i.e. y = height * pitch.
            const pixel::View view{0.0, (double)height * pitchNm, pitchNm, width, height};
            std::vector<uint8_t> coverage;
            scene.coverage(0, view, coverage);
            auto differs = [&](size_t i) {
                // On the pixel grid every pixel is either fully inside or fully outside.
                return coverage[i] != mask[i] * 255u;
            };
            long long different = 0;
            for (size_t i = 0; i < mask.size(); ++i) different += differs(i) ? 1 : 0;
            if (!report.empty()) report += ", ";
            report += source.fileName + "=" + std::to_string(different);
            if (different != 0) {
                ++checked;
                long long shown = 0;
                for (size_t i = 0; i < mask.size() && shown < 5; ++i) {
                    if (differs(i)) {
                        std::fprintf(stderr, "  %s pixel (%d,%d): gds=%u png=%u\n", source.fileName.c_str(),
                                     (int)(i % (size_t)width), (int)(i / (size_t)width), coverage[i], mask[i]);
                        ++shown;
                    }
                }
            }
        }
        std::fprintf(stderr, "pixel check (mask pixels differing from GDS): %s\n", report.c_str());
        if (checked != 0) return 23;

        // Exact outlines are pixel outlines: every vertex sits on the mask
        // grid and no edge is diagonal.
        const double dbuPerPixel = convertOptions.micrometerPerPixel * 1000.0 / dbuNm;
        long long offGrid = 0, diagonals = 0;
        for (const gdsio::Polygon& polygon : library.polygons) {
            for (size_t i = 0; i < polygon.points.size(); ++i) {
                const gdsio::Point& a = polygon.points[i];
                const gdsio::Point& b = polygon.points[(i + 1) % polygon.points.size()];
                if (std::fmod(a.x, dbuPerPixel) != 0.0 || std::fmod(a.y, dbuPerPixel) != 0.0) {
                    if (offGrid < 5) {
                        std::fprintf(stderr, "  layer %d/%d vertex (%.10g, %.10g) is off the pixel grid\n", polygon.layer,
                                     polygon.datatype, a.x, a.y);
                    }
                    ++offGrid;
                }
                if (a.x != b.x && a.y != b.y) {
                    if (diagonals < 5) {
                        std::fprintf(stderr, "  layer %d/%d diagonal edge (%.10g, %.10g)-(%.10g, %.10g)\n", polygon.layer,
                                     polygon.datatype, a.x, a.y, b.x, b.y);
                    }
                    ++diagonals;
                }
            }
        }
        std::fprintf(stderr, "geometry check (off-grid vertices, diagonal edges): %lld, %lld\n", offGrid, diagonals);
        if (offGrid != 0 || diagonals != 0) return 24;

        // Rebuild cost of the whole converted layout in a 1180x850 viewport.
        const auto start = std::chrono::steady_clock::now();
        pixel::Scene scene;
        scene.setDbuToNm(dbuNm);
        double minX = 0, minY = 0, maxX = 0, maxY = 0;
        bool have = false;
        for (int slot = 0; slot < (int)kLayers.size(); ++slot) {
            std::vector<gdsio::Polygon> polygons;
            for (const gdsio::Polygon& polygon : library.polygons) {
                if (polygon.layer == kLayers[(size_t)slot].level &&
                    polygon.datatype == kLayers[(size_t)slot].datatype) {
                    polygons.push_back(polygon);
                }
                for (const gdsio::Point& p : polygon.points) {
                    const double x = p.x * dbuNm, y = p.y * dbuNm;
                    if (!have) { minX = maxX = x; minY = maxY = y; have = true; continue; }
                    minX = std::min(minX, x); maxX = std::max(maxX, x);
                    minY = std::min(minY, y); maxY = std::max(maxY, y);
                }
            }
            scene.setLayer(slot, std::move(polygons));
        }
        std::vector<pixel::LayerStyle> styles((size_t)kLayers.size());
        std::vector<int> order;
        for (int slot : kDrawOrder) {
            styles[(size_t)slot] = {kLayers[(size_t)slot].colorV1, 1.0f};
            order.push_back(slot);
        }
        std::vector<uint32_t> rgba;
        double renderMs = 0.0;
        for (int repeat = 0; repeat < 5; ++repeat) {
            const auto t0 = std::chrono::steady_clock::now();
            pixel::View view;
            view.nmPerPixel = std::max(maxX - minX, maxY - minY) / 1180.0;
            view.leftNm = minX;
            view.topNm = maxY;
            view.width = 1180;
            view.height = 850;
            scene.render(view, order, styles.data(), rgba);
            renderMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        }
        std::fprintf(stderr, "pixel raster: full-layout 1180x850 composite %.2f ms per frame (unit %.4g nm)\n",
                     renderMs / 5.0, scene.unitNm());
    }
    SDL_Quit();
    return 0;
}
