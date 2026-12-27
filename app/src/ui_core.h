#pragma once

#include "app.h"
#include "i18n.h"
#include "pixel_raster.h"

#include "imgui.h"

#include <SDL3/SDL.h>

#include <array>
#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

struct Rect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;

    constexpr float right() const { return x + w; }
    constexpr float bottom() const { return y + h; }
    ImVec2 min() const { return ImVec2(x, y); }
    ImVec2 max() const { return ImVec2(x + w, y + h); }
    ImVec2 center() const { return ImVec2(x + w * 0.5f, y + h * 0.5f); }
    bool contains(const ImVec2& p) const { return p.x >= x && p.y >= y && p.x < x + w && p.y < y + h; }
    Rect inset(float d) const { return {x + d, y + d, w - d * 2.0f, h - d * 2.0f}; }
    Rect inset(float dx, float dy) const { return {x + dx, y + dy, w - dx * 2.0f, h - dy * 2.0f}; }
    Rect translated(float dx, float dy) const { return {x + dx, y + dy, w, h}; }
};

struct Theme {
    bool light = false;
    ImU32 bg = 0;
    ImU32 topbar = 0;
    ImU32 toolbar = 0;
    ImU32 panel = 0;
    ImU32 panel2 = 0;
    ImU32 panel3 = 0;
    ImU32 line = 0;
    ImU32 lineSoft = 0;
    ImU32 ink = 0;
    ImU32 ink2 = 0;
    ImU32 muted = 0;
    ImU32 dim = 0;
    ImU32 accent = 0;
    ImU32 accentInk = 0;
    ImU32 accentSoft = 0;
    ImU32 accentLine = 0;
    ImU32 hover = 0;
    ImU32 danger = 0;
    ImU32 dangerSoft = 0;
    ImU32 scrim = 0;
    ImU32 previewBg = 0;
    ImU32 gridDot = 0;
    ImU32 valueBg[3] = {};
    ImU32 valueFg[3] = {};
    ImU32 valueLine[3] = {};
    ImU32 chipBlueBg = 0, chipBlueFg = 0, chipBlueLine = 0;
    ImU32 chipGreenBg = 0, chipGreenFg = 0, chipGreenLine = 0;
    ImU32 chipAmberBg = 0, chipAmberFg = 0, chipAmberLine = 0;
    ImU32 chipGrayBg = 0, chipGrayFg = 0, chipGrayLine = 0;
    ImU32 chipCoralBg = 0, chipCoralFg = 0, chipCoralLine = 0;
    ImU32 agentBg = 0, agentLine = 0, agentFg = 0;
    ImU32 successBg = 0, successFg = 0, successLine = 0;
    float radiusPanel = 12.0f;
    float radiusCard = 14.0f;
    float radiusButton = 8.0f;
};

enum class Icon {
    None,
    Play,
    Pause,
    Stop,
    Step,
    Reset,
    Plus,
    Minus,
    X,
    Check,
    ChevronDown,
    ChevronRight,
    ChevronLeft,
    Search,
    Download,
    Upload,
    Layers,
    Eye,
    Sliders,
    Wand,
    Bot,
    Activity,
    Cpu,
    Clock,
    Grid,
    Target,
    Move,
    Copy,
    ArrowRight,
    Info,
    Alert,
    CheckCircle,
    External,
    File,
    Folder,
    Gear,
    More,
    Bell,
    Save,
    Queue,
    Trash
};

enum class ButtonStyle { Default, Primary, Ghost, Subtle, Danger, Agent, TopGhost, Link };

struct FontSet {
    std::unordered_map<int, ImFont*> regular;
    std::unordered_map<int, ImFont*> semibold;
    ImFont* get(int size, bool semi = false) const;
};

struct SceneTextures {
    bool loaded = false;
    bool attempted = false;
    int width = 0;
    int height = 0;
    SDL_Texture* layers[13] = {};
    SDL_Texture* preview = nullptr;
};

struct ResourceCache {
    SDL_Renderer* renderer = nullptr;
    std::filesystem::path assetDir;
    SceneTextures scenes[3];
    bool gdsLoaded = false;
    int gdsWidth = 0;
    int gdsHeight = 0;
    double gdsDbuToNm = 1.0;

    // GDS canvas: the visible window is rasterized on a worker thread with
    // exact area coverage, the visible layers are composited into one
    // straight-alpha image and it is blitted 1:1 onto whole screen pixels.
    // Three frame buffers rotate: shown, rendering, ready for upload; a
    // stale frame is drawn where its pixels belong until the next one lands.
    pixel::Scene gdsScene;
    struct GdsJob {
        pixel::View view;
        std::vector<int> order; // slots, bottom to top
        std::array<pixel::LayerStyle, 13> styles{};
    };
    enum class GdsFrameState { Free, Rendering, Ready, Shown };
    struct GdsFrame {
        pixel::View view;
        std::vector<uint32_t> rgba;
    };
    std::array<GdsFrame, 3> gdsFrames;
    std::array<GdsFrameState, 3> gdsFrameStates = {GdsFrameState::Free, GdsFrameState::Free,
                                                    GdsFrameState::Free};
    int gdsReadyFrame = -1;
    int gdsShownFrame = -1;
    GdsJob gdsRequestedJob;
    bool gdsRequestedValid = false;
    GdsJob gdsQueuedJob;
    int gdsQueuedFrame = -1;
    bool gdsJobQueued = false;
    std::thread gdsWorker;
    std::mutex gdsWorkerMutex;
    std::condition_variable gdsWorkerCv;
    bool gdsWorkerStop = false;
    SDL_Texture* gdsViewportTexture = nullptr;
    int gdsViewportTextureWidth = 0;
    int gdsViewportTextureHeight = 0;

    // Tint layer of the selected net: white RGBA whose alpha channel is the
    // net mask from App::netHighlightMask. Rebuilt when the stamp differs.
    SDL_Texture* netHighlightTexture = nullptr;
    int netHighlightTextureWidth = 0;
    int netHighlightTextureHeight = 0;
    uint64_t netHighlightTextureStamp = 0;
    // Uploads App::netHighlightMask when its stamp moved. Returns false while
    // there is nothing to draw (no selection, oversized raster).
    bool updateNetHighlight(const App& app);

    // Wizard live preview: a composite of the loaded mask PNGs, built on a
    // worker thread and uploaded here when ready. `wizardPreviewStamp` is the
    // App::wizardPreviewStamp value the current texture reflects.
    SDL_Texture* wizardPreview = nullptr;
    int wizardPreviewWidth = 0;
    int wizardPreviewHeight = 0;
    uint64_t wizardPreviewReadyStamp = 0;
    bool wizardPreviewBuilding = false;
    bool wizardPreviewJobDone = false; // guarded by wizardPreviewMutex
    std::thread wizardPreviewThread;
    std::mutex wizardPreviewMutex;
    std::vector<uint32_t> wizardPreviewPixels;
    int wizardPreviewPendingWidth = 0;
    int wizardPreviewPendingHeight = 0;
    uint64_t wizardPreviewPendingStamp = 0;
    uint32_t wizardPreviewBackground = 0x060F1A;

    SDL_Texture* layerTexture(int layout, int layerIndex);
    SDL_Texture* previewTexture(int layout);
    int sceneWidth(int layout);
    int sceneHeight(int layout);
    void loadScene(int layout);
    bool loadGdsProject(const std::filesystem::path& path, App& app, std::string& error);
    void clearGdsProject();
    bool hasGdsProject() const { return gdsLoaded; }

    // Hands the canvas view to the pipeline: uploads a finished frame and
    // starts a render when the view or the layer styles changed. The first
    // frame of a project is rendered synchronously so the canvas never blanks.
    void updateGdsViewport(const GdsJob& job);
    // Screen rectangle of the shown frame for the current view `now` with the
    // canvas origin (x0, y0). False while nothing is shown yet.
    bool gdsViewportPlacement(const pixel::View& now, int x0, int y0, ImVec2& pmin, ImVec2& pmax) const;

    // Called each frame the wizard is open: launches the composite job when
    // App::wizardPreviewStamp moved, uploads the finished buffer.
    void updateWizardPreview(const App& app, uint32_t backgroundRgb);
    ~ResourceCache();

  private:
    void gdsWorkerLoop();
    void stopGdsWorker();
    void uploadGdsFrame(size_t frame);
};

struct UI {
    ImDrawList* dl = nullptr;
    const Theme* th = nullptr;
    App* app = nullptr;
    ResourceCache* res = nullptr;
    FontSet* fonts = nullptr;
    float W = 0.0f;
    float H = 0.0f;
    bool blockInput = false;
    int nextId = 0;

    ImFont* font(int size, bool semi = false) const;
    ImVec2 measure(const char* text, int size, bool semi = false) const;
    void text(float x, float y, const char* text, ImU32 color, int size = 12, bool semi = false);
    void textAligned(Rect r, const char* text, ImU32 color, int size = 12, bool semi = false,
                     float alignX = 0.0f, float alignY = 0.5f);
    void paragraph(Rect r, const char* text, ImU32 color, int size = 12, bool semi = false, float lineFactor = 1.45f);

    void panel(Rect r, ImU32 fill, float radius, ImU32 border = 0, float thickness = 1.0f);
    void stroke(Rect r, ImU32 color, float radius, float thickness = 1.0f);
    void lineH(float x1, float x2, float y, ImU32 color, float thickness = 1.0f);
    void lineV(float x, float y1, float y2, ImU32 color, float thickness = 1.0f);

    bool hit(Rect r, bool enabled = true, bool* hovered = nullptr);
    bool button(Rect r, const char* label, ButtonStyle style = ButtonStyle::Default, Icon icon = Icon::None,
                bool enabled = true, int fontSize = 12, bool semi = true);
    bool iconButton(Rect r, Icon icon, ImU32 color, ImU32 hoverBg, bool enabled = true, float iconScale = 0.58f);
    bool toggle(Rect hitRect, bool value, bool enabled = true);
    bool checkbox(Rect box, bool value, ImU32 accent, ImU32 border, ImU32 bg, bool enabled = true);

    void icon(Icon icon, Rect box, ImU32 color, float thickness = 1.7f);
    void valuePill(ImVec2 center, LogicVal value, bool compact = false, float scale = 1.0f);
    ImVec2 valuePillSize(LogicVal value, bool compact = false, float scale = 1.0f) const;
    float chip(ImVec2 pos, const char* text, ImU32 bg, ImU32 fg, ImU32 border, int fontSize = 10, float height = 20.0f);
    void chipCentered(Rect r, const char* text, ImU32 bg, ImU32 fg, ImU32 border, int fontSize = 10);
};

Theme themeFor(int layout);
ImU32 hexColor(uint32_t rgb, int alpha = 255);
ImU32 withAlpha(ImU32 color, float factor);
ImU32 mixColor(ImU32 a, ImU32 b, float t);
void applyImGuiTheme(const Theme& theme);
void loadFonts(ImGuiIO& io, FontSet& fonts);
// Paints a small procedural language flag (vector art in the Icon style).
void drawFlag(ImDrawList* dl, Rect box, Lang lang, float radius = 2.0f);
void drawToast(UI& ui);

void drawWavesPanel(UI& ui, Rect body, int layout);
void drawStimulusPanel(UI& ui, Rect body, int layout);
void drawLayersList(UI& ui, Rect body, int layout, float rowHeight, int fontSize, bool showCounts, bool showHint);
void drawMonitorList(UI& ui, Rect body, int layout, float rowHeight, int nameSize, int maxRows, bool showType);
void drawCanvasBody(UI& ui, Rect body, int layout);

void drawLayout(UI& ui);
void drawModal(UI& ui);
void drawWelcomeScreen(UI& ui);
void drawGdsViewer(UI& ui);
bool openGdsProjectFromDialog(UI& ui);
void showProjectChooser(UI& ui);
std::string issueCategoryRu(const std::string& category);
void showGdsExtractionOnTopology(UI& ui, int issueIndex);
void showGdsExtractionInSimulator(UI& ui);
