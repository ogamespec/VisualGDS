#include "ui_core.h"

#include "gds_reader.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <string>
#include <vector>

namespace {

bool equalsIgnoreCase(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower((unsigned char)a[i]) != std::tolower((unsigned char)b[i])) return false;
    }
    return true;
}

float clampValue(float value, float low, float high) {
    return std::max(low, std::min(high, value));
}

void textMid(UI& ui, float x, float centerY, const char* text, ImU32 color, int size, bool semi = false) {
    const ImVec2 ts = ui.measure(text, size, semi);
    ui.text(x, centerY - ts.y * 0.5f, text, color, size, semi);
}

void textRightMid(UI& ui, float rightX, float centerY, const char* text, ImU32 color, int size, bool semi = false) {
    const ImVec2 ts = ui.measure(text, size, semi);
    ui.text(rightX - ts.x, centerY - ts.y * 0.5f, text, color, size, semi);
}

void drawBrandMark(UI& ui, float x, float cy, float size) {
    const Theme& th = *ui.th;
    const Rect mark{x, cy - size * 0.5f, size, size};
    ui.panel(mark, th.accent, size * 0.28f, 0, 0);
    const float iconSize = size * 0.55f;
    ui.icon(Icon::Cpu, {mark.x + (size - iconSize) * 0.5f, mark.y + (size - iconSize) * 0.5f, iconSize, iconSize},
            th.accentInk, 1.9f);
}

void drawDotBackground(UI& ui, float top, ImU32 color) {
    if (!ui.app->settings.showGrid) return;
    const float spacing = 20.0f;
    for (float y = top + 12.0f; y < ui.H; y += spacing) {
        for (float x = 12.0f; x < ui.W; x += spacing) {
            ui.dl->AddCircleFilled(ImVec2(x, y), 1.1f, color);
        }
    }
}

int severityForIssueFilter(int filter) {
    if (filter == 0) return (int)netlist::Issue::Severity::Error;
    if (filter == 1) return (int)netlist::Issue::Severity::Warning;
    if (filter == 2) return (int)netlist::Issue::Severity::Info;
    return -1;
}

int issueFilterForSeverity(netlist::Issue::Severity severity) {
    if (severity == netlist::Issue::Severity::Error) return 0;
    if (severity == netlist::Issue::Severity::Warning) return 1;
    return 2;
}

bool hasValidTopologyIssue(const App& app, int filter) {
    const int severity = severityForIssueFilter(filter);
    for (const netlist::Issue& issue : app.gdsExtraction.issues) {
        if (!issue.gdsUm.valid) continue;
        if (severity >= 0 && (int)issue.severity != severity) continue;
        return true;
    }
    return false;
}

std::vector<int> topologyIssueIndices(const App& app, int filter) {
    std::vector<int> result;
    const auto& issues = app.gdsExtraction.issues;
    const int severity = severityForIssueFilter(filter);
    for (int i = 0; i < (int)issues.size(); ++i) {
        const netlist::Issue& issue = issues[(size_t)i];
        if (!issue.gdsUm.valid) continue;
        if (severity >= 0 && (int)issue.severity != severity) continue;
        result.push_back(i);
    }
    std::stable_sort(result.begin(), result.end(), [&](int a, int b) {
        const netlist::Issue& left = issues[(size_t)a];
        const netlist::Issue& right = issues[(size_t)b];
        if (left.severity != right.severity) return (int)left.severity > (int)right.severity;
        if (left.category != right.category) return left.category < right.category;
        return false;
    });
    return result;
}

int chooseTopologyFilter(const App& app) {
    if (app.gdsIssueFilter >= 0 && app.gdsIssueFilter <= 2 &&
        hasValidTopologyIssue(app, app.gdsIssueFilter)) {
        return app.gdsIssueFilter;
    }
    if (hasValidTopologyIssue(app, 0)) return 0;
    if (hasValidTopologyIssue(app, 1)) return 1;
    if (hasValidTopologyIssue(app, 2)) return 2;
    return 3;
}

} // namespace

bool openGdsProjectFromDialog(UI& ui) {
    App& app = *ui.app;
    const std::filesystem::path path = gdsio::pickGdsFile();
    if (path.empty()) return false;
    std::string error;
    if (!ui.res->loadGdsProject(path, app, error)) {
        if (app.project.mode == ProjectMode::None) app.project.error = error;
        app.showToast("Не удалось открыть GDS");
        return false;
    }
    app.modal = ModalKind::None;
    app.showToast(trf("GDS открыт: %s", app.project.fileName.c_str()));
    return true;
}

void showProjectChooser(UI& ui) {
    App& app = *ui.app;
    ui.res->clearGdsProject();
    app.closeProject();
    app.modal = ModalKind::None;
}

void showGdsExtractionOnTopology(UI& ui, int issueIndex) {
    App& app = *ui.app;
    if (!app.gdsExtractionDone) return;
    if (issueIndex < 0 || issueIndex >= (int)app.gdsExtraction.issues.size()) issueIndex = -1;
    if (!app.gdsIssuesMatchProject) {
        if (app.gdsExtractionPath.empty()) {
            app.showToast("Нет GDS для просмотра");
            return;
        }
        std::string error;
        if (!ui.res->loadGdsProject(app.gdsExtractionPath, app, error)) {
            app.showToast("Не удалось открыть GDS в просмотрщике");
            return;
        }
    }
    if (issueIndex >= 0) {
        const netlist::Issue& issue = app.gdsExtraction.issues[(size_t)issueIndex];
        app.gdsTopologyFilter = issueFilterForSeverity(issue.severity);
        app.gdsSelectedIssue = issueIndex;
        app.gdsIssueFocusPending = issue.gdsUm.valid;
    } else {
        app.gdsTopologyFilter = chooseTopologyFilter(app);
        app.gdsSelectedIssue = -1;
        app.gdsIssueFocusPending = false;
        const std::vector<int> issueList = topologyIssueIndices(app, app.gdsTopologyFilter);
        if (!issueList.empty()) app.gdsSelectedIssue = issueList.front();
    }
    app.gdsShowIssueOverlay = true;
    app.modal = ModalKind::None;
}

void showGdsExtractionInSimulator(UI& ui) {
    App& app = *ui.app;
    if (!app.gdsExtractionDone) return;
    if (!app.gdsIssuesMatchProject) {
        if (app.gdsExtractionPath.empty()) {
            app.showToast("Нет GDS для симуляции");
            return;
        }
        std::string error;
        if (!ui.res->loadGdsProject(app.gdsExtractionPath, app, error)) {
            app.showToast("Не удалось открыть GDS в просмотрщике");
            return;
        }
    }
    std::string simError;
    if (!app.startNetlistSimulation(simError)) {
        app.showToast(simError.empty() ? "Не удалось запустить симуляцию нетлиста" : simError);
        return;
    }
    app.gdsSimScreen = true;
    app.setRunning(false);
    app.modal = ModalKind::None;
}

void drawWelcomeScreen(UI& ui) {
    App& app = *ui.app;
    const Theme& th = *ui.th;
    const float W = ui.W;
    const float H = ui.H;

    ui.dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), th.bg);
    drawDotBackground(ui, 0.0f, withAlpha(th.gridDot, 0.75f));
    const float topH = 64.0f;
    ui.dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, topH), th.topbar);
    ui.lineH(0, W, topH, th.line, 1.0f);
    drawBrandMark(ui, 18.0f, topH * 0.5f, 32.0f);
    textMid(ui, 62.0f, topH * 0.5f - 11.0f, "VisualGDS", th.ink, 17, true);
    textMid(ui, 62.0f, topH * 0.5f + 12.0f, "GDSII · просмотр и извлечение нетлиста", th.dim, 9, false);

    const float settingsW = 112.0f;
    const float wizardW = 174.0f;
    const float topButtonW = settingsW + wizardW + 8.0f;
    const float topButtonX = W - 18.0f - topButtonW;
    if (ui.button({topButtonX, topH * 0.5f - 16.0f, wizardW, 32.0f}, "Мастер PNG → GDS", ButtonStyle::Default,
                  Icon::Wand, true, 10, true)) {
        app.modal = ModalKind::Wizard;
    }
    if (ui.button({topButtonX + wizardW + 8.0f, topH * 0.5f - 16.0f, settingsW, 32.0f}, "Настройки",
                  ButtonStyle::Default, Icon::Gear, true, 10, true)) {
        app.modal = ModalKind::Settings;
    }

    const float cardW = std::min(W - 140.0f, 980.0f);
    const float cardH = 448.0f;
    const Rect card{(W - cardW) * 0.5f, topH + (H - topH - cardH) * 0.5f - 16.0f, cardW, cardH};
    ui.panel(card, th.panel, 22.0f, th.line, 1.0f);
    ui.dl->AddRectFilled(ImVec2(card.x + 22.0f, card.y + 1.0f), ImVec2(card.right() - 22.0f, card.y + 4.0f), th.accent,
                         2.0f);

    const float centerX = card.x + card.w * 0.5f;
    const char* kicker = "ПРОЕКТ · GDSII";
    const ImVec2 kickerSize = ui.measure(kicker, 9, true);
    ui.text(centerX - kickerSize.x * 0.5f, card.y + 38.0f, kicker, th.dim, 9, true);
    const char* title = "Откройте GDSII-проект";
    const ImVec2 titleSize = ui.measure(title, 30, true);
    ui.text(centerX - titleSize.x * 0.5f, card.y + 60.0f, title, th.ink, 30, true);

    const char* desc1 = "Загрузите GDSII, чтобы увидеть слои, скрывать и показывать их,";
    const char* desc2 = "масштабировать топологию и извлечь нетлист из схемы.";
    const ImVec2 d1 = ui.measure(desc1, 11, false);
    const ImVec2 d2 = ui.measure(desc2, 11, false);
    ui.text(centerX - d1.x * 0.5f, card.y + 112.0f, desc1, th.muted, 11, false);
    ui.text(centerX - d2.x * 0.5f, card.y + 133.0f, desc2, th.muted, 11, false);

    const float openW = 250.0f;
    const float buttonsX = centerX - openW * 0.5f;
    if (ui.button({buttonsX, card.y + 174.0f, openW, 48.0f}, "Открыть GDS…", ButtonStyle::Primary, Icon::Upload, true,
                  12, true)) {
        openGdsProjectFromDialog(ui);
    }

    if (!app.project.error.empty()) {
        const Rect errorBox{card.x + 56.0f, card.y + 246.0f, card.w - 112.0f, 96.0f};
        ui.panel(errorBox, th.chipCoralBg, 9.0f, th.chipCoralLine, 1.0f);
        ui.icon(Icon::Alert, {errorBox.x + 12.0f, errorBox.y + 12.0f, 15.0f, 15.0f}, th.chipCoralFg, 1.4f);
        ui.dl->PushClipRect(ImVec2(errorBox.x + 36.0f, errorBox.y + 5.0f),
                            ImVec2(errorBox.right() - 10.0f, errorBox.bottom() - 5.0f), true);
        ui.paragraph({errorBox.x + 36.0f, errorBox.y + 9.0f, errorBox.w - 50.0f, 78.0f},
                     app.project.error.c_str(), th.chipCoralFg, 9, false);
        ui.dl->PopClipRect();
    } else {
        struct Feature {
            const char* title;
            const char* description;
            Icon icon;
        };
        const Feature features[3] = {
            {"Слои GDSII", "Видимость, масштаб и панорама геометрии", Icon::Layers},
            {"Извлечение нетлиста", "MOSFET, соединения и проблемные места", Icon::File},
            {"Отчёты", "Список проблемных мест с координатами", Icon::Alert},
        };
        const float featureGap = 12.0f;
        const float featureW = (card.w - 112.0f - featureGap * 2.0f) / 3.0f;
        const float featureY = card.y + 246.0f;
        for (int i = 0; i < 3; ++i) {
            const Rect tile{card.x + 56.0f + (featureW + featureGap) * (float)i, featureY, featureW, 96.0f};
            ui.panel(tile, th.panel2, 12.0f, th.lineSoft, 1.0f);
            ui.icon(features[i].icon, {tile.x + 16.0f, tile.y + 15.0f, 16.0f, 16.0f},
                    i == 0 ? th.accent : th.muted, 1.5f);
            ui.text(tile.x + 41.0f, tile.y + 12.0f, features[i].title, th.ink2, 11, true);
            ui.paragraph({tile.x + 16.0f, tile.y + 44.0f, tile.w - 32.0f, 40.0f}, features[i].description,
                         th.muted, 10, false);
        }
    }
    textMid(ui, centerX, card.y + 374.0f,
            "GDSII-файл ещё не открыт. Загрузите GDS, чтобы просмотреть слои и извлечь нетлист.",
            th.dim, 9, false);
    textMid(ui, centerX, card.y + 393.0f,
            "Логотип VisualGDS в шапке возвращает к выбору проекта.", th.dim, 9, false);
    textMid(ui, centerX, card.bottom() - 28.0f, "VisualGDS · GDSII viewer", th.muted, 9, false);
}

namespace {

// Layer opacity on the GDS canvas; power planes are semi-transparent so the
// signal metal beneath stays readable.
constexpr float kGdsOpacity[13] = {0.90f, 0.20f, 1.0f, 1.0f, 1.0f, 0.26f, 1.0f, 1.0f, 1.0f, 1.0f,
                                   0.60f, 0.60f, 0.90f};

// Deepest zoom: a layout grid cell spans this many screen pixels.
constexpr double kMaxPxPerUnit = 1024.0;
constexpr double kMaxZoomWithoutGrid = 65536.0;

// The die behind the canvas; the static preview defines its coordinate system.
struct GdsDie {
    double originX = 0.0; // left edge, nm
    double topY = 0.0;    // top edge, nm
    double widthNm = 0.0;
    double heightNm = 0.0;
    int previewWidth = 1;
    int previewHeight = 1;
    double nmPerPreviewPx = 1.0;
};

// Effective canvas view. Kept in doubles: at pixel-level zoom a float pan
// would jitter by whole pixels.
struct GdsCanvasView {
    int x0 = 0, y0 = 0; // canvas origin in whole screen pixels
    int width = 0;
    int height = 0;
    double leftNm = 0.0; // layout point in the corner of pixel (0, 0)
    double topNm = 0.0;
    double nmPerPixel = 1.0;
    double zoom = 1.0;      // effective zoom relative to fitting the die
    double pxPerUnit = 0.0; // screen pixels per layout grid cell
    bool snapped = false;   // locked to whole grid cells

    float screenX(double nm) const { return (float)((double)x0 + (nm - leftNm) / nmPerPixel); }
    float screenY(double nm) const { return (float)((double)y0 + (topNm - nm) / nmPerPixel); }
};

double gdsFitScale(const GdsDie& die, const GdsCanvasView& view) {
    return std::min((double)view.width / (double)die.previewWidth,
                    (double)view.height / (double)die.previewHeight);
}

double gdsMaxZoom(const ResourceCache& res, const GdsDie& die, double base) {
    const double unit = res.gdsScene.unitNm();
    if (!(unit > 0.0) || !(base > 0.0)) return kMaxZoomWithoutGrid;
    return std::max(8.0, kMaxPxPerUnit * die.nmPerPreviewPx / (unit * base));
}

GdsCanvasView computeGdsView(App& app, const ResourceCache& res, int layout, const GdsDie& die, Rect body) {
    GdsCanvasView view;
    view.x0 = (int)std::lround(body.x);
    view.y0 = (int)std::lround(body.y);
    view.width = std::max(1, (int)std::lround(body.right()) - view.x0);
    view.height = std::max(1, (int)std::lround(body.bottom()) - view.y0);
    const double base = gdsFitScale(die, view);
    App::GdsView& state = app.gdsView[layout];
    if (app.gdsPxPerUnitRequest > 0.0) {
        const double unit = res.gdsScene.unitNm();
        if (unit > 0.0 && base > 0.0) {
            state.zoom = app.gdsPxPerUnitRequest * die.nmPerPreviewPx / (unit * base);
        }
        app.gdsPxPerUnitRequest = -1.0;
    }
    state.zoom = std::clamp(state.zoom, 1.0, gdsMaxZoom(res, die, base));
    double nmPerPixel = die.nmPerPreviewPx / (base * state.zoom);
    const double unit = res.gdsScene.unitNm();
    if (app.settings.pixelSnap && unit > 0.0) {
        // From about one cell per pixel on, show whole cells: an integer
        // number of screen pixels each, grid lines on pixel boundaries.
        const double cellsPerPx = unit / nmPerPixel;
        if (cellsPerPx >= 0.9) {
            nmPerPixel = unit / (double)std::lround(cellsPerPx);
            view.snapped = true;
        }
    }
    const double viewWNm = (double)view.width * nmPerPixel;
    const double viewHNm = (double)view.height * nmPerPixel;
    const double centerX = die.originX + state.centerX * die.widthNm;
    const double centerY = die.topY - state.centerY * die.heightNm;
    double left = centerX - viewWNm * 0.5;
    double top = centerY + viewHNm * 0.5;
    // The die never leaves the viewport: pan is clamped to its edges.
    left = die.widthNm >= viewWNm ? std::clamp(left, die.originX, die.originX + die.widthNm - viewWNm)
                                  : die.originX + (die.widthNm - viewWNm) * 0.5;
    top = die.heightNm >= viewHNm ? std::clamp(top, die.topY - die.heightNm + viewHNm, die.topY)
                                  : die.topY - (die.heightNm - viewHNm) * 0.5;
    if (view.snapped) {
        left = die.originX + std::floor((left - die.originX) / unit + 0.5) * unit;
        top = die.topY - std::floor((die.topY - top) / unit + 0.5) * unit;
    }
    view.leftNm = left;
    view.topNm = top;
    view.nmPerPixel = nmPerPixel;
    view.zoom = die.nmPerPreviewPx / (nmPerPixel * base);
    view.pxPerUnit = unit > 0.0 ? unit / nmPerPixel : 0.0;
    return view;
}

void dumpGdsView(const std::filesystem::path& path, const GdsCanvasView& view, const std::vector<int>& order) {
    std::ofstream out(path, std::ios::trunc);
    if (!out) return;
    out << std::setprecision(17) << "x0 " << view.x0 << "\ny0 " << view.y0 << "\nwidth " << view.width
        << "\nheight " << view.height << "\nleftNm " << view.leftNm << "\ntopNm " << view.topNm
        << "\nnmPerPixel " << view.nmPerPixel << "\npxPerUnit " << view.pxPerUnit << "\nsnapped "
        << (view.snapped ? 1 : 0) << "\nzoom " << view.zoom << "\norder";
    for (int slot : order) out << ' ' << slot;
    out << '\n';
}

void drawGdsCanvas(UI& ui, Rect body) {
    App& app = *ui.app;
    const Theme& th = *ui.th;
    if (body.w < 80.0f || body.h < 80.0f) return;
    const int layout = (int)app.layout;

    GdsDie die;
    die.previewWidth = std::max(1, ui.res->sceneWidth(layout));
    die.previewHeight = std::max(1, ui.res->sceneHeight(layout));
    die.nmPerPreviewPx = app.project.previewNmPerPixel > 0.0 ? app.project.previewNmPerPixel : 1.0;
    die.originX = app.project.previewOriginXnm;
    die.topY = app.project.previewTopYnm;
    die.widthNm = die.nmPerPreviewPx * (double)die.previewWidth;
    die.heightNm = die.nmPerPreviewPx * (double)die.previewHeight;

    GdsCanvasView view = computeGdsView(app, *ui.res, layout, die, body);
    const double base = gdsFitScale(die, view);

    if (app.gdsNetlistFocusPending) {
        app.gdsNetlistFocusPending = false;
        if (app.gdsIssuesMatchProject) {
            App::GdsView& state = app.gdsView[layout];
            const double bboxW = std::max(1.0, (app.gdsFocusRectUm[2] - app.gdsFocusRectUm[0]) * 1000.0);
            const double bboxH = std::max(1.0, (app.gdsFocusRectUm[3] - app.gdsFocusRectUm[1]) * 1000.0);
            const double target = (double)std::min(body.w, body.h) * 0.42;
            state.zoom = std::clamp(target / (std::max(bboxW, bboxH) / die.nmPerPreviewPx * base), 1.0,
                                    gdsMaxZoom(*ui.res, die, base));
            state.centerX = ((app.gdsFocusRectUm[0] + app.gdsFocusRectUm[2]) * 500.0 - die.originX) / die.widthNm;
            state.centerY = (die.topY - (app.gdsFocusRectUm[1] + app.gdsFocusRectUm[3]) * 500.0) / die.heightNm;
        }
        view = computeGdsView(app, *ui.res, layout, die, body);
    }

    if (app.gdsIssueFocusPending) {
        app.gdsIssueFocusPending = false;
        if (app.gdsIssuesMatchProject && app.gdsSelectedIssue >= 0 &&
            app.gdsSelectedIssue < (int)app.gdsExtraction.issues.size()) {
            const netlist::Issue& issue = app.gdsExtraction.issues[(size_t)app.gdsSelectedIssue];
            if (issue.gdsUm.valid) {
                App::GdsView& state = app.gdsView[layout];
                const double bboxW = std::max(1.0, (issue.gdsUm.x1 - issue.gdsUm.x0) * 1000.0);
                const double bboxH = std::max(1.0, (issue.gdsUm.y1 - issue.gdsUm.y0) * 1000.0);
                const double target = (double)std::min(body.w, body.h) * 0.42;
                state.zoom = std::clamp(target / (std::max(bboxW, bboxH) / die.nmPerPreviewPx * base), 1.0,
                                        gdsMaxZoom(*ui.res, die, base));
                state.centerX = ((issue.gdsUm.x0 + issue.gdsUm.x1) * 500.0 - die.originX) / die.widthNm;
                state.centerY = (die.topY - (issue.gdsUm.y0 + issue.gdsUm.y1) * 500.0) / die.heightNm;
            }
        }
        view = computeGdsView(app, *ui.res, layout, die, body);
    }

    const std::string infoText = app.project.cellName.empty() ? std::string("GDSII")
                                                               : ("GDSII · " + app.project.cellName);
    const ImVec2 infoSize = ui.measure(infoText.c_str(), 9, true);
    const Rect infoRect{body.x + 14.0f, body.y + 14.0f, infoSize.x + 24.0f, 30.0f};
    const Rect fitButton{body.right() - 14.0f - 86.0f, body.y + 14.0f, 86.0f, 30.0f};
    char zoomBuffer[48];
    if (view.snapped) {
        std::snprintf(zoomBuffer, sizeof(zoomBuffer), "%d%%  ·  1:%d", (int)std::lround(view.zoom * 100.0),
                      (int)std::lround(view.pxPerUnit));
    } else {
        std::snprintf(zoomBuffer, sizeof(zoomBuffer), "%d%%", (int)std::lround(view.zoom * 100.0));
    }
    const float zoomWidth = ui.measure(zoomBuffer, 10, true).x + 24.0f;
    const Rect zoomPill{fitButton.x - 8.0f - zoomWidth, body.y + 14.0f, zoomWidth, 30.0f};
    const char* snapLabel = "Пиксели";
    const float snapWidth = 12.0f + 30.0f + 8.0f + ui.measure(snapLabel, 9, true).x + 12.0f;
    const Rect snapPill{zoomPill.x - 8.0f - snapWidth, body.y + 14.0f, snapWidth, 30.0f};

    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool overBody = body.contains(mouse);
    const bool overHud = fitButton.contains(mouse) || zoomPill.contains(mouse) || snapPill.contains(mouse) ||
                         infoRect.contains(mouse);

    if (!ui.blockInput && overBody && !overHud) {
        App::GdsView& state = app.gdsView[layout];
        const float wheel = ImGui::GetIO().MouseWheel;
        const bool panning = ImGui::IsMouseDown(ImGuiMouseButton_Right);
        if (wheel != 0.0f) {
            // Zoom about the pointer so the detail under it stays in place.
            const double nmX = view.leftNm + ((double)mouse.x - (double)view.x0) * view.nmPerPixel;
            const double nmY = view.topNm - ((double)mouse.y - (double)view.y0) * view.nmPerPixel;
            state.zoom = std::clamp(state.zoom * std::pow(1.14, (double)wheel), 1.0, gdsMaxZoom(*ui.res, die, base));
            const double nm2 = die.nmPerPreviewPx / (base * state.zoom);
            state.centerX = (nmX - ((double)mouse.x - (double)view.x0) * nm2 + (double)view.width * nm2 * 0.5 -
                             die.originX) / die.widthNm;
            state.centerY = (die.topY - (nmY + ((double)mouse.y - (double)view.y0) * nm2 -
                                         (double)view.height * nm2 * 0.5)) / die.heightNm;
        }
        if (panning) {
            const ImVec2 delta = ImGui::GetIO().MouseDelta;
            // The canvas follows the cursor: dragging up moves the content up.
            state.centerX -= (double)delta.x * view.nmPerPixel / die.widthNm;
            state.centerY -= (double)delta.y * view.nmPerPixel / die.heightNm;
        }
        if (wheel != 0.0f || panning) view = computeGdsView(app, *ui.res, layout, die, body);
    }

    ui.panel(body, th.light ? hexColor(0xFBF8F2) : hexColor(0x060F1A), 12.0f, th.line, 1.0f);
    if (app.settings.showGrid) {
        const ImU32 dot = th.light ? IM_COL32(120, 105, 88, 38) : IM_COL32(108, 150, 196, 34);
        for (float y = body.y + 9.0f; y < body.bottom(); y += 18.0f) {
            for (float x = body.x + 9.0f; x < body.right(); x += 18.0f) {
                ui.dl->AddRectFilled(ImVec2(x, y), ImVec2(x + 1.5f, y + 1.5f), dot);
            }
        }
    }

    // The visible window goes to the exact-area rasterizer: one texture pixel
    // per screen pixel, all visible layers already composited bottom to top.
    ResourceCache::GdsJob job;
    job.view.leftNm = view.leftNm;
    job.view.topNm = view.topNm;
    job.view.nmPerPixel = view.nmPerPixel;
    job.view.width = view.width;
    job.view.height = view.height;
    for (int slot : kDrawOrder) {
        if (app.layerVisible[slot]) job.order.push_back(slot);
    }
    for (int slot = 0; slot < (int)kLayers.size(); ++slot) {
        job.styles[(size_t)slot] = {layerColorFor(layout, slot), kGdsOpacity[slot]};
    }
    if (!app.gdsViewDumpPath.empty()) dumpGdsView(app.gdsViewDumpPath, view, job.order);
    ui.res->updateGdsViewport(job);

    ui.dl->PushClipRect(body.min(), body.max(), true);
    ImVec2 pmin, pmax;
    if (ui.res->gdsViewportPlacement(job.view, view.x0, view.y0, pmin, pmax)) {
        ui.dl->AddImage((ImTextureID)(intptr_t)ui.res->gdsViewportTexture, pmin, pmax, ImVec2(0.0f, 0.0f),
                        ImVec2(1.0f, 1.0f), IM_COL32(255, 255, 255, 255));
    }
    // The selected net tints its conductor pixels over the layout; the rest of
    // the die recedes so thin traces stay readable in the dense canvas.
    if (app.gdsShowNetHighlight && app.gdsIssuesMatchProject && app.gdsSelectedNet > 0 &&
        ui.res->updateNetHighlight(app) && app.gdsExtraction.nmPerPixel > 0.0) {
        const double nmpp = app.gdsExtraction.nmPerPixel;
        const double x0 = app.gdsExtraction.originXnm;
        const double x1 = x0 + (double)app.netHighlightMaskWidth * nmpp;
        const double yTop = app.gdsExtraction.originYnm;
        const double yBottom = yTop - (double)app.netHighlightMaskHeight * nmpp;
        const ImVec2 ta(view.screenX(x0), view.screenY(yTop));
        const ImVec2 tb(view.screenX(x1), view.screenY(yBottom));
        const ImU32 dim = th.light ? IM_COL32(0x10, 0x18, 0x24, 118) : IM_COL32(0x01, 0x06, 0x0E, 120);
        ui.dl->AddRectFilled(body.min(), body.max(), dim);
        // The light tint leaves the blue-metal hue family: every other tone on
        // the dimmed canvas converges toward it, so fuchsia keeps the fill
        // unmistakable there.
        const ImU32 tint = th.light ? IM_COL32(0xB4, 0x00, 0xBE, 175) : IM_COL32(0x40, 0xE0, 0xFF, 175);
        // Two passes push the fill near opacity, so thin traces stay readable
        // over busy metal instead of washing out.
        for (int pass = 0; pass < 2; ++pass) {
            ui.dl->AddImage((ImTextureID)(intptr_t)ui.res->netHighlightTexture, ta, tb, ImVec2(0.0f, 0.0f),
                            ImVec2(1.0f, 1.0f), tint);
        }
    }
    if (job.order.empty()) {
        textMid(ui, body.x + body.w * 0.5f, body.y + body.h * 0.5f,
                "Все слои GDS скрыты. Включите нужные слои слева.", th.muted, 12, false);
    }
    ui.dl->PopClipRect();

    if (app.gdsShowIssueOverlay && app.gdsIssuesMatchProject && app.gdsExtractionDone &&
        app.project.previewNmPerPixel > 0.0) {
        const std::vector<int> markerIssues = topologyIssueIndices(app, app.gdsTopologyFilter);
        if (!markerIssues.empty()) {
            auto screenFromGds = [&](double xUm, double yUm) -> ImVec2 {
                return ImVec2(view.screenX(xUm * 1000.0), view.screenY(yUm * 1000.0));
            };
            auto markerRect = [&](const netlist::Issue& issue, float minSize) -> Rect {
                const ImVec2 a = screenFromGds(issue.gdsUm.x0, issue.gdsUm.y1);
                const ImVec2 b = screenFromGds(issue.gdsUm.x1, issue.gdsUm.y0);
                const float left = std::min(a.x, b.x);
                const float right = std::max(a.x, b.x);
                const float top = std::min(a.y, b.y);
                const float bottom = std::max(a.y, b.y);
                const float width = std::max(minSize, right - left);
                const float height = std::max(minSize, bottom - top);
                return Rect{(left + right) * 0.5f - width * 0.5f,
                            (top + bottom) * 0.5f - height * 0.5f, width, height};
            };
            auto severityColor = [&](netlist::Issue::Severity severity) -> ImU32 {
                if (severity == netlist::Issue::Severity::Error) {
                    return th.light ? hexColor(0xC62828) : hexColor(0xFF5A5A);
                }
                if (severity == netlist::Issue::Severity::Warning) {
                    return th.light ? hexColor(0xA15C00) : hexColor(0xFFB74D);
                }
                return th.light ? hexColor(0x1565C0) : hexColor(0x6CCBFF);
            };
            auto severityLabel = [](netlist::Issue::Severity severity) -> const char* {
                if (severity == netlist::Issue::Severity::Error) return "ОШИБКА";
                if (severity == netlist::Issue::Severity::Warning) return "ПРЕДУПР.";
                return "ПРИМЕЧ.";
            };
            auto severityChip = [&](netlist::Issue::Severity severity, ImU32& bg, ImU32& fg, ImU32& line) {
                if (severity == netlist::Issue::Severity::Error) {
                    bg = th.chipCoralBg;
                    fg = th.chipCoralFg;
                    line = th.chipCoralLine;
                } else if (severity == netlist::Issue::Severity::Warning) {
                    bg = th.chipAmberBg;
                    fg = th.chipAmberFg;
                    line = th.chipAmberLine;
                } else {
                    bg = th.chipBlueBg;
                    fg = th.chipBlueFg;
                    line = th.chipBlueLine;
                }
            };
            const ImU32 contrast = th.light ? hexColor(0x18212E, 245) : hexColor(0xFFFFFF, 245);
            ui.dl->PushClipRect(body.min(), body.max(), true);
            for (int index : markerIssues) {
                if (index == app.gdsSelectedIssue) continue;
                const netlist::Issue& issue = app.gdsExtraction.issues[(size_t)index];
                const Rect marker = markerRect(issue, 9.0f);
                if (marker.right() < body.x || marker.x > body.right() || marker.bottom() < body.y ||
                    marker.y > body.bottom()) {
                    continue;
                }
                const ImU32 color = severityColor(issue.severity);
                ui.dl->AddRectFilled(ImVec2(marker.x, marker.y), ImVec2(marker.right(), marker.bottom()),
                                     withAlpha(color, 0.14f), 2.0f);
                ui.dl->AddRect(ImVec2(marker.x, marker.y), ImVec2(marker.right(), marker.bottom()),
                               withAlpha(contrast, 0.32f), 2.0f, 0, 2.4f);
                ui.dl->AddRect(ImVec2(marker.x, marker.y), ImVec2(marker.right(), marker.bottom()),
                               withAlpha(color, 0.92f), 2.0f, 0, 1.8f);
            }
            for (int index : markerIssues) {
                if (index != app.gdsSelectedIssue) continue;
                const netlist::Issue& issue = app.gdsExtraction.issues[(size_t)index];
                const Rect marker = markerRect(issue, 34.0f);
                if (marker.right() < body.x || marker.x > body.right() || marker.bottom() < body.y ||
                    marker.y > body.bottom()) {
                    continue;
                }
                const ImU32 color = severityColor(issue.severity);
                const Rect glowOuter{marker.x - 9.0f, marker.y - 9.0f, marker.w + 18.0f, marker.h + 18.0f};
                const Rect glowInner{marker.x - 4.0f, marker.y - 4.0f, marker.w + 8.0f, marker.h + 8.0f};
                ui.dl->AddRect(ImVec2(glowOuter.x, glowOuter.y), ImVec2(glowOuter.right(), glowOuter.bottom()),
                               withAlpha(color, 0.16f), 8.0f, 0, 6.0f);
                ui.dl->AddRect(ImVec2(glowInner.x, glowInner.y), ImVec2(glowInner.right(), glowInner.bottom()),
                               withAlpha(color, 0.34f), 6.0f, 0, 4.5f);
                ui.dl->AddRectFilled(ImVec2(marker.x, marker.y), ImVec2(marker.right(), marker.bottom()),
                                     withAlpha(color, 0.24f), 4.0f);
                ui.dl->AddRect(ImVec2(marker.x, marker.y), ImVec2(marker.right(), marker.bottom()), contrast,
                               4.0f, 0, 5.0f);
                ui.dl->AddRect(ImVec2(marker.x, marker.y), ImVec2(marker.right(), marker.bottom()), color,
                               4.0f, 0, 2.6f);

                // Corner brackets extend beyond the box so the selected target
                // remains visible even when its physical bbox is tiny.
                const float ext = 8.0f;
                const float corner = 14.0f;
                const float left = marker.x - ext;
                const float right = marker.right() + ext;
                const float top = marker.y - ext;
                const float bottom = marker.bottom() + ext;
                ui.dl->AddLine(ImVec2(left, top), ImVec2(left + corner, top), contrast, 3.0f);
                ui.dl->AddLine(ImVec2(left, top), ImVec2(left, top + corner), contrast, 3.0f);
                ui.dl->AddLine(ImVec2(right, top), ImVec2(right - corner, top), contrast, 3.0f);
                ui.dl->AddLine(ImVec2(right, top), ImVec2(right, top + corner), contrast, 3.0f);
                ui.dl->AddLine(ImVec2(left, bottom), ImVec2(left + corner, bottom), contrast, 3.0f);
                ui.dl->AddLine(ImVec2(left, bottom), ImVec2(left, bottom - corner), contrast, 3.0f);
                ui.dl->AddLine(ImVec2(right, bottom), ImVec2(right - corner, bottom), contrast, 3.0f);
                ui.dl->AddLine(ImVec2(right, bottom), ImVec2(right, bottom - corner), contrast, 3.0f);

                const char* label = severityLabel(issue.severity);
                const float tagH = 26.0f;
                const float tagW = ui.measure(label, 9, true).x + 22.0f;
                float tagX = marker.center().x - tagW * 0.5f;
                float tagY = marker.y - tagH - 22.0f;
                bool tagAbove = true;
                if (tagY < body.y + 8.0f) {
                    tagY = marker.bottom() + 22.0f;
                    tagAbove = false;
                }
                tagX = clampValue(tagX, body.x + 8.0f, body.right() - tagW - 8.0f);
                tagY = clampValue(tagY, body.y + 8.0f, body.bottom() - tagH - 8.0f);
                const Rect tagRect{tagX, tagY, tagW, tagH};
                const float leaderX = marker.center().x;
                if (tagAbove) {
                    ui.dl->AddLine(ImVec2(leaderX, tagRect.bottom()), ImVec2(leaderX, marker.y), contrast, 1.8f);
                } else {
                    ui.dl->AddLine(ImVec2(leaderX, tagRect.y), ImVec2(leaderX, marker.bottom()), contrast, 1.8f);
                }
                ImU32 tagBg = 0, tagFg = 0, tagLine = 0;
                severityChip(issue.severity, tagBg, tagFg, tagLine);
                ui.panel({tagRect.x - 2.0f, tagRect.y - 2.0f, tagRect.w + 4.0f, tagRect.h + 4.0f},
                         tagBg, 8.0f, contrast, 1.4f);
                ui.chipCentered(tagRect, label, tagBg, tagFg, tagLine, 9);
            }
            ui.dl->PopClipRect();
        }
    }

    // Netlist elements on the canvas: device boxes with names (LOD-gated),
    // hover, click selection and outlines of the selected net's devices.
    if (app.gdsShowDeviceOverlay && app.gdsExtractionDone && app.gdsIssuesMatchProject &&
        app.project.previewNmPerPixel > 0.0) {
        const auto screenFromGds = [&](double xUm, double yUm) -> ImVec2 {
            return ImVec2(view.screenX(xUm * 1000.0), view.screenY(yUm * 1000.0));
        };
        const double pxPerUm = 1000.0 / view.nmPerPixel;
        const ImU32 nmosColor = th.light ? hexColor(0x0B5E86) : hexColor(0x5FC7FF);
        const ImU32 pmosColor = th.light ? hexColor(0x8E2F66) : hexColor(0xFF7FC4);
        const ImU32 netOutline = th.light ? hexColor(0x0E7DA8) : hexColor(0x40E0FF);
        const ImU32 contrast = th.light ? hexColor(0x18212E, 235) : hexColor(0xFFFFFF, 235);
        constexpr float kBoxMinPx = 3.0f;
        constexpr float kLabelMinPx = 20.0f;
        constexpr int kMaxDrawn = 8000;
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        const bool canvasClick = !ui.blockInput && overBody && !overHud &&
                                 ImGui::IsMouseClicked(ImGuiMouseButton_Left);
        int hoverDevice = -1;
        float hoverArea = 3.4e38f;
        int drawn = 0;
        ui.dl->PushClipRect(body.min(), body.max(), true);
        for (const netlist::Device& device : app.gdsExtraction.devices) {
            if (!device.bboxUm.valid) continue;
            const ImVec2 a = screenFromGds(device.bboxUm.x0, device.bboxUm.y1);
            const ImVec2 b = screenFromGds(device.bboxUm.x1, device.bboxUm.y0);
            const float left = std::min(a.x, b.x);
            const float right = std::max(a.x, b.x);
            const float top = std::min(a.y, b.y);
            const float bottom = std::max(a.y, b.y);
            if (right < body.x || left > body.right() || bottom < body.y || top > body.bottom()) continue;
            const bool selected = device.id == app.gdsSelectedDevice;
            const bool netMember = app.gdsSelectedNet > 0 &&
                (device.gate == app.gdsSelectedNet || device.source == app.gdsSelectedNet ||
                 device.drain == app.gdsSelectedNet);
            const float widthPx = (float)((device.bboxUm.x1 - device.bboxUm.x0) * pxPerUm);
            const float heightPx = (float)((device.bboxUm.y1 - device.bboxUm.y0) * pxPerUm);
            const bool hovered = overBody && !overHud && mouse.x >= left - 4.0f && mouse.x <= right + 4.0f &&
                                 mouse.y >= top - 4.0f && mouse.y <= bottom + 4.0f;
            if (hovered) {
                const float area = std::max(widthPx, 1.0f) * std::max(heightPx, 1.0f);
                if (area < hoverArea) {
                    hoverArea = area;
                    hoverDevice = device.id;
                }
            }
            if (widthPx < kBoxMinPx && heightPx < kBoxMinPx && !selected && !hovered && !netMember) continue;
            if (++drawn > kMaxDrawn) break;
            const ImU32 color = selected ? th.accent : (device.type == "pmos" ? pmosColor : nmosColor);
            const float boxLeft = (left + right) * 0.5f - std::max(widthPx, kBoxMinPx) * 0.5f;
            const float boxTop = (top + bottom) * 0.5f - std::max(heightPx, kBoxMinPx) * 0.5f;
            const float boxRight = boxLeft + std::max(widthPx, kBoxMinPx);
            const float boxBottom = boxTop + std::max(heightPx, kBoxMinPx);
            if (netMember && !selected) {
                ui.dl->AddRect(ImVec2(boxLeft, boxTop), ImVec2(boxRight, boxBottom),
                               withAlpha(netOutline, 0.85f), 1.5f, 0, 1.6f);
            }
            if (selected) {
                const Rect glowOuter{boxLeft - 8.0f, boxTop - 8.0f, boxRight - boxLeft + 16.0f,
                                     boxBottom - boxTop + 16.0f};
                ui.dl->AddRect(ImVec2(glowOuter.x, glowOuter.y), ImVec2(glowOuter.right(), glowOuter.bottom()),
                               withAlpha(color, 0.18f), 7.0f, 0, 5.0f);
                ui.dl->AddRectFilled(ImVec2(boxLeft, boxTop), ImVec2(boxRight, boxBottom),
                                     withAlpha(color, 0.22f), 3.0f);
                const float ext = 7.0f;
                const float corner = 12.0f;
                ui.dl->AddLine(ImVec2(boxLeft - ext, boxTop - ext), ImVec2(boxLeft - ext + corner, boxTop - ext),
                               contrast, 2.6f);
                ui.dl->AddLine(ImVec2(boxLeft - ext, boxTop - ext), ImVec2(boxLeft - ext, boxTop - ext + corner),
                               contrast, 2.6f);
                ui.dl->AddLine(ImVec2(boxRight + ext, boxTop - ext), ImVec2(boxRight + ext - corner, boxTop - ext),
                               contrast, 2.6f);
                ui.dl->AddLine(ImVec2(boxRight + ext, boxTop - ext), ImVec2(boxRight + ext, boxTop - ext + corner),
                               contrast, 2.6f);
                ui.dl->AddLine(ImVec2(boxLeft - ext, boxBottom + ext), ImVec2(boxLeft - ext + corner, boxBottom + ext),
                               contrast, 2.6f);
                ui.dl->AddLine(ImVec2(boxLeft - ext, boxBottom + ext), ImVec2(boxLeft - ext, boxBottom + ext - corner),
                               contrast, 2.6f);
                ui.dl->AddLine(ImVec2(boxRight + ext, boxBottom + ext), ImVec2(boxRight + ext - corner, boxBottom + ext),
                               contrast, 2.6f);
                ui.dl->AddLine(ImVec2(boxRight + ext, boxBottom + ext), ImVec2(boxRight + ext, boxBottom + ext - corner),
                               contrast, 2.6f);
                ui.dl->AddRect(ImVec2(boxLeft, boxTop), ImVec2(boxRight, boxBottom), contrast, 3.0f, 0, 2.6f);
            } else {
                ui.dl->AddRectFilled(ImVec2(boxLeft, boxTop), ImVec2(boxRight, boxBottom),
                                     withAlpha(color, hovered ? 0.30f : 0.12f), 1.5f);
                ui.dl->AddRect(ImVec2(boxLeft, boxTop), ImVec2(boxRight, boxBottom),
                               withAlpha(color, hovered ? 1.0f : 0.75f), 1.5f, 0, hovered ? 2.2f : 1.3f);
            }
            const bool showLabel = (app.gdsShowDeviceLabels || hovered || selected) &&
                                   (selected || hovered || (widthPx >= kLabelMinPx && heightPx >= kLabelMinPx));
            if (showLabel) {
                const std::string labelText = app.netlistDeviceLabel(device.id);
                const float tagH = 18.0f;
                const float tagW = ui.measure(labelText.c_str(), 8, true).x + 14.0f;
                float tagX = (boxLeft + boxRight) * 0.5f - tagW * 0.5f;
                float tagY = boxTop - tagH - 4.0f;
                if (tagY < body.y + 2.0f) tagY = boxBottom + 4.0f;
                tagX = clampValue(tagX, body.x + 2.0f, body.right() - tagW - 2.0f);
                tagY = clampValue(tagY, body.y + 2.0f, body.bottom() - tagH - 2.0f);
                ui.dl->AddRectFilled(ImVec2(tagX, tagY), ImVec2(tagX + tagW, tagY + tagH),
                                     withAlpha(th.panel2, 0.92f), 5.0f);
                ui.dl->AddRect(ImVec2(tagX, tagY), ImVec2(tagX + tagW, tagY + tagH),
                               withAlpha(color, 0.9f), 5.0f, 0, 1.0f);
                ui.text(tagX + 7.0f, tagY + 3.0f, labelText.c_str(), contrast, 8, true);
            }
        }
        if (canvasClick) {
            if (hoverDevice > 0) {
                app.selectNetlistDeviceExclusive(hoverDevice, false);
            } else {
                // No device under the cursor: select the net owning the
                // clicked pixel (metal/poly/diffusion/via of the extraction).
                int pickedNet = -1;
                if (app.netPickReady() && app.gdsExtraction.nmPerPixel > 0.0) {
                    const double nmX = view.leftNm + ((double)mouse.x - (double)view.x0) * view.nmPerPixel;
                    const double nmY = view.topNm - ((double)mouse.y - (double)view.y0) * view.nmPerPixel;
                    const int px = (int)std::floor((nmX - app.gdsExtraction.originXnm) / app.gdsExtraction.nmPerPixel);
                    const int py = (int)std::floor((app.gdsExtraction.originYnm - nmY) / app.gdsExtraction.nmPerPixel);
                    pickedNet = app.netPickAt(px, py);
                }
                if (pickedNet > 0) {
                    app.selectNetlistNetExclusive(pickedNet, false);
                } else {
                    app.clearNetlistSelection();
                }
            }
        }
        if (hoverDevice > 0 && !ui.blockInput) {
            const netlist::Device& device = app.gdsExtraction.devices[(size_t)hoverDevice - 1u];
            char tipBuffer[192];
            std::snprintf(tipBuffer, sizeof(tipBuffer), "%s · %s · G %s · S %s · D %s",
                          app.netlistDeviceLabel(hoverDevice).c_str(), device.type.c_str(),
                          app.netlistNetLabel(device.gate).c_str(), app.netlistNetLabel(device.source).c_str(),
                          app.netlistNetLabel(device.drain).c_str());
            const float tipH = 22.0f;
            const float tipW = ui.measure(tipBuffer, 8, true).x + 16.0f;
            float tipX = mouse.x + 14.0f;
            float tipY = mouse.y + 16.0f;
            tipX = clampValue(tipX, body.x + 4.0f, body.right() - tipW - 4.0f);
            tipY = clampValue(tipY, body.y + 4.0f, body.bottom() - tipH - 4.0f);
            ui.dl->AddRectFilled(ImVec2(tipX, tipY), ImVec2(tipX + tipW, tipY + tipH),
                                 withAlpha(th.panel2, 0.95f), 6.0f);
            ui.dl->AddRect(ImVec2(tipX, tipY), ImVec2(tipX + tipW, tipY + tipH), th.lineSoft, 6.0f, 0, 1.0f);
            ui.text(tipX + 8.0f, tipY + 5.0f, tipBuffer, contrast, 8, true);
        } else if (!ui.blockInput && overBody && !overHud && app.netPickReady() &&
                   app.gdsExtraction.nmPerPixel > 0.0) {
            // Net name under the cursor when no device is hovered.
            const double nmX = view.leftNm + ((double)mouse.x - (double)view.x0) * view.nmPerPixel;
            const double nmY = view.topNm - ((double)mouse.y - (double)view.y0) * view.nmPerPixel;
            const int px = (int)std::floor((nmX - app.gdsExtraction.originXnm) / app.gdsExtraction.nmPerPixel);
            const int py = (int)std::floor((app.gdsExtraction.originYnm - nmY) / app.gdsExtraction.nmPerPixel);
            const int pickedNet = app.netPickAt(px, py);
            if (pickedNet > 0 && pickedNet <= (int)app.gdsExtraction.nets.size()) {
                const std::string& extractionName = app.gdsExtraction.nets[(size_t)pickedNet - 1u].name;
                const std::string display = app.netlistNetLabel(pickedNet);
                std::string tip = trf("Цепь %s", display.c_str());
                if (!equalsIgnoreCase(extractionName, display)) {
                    tip += trf(" (извл. %s)", extractionName.c_str());
                }
                const float tipH = 22.0f;
                const float tipW = ui.measure(tip.c_str(), 8, true).x + 16.0f;
                float tipX = clampValue(mouse.x + 14.0f, body.x + 4.0f, body.right() - tipW - 4.0f);
                float tipY = clampValue(mouse.y + 16.0f, body.y + 4.0f, body.bottom() - tipH - 4.0f);
                ui.dl->AddRectFilled(ImVec2(tipX, tipY), ImVec2(tipX + tipW, tipY + tipH),
                                     withAlpha(th.panel2, 0.95f), 6.0f);
                ui.dl->AddRect(ImVec2(tipX, tipY), ImVec2(tipX + tipW, tipY + tipH),
                               withAlpha(netOutline, 0.9f), 6.0f, 0, 1.0f);
                ui.text(tipX + 8.0f, tipY + 5.0f, tip.c_str(), contrast, 8, true);
            }
        }
        ui.dl->PopClipRect();
    }

    ui.panel(infoRect, withAlpha(th.panel2, 0.92f), 8.0f, th.line, 1.0f);
    ui.textAligned(infoRect, infoText.c_str(), th.ink2, 9, true, 0.5f, 0.5f);

    ui.panel(zoomPill, withAlpha(th.panel2, 0.92f), 8.0f, th.line, 1.0f);
    ui.textAligned(zoomPill, zoomBuffer, th.ink2, 10, true, 0.5f, 0.5f);

    // "Пиксели": lock deep zoom to whole cells of the layout grid, so a
    // PNG-derived mask is shown pixel for pixel instead of anti-aliased.
    const bool gridKnown = ui.res->gdsScene.unitNm() > 0.0;
    ui.panel(snapPill, withAlpha(th.panel2, 0.92f), 8.0f, th.line, 1.0f);
    const Rect snapToggle{snapPill.x + 12.0f, snapPill.y, 30.0f, snapPill.h};
    if (ui.toggle(snapToggle, app.settings.pixelSnap && gridKnown, gridKnown)) {
        app.settings.pixelSnap = !app.settings.pixelSnap;
        app.settingsDirty = true;
    }
    ui.textAligned({snapToggle.right() + 8.0f, snapPill.y, snapPill.right() - snapToggle.right() - 12.0f, snapPill.h},
                   snapLabel, gridKnown ? th.ink2 : th.dim, 9, true, 0.0f, 0.5f);

    if (ui.button(fitButton, "Вписать", ButtonStyle::Default, Icon::Target, true, 9, true)) {
        app.gdsView[layout] = App::GdsView{};
    }

    const char* hint = "Колесо — масштаб к курсору · правая кнопка — панорама";
    const ImVec2 hintSize = ui.measure(hint, 9, false);
    const Rect hintRect{body.x + 14.0f, body.bottom() - 40.0f, hintSize.x + 22.0f, 26.0f};
    if (app.settings.showHints) {
        ui.panel(hintRect, withAlpha(th.panel2, 0.88f), 8.0f, th.lineSoft, 1.0f);
        ui.textAligned(hintRect, hint, th.muted, 9, false, 0.5f, 0.5f);
    }
}

void drawGdsInfoRow(UI& ui, float& y, float x, float right, const char* label, const std::string& value,
                    ImU32 valueColor) {
    const Theme& th = *ui.th;
    ui.text(x, y, label, th.dim, 9, false);
    ui.dl->PushClipRect(ImVec2(x + 98.0f, y - 1.0f), ImVec2(right, y + 20.0f), true);
    ui.text(x + 98.0f, y, value.c_str(), valueColor, 10, false);
    ui.dl->PopClipRect();
    y += 20.0f;
}

// The netlist sidebar block: overlay toggles, element search, the selected
// element card with SPICE binding and the agent task. Returns the y where the
// next sidebar block should start.
float drawGdsNetlistPanel(UI& ui, float sidebarW, float startY) {
    App& app = *ui.app;
    const Theme& th = *ui.th;
    const netlist::Extraction& ex = app.gdsExtraction;
    const float x0 = 14.0f;
    const float x1 = sidebarW - 14.0f;
    static bool open = true;
    static char searchBuffer[64] = "";
    static char bindBuffer[64] = "";
    static int searchIndex = -1;

    float y = startY;
    ui.icon(Icon::Cpu, {16.0f, y + 2.0f, 15.0f, 15.0f}, th.chipBlueFg, 1.5f);
    ui.text(38.0f, y, "Нетлист", th.ink, 13, true);
    const char* countLabel = nullptr;
    char countBuffer[48];
    {
        std::snprintf(countBuffer, sizeof(countBuffer), trFmt("%d транз. · %d цепей"), ex.counts.transistors, ex.counts.nets);
        countLabel = countBuffer;
    }
    const Rect chevron{x1 - 28.0f, y + 1.0f, 28.0f, 24.0f};
    if (ui.button(chevron, "", ButtonStyle::Default, open ? Icon::ChevronDown : Icon::ChevronRight, true, 10, true)) {
        open = !open;
    }
    if (countLabel) textRightMid(ui, chevron.x - 6.0f, y + 10.0f, countLabel, th.dim, 9, false);
    y += 27.0f;
    if (!open) return y + 6.0f;

    // Overlay toggles.
    const char* toggleLabels[3] = {"устройства", "подписи", "цепь"};
    bool* toggleValues[3] = {&app.gdsShowDeviceOverlay, &app.gdsShowDeviceLabels, &app.gdsShowNetHighlight};
    float toggleX = x0;
    for (int i = 0; i < 3; ++i) {
        const Rect box{toggleX, y + 4.0f, 15.0f, 15.0f};
        if (ui.checkbox(box, *toggleValues[i], th.accent, th.line, th.panel3, true)) {
            *toggleValues[i] = !*toggleValues[i];
        }
        ui.text(box.right() + 6.0f, y + 5.0f, toggleLabels[i], th.muted, 9, false);
        toggleX = box.right() + 6.0f + ui.measure(toggleLabels[i], 9, false).x + 18.0f;
    }
    y += 28.0f;

    // Search over devices and nets with prev/next navigation.
    const float navH = 26.0f;
    const Rect searchRect{x0, y, x1 - x0 - 76.0f, navH};
    ui.panel(searchRect, th.panel2, 8.0f, th.lineSoft, 1.0f);
    {
        ImGui::PushID("netlistSearch");
        ImGui::PushStyleColor(ImGuiCol_FrameBg, 0);
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, 0);
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, 0);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f, 5.0f));
        ImGui::SetCursorScreenPos(ImVec2(searchRect.x + 2.0f, searchRect.y + 1.0f));
        const bool searchEnter = ImGui::InputText("##netlistSearch", searchBuffer, sizeof(searchBuffer),
                                                  ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(3);
        ImGui::PopID();
        if (searchEnter) {
            const std::vector<NetlistSearchResult> enterHits = app.netlistSearch(searchBuffer);
            if (!enterHits.empty()) searchIndex = 0;
        }
    }
    if (app.gdsNetlistSearch != searchBuffer) {
        app.gdsNetlistSearch = searchBuffer;
        searchIndex = -1;
    }
    const std::vector<NetlistSearchResult> hits = app.netlistSearch(app.gdsNetlistSearch);
    const Rect prevRect{x1 - 70.0f, y, 30.0f, navH};
    const Rect nextRect{x1 - 36.0f, y, 30.0f, navH};
    if (ui.button(prevRect, "", ButtonStyle::Default, Icon::ChevronLeft, !hits.empty(), 10, true)) {
        searchIndex = searchIndex <= 0 ? (int)hits.size() - 1 : searchIndex - 1;
    }
    if (ui.button(nextRect, "", ButtonStyle::Default, Icon::ChevronRight, !hits.empty(), 10, true)) {
        searchIndex = searchIndex + 1 >= (int)hits.size() ? 0 : searchIndex + 1;
    }
    if (!hits.empty() && searchIndex >= 0 && searchIndex < (int)hits.size()) {
        const NetlistSearchResult& hit = hits[(size_t)searchIndex];
        if (hit.isNet) app.selectNetlistNetExclusive(hit.id, true);
        else app.selectNetlistDeviceExclusive(hit.id, true);
    }
    char hitsBuffer[48] = "—";
    if (!app.gdsNetlistSearch.empty()) {
        std::snprintf(hitsBuffer, sizeof(hitsBuffer), hits.empty() ? "нет" : "%d", (int)hits.size());
    }
    textMid(ui, x0 + (x1 - x0 - 76.0f) * 0.5f, y + navH * 0.5f - 8.0f,
            app.gdsNetlistSearch.empty() ? "поиск M123, GND…" : hitsBuffer, th.dim, 8, false);
    y += navH + 10.0f;

    // Selected element card.
    const bool hasDevice = app.gdsSelectedDevice > 0 &&
                           app.gdsSelectedDevice <= (int)ex.devices.size();
    const bool hasNet = app.gdsSelectedNet > 0 && app.gdsSelectedNet <= (int)ex.nets.size();
    const bool hasIssue = app.gdsSelectedIssue >= 0 &&
                          app.gdsSelectedIssue < (int)ex.issues.size() &&
                          !hasDevice && !hasNet;
    if (hasDevice || hasNet) {
        const bool spiceBound = app.spiceLoaded && hasDevice &&
                                app.spiceBinding.externalForDevice(app.gdsSelectedDevice) >= 0;
        (void)spiceBound;
        const float cardH = hasDevice ? (app.spiceLoaded ? 218.0f : 170.0f) : 104.0f;
        const Rect card{x0, y, x1 - x0, cardH};
        ui.panel(card, th.panel2, 9.0f, th.lineSoft, 1.0f);
        float cy = card.y + 10.0f;
        if (hasDevice) {
            const netlist::Device& device = ex.devices[(size_t)app.gdsSelectedDevice - 1u];
            const std::string label = app.netlistDeviceLabel(device.id);
            ui.text(card.x + 12.0f, cy, label.c_str(), th.ink, 11, true);
            const Rect typeChip{card.right() - 66.0f, cy - 2.0f, 54.0f, 20.0f};
            ui.chipCentered(typeChip, device.type.c_str(),
                            device.type == "pmos" ? th.chipCoralBg : th.chipBlueBg,
                            device.type == "pmos" ? th.chipCoralFg : th.chipBlueFg, th.lineSoft, 8);
            cy += 24.0f;
            struct PinRow {
                const char* name;
                int netId;
            };
            const PinRow pins[3] = {{"затвор", device.gate}, {"исток", device.source}, {"сток", device.drain}};
            for (const PinRow& pin : pins) {
                ui.text(card.x + 12.0f, cy + 3.0f, pin.name, th.dim, 9, false);
                const std::string netText = app.netlistNetLabel(pin.netId);
                const float chipW = std::min(190.0f, ui.measure(netText.c_str(), 9, true).x + 20.0f);
                const Rect chip{card.x + 64.0f, cy, chipW, 22.0f};
                const bool active = pin.netId > 0 && pin.netId == app.gdsSelectedNet;
                if (ui.button(chip, netText.c_str(), active ? ButtonStyle::Primary : ButtonStyle::Default,
                              Icon::None, pin.netId > 0, 9, true)) {
                    app.selectNetlistNet(pin.netId, false);
                }
                cy += 25.0f;
            }
            char bboxBuffer[128] = "";
            if (device.bboxUm.valid) {
                std::snprintf(bboxBuffer, sizeof(bboxBuffer), trFmt("bbox %.2f..%.2f × %.2f..%.2f мкм"),
                              device.bboxUm.x0, device.bboxUm.x1, device.bboxUm.y0, device.bboxUm.y1);
            }
            ui.dl->PushClipRect(ImVec2(card.x + 12.0f, cy), ImVec2(card.right() - 12.0f, cy + 16.0f), true);
            ui.text(card.x + 12.0f, cy, bboxBuffer, th.dim, 8, false);
            ui.dl->PopClipRect();
            cy += 20.0f;
            const float buttonW = (card.w - 24.0f - (app.spiceLoaded ? 8.0f : 0.0f)) / (app.spiceLoaded ? 3.0f : 2.0f);
            const Rect showButton{card.x + 12.0f, cy, buttonW, 26.0f};
            if (ui.button(showButton, "Показать", ButtonStyle::Default, Icon::Target, true, 9, true)) {
                app.selectNetlistDevice(device.id, true);
            }
            float buttonX = showButton.right() + 8.0f;
            if (app.spiceLoaded) {
                const Rect copyButton{buttonX, cy, buttonW, 26.0f};
                if (ui.button(copyButton, "Копировать", ButtonStyle::Default, Icon::Copy, true, 9, true)) {
                    ImGui::SetClipboardText(app.netlistElementContextJson().c_str());
                }
                buttonX = copyButton.right() + 8.0f;
            }
            const Rect agentButton{buttonX, cy, buttonW, 26.0f};
            if (ui.button(agentButton, "Агенту", ButtonStyle::Default, Icon::Bot, true, 9, true)) {
                app.addNetlistAgentTask();
            }
            cy += 32.0f;
            if (app.spiceLoaded) {
                const float fieldW = card.w - 24.0f - 118.0f;
                const Rect bindRect{card.x + 12.0f, cy, fieldW, 26.0f};
                ui.panel(bindRect, th.panel3, 7.0f, th.lineSoft, 1.0f);
                ImGui::PushID("spiceBind");
                ImGui::PushStyleColor(ImGuiCol_FrameBg, 0);
                ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, 0);
                ImGui::PushStyleColor(ImGuiCol_FrameBgActive, 0);
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f, 4.0f));
                ImGui::SetCursorScreenPos(ImVec2(bindRect.x + 2.0f, bindRect.y + 1.0f));
                ImGui::InputText("##bind", bindBuffer, sizeof(bindBuffer));
                ImGui::PopStyleVar();
                ImGui::PopStyleColor(3);
                ImGui::PopID();
                if (app.spiceBindInput != bindBuffer) app.spiceBindInput = bindBuffer;
                const Rect applyRect{bindRect.right() + 8.0f, cy, 52.0f, 26.0f};
                if (ui.button(applyRect, "OK", ButtonStyle::Default, Icon::Check, bindBuffer[0] != '\0', 9, true)) {
                    if (!app.bindSpiceDevice(app.gdsSelectedDevice, app.spiceBindInput)) {
                        app.showToast("Устройство не найдено в SPICE");
                    }
                }
                const Rect clearRect{applyRect.right() + 6.0f, cy, 52.0f, 26.0f};
                if (ui.button(clearRect, "Снять", ButtonStyle::Default, Icon::X, spiceBound, 9, true)) {
                    app.unbindSpiceDevice(app.gdsSelectedDevice);
                }
                cy += 32.0f;
            }
        } else {
            const netlist::Net& net = ex.nets[(size_t)app.gdsSelectedNet - 1u];
            const std::string label = app.netlistNetLabel(net.id);
            std::string title = trf("Цепь %s", label.c_str());
            if (app.spiceLoaded && !app.spiceBinding.netName(net.id).empty() &&
                !equalsIgnoreCase(app.spiceBinding.netName(net.id), net.name)) {
                title += trf(" (извл. %s)", net.name.c_str());
            }
            ui.dl->PushClipRect(ImVec2(card.x + 12.0f, cy), ImVec2(card.right() - 12.0f, cy + 18.0f), true);
            ui.text(card.x + 12.0f, cy, title.c_str(), th.ink, 11, true);
            ui.dl->PopClipRect();
            cy += 24.0f;
            char statsBuffer[96];
            std::snprintf(statsBuffer, sizeof(statsBuffer), trFmt("%d терминалов · %d затворов · %d tap%s"),
                          net.terminalCount, net.gateCount, net.tapCount,
                          net.runs.empty() ? "" : tr(" · геометрия есть"));
            ui.dl->PushClipRect(ImVec2(card.x + 12.0f, cy), ImVec2(card.right() - 12.0f, cy + 16.0f), true);
            ui.text(card.x + 12.0f, cy, statsBuffer, th.muted, 9, false);
            ui.dl->PopClipRect();
            cy += 24.0f;
            const float buttonW = (card.w - 24.0f - 8.0f) / 2.0f;
            const Rect showButton{card.x + 12.0f, cy, buttonW, 26.0f};
            if (ui.button(showButton, "Показать", ButtonStyle::Default, Icon::Target, true, 9, true)) {
                app.selectNetlistNet(net.id, true);
            }
            const Rect agentButton{showButton.right() + 8.0f, cy, buttonW, 26.0f};
            if (ui.button(agentButton, "Агенту", ButtonStyle::Default, Icon::Bot, true, 9, true)) {
                app.addNetlistAgentTask();
            }
        }
        y = card.bottom() + 10.0f;
    } else if (hasIssue) {
        const netlist::Issue& issue = ex.issues[(size_t)app.gdsSelectedIssue];
        const Rect card{x0, y, x1 - x0, 96.0f};
        ui.panel(card, th.panel2, 9.0f, th.lineSoft, 1.0f);
        ui.dl->PushClipRect(ImVec2(card.x + 12.0f, card.y + 8.0f), ImVec2(card.right() - 12.0f, card.y + 26.0f), true);
        ui.text(card.x + 12.0f, card.y + 10.0f, issueCategoryRu(issue.category).c_str(), th.ink, 10, true);
        ui.dl->PopClipRect();
        ui.dl->PushClipRect(ImVec2(card.x + 12.0f, card.y + 30.0f), ImVec2(card.right() - 12.0f, card.y + 62.0f), true);
        ui.paragraph({card.x + 12.0f, card.y + 32.0f, card.w - 24.0f, 30.0f}, issue.message.c_str(), th.muted, 8, false);
        ui.dl->PopClipRect();
        const float buttonW = (card.w - 24.0f - 8.0f) / 2.0f;
        const Rect showButton{card.x + 12.0f, card.bottom() - 32.0f, buttonW, 26.0f};
        if (ui.button(showButton, "Показать", ButtonStyle::Default, Icon::Target, issue.gdsUm.valid, 9, true)) {
            app.requestNetlistFocus(issue.gdsUm.x0, issue.gdsUm.y0, issue.gdsUm.x1, issue.gdsUm.y1);
        }
        const Rect agentButton{showButton.right() + 8.0f, card.bottom() - 32.0f, buttonW, 26.0f};
        if (ui.button(agentButton, "Агенту", ButtonStyle::Default, Icon::Bot, true, 9, true)) {
            app.addNetlistAgentTask();
        }
        y = card.bottom() + 10.0f;
    } else {
        ui.dl->PushClipRect(ImVec2(x0, y), ImVec2(x1, y + 34.0f), true);
        ui.paragraph({x0, y, x1 - x0, 34.0f},
                     "Кликните транзистор или металл цепи на топологии, или найдите элемент по имени (Enter — первый результат).",
                     th.dim, 9, false);
        ui.dl->PopClipRect();
        y += 40.0f;
    }

    // SPICE import and comparison summary.
    const float halfW = (x1 - x0 - 8.0f) / 2.0f;
    const Rect loadRect{x0, y, halfW, 28.0f};
    if (ui.button(loadRect, "Загрузить SPICE…", ButtonStyle::Default, Icon::Upload, true, 9, true)) {
        const std::filesystem::path path = gdsio::pickSpiceFile();
        if (!path.empty()) {
            std::string error;
            if (!app.loadSpiceForExtraction(path)) {
                app.showToast(app.spiceError.empty() ? "SPICE не загружен" : app.spiceError);
            } else {
                app.showToast(trf("SPICE загружен: %s", app.spiceSourceName.c_str()));
            }
        }
    }
    const Rect autoRect{loadRect.right() + 8.0f, y, halfW, 28.0f};
    if (ui.button(autoRect, "Автоподбор", ButtonStyle::Default, Icon::Wand, app.spiceLoaded, 9, true)) {
        app.autoBindSpice();
        app.showToast("Автопривязка по именам M<id> выполнена");
    }
    y += 34.0f;
    if (!app.spiceError.empty()) {
        ui.dl->PushClipRect(ImVec2(x0, y), ImVec2(x1, y + 30.0f), true);
        ui.paragraph({x0, y, x1 - x0, 30.0f}, app.spiceError.c_str(), th.chipAmberFg, 8, false);
        ui.dl->PopClipRect();
        y += 34.0f;
    } else if (app.spiceLoaded) {
        const spice::Comparison& comparison = app.spiceBinding.comparison();
        char summaryBuffer[160];
        std::snprintf(summaryBuffer, sizeof(summaryBuffer), trFmt("%s: привязано %d/%d · имён %d · конфликтов %d · расхождений %d"),
                      app.spiceSourceName.c_str(), comparison.matched, (int)app.spiceNetlist.devices.size(),
                      comparison.adoptedNets, (int)comparison.conflicts.size(), comparison.wiringMismatches);
        ui.dl->PushClipRect(ImVec2(x0, y), ImVec2(x1, y + 30.0f), true);
        ui.paragraph({x0, y, x1 - x0, 30.0f}, summaryBuffer,
                     (comparison.conflicts.empty() && comparison.wiringMismatches == 0) ? th.dim : th.chipAmberFg, 8,
                     false);
        ui.dl->PopClipRect();
        y += 34.0f;
    }
    return y;
}

float drawGdsIssuesPanel(UI& ui, float sidebarW, float startY) {
    App& app = *ui.app;
    const Theme& th = *ui.th;
    const netlist::Extraction& ex = app.gdsExtraction;
    const float x0 = 14.0f;
    const float x1 = sidebarW - 14.0f;
    float y = startY;

    ui.icon(Icon::Alert, {16.0f, y + 2.0f, 15.0f, 15.0f}, th.chipCoralFg, 1.5f);
    ui.text(38.0f, y, "Проблемы", th.ink, 13, true);
    const char* markerLabel = "маркеры";
    const float markerLabelW = ui.measure(markerLabel, 9, false).x;
    const Rect markerBox{x1 - markerLabelW - 6.0f - 15.0f, y + 3.0f, 15.0f, 15.0f};
    if (ui.checkbox(markerBox, app.gdsShowIssueOverlay, th.accent, th.line, th.panel3, true)) {
        app.gdsShowIssueOverlay = !app.gdsShowIssueOverlay;
    }
    ui.text(markerBox.right() + 6.0f, y + 1.0f, markerLabel, th.muted, 9, false);
    y += 27.0f;

    int locatedCounts[4] = {};
    for (const netlist::Issue& issue : ex.issues) {
        if (!issue.gdsUm.valid) continue;
        if (issue.severity == netlist::Issue::Severity::Error) ++locatedCounts[0];
        else if (issue.severity == netlist::Issue::Severity::Warning) ++locatedCounts[1];
        else ++locatedCounts[2];
        ++locatedCounts[3];
    }
    std::string labels[4] = {
        trf("Ошибки %d", locatedCounts[0]),
        trf("Предупреждения %d", locatedCounts[1]),
        trf("Примечания %d", locatedCounts[2]),
        trf("Все %d", locatedCounts[3]),
    };
    const float filterGap = 6.0f;
    const float filterW = (x1 - x0 - filterGap) * 0.5f;
    const float filterH = 24.0f;
    for (int i = 0; i < 4; ++i) {
        const Rect button{x0 + (float)(i % 2) * (filterW + filterGap),
                          y + (float)(i / 2) * (filterH + filterGap), filterW, filterH};
        if (ui.button(button, labels[i].c_str(),
                      app.gdsTopologyFilter == i ? ButtonStyle::Primary : ButtonStyle::Default, Icon::None,
                      true, 9, true)) {
            app.gdsTopologyFilter = i;
            app.gdsSelectedIssue = -1;
            app.gdsIssueFocusPending = false;
        }
    }
    y += 2.0f * filterH + filterGap + 8.0f;

    const std::vector<int> issues = topologyIssueIndices(app, app.gdsTopologyFilter);
    int position = -1;
    if (app.gdsSelectedIssue >= 0) {
        for (int i = 0; i < (int)issues.size(); ++i) {
            if (issues[(size_t)i] == app.gdsSelectedIssue) {
                position = i;
                break;
            }
        }
    }

    const float navH = 26.0f;
    const Rect prevRect{x0, y, 30.0f, navH};
    const Rect nextRect{x0 + 36.0f, y, 30.0f, navH};
    if (ui.button(prevRect, "", ButtonStyle::Default, Icon::ChevronLeft, position > 0, 10, true)) {
        app.gdsSelectedIssue = issues[(size_t)(position - 1)];
        app.gdsIssueFocusPending = true;
        app.gdsShowIssueOverlay = true;
    }
    if (ui.button(nextRect, "", ButtonStyle::Default, Icon::ChevronRight,
                  !issues.empty() && (position < 0 || position + 1 < (int)issues.size()), 10, true)) {
        const int next = position < 0 ? 0 : position + 1;
        app.gdsSelectedIssue = issues[(size_t)next];
        app.gdsIssueFocusPending = true;
        app.gdsShowIssueOverlay = true;
    }
    position = -1;
    if (app.gdsSelectedIssue >= 0) {
        for (int i = 0; i < (int)issues.size(); ++i) {
            if (issues[(size_t)i] == app.gdsSelectedIssue) {
                position = i;
                break;
            }
        }
    }
    char countBuffer[64];
    if (issues.empty()) {
        std::snprintf(countBuffer, sizeof(countBuffer), trFmt("нет с координатами"));
    } else if (position >= 0) {
        std::snprintf(countBuffer, sizeof(countBuffer), "%d / %d", position + 1, (int)issues.size());
    } else {
        std::snprintf(countBuffer, sizeof(countBuffer), "— / %d", (int)issues.size());
    }
    textMid(ui, nextRect.right() + 8.0f, y + navH * 0.5f, countBuffer, th.dim, 9, false);

    const float listW = 86.0f;
    const Rect listRect{x1 - listW, y, listW, navH};
    if (ui.button(listRect, "Список", ButtonStyle::Default, Icon::File, true, 9, true)) {
        app.gdsIssueFilter = app.gdsTopologyFilter;
        app.gdsIssuePage = 0;
        app.modal = ModalKind::Netlist;
    }
    y += navH + 10.0f;

    if (position >= 0) {
        const netlist::Issue& issue = ex.issues[(size_t)issues[(size_t)position]];
        const Rect panel{x0, y, x1 - x0, 68.0f};
        ui.panel(panel, th.panel2, 9.0f, th.lineSoft, 1.0f);
        ImU32 chipBg = th.chipBlueBg;
        ImU32 chipFg = th.chipBlueFg;
        ImU32 chipLine = th.chipBlueLine;
        const char* severityText = "ПРИМЕЧ.";
        if (issue.severity == netlist::Issue::Severity::Error) {
            chipBg = th.chipCoralBg;
            chipFg = th.chipCoralFg;
            chipLine = th.chipCoralLine;
            severityText = "ОШИБКА";
        } else if (issue.severity == netlist::Issue::Severity::Warning) {
            chipBg = th.chipAmberBg;
            chipFg = th.chipAmberFg;
            chipLine = th.chipAmberLine;
            severityText = "ПРЕДУПР.";
        }
        const Rect chip{panel.x + 10.0f, panel.y + 8.0f, 62.0f, 18.0f};
        ui.chipCentered(chip, severityText, chipBg, chipFg, chipLine, 8);
        const float textX = chip.right() + 8.0f;
        const float textRight = panel.right() - 10.0f;
        const std::string category = issueCategoryRu(issue.category);
        ui.dl->PushClipRect(ImVec2(textX, panel.y + 4.0f), ImVec2(textRight, panel.y + 28.0f), true);
        ui.text(textX, panel.y + 8.0f, category.c_str(), th.ink, 9, true);
        ui.dl->PopClipRect();
        ui.dl->PushClipRect(ImVec2(panel.x + 10.0f, panel.y + 28.0f),
                            ImVec2(panel.right() - 10.0f, panel.y + 49.0f), true);
        ui.text(panel.x + 10.0f, panel.y + 31.0f, issue.message.c_str(), th.muted, 9, false);
        ui.dl->PopClipRect();
        char bboxBuffer[160];
        std::snprintf(bboxBuffer, sizeof(bboxBuffer), trFmt("bbox x=%.2f..%.2f, y=%.2f..%.2f мкм"),
                      issue.gdsUm.x0, issue.gdsUm.x1, issue.gdsUm.y0, issue.gdsUm.y1);
        ui.dl->PushClipRect(ImVec2(panel.x + 10.0f, panel.y + 49.0f),
                            ImVec2(panel.right() - 10.0f, panel.y + 65.0f), true);
        ui.text(panel.x + 10.0f, panel.y + 51.0f, bboxBuffer, th.dim, 8, false);
        ui.dl->PopClipRect();
    } else {
        const char* hint = issues.empty()
            ? "Нет проблем этой категории с координатами."
            : "Нажмите «Вперёд», чтобы перейти к первой проблеме.";
        ui.dl->PushClipRect(ImVec2(x0, y), ImVec2(x1, y + 38.0f), true);
        ui.paragraph({x0, y, x1 - x0, 38.0f}, hint, th.dim, 9, false);
        ui.dl->PopClipRect();
    }
    const float footerY = y + (position >= 0 ? 78.0f : 48.0f);
    if (footerY + 40.0f < ui.H - 16.0f) {
        ui.dl->PushClipRect(ImVec2(x0, footerY), ImVec2(x1, footerY + 40.0f), true);
        ui.paragraph({x0, footerY, x1 - x0, 38.0f},
                     app.netSimActive
                         ? "Симуляция нетлиста: ошибки и висячие узлы не блокируют расчёт."
                         : "Симулятор нетлиста — кнопка «Симуляция»; маркеры — только проблемы с координатами.",
                     th.dim, 9, false);
        ui.dl->PopClipRect();
    }
    return footerY + 48.0f;
}

// The whole GDS sidebar content in virtual coordinates: collapsible layer
// list, GDSII info, netlist block and (when extraction matches) the issues
// block. Returns the bottom of the content so the scroll wrapper can clamp.
float drawGdsSidebarContent(UI& ui, float sidebarW, float startY, bool showExtractHint) {
    App& app = *ui.app;
    const Theme& th = *ui.th;
    static bool layersOpen = true;
    float y = startY;

    ui.icon(Icon::Layers, {16.0f, y + 2.0f, 15.0f, 15.0f}, th.muted, 1.5f);
    ui.text(38.0f, y, "Слои", th.ink, 13, true);
    int presentLayers = 0;
    for (int count : app.project.layerCounts) {
        if (count > 0) ++presentLayers;
    }
    char layerCountBuffer[32];
    std::snprintf(layerCountBuffer, sizeof(layerCountBuffer), "%d / %d", presentLayers, (int)kLayers.size());
    const Rect layersChevron{sidebarW - 42.0f, y + 1.0f, 28.0f, 24.0f};
    if (ui.button(layersChevron, "", ButtonStyle::Default,
                  layersOpen ? Icon::ChevronDown : Icon::ChevronRight, true, 10, true)) {
        layersOpen = !layersOpen;
    }
    textRightMid(ui, layersChevron.x - 6.0f, y + 9.0f, layerCountBuffer, th.dim, 9, false);
    y += 30.0f;
    if (layersOpen) {
        drawLayersList(ui, {8.0f, y, sidebarW - 16.0f, (float)kLayers.size() * 38.0f}, (int)app.layout, 38.0f, 11,
                       true, false);
        y += (float)kLayers.size() * 38.0f + 10.0f;
        ui.lineH(14.0f, sidebarW - 14.0f, y, th.lineSoft, 1.0f);
        y += 15.0f;
    }
    ui.text(16.0f, y, "GDSII", th.dim, 9, true);
    y += 22.0f;
    const float infoX = 16.0f;
    const float infoRight = sidebarW - 16.0f;
    drawGdsInfoRow(ui, y, infoX, infoRight, "Файл", app.project.fileName, th.ink2);
    drawGdsInfoRow(ui, y, infoX, infoRight, "Ячейка", app.project.cellName, th.ink2);
    char dimensions[96];
    std::snprintf(dimensions, sizeof(dimensions), trFmt("%.2f × %.2f мкм"), app.project.widthUm, app.project.heightUm);
    drawGdsInfoRow(ui, y, infoX, infoRight, "Размер", dimensions, th.ink2);
    drawGdsInfoRow(ui, y, infoX, infoRight, "Полигонов", std::to_string(app.project.polygons), th.ink2);
    drawGdsInfoRow(ui, y, infoX, infoRight, "Слоёв в GDS", std::to_string(app.project.layerCount), th.ink2);
    char baseBuffer[64];
    const double baseNm = app.project.dbuMeters * 1e9;
    std::snprintf(baseBuffer, sizeof(baseBuffer), trFmt("%.4g нм"), baseNm);
    drawGdsInfoRow(ui, y, infoX, infoRight, "База", baseBuffer, th.ink2);
    if (app.project.ignoredLayerCount > 0) {
        std::string ignored = trf("не показаны: %s", app.project.ignoredLayers.c_str());
        drawGdsInfoRow(ui, y, infoX, infoRight, "Прочие слои", ignored, th.chipAmberFg);
    }

    if (app.gdsExtractionDone && app.gdsIssuesMatchProject) {
        const float netlistEnd = drawGdsNetlistPanel(ui, sidebarW, y + 14.0f);
        y = drawGdsIssuesPanel(ui, sidebarW, netlistEnd + 14.0f);
    } else if (showExtractHint) {
        const Rect note{14.0f, y + 14.0f, sidebarW - 28.0f, 76.0f};
        ui.panel(note, th.panel2, 9.0f, th.lineSoft, 1.0f);
        ui.icon(Icon::Info, {note.x + 11.0f, note.y + 12.0f, 14.0f, 14.0f}, th.chipBlueFg, 1.4f);
        ui.paragraph({note.x + 31.0f, note.y + 8.0f, note.w - 42.0f, 60.0f},
                     "GDS загружен в просмотрщик. Извлеките нетлист — и станет доступен симулятор подключений.",
                     th.muted, 9, false);
        y = note.bottom();
    }
    return y;
}

// Sidebar background + scrolling: the content is laid out once per frame in
// virtual space, clipped to the panel, and the offset (wheel or scrollbar
// drag) keeps the visible part in view.
void drawGdsSidebarPanel(UI& ui, float sidebarW, float topY, bool showExtractHint) {
    App& app = *ui.app;
    const Theme& th = *ui.th;
    const float H = ui.H;
    const float panelH = std::max(120.0f, H - topY);
    ui.dl->AddRectFilled(ImVec2(0, topY), ImVec2(sidebarW, H), th.panel);
    ui.lineV(sidebarW, topY, H, th.line, 1.0f);

    ui.dl->PushClipRect(ImVec2(0, topY), ImVec2(sidebarW, H), true);
    const float contentY = topY + 16.0f - app.gdsSidebarScroll;
    const float endY = drawGdsSidebarContent(ui, sidebarW, contentY, showExtractHint);
    const float contentHeight = std::max(panelH, endY - contentY + 30.0f);
    const float maxScroll = std::max(0.0f, contentHeight - panelH);
    ui.dl->PopClipRect();

    const ImGuiIO& io = ImGui::GetIO();
    const bool overPanel = io.MousePos.x >= 0.0f && io.MousePos.x <= sidebarW && io.MousePos.y >= topY &&
                           io.MousePos.y <= H;
    if (overPanel && !ui.blockInput && io.MouseWheel != 0.0f) {
        app.gdsSidebarScroll -= io.MouseWheel * 56.0f;
    }
    app.gdsSidebarScroll = std::clamp(app.gdsSidebarScroll, 0.0f, maxScroll);

    if (maxScroll <= 0.0f) return;
    // Scrollbar on the right edge: thin track, draggable thumb.
    const float trackW = 5.0f;
    const float trackX = sidebarW - trackW - 3.0f;
    const float trackY = topY + 4.0f;
    const float trackH = panelH - 8.0f;
    const float thumbH = std::max(28.0f, trackH * (trackH / contentHeight));
    const float thumbY = trackY + (maxScroll > 0.0f ? app.gdsSidebarScroll / maxScroll : 0.0f) * (trackH - thumbH);
    const Rect grab{trackX - 6.0f, thumbY - 3.0f, trackW + 12.0f, thumbH + 6.0f};
    const bool hoveredThumb = grab.contains(io.MousePos);
    static bool draggingThumb = false;
    static float dragGrab = 0.0f;
    if (!ui.blockInput && ImGui::IsMouseClicked(0) && hoveredThumb) {
        draggingThumb = true;
        dragGrab = io.MousePos.y - thumbY;
    }
    if (draggingThumb) {
        if (!ImGui::IsMouseDown(0)) {
            draggingThumb = false;
        } else if (trackH > thumbH) {
            const float t = std::clamp((io.MousePos.y - dragGrab - trackY) / (trackH - thumbH), 0.0f, 1.0f);
            app.gdsSidebarScroll = t * maxScroll;
        }
    }
    ui.dl->AddRectFilled(ImVec2(trackX, trackY), ImVec2(trackX + trackW, trackY + trackH),
                         withAlpha(th.line, hoveredThumb || draggingThumb ? 0.30f : 0.18f), 2.5f);
    ui.dl->AddRectFilled(ImVec2(trackX, thumbY), ImVec2(trackX + trackW, thumbY + thumbH),
                         withAlpha(th.muted, hoveredThumb || draggingThumb ? 0.60f : 0.38f), 2.5f);
}

void drawGdsSimulation(UI& ui) {
    App& app = *ui.app;
    const Theme& th = *ui.th;
    const float W = ui.W;
    const float H = ui.H;
    const float topH = 64.0f;
    const float barH = 48.0f;
    const float contentTop = topH + barH;
    const float sidebarW = 392.0f;

    ui.dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), th.bg);
    ui.dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, topH), th.topbar);
    ui.lineH(0, W, topH, th.line, 1.0f);
    drawBrandMark(ui, 18.0f, topH * 0.5f, 32.0f);
    if (ui.hit({12.0f, topH * 0.5f - 22.0f, 44.0f, 44.0f}, true)) {
        showProjectChooser(ui);
    }
    textMid(ui, 62.0f, topH * 0.5f - 9.0f, "VisualGDS", th.dim, 10, false);
    const float fileNameX = 62.0f + ui.measure("VisualGDS", 10, false).x + 10.0f;
    const float rightButtonsWidth = 112.0f + 8.0f + 104.0f + 8.0f + 132.0f;
    const float buttonsStart = W - 18.0f - rightButtonsWidth;
    ui.dl->PushClipRect(ImVec2(fileNameX, 8.0f), ImVec2(buttonsStart - 14.0f, topH - 8.0f), true);
    textMid(ui, fileNameX, topH * 0.5f - 10.0f, app.project.fileName.c_str(), th.ink, 15, true);
    const int vdd = app.netMapping.vddNet;
    const int vss = app.netMapping.vssNet;
    char vddBuffer[24];
    char vssBuffer[24];
    std::snprintf(vddBuffer, sizeof(vddBuffer), vdd > 0 ? "N%d" : "—", vdd);
    std::snprintf(vssBuffer, sizeof(vssBuffer), vss > 0 ? "N%d" : "—", vss);
    char metaBuffer[256];
    std::snprintf(metaBuffer, sizeof(metaBuffer), trFmt("Симуляция нетлиста · VDD %s · VSS %s · %d транзисторов"),
                  vddBuffer, vssBuffer, app.gdsExtraction.counts.transistors);
    textMid(ui, fileNameX, topH * 0.5f + 11.0f, metaBuffer, th.dim, 9, false);
    ui.dl->PopClipRect();

    float bx = buttonsStart;
    const float buttonH = 34.0f;
    const float buttonY = topH * 0.5f - buttonH * 0.5f;
    if (ui.button({bx, buttonY, 112.0f, buttonH}, "Настройки", ButtonStyle::Default, Icon::Gear, true, 10, true)) {
        app.modal = ModalKind::Settings;
    }
    bx += 120.0f;
    if (ui.button({bx, buttonY, 104.0f, buttonH}, "Проекты", ButtonStyle::Default, Icon::Folder, true, 10, true)) {
        showProjectChooser(ui);
    }
    bx += 112.0f;
    if (ui.button({bx, buttonY, 132.0f, buttonH}, "Просмотр", ButtonStyle::Default, Icon::Eye, true, 10, true)) {
        app.gdsSimScreen = false;
        app.setRunning(false);
    }

    ui.dl->AddRectFilled(ImVec2(0, topH), ImVec2(W, contentTop), th.toolbar);
    ui.lineH(0, W, contentTop, th.line, 1.0f);
    const float toolY = topH + barH * 0.5f - 15.0f;
    float tx = 18.0f;
    if (ui.button({tx, toolY, 86.0f, 30.0f}, "Сброс", ButtonStyle::Default, Icon::Reset, true, 10, true)) {
        app.resetSim(true);
    }
    tx += 94.0f;
    if (ui.button({tx, toolY, 78.0f, 30.0f}, "Шаг", ButtonStyle::Default, Icon::Step, true, 10, true)) {
        app.setRunning(false);
        app.stepSim();
    }
    tx += 86.0f;
    if (ui.button({tx, toolY, 96.0f, 30.0f}, app.running ? "Пауза" : "Запуск",
                  app.running ? ButtonStyle::Primary : ButtonStyle::Default,
                  app.running ? Icon::Pause : Icon::Play, true, 10, true)) {
        app.setRunning(!app.running);
    }
    tx += 104.0f;
    if (ui.button({tx, toolY, 68.0f, 30.0f}, "Стоп", ButtonStyle::Default, Icon::Stop, app.running, 10, true)) {
        app.setRunning(false);
    }
    tx += 76.0f;
    char speedBuffer[16];
    std::snprintf(speedBuffer, sizeof(speedBuffer), "×%d", app.runMultiplier());
    if (ui.button({tx, toolY, 48.0f, 30.0f}, speedBuffer, ButtonStyle::Default, Icon::Clock, true, 10, true)) {
        const int multiplier = app.runMultiplier();
        app.setRunMultiplier(multiplier >= 4 ? 1 : multiplier * 2);
    }
    tx += 56.0f;

    const float rightWidth = 142.0f + 8.0f + 126.0f;
    const float rightX = W - 18.0f - rightWidth;
    if (ui.button({rightX, toolY, 142.0f, 30.0f}, "Подключения", ButtonStyle::Default, Icon::Target, true, 10, true)) {
        app.setRunning(false);
        if (app.netVddCandidates.empty()) app.refreshNetlistMappingCandidates();
        app.netMappingDraft = app.netMapping;
        app.netMappingRole = 0;
        app.netMappingEntry = app.netMappingDraft.vddNet;
        app.modal = ModalKind::SimMapping;
    }
    if (ui.button({rightX + 150.0f, toolY, 126.0f, 30.0f}, "Воздействия", ButtonStyle::Default, Icon::Sliders,
                  true, 10, true)) {
        app.setRunning(false);
        app.modal = ModalKind::Scenario;
    }

    const netsim::Stats& stats = app.netSim.stats();
    const float statusX = tx + 4.0f;
    const float statusW = std::max(10.0f, rightX - 12.0f - statusX);
    ui.dl->PushClipRect(ImVec2(statusX, topH + 4.0f), ImVec2(statusX + statusW, contentTop - 4.0f), true);
    char line1[128];
    std::snprintf(line1, sizeof(line1), trFmt("Шаг %d · итераций: %d · %s"), app.step, stats.iterations,
                  stats.settled ? tr("сошлось") : tr("не сошлось"));
    ui.text(statusX, topH + 5.0f, line1, stats.settled ? th.ink : th.chipAmberFg, 10, true);
    char line2[192];
    std::snprintf(line2, sizeof(line2), trFmt("1: %d · 0: %d · Z: %d · изменений %d · конфликтов %d · вкл. %d"),
                  stats.high, stats.low, stats.highZ, stats.changes, stats.conflicts, stats.onDevices);
    ui.text(statusX, topH + 23.0f, line2, stats.conflicts > 0 ? th.chipCoralFg : th.muted, 9, false);
    ui.dl->PopClipRect();

    drawGdsSidebarPanel(ui, sidebarW, contentTop, false);

    const float mainX = sidebarW + 14.0f;
    const float mainW = W - sidebarW - 28.0f;
    const float mainTop = contentTop + 14.0f;
    const float availableH = H - contentTop - 28.0f;
    float wavesH = std::clamp(availableH * 0.36f, 150.0f, 246.0f);
    float canvasH = availableH - wavesH - 12.0f;
    if (canvasH < 160.0f) {
        canvasH = std::max(80.0f, availableH - 162.0f);
        wavesH = std::max(80.0f, availableH - canvasH - 12.0f);
    }
    const Rect canvas{mainX, mainTop, mainW, std::max(80.0f, canvasH)};
    drawGdsCanvas(ui, canvas);
    const Rect waves{mainX, canvas.bottom() + 12.0f, mainW, wavesH};
    drawWavesPanel(ui, waves, 0);
}

} // namespace

void drawGdsViewer(UI& ui) {
    App& app = *ui.app;
    const Theme& th = *ui.th;
    const float W = ui.W;
    const float H = ui.H;
    const float topH = 64.0f;

    if (app.gdsSimScreen && app.netSimActive) {
        drawGdsSimulation(ui);
        return;
    }
    if (app.gdsSimScreen) app.gdsSimScreen = false;

    ui.dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), th.bg);
    ui.dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, topH), th.topbar);
    ui.lineH(0, W, topH, th.line, 1.0f);
    drawBrandMark(ui, 18.0f, topH * 0.5f, 32.0f);
    if (ui.hit({12.0f, topH * 0.5f - 22.0f, 44.0f, 44.0f}, true)) {
        showProjectChooser(ui);
    }
    textMid(ui, 62.0f, topH * 0.5f - 9.0f, "VisualGDS", th.dim, 10, false);
    const float fileNameX = 62.0f + ui.measure("VisualGDS", 10, false).x + 10.0f;
    const float rightButtonsWidth = 112.0f + 8.0f + 104.0f + 8.0f + 152.0f + 8.0f + 180.0f + 8.0f + 132.0f;
    const float buttonsStart = W - 18.0f - rightButtonsWidth;
    ui.dl->PushClipRect(ImVec2(fileNameX, 8.0f), ImVec2(buttonsStart - 14.0f, topH - 8.0f), true);
    textMid(ui, fileNameX, topH * 0.5f - 10.0f, app.project.fileName.c_str(), th.ink, 15, true);
    char metaBuffer[256];
    std::snprintf(metaBuffer, sizeof(metaBuffer), trFmt("GDSII · %s · %d полигонов · %d слоёв"),
                  app.project.cellName.c_str(), app.project.polygons, app.project.layerCount);
    textMid(ui, fileNameX, topH * 0.5f + 11.0f, metaBuffer, th.dim, 9, false);
    ui.dl->PopClipRect();

    float bx = buttonsStart;
    const float buttonH = 34.0f;
    const float buttonY = topH * 0.5f - buttonH * 0.5f;
    if (ui.button({bx, buttonY, 112.0f, buttonH}, "Настройки", ButtonStyle::Default, Icon::Gear, true, 10, true)) {
        app.modal = ModalKind::Settings;
    }
    bx += 120.0f;
    if (ui.button({bx, buttonY, 104.0f, buttonH}, "Проекты", ButtonStyle::Default, Icon::Folder, true, 10, true)) {
        showProjectChooser(ui);
    }
    bx += 112.0f;
    if (ui.button({bx, buttonY, 152.0f, buttonH}, "Открыть GDS…", ButtonStyle::Default, Icon::Upload, true, 10, true)) {
        openGdsProjectFromDialog(ui);
    }
    bx += 160.0f;
    if (ui.button({bx, buttonY, 180.0f, buttonH}, "Извлечь нетлист",
                  app.netlistSimulationReady() ? ButtonStyle::Default : ButtonStyle::Primary,
                  Icon::File, true, 10, true)) {
        if (!app.project.sourcePath.empty()) app.extractGds(app.project.sourcePath);
    }
    bx += 188.0f;
    if (ui.button({bx, buttonY, 132.0f, buttonH}, "Симуляция",
                  app.netlistSimulationReady() ? ButtonStyle::Primary : ButtonStyle::Default, Icon::Activity, true,
                  10, true)) {
        std::string error;
        if (!app.startNetlistSimulation(error)) {
            app.showToast(error);
        } else {
            app.gdsSimScreen = true;
            app.setRunning(false);
        }
    }

    const float sidebarW = 392.0f;
    drawGdsSidebarPanel(ui, sidebarW, topH, true);

    const Rect canvas{sidebarW + 14.0f, topH + 14.0f, W - sidebarW - 28.0f, H - topH - 28.0f};
    drawGdsCanvas(ui, canvas);
}
