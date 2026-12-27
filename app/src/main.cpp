#include "app.h"
#include "gds_view.h"
#include "i18n.h"
#include "ui_core.h"

#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

namespace {

struct CommandLine {
    std::string screenshot;
    std::string modal;
    std::string script;
    std::string gdsPath;
    std::string openGdsPath;
    int layout = -1;
    double zoom = 0.0;
    double centerXUm = 0.0;
    double centerYUm = 0.0;
    bool hasCenter = false;
    std::string layers;      // "4/0,5,6/2": only these GDS layer/datatype slots stay visible
    double pxPerUnit = 0.0;  // one layout grid cell in this many screen pixels
    bool noSnap = false;
    std::string dumpView;    // file receiving the effective canvas view
    std::string spicePath;   // SPICE netlist imported and bound after --gds
    std::string stimPath;    // load a stimulus model (.stim) after startup
    std::string focusDevice; // select + zoom to a device: "M123" or "123"
    std::string focusNet;    // select + zoom to a net by its display name
    int focusIssue = -1;     // select + zoom to an extraction issue by index (0-based)
    bool demo = false;
    bool simulate = false;
    int width = 1600;
    int height = 1000;
    bool visible = true;
    bool keepConsole = false;
    std::string lang; // "en"/"ru"/"de"/"zh"/"kk" override, not persisted
};

CommandLine parseArgs(int argc, char** argv) {
    CommandLine options;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--screenshot" && i + 1 < argc) options.screenshot = argv[++i];
        else if (arg == "--modal" && i + 1 < argc) options.modal = argv[++i];
        else if (arg == "--gds" && i + 1 < argc) options.gdsPath = argv[++i];
        else if (arg == "--open-gds" && i + 1 < argc) options.openGdsPath = argv[++i];
        else if (arg == "--demo") options.demo = true;
        else if (arg == "--sim") options.simulate = true;
        else if (arg == "--script" && i + 1 < argc) options.script = argv[++i];
        else if (arg == "--layout" && i + 1 < argc) options.layout = std::atoi(argv[++i]);
        else if (arg == "--zoom" && i + 1 < argc) options.zoom = std::atof(argv[++i]);
        else if (arg == "--px-per-unit" && i + 1 < argc) options.pxPerUnit = std::atof(argv[++i]);
        else if (arg == "--no-snap") options.noSnap = true;
        else if (arg == "--layers" && i + 1 < argc) options.layers = argv[++i];
        else if (arg == "--dump-view" && i + 1 < argc) options.dumpView = argv[++i];
        else if (arg == "--spice" && i + 1 < argc) options.spicePath = argv[++i];
        else if (arg == "--focus-device" && i + 1 < argc) options.focusDevice = argv[++i];
        else if (arg == "--focus-net" && i + 1 < argc) options.focusNet = argv[++i];
        else if (arg == "--focus-issue" && i + 1 < argc) options.focusIssue = std::atoi(argv[++i]);
        else if (arg == "--stim" && i + 1 < argc) options.stimPath = argv[++i];
        else if (arg == "--center" && i + 1 < argc) {
            const std::string value = argv[++i];
            const size_t comma = value.find(',');
            if (comma != std::string::npos) {
                options.centerXUm = std::atof(value.substr(0, comma).c_str());
                options.centerYUm = std::atof(value.substr(comma + 1).c_str());
                options.hasCenter = true;
            }
        }
        else if (arg == "--console") options.keepConsole = true;
        else if (arg == "--lang" && i + 1 < argc) options.lang = argv[++i];
        else if (arg == "--width" && i + 1 < argc) options.width = std::clamp(std::atoi(argv[++i]), 1200, 3840);
        else if (arg == "--height" && i + 1 < argc) options.height = std::clamp(std::atoi(argv[++i]), 760, 2400);
    }
    if (!options.screenshot.empty()) options.visible = false;
    return options;
}

std::filesystem::path findAssetDir(const std::filesystem::path& exeDir) {
    const std::vector<std::filesystem::path> candidates = {
        exeDir / "assets" / "app",
        exeDir.parent_path() / "assets" / "app",
        std::filesystem::current_path() / "assets" / "app",
        std::filesystem::path("C:/Work/VisualGDS/assets/app"),
    };
    for (const auto& candidate : candidates) {
        std::error_code ec;
        if (std::filesystem::exists(candidate / "scene1" / "layer-clk.png", ec)) return candidate;
        if (std::filesystem::exists(candidate / "scene1" / "layer-diffusion.png", ec)) return candidate;
    }
    return exeDir / "assets" / "app";
}

ModalKind parseModal(const std::string& value) {
    if (value == "settings") return ModalKind::Settings;
    if (value == "wizard") return ModalKind::Wizard;
    if (value == "agents") return ModalKind::Agents;
    if (value == "scenario") return ModalKind::Scenario;
    if (value == "netlist") return ModalKind::Netlist;
    if (value == "mapping") return ModalKind::SimMapping;
    return ModalKind::None;
}

struct ScriptEvent {
    int frame = 0;
    int type = 0;   // 0 = move, 1 = button down, 2 = button up, 3 = wheel
    float x = 0.0f;
    float y = 0.0f;
    float wheel = 0.0f;
    int button = 0; // 0 = left, 1 = right
};

struct UiScript {
    std::vector<ScriptEvent> events;
    int endFrame = 0;
};

// "4/0,5,6/2": the slots whose layer (and datatype, when given) are listed
// stay visible, every other slot is hidden.
void applyLayerFilter(App& app, const std::string& spec) {
    std::array<bool, 13> keep{};
    size_t begin = 0;
    while (begin <= spec.size()) {
        const size_t end = spec.find(',', begin);
        const std::string item = spec.substr(begin, end == std::string::npos ? std::string::npos : end - begin);
        const size_t slash = item.find('/');
        const int layer = std::atoi(item.c_str());
        const int datatype = slash == std::string::npos ? 0 : std::atoi(item.c_str() + slash + 1);
        for (int slot = 0; slot < (int)kLayers.size(); ++slot) {
            if (slash == std::string::npos) {
                if (gdsview::kLayerNumbers[(size_t)slot] != layer) continue;
            } else if (!gdsview::slotTakes(slot, layer, datatype)) {
                continue;
            }
            keep[(size_t)slot] = true;
        }
        if (end == std::string::npos) break;
        begin = end + 1;
    }
    for (int slot = 0; slot < (int)kLayers.size(); ++slot) app.layerVisible[(size_t)slot] = keep[(size_t)slot];
}

UiScript parseUiScript(const std::string& source) {
    UiScript script;
    int cursor = 3;
    size_t begin = 0;
    while (begin <= source.size()) {
        const size_t end = source.find(';', begin);
        const std::string token = source.substr(begin, end == std::string::npos ? std::string::npos : end - begin);
        if (token.rfind("click:", 0) == 0) {
            const size_t comma = token.find(',', 6);
            if (comma != std::string::npos) {
                const float x = (float)std::atof(token.substr(6, comma - 6).c_str());
                const float y = (float)std::atof(token.substr(comma + 1).c_str());
                script.events.push_back({cursor, 0, x, y});
                script.events.push_back({cursor, 1, x, y});
                script.events.push_back({cursor + 1, 2, x, y});
                cursor += 3;
            }
        } else if (token.rfind("wheel:", 0) == 0) {
            // "wheel:dz" or the documented "wheel:x,y,dz": x,y place the
            // cursor so the wheel lands on the widget under it.
            const std::string args = token.substr(6);
            const size_t c1 = args.find(',');
            if (c1 == std::string::npos) {
                script.events.push_back({cursor, 3, 0.0f, 0.0f, (float)std::atof(args.c_str())});
            } else {
                const float wx = (float)std::atof(args.substr(0, c1).c_str());
                const size_t c2 = args.find(',', c1 + 1);
                float wy = 0.0f;
                float dz = 0.0f;
                if (c2 == std::string::npos) {
                    dz = (float)std::atof(args.substr(c1 + 1).c_str());
                } else {
                    wy = (float)std::atof(args.substr(c1 + 1, c2 - c1 - 1).c_str());
                    dz = (float)std::atof(args.substr(c2 + 1).c_str());
                }
                script.events.push_back({cursor, 0, wx, wy});
                script.events.push_back({cursor, 3, wx, wy, dz});
            }
            cursor += 2;
        } else if (token.rfind("move:", 0) == 0) {
            const size_t comma = token.find(',', 5);
            if (comma != std::string::npos) {
                script.events.push_back({cursor, 0, (float)std::atof(token.substr(5, comma - 5).c_str()),
                                         (float)std::atof(token.substr(comma + 1).c_str())});
                cursor += 1;
            }
        } else if (token.rfind("rdown:", 0) == 0) {
            const size_t comma = token.find(',', 6);
            if (comma != std::string::npos) {
                script.events.push_back({cursor, 1, (float)std::atof(token.substr(6, comma - 6).c_str()),
                                         (float)std::atof(token.substr(comma + 1).c_str()), 0.0f, 1});
                cursor += 2;
            }
        } else if (token.rfind("rup:", 0) == 0) {
            const size_t comma = token.find(',', 4);
            if (comma != std::string::npos) {
                script.events.push_back({cursor, 2, (float)std::atof(token.substr(4, comma - 4).c_str()),
                                         (float)std::atof(token.substr(comma + 1).c_str()), 0.0f, 1});
                cursor += 2;
            }
        } else if (token.rfind("wait:", 0) == 0) {
            cursor += std::max(1, std::atoi(token.substr(5).c_str()));
        }
        if (end == std::string::npos) break;
        begin = end + 1;
    }
    script.endFrame = cursor + 2;
    return script;
}

} // namespace

int main(int argc, char** argv) {
    const CommandLine options = parseArgs(argc, argv);
    const UiScript uiScript = parseUiScript(options.script);

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_WindowFlags windowFlags = SDL_WINDOW_RESIZABLE;
    if (!options.visible) windowFlags |= SDL_WINDOW_HIDDEN;
    SDL_Window* window = SDL_CreateWindow("VisualGDS", options.width, options.height, windowFlags);
    if (!window) {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_SetWindowMinimumSize(window, 1440, 940);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, nullptr);
    if (!renderer) renderer = SDL_CreateRenderer(window, "software");
    if (!renderer) {
        std::fprintf(stderr, "SDL_CreateRenderer failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }
    SDL_SetRenderVSync(renderer, 1);
    SDL_SetRenderDrawColor(renderer, 7, 12, 19, 255);
    SDL_RenderClear(renderer);
    SDL_RenderPresent(renderer);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

    FontSet fonts;
    loadFonts(io, fonts);
    ImGui_ImplSDL3_InitForSDLRenderer(window, renderer);
    ImGui_ImplSDLRenderer3_Init(renderer);

    const std::filesystem::path exeDir = SDL_GetBasePath();
    App app;
    app.assetDir = findAssetDir(exeDir);
    if (SDL_Surface* icon = SDL_LoadPNG((app.assetDir / "icon.png").string().c_str())) {
        SDL_SetWindowIcon(window, icon);
        SDL_DestroySurface(icon);
    }
    app.init(exeDir / "data");
    if (!options.lang.empty()) {
        i18nSetLang((Lang)langFromCode(options.lang.c_str()));
        app.settings.language = i18nLangIndex();
    }
    if (options.layout >= 0) {
        app.layout = (LayoutMode)std::clamp(options.layout, 0, 2);
        app.settings.layout = (int)app.layout;
    }
    app.modal = parseModal(options.modal);
    const bool modalRequested = !options.modal.empty();

    ResourceCache resources;
    resources.renderer = renderer;
    resources.assetDir = app.assetDir;
    const std::filesystem::path viewerPath = !options.gdsPath.empty()
        ? std::filesystem::path(options.gdsPath)
        : std::filesystem::path(options.openGdsPath);
    if (!viewerPath.empty()) {
        std::string error;
        if (!resources.loadGdsProject(viewerPath, app, error)) {
            std::fprintf(stderr, "GDS viewer: %s\n", error.c_str());
            app.project.error = error;
        }
    } else if (options.demo) {
        app.activateDemoProject();
    }
    App::GdsView& gdsView = app.gdsView[(int)app.layout];
    if (options.zoom > 0.0) gdsView.zoom = std::max(1.0, options.zoom);
    if (options.pxPerUnit > 0.0) app.gdsPxPerUnitRequest = options.pxPerUnit;
    if (options.noSnap) app.settings.pixelSnap = false;
    if (options.hasCenter && !viewerPath.empty()) {
        // Aim the viewer at a die point (um) for scripted inspection.
        const int layoutIndex = (int)app.layout;
        const double dieWnm = app.project.previewNmPerPixel * (double)std::max(1, resources.sceneWidth(layoutIndex));
        const double dieHnm = app.project.previewNmPerPixel * (double)std::max(1, resources.sceneHeight(layoutIndex));
        if (dieWnm > 0.0) {
            gdsView.centerX = (options.centerXUm * 1000.0 - app.project.previewOriginXnm) / dieWnm;
        }
        if (dieHnm > 0.0) {
            gdsView.centerY = (app.project.previewTopYnm - options.centerYUm * 1000.0) / dieHnm;
        }
    }
    if (!options.layers.empty() && !viewerPath.empty()) applyLayerFilter(app, options.layers);
    app.gdsViewDumpPath = options.dumpView;
    if (!options.gdsPath.empty()) {
        app.extractGds(std::filesystem::path(options.gdsPath));
    }
    if (!options.spicePath.empty()) {
        if (!app.loadSpiceForExtraction(std::filesystem::path(options.spicePath))) {
            std::fprintf(stderr, "SPICE import: %s\n", app.spiceError.c_str());
        } else {
            const spice::Comparison& comparison = app.spiceBinding.comparison();
            std::fprintf(stderr, "SPICE: %s · устройств %d · привязано %d · имён цепей %d · конфликтов %d · расхождений %d\n",
                         options.spicePath.c_str(), (int)app.spiceNetlist.devices.size(), comparison.matched,
                         comparison.adoptedNets, (int)comparison.conflicts.size(), comparison.wiringMismatches);
        }
    }
    if (!options.focusDevice.empty() && app.gdsExtractionDone) {
        const std::string& name = options.focusDevice;
        const std::string digits = (!name.empty() && (name[0] == 'M' || name[0] == 'm')) ? name.substr(1) : name;
        const bool allDigits = !digits.empty() &&
            std::all_of(digits.begin(), digits.end(), [](char c) { return std::isdigit((unsigned char)c); });
        int deviceId = allDigits ? std::atoi(digits.c_str()) : -1;
        if (deviceId < 1 && app.spiceLoaded) {
            const int externalIndex = app.spiceNetlist.findDevice(name);
            if (externalIndex >= 0) deviceId = app.spiceBinding.deviceForExternal(externalIndex);
        }
        if (deviceId >= 1 && deviceId <= (int)app.gdsExtraction.devices.size()) {
            app.selectNetlistDevice(deviceId, true);
            std::fprintf(stderr, "focus: device %d (%s)\n", deviceId, app.netlistDeviceLabel(deviceId).c_str());
        } else {
            std::fprintf(stderr, "focus-device: устройство «%s» не найдено\n", name.c_str());
        }
    }
    if (!options.focusNet.empty() && app.gdsExtractionDone) {
        int netId = -1;
        for (const netlist::Net& net : app.gdsExtraction.nets) {
            std::string label = app.netlistNetLabel(net.id);
            for (char& c : label) c = (char)std::tolower((unsigned char)c);
            std::string wanted = options.focusNet;
            for (char& c : wanted) c = (char)std::tolower((unsigned char)c);
            if (label == wanted) {
                netId = net.id;
                break;
            }
        }
        if (netId > 0) {
            app.selectNetlistNet(netId, true);
            std::fprintf(stderr, "focus: net %d (%s)\n", netId, app.netlistNetLabel(netId).c_str());
        } else {
            std::fprintf(stderr, "focus-net: цепь «%s» не найдена\n", options.focusNet.c_str());
        }
    }
    if (options.focusIssue >= 0 && app.gdsExtractionDone) {
        const int index = options.focusIssue;
        if (index < (int)app.gdsExtraction.issues.size()) {
            app.gdsSelectedIssue = index;
            app.gdsIssueFocusPending = true;
            std::fprintf(stderr, "focus: issue %d\n", index);
        } else {
            std::fprintf(stderr, "focus-issue: index %d out of range (%d issues)\n", index,
                         (int)app.gdsExtraction.issues.size());
        }
    }
    // Explicit element focus means the canvas, not the report window.
    if ((!options.focusDevice.empty() || !options.focusNet.empty() || options.focusIssue >= 0) &&
        app.modal == ModalKind::Netlist) {
        app.modal = ModalKind::None;
    }
    if (options.simulate) {
        std::string error;
        if (!app.startNetlistSimulation(error)) {
            std::fprintf(stderr, "Netlist simulation: %s\n", error.c_str());
        } else {
            app.modal = ModalKind::None;
            app.gdsSimScreen = true;
            app.setRunning(false);
            app.toastTimer = 0.0f;
            app.toast.clear();
        }
    }
    if (!options.stimPath.empty()) {
        std::string skipped;
        if (app.loadScenario(options.stimPath, skipped)) {
            std::fprintf(stderr, "stimulus: %s%s\n", options.stimPath.c_str(),
                         skipped.empty() ? "" : (" (skipped " + skipped + " unknown rules)").c_str());
        } else {
            std::fprintf(stderr, "stimulus: не удалось загрузить %s\n", options.stimPath.c_str());
        }
    }
    // An explicit --modal wins over modal changes made by loading/simulation,
    // so headless runs (and agents) can open or close windows deterministically.
    if (modalRequested) app.modal = parseModal(options.modal);
    if (app.project.mode == ProjectMode::Demo) {
        resources.loadScene((int)app.layout);
    }
#ifdef _WIN32
    if (!options.keepConsole && options.screenshot.empty()) {
        FreeConsole();
    }
#endif

    bool quit = false;
    int frame = 0;
    std::string lastWindowTitle = app.windowTitle();
    SDL_SetWindowTitle(window, lastWindowTitle.c_str());
    const int captureFrame = std::max(3, uiScript.endFrame);
    bool scriptHasPosition = false;
    ImVec2 scriptPosition(0.0f, 0.0f);
    while (!quit) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            ImGui_ImplSDL3_ProcessEvent(&event);
            if (event.type == SDL_EVENT_QUIT) quit = true;
            if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) quit = true;
            if (event.type == SDL_EVENT_KEY_DOWN) {
                if (event.key.key == SDLK_ESCAPE && app.modal != ModalKind::None) {
                    const bool popupOpen = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
                    if (!ImGui::IsAnyItemActive() && !popupOpen) {
                        app.modal = ModalKind::None;
                        app.saveSettings();
                    }
                }
                if (event.key.key == SDLK_F11) {
                    const bool fullscreen = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
                    SDL_SetWindowFullscreen(window, !fullscreen);
                }
                if (event.key.key == SDLK_SPACE &&
                    (app.project.mode == ProjectMode::Demo ||
                     (app.project.mode == ProjectMode::Gds && app.gdsSimScreen && app.netSimActive)) &&
                    app.modal == ModalKind::None && !io.WantTextInput) {
                    app.stepSim();
                }
            }
        }

        ImGui_ImplSDLRenderer3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        if (!uiScript.events.empty() && frame <= uiScript.endFrame) {
            for (const ScriptEvent& ev : uiScript.events) {
                if (ev.frame != frame) continue;
                if (ev.type == 0) {
                    scriptPosition = ImVec2(ev.x, ev.y);
                    scriptHasPosition = true;
                }
                if (scriptHasPosition) io.AddMousePosEvent(scriptPosition.x, scriptPosition.y);
                if (ev.type == 1) io.AddMouseButtonEvent(ev.button, true);
                if (ev.type == 2) io.AddMouseButtonEvent(ev.button, false);
                if (ev.type == 3) io.AddMouseWheelEvent(0.0f, ev.wheel);
            }
            if (scriptHasPosition) io.AddMousePosEvent(scriptPosition.x, scriptPosition.y);
        }
        ImGui::NewFrame();
        const float dt = std::min(io.DeltaTime, 0.1f);
        app.tick(dt);

        const Theme theme = themeFor((int)app.layout);
        applyImGuiTheme(theme);

        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->Pos);
        ImGui::SetNextWindowSize(viewport->Size);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::Begin("##VisualGDSRoot", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus |
                     ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::PopStyleVar(3);

        UI ui;
        ui.dl = ImGui::GetWindowDrawList();
        ui.th = &theme;
        ui.app = &app;
        ui.res = &resources;
        ui.fonts = &fonts;
        ui.W = viewport->Size.x;
        ui.H = viewport->Size.y;
        ui.dl->AddRectFilled(ImVec2(0, 0), ImVec2(ui.W, ui.H), theme.bg);

        ui.blockInput = app.modal != ModalKind::None;
        drawLayout(ui);
        ui.blockInput = false;
        if (app.modal != ModalKind::None) drawModal(ui);
        drawToast(ui);
        {
            const std::string title = app.windowTitle();
            if (title != lastWindowTitle) {
                lastWindowTitle = title;
                SDL_SetWindowTitle(window, title.c_str());
            }
        }

        ImGui::End();
        ImGui::Render();

        SDL_SetRenderDrawColor(renderer, 7, 12, 19, 255);
        SDL_RenderClear(renderer);
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);

        ++frame;
        if (!options.screenshot.empty()) {
            if (frame >= captureFrame) {
                SDL_Surface* surface = SDL_RenderReadPixels(renderer, nullptr);
                if (surface) {
                    const auto screenshotPath = std::filesystem::path(options.screenshot);
                    if (screenshotPath.has_parent_path()) {
                        std::error_code ec;
                        std::filesystem::create_directories(screenshotPath.parent_path(), ec);
                    }
    if (!SDL_SavePNG(surface, screenshotPath.string().c_str())) {
        std::fprintf(stderr, "SDL_SavePNG failed: %s\n", SDL_GetError());
                    }
                    SDL_DestroySurface(surface);
                }
                quit = true;
            }
        } else {
            SDL_RenderPresent(renderer);
        }
    }

    if (options.screenshot.empty()) {
        app.saveSettings();
        app.saveQueue();
    }
    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
