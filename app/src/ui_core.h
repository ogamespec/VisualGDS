#pragma once

#include "app.h"

#include "imgui.h"

#include <SDL3/SDL.h>

#include <filesystem>
#include <string>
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
    SDL_Texture* layers[7] = {};
    SDL_Texture* preview = nullptr;
};

struct ResourceCache {
    SDL_Renderer* renderer = nullptr;
    std::filesystem::path assetDir;
    SceneTextures scenes[3];
    bool gdsLoaded = false;
    int gdsWidth = 0;
    int gdsHeight = 0;
    std::array<SDL_Texture*, 7> gdsLayers{};

    SDL_Texture* layerTexture(int layout, int layerIndex);
    SDL_Texture* previewTexture(int layout);
    int sceneWidth(int layout);
    int sceneHeight(int layout);
    void loadScene(int layout);
    bool loadGdsProject(const std::filesystem::path& path, App& app, std::string& error);
    void clearGdsProject();
    bool hasGdsProject() const { return gdsLoaded; }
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
