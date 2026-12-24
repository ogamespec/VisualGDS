#include "app.h"
#include "gds_view.h"
#include "netlist_sim.h"

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>

#include <cstdio>
#include <filesystem>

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
    const bool ok = app.runWizardConversion();
    std::fprintf(stderr, "conversion ok=%d polygons=%d angles=%d output=%s\n", ok ? 1 : 0,
                 app.wizardPolygons, app.wizardAngleCount, app.wizardOutput.c_str());
    if (!ok) return 5;
    if (!app.extractGds(app.wizardOutput)) {
        std::fprintf(stderr, "GDS extraction failed: %s\n", app.gdsExtractionError.c_str());
        return 6;
    }
    std::fprintf(stderr, "extraction transistors=%d nmos=%d pmos=%d nets=%d errors=%d warnings=%d\n",
                 app.gdsExtraction.counts.transistors, app.gdsExtraction.counts.nmos,
                 app.gdsExtraction.counts.pmos, app.gdsExtraction.counts.nets,
                 app.gdsExtraction.counts.errors, app.gdsExtraction.counts.warnings);
    if (app.gdsExtraction.counts.transistors <= 0) return 7;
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
    SDL_Quit();
    return 0;
}
