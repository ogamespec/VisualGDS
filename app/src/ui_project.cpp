#include "ui_core.h"

#include "gds_reader.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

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

void openDemoProject(UI& ui) {
    ui.res->clearGdsProject();
    ui.app->activateDemoProject();
    ui.app->modal = ModalKind::None;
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
    app.showToast("GDS открыт: " + app.project.fileName);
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
    const float demoW = 208.0f;
    const float gap = 12.0f;
    const float buttonsX = centerX - (openW + gap + demoW) * 0.5f;
    if (ui.button({buttonsX, card.y + 174.0f, openW, 48.0f}, "Открыть GDS…", ButtonStyle::Primary, Icon::Upload, true,
                  12, true)) {
        openGdsProjectFromDialog(ui);
    }
    if (ui.button({buttonsX + openW + gap, card.y + 174.0f, demoW, 48.0f}, "Демо SM83", ButtonStyle::Default,
                  Icon::Cpu, true, 12, true)) {
        openDemoProject(ui);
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
            "GDSII-файл ещё не открыт. Демо использует встроенный симулятор, GDS — извлечённый нетлист.",
            th.dim, 9, false);
    textMid(ui, centerX, card.y + 393.0f,
            "Логотип VisualGDS в шапке возвращает к выбору проекта.", th.dim, 9, false);
    textMid(ui, centerX, card.bottom() - 28.0f, "VisualGDS · GDSII viewer", th.muted, 9, false);
}

namespace {

void drawGdsCanvas(UI& ui, Rect body) {
    App& app = *ui.app;
    const Theme& th = *ui.th;
    if (body.w < 80.0f || body.h < 80.0f) return;
    const int layout = (int)app.layout;
    const int sw = std::max(1, ui.res->sceneWidth(layout));
    const int sh = std::max(1, ui.res->sceneHeight(layout));

    auto computeGeometry = [&](float& zoom, float& panX, float& panY, ImVec2& imagePos, ImVec2& imageSize) {
        zoom = clampValue(zoom, 1.0f, 8.0f);
        const float base = std::min(body.w / (float)sw, body.h / (float)sh);
        const float scale = base * zoom;
        imageSize = ImVec2(sw * scale, sh * scale);
        const float maxPanX = std::max(0.0f, (imageSize.x - body.w) * 0.5f);
        const float maxPanY = std::max(0.0f, (imageSize.y - body.h) * 0.5f);
        panX = clampValue(panX, -maxPanX, maxPanX);
        panY = clampValue(panY, -maxPanY, maxPanY);
        imagePos = ImVec2(body.x + body.w * 0.5f - imageSize.x * 0.5f + panX,
                          body.y + body.h * 0.5f - imageSize.y * 0.5f + panY);
    };

    if (app.gdsIssueFocusPending) {
        app.gdsIssueFocusPending = false;
        if (app.gdsIssuesMatchProject && app.gdsSelectedIssue >= 0 &&
            app.gdsSelectedIssue < (int)app.gdsExtraction.issues.size() &&
            app.project.previewNmPerPixel > 0.0) {
            const netlist::Issue& issue = app.gdsExtraction.issues[(size_t)app.gdsSelectedIssue];
            if (issue.gdsUm.valid) {
                const double nmPerTexturePixel = app.project.previewNmPerPixel;
                const double x0 = (issue.gdsUm.x0 * 1000.0 - app.project.previewOriginXnm) / nmPerTexturePixel;
                const double x1 = (issue.gdsUm.x1 * 1000.0 - app.project.previewOriginXnm) / nmPerTexturePixel;
                const double y0 = (app.project.previewTopYnm - issue.gdsUm.y1 * 1000.0) / nmPerTexturePixel;
                const double y1 = (app.project.previewTopYnm - issue.gdsUm.y0 * 1000.0) / nmPerTexturePixel;
                const double bboxW = std::max(1.0, x1 - x0);
                const double bboxH = std::max(1.0, y1 - y0);
                const float base = std::min(body.w / (float)sw, body.h / (float)sh);
                const float target = std::min(body.w, body.h) * 0.42f;
                const float largest = (float)std::max(bboxW, bboxH) * base;
                const float targetZoom = clampValue(target / std::max(largest, 0.001f), 1.0f, 8.0f);
                const float scale = base * targetZoom;
                const float imageW = (float)sw * scale;
                const float imageH = (float)sh * scale;
                const float cx = (float)((x0 + x1) * 0.5);
                const float cy = (float)((y0 + y1) * 0.5);
                app.zoom[layout] = targetZoom;
                app.panX[layout] = imageW * 0.5f - cx * scale;
                app.panY[layout] = imageH * 0.5f - cy * scale;
            }
        }
    }

    float zoom = app.zoom[layout];
    float panX = app.panX[layout];
    float panY = app.panY[layout];
    ImVec2 imagePos, imageSize;
    computeGeometry(zoom, panX, panY, imagePos, imageSize);

    const Rect fitButton{body.right() - 14.0f - 86.0f, body.y + 14.0f, 86.0f, 30.0f};
    const Rect zoomPill{fitButton.x - 8.0f - 78.0f, body.y + 14.0f, 78.0f, 30.0f};
    const std::string infoText = app.project.cellName.empty() ? std::string("GDSII")
                                                               : ("GDSII · " + app.project.cellName);
    const ImVec2 infoSize = ui.measure(infoText.c_str(), 9, true);
    const Rect infoRect{body.x + 14.0f, body.y + 14.0f, infoSize.x + 24.0f, 30.0f};
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool overBody = body.contains(mouse);
    const bool overHud = fitButton.contains(mouse) || zoomPill.contains(mouse) || infoRect.contains(mouse);

    if (!ui.blockInput && overBody && !overHud) {
        const float wheel = ImGui::GetIO().MouseWheel;
        if (wheel != 0.0f) {
            zoom = clampValue(zoom * std::pow(1.14f, wheel), 1.0f, 8.0f);
            computeGeometry(zoom, panX, panY, imagePos, imageSize);
        }
        if (ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
            const ImVec2 delta = ImGui::GetIO().MouseDelta;
            panX += delta.x;
            panY += delta.y;
            computeGeometry(zoom, panX, panY, imagePos, imageSize);
        }
        app.zoom[layout] = zoom;
        app.panX[layout] = panX;
        app.panY[layout] = panY;
    }

    static const float kOpacity[7] = {0.90f, 0.20f, 1.0f, 1.0f, 1.0f, 0.26f, 1.0f};
    ui.panel(body, th.light ? hexColor(0xFBF8F2) : hexColor(0x060F1A), 12.0f, th.line, 1.0f);
    if (app.settings.showGrid) {
        const ImU32 dot = th.light ? IM_COL32(120, 105, 88, 38) : IM_COL32(108, 150, 196, 34);
        for (float y = body.y + 9.0f; y < body.bottom(); y += 18.0f) {
            for (float x = body.x + 9.0f; x < body.right(); x += 18.0f) {
                ui.dl->AddRectFilled(ImVec2(x, y), ImVec2(x + 1.5f, y + 1.5f), dot);
            }
        }
    }

    ui.dl->PushClipRect(body.min(), body.max(), true);
    bool anyVisible = false;
    for (int i = 6; i >= 0; --i) {
        if (!app.layerVisible[i]) continue;
        SDL_Texture* texture = ui.res->layerTexture(layout, i);
        if (!texture) continue;
        anyVisible = true;
        const ImU32 tint = hexColor(layerColorFor(layout, i), (int)std::lround(kOpacity[i] * 255.0f));
        ui.dl->AddImage((ImTextureID)(intptr_t)texture, imagePos,
                        ImVec2(imagePos.x + imageSize.x, imagePos.y + imageSize.y), ImVec2(0.0f, 0.0f),
                        ImVec2(1.0f, 1.0f), tint);
    }
    if (!anyVisible) {
        textMid(ui, body.x + body.w * 0.5f, body.y + body.h * 0.5f,
                "Все слои GDS скрыты. Включите нужные слои слева.", th.muted, 12, false);
    }
    ui.dl->PopClipRect();

    if (app.gdsShowIssueOverlay && app.gdsIssuesMatchProject && app.gdsExtractionDone &&
        app.project.previewNmPerPixel > 0.0) {
        const std::vector<int> markerIssues = topologyIssueIndices(app, app.gdsTopologyFilter);
        if (!markerIssues.empty()) {
            auto screenFromGds = [&](double xUm, double yUm) -> ImVec2 {
                const double xNorm = (xUm * 1000.0 - app.project.previewOriginXnm) /
                                     (app.project.previewNmPerPixel * (double)sw);
                const double yNorm = (app.project.previewTopYnm - yUm * 1000.0) /
                                     (app.project.previewNmPerPixel * (double)sh);
                return ImVec2(imagePos.x + (float)xNorm * imageSize.x,
                              imagePos.y + (float)yNorm * imageSize.y);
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

    ui.panel(infoRect, withAlpha(th.panel2, 0.92f), 8.0f, th.line, 1.0f);
    ui.textAligned(infoRect, infoText.c_str(), th.ink2, 9, true, 0.5f, 0.5f);

    char zoomBuffer[32];
    std::snprintf(zoomBuffer, sizeof(zoomBuffer), "%d%%", (int)std::lround(zoom * 100.0f));
    ui.panel(zoomPill, withAlpha(th.panel2, 0.92f), 8.0f, th.line, 1.0f);
    ui.textAligned(zoomPill, zoomBuffer, th.ink2, 10, true, 0.5f, 0.5f);
    if (ui.button(fitButton, "Вписать", ButtonStyle::Default, Icon::Target, true, 9, true)) {
        app.zoom[layout] = 1.0f;
        app.panX[layout] = 0.0f;
        app.panY[layout] = 0.0f;
    }

    const char* hint = "Колесо — масштаб · правая кнопка — панорама";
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

void drawGdsIssuesPanel(UI& ui, float sidebarW, float startY) {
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
        "Ошибки " + std::to_string(locatedCounts[0]),
        "Предупреждения " + std::to_string(locatedCounts[1]),
        "Примечания " + std::to_string(locatedCounts[2]),
        "Все " + std::to_string(locatedCounts[3]),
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
        std::snprintf(countBuffer, sizeof(countBuffer), "нет с координатами");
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
        std::snprintf(bboxBuffer, sizeof(bboxBuffer), "bbox x=%.2f..%.2f, y=%.2f..%.2f мкм",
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
    std::snprintf(metaBuffer, sizeof(metaBuffer), "Симуляция нетлиста · VDD %s · VSS %s · %d транзисторов",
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
    std::snprintf(line1, sizeof(line1), "Шаг %d · итераций: %d · %s", app.step, stats.iterations,
                  stats.settled ? "сошлось" : "не сошлось");
    ui.text(statusX, topH + 5.0f, line1, stats.settled ? th.ink : th.chipAmberFg, 10, true);
    char line2[192];
    std::snprintf(line2, sizeof(line2), "1: %d · 0: %d · Z: %d · изменений %d · конфликтов %d · вкл. %d",
                  stats.high, stats.low, stats.highZ, stats.changes, stats.conflicts, stats.onDevices);
    ui.text(statusX, topH + 23.0f, line2, stats.conflicts > 0 ? th.chipCoralFg : th.muted, 9, false);
    ui.dl->PopClipRect();

    ui.dl->AddRectFilled(ImVec2(0, contentTop), ImVec2(sidebarW, H), th.panel);
    ui.lineV(sidebarW, contentTop, H, th.line, 1.0f);
    float y = contentTop + 16.0f;
    ui.icon(Icon::Layers, {16.0f, y + 2.0f, 15.0f, 15.0f}, th.muted, 1.5f);
    ui.text(38.0f, y, "Слои", th.ink, 13, true);
    int presentLayers = 0;
    for (int count : app.project.layerCounts) {
        if (count > 0) ++presentLayers;
    }
    char layerCountBuffer[32];
    std::snprintf(layerCountBuffer, sizeof(layerCountBuffer), "%d / 7", presentLayers);
    textRightMid(ui, sidebarW - 14.0f, y + 9.0f, layerCountBuffer, th.dim, 9, false);
    y += 30.0f;
    drawLayersList(ui, {8.0f, y, sidebarW - 16.0f, 7.0f * 38.0f}, (int)app.layout, 38.0f, 11, true, false);
    y += 7.0f * 38.0f + 10.0f;
    ui.lineH(14.0f, sidebarW - 14.0f, y, th.lineSoft, 1.0f);
    y += 15.0f;
    ui.text(16.0f, y, "GDSII", th.dim, 9, true);
    y += 22.0f;
    const float infoX = 16.0f;
    const float infoRight = sidebarW - 16.0f;
    drawGdsInfoRow(ui, y, infoX, infoRight, "Файл", app.project.fileName, th.ink2);
    drawGdsInfoRow(ui, y, infoX, infoRight, "Ячейка", app.project.cellName, th.ink2);
    char dimensions[96];
    std::snprintf(dimensions, sizeof(dimensions), "%.2f × %.2f мкм", app.project.widthUm, app.project.heightUm);
    drawGdsInfoRow(ui, y, infoX, infoRight, "Размер", dimensions, th.ink2);
    drawGdsInfoRow(ui, y, infoX, infoRight, "Полигонов", std::to_string(app.project.polygons), th.ink2);
    drawGdsInfoRow(ui, y, infoX, infoRight, "Слоёв в GDS", std::to_string(app.project.layerCount), th.ink2);
    char baseBuffer[64];
    const double baseNm = app.project.dbuMeters * 1e9;
    std::snprintf(baseBuffer, sizeof(baseBuffer), "%.4g нм", baseNm);
    drawGdsInfoRow(ui, y, infoX, infoRight, "База", baseBuffer, th.ink2);
    if (app.project.ignoredLayerCount > 0) {
        std::string ignored = "не показаны: " + app.project.ignoredLayers;
        drawGdsInfoRow(ui, y, infoX, infoRight, "Прочие слои", ignored, th.chipAmberFg);
    }
    if (app.gdsExtractionDone && app.gdsIssuesMatchProject) {
        drawGdsIssuesPanel(ui, sidebarW, y + 14.0f);
    }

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
    std::snprintf(metaBuffer, sizeof(metaBuffer), "GDSII · %s · %d полигонов · %d слоёв",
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
    ui.dl->AddRectFilled(ImVec2(0, topH), ImVec2(sidebarW, H), th.panel);
    ui.lineV(sidebarW, topH, H, th.line, 1.0f);
    float y = topH + 16.0f;
    ui.icon(Icon::Layers, {16.0f, y + 2.0f, 15.0f, 15.0f}, th.muted, 1.5f);
    ui.text(38.0f, y, "Слои", th.ink, 13, true);
    int presentLayers = 0;
    for (int count : app.project.layerCounts) {
        if (count > 0) ++presentLayers;
    }
    char layerCountBuffer[32];
    std::snprintf(layerCountBuffer, sizeof(layerCountBuffer), "%d / 7", presentLayers);
    textRightMid(ui, sidebarW - 14.0f, y + 9.0f, layerCountBuffer, th.dim, 9, false);
    y += 30.0f;
    drawLayersList(ui, {8.0f, y, sidebarW - 16.0f, 7.0f * 38.0f}, (int)app.layout, 38.0f, 11, true, false);
    y += 7.0f * 38.0f + 10.0f;
    ui.lineH(14.0f, sidebarW - 14.0f, y, th.lineSoft, 1.0f);
    y += 15.0f;
    ui.text(16.0f, y, "GDSII", th.dim, 9, true);
    y += 22.0f;
    const float infoX = 16.0f;
    const float infoRight = sidebarW - 16.0f;
    drawGdsInfoRow(ui, y, infoX, infoRight, "Файл", app.project.fileName, th.ink2);
    drawGdsInfoRow(ui, y, infoX, infoRight, "Ячейка", app.project.cellName, th.ink2);
    char dimensions[96];
    std::snprintf(dimensions, sizeof(dimensions), "%.2f × %.2f мкм", app.project.widthUm, app.project.heightUm);
    drawGdsInfoRow(ui, y, infoX, infoRight, "Размер", dimensions, th.ink2);
    drawGdsInfoRow(ui, y, infoX, infoRight, "Полигонов", std::to_string(app.project.polygons), th.ink2);
    drawGdsInfoRow(ui, y, infoX, infoRight, "Слоёв в GDS", std::to_string(app.project.layerCount), th.ink2);
    char baseBuffer[64];
    const double baseNm = app.project.dbuMeters * 1e9;
    std::snprintf(baseBuffer, sizeof(baseBuffer), "%.4g нм", baseNm);
    drawGdsInfoRow(ui, y, infoX, infoRight, "База", baseBuffer, th.ink2);
    if (app.project.ignoredLayerCount > 0) {
        std::string ignored = "не показаны: " + app.project.ignoredLayers;
        drawGdsInfoRow(ui, y, infoX, infoRight, "Прочие слои", ignored, th.chipAmberFg);
    }

    if (app.gdsExtractionDone && app.gdsIssuesMatchProject) {
        drawGdsIssuesPanel(ui, sidebarW, y + 14.0f);
    } else {
        const float noteY = std::min(y + 14.0f, H - 110.0f);
        const Rect note{14.0f, noteY, sidebarW - 28.0f, 76.0f};
        ui.panel(note, th.panel2, 9.0f, th.lineSoft, 1.0f);
        ui.icon(Icon::Info, {note.x + 11.0f, note.y + 12.0f, 14.0f, 14.0f}, th.chipBlueFg, 1.4f);
        ui.paragraph({note.x + 31.0f, note.y + 8.0f, note.w - 42.0f, 60.0f},
                     "GDS загружен в просмотрщик. Извлеките нетлист — и станет доступен симулятор подключений.",
                     th.muted, 9, false);
    }

    const Rect canvas{sidebarW + 14.0f, topH + 14.0f, W - sidebarW - 28.0f, H - topH - 28.0f};
    drawGdsCanvas(ui, canvas);
}
