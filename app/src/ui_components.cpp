#include "ui_core.h"

#include "gds_reader.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

float clampf(float v, float lo, float hi) { return std::max(lo, std::min(hi, v)); }

ImTextureID texId(SDL_Texture* texture) {
    return (ImTextureID)(intptr_t)texture;
}
// "%d rules" with the Russian plural forms; "no rules" for an empty model.
std::string ruleCountText(const App& app) {
    const int n = (int)app.rules.size();
    if (n == 0) return tr("нет правил");
    const int mod100 = n % 100, mod10 = n % 10;
    const char* form = (mod100 >= 11 && mod100 <= 14) ? tr("правил")
                       : mod10 == 1                   ? tr("правило")
                       : (mod10 >= 2 && mod10 <= 4)   ? tr("правила")
                                                      : tr("правил");
    return trf("%d %s", n, form);
}

std::string stepLabel(int step) {
    return "Шаг " + std::to_string(step);
}

std::string zoomLabel(float zoom) {
    return std::to_string((int)std::lround(zoom * 100.0f)) + "%";
}

void addNextMonitor(App& app) {
    for (auto& s : app.signals) {
        if (!s.monitored && s.canMonitor) {
            s.monitored = true;
            app.showToast(trf("Сигнал %s добавлен в монитор", s.name.c_str()));
            return;
        }
    }
    app.showToast("Все сигналы уже в мониторе");
}

bool exportVcd(UI& ui) {
    App& app = *ui.app;
    const auto path = app.exportDir / ("waves_step_" + std::to_string(app.step) + ".vcd");
    if (!app.exportVCD(path)) {
        app.showToast("Не удалось сохранить VCD");
        return false;
    }
    app.lastVcdPath = path.string();
    app.showToast("VCD сохранён: " + path.filename().string());
    return true;
}

void dashedHorizontal(ImDrawList* dl, float x0, float x1, float y, ImU32 color, float thickness) {
    const float dash = 5.0f;
    const float gap = 4.0f;
    for (float x = x0; x < x1; x += dash + gap) {
        dl->AddLine(ImVec2(x, y), ImVec2(std::min(x + dash, x1), y), color, thickness);
    }
}

void glassPanel(UI& ui, Rect r, bool strong = false) {
    const ImU32 fill = withAlpha(ui.th->panel2, strong ? 0.97f : 0.92f);
    ui.panel(r, fill, 8.0f, ui.th->line, 1.0f);
}

void drawSignalPill(UI& ui, float x, float centerY, LogicVal value, float scale, bool alignRight = false, bool compact = true) {
    const ImVec2 size = ui.valuePillSize(value, compact, scale);
    const float cx = alignRight ? x - size.x * 0.5f : x + size.x * 0.5f;
    ui.valuePill(ImVec2(cx, centerY), value, compact, scale);
}

std::string ruleTimeText(const ScenarioRule& rule) {
    if (rule.id == "clk") return "∞";
    if (rule.id == "reset" || rule.id == "pa" || rule.id == "nmi") return "шаг " + std::to_string(rule.step);
    return "шаг " + std::to_string(rule.step);
}

Icon ruleIcon(const ScenarioRule& rule) {
    if (rule.id == "clk") return Icon::Clock;
    if (rule.id == "reset") return Icon::Reset;
    if (rule.id == "pa") return Icon::Grid;
    if (rule.id == "nmi") return Icon::Activity;
    return Icon::Sliders;
}

} // namespace

void drawLayersList(UI& ui, Rect body, int layout, float rowH, int fontSize, bool showCounts, bool showHint) {
    App& app = *ui.app;
    const Theme& th = *ui.th;
    const float x0 = body.x + 12.0f;
    const float x1 = body.right() - 12.0f;
    float y = body.y;
    const int nameSize = std::max(10, fontSize);
    const int subSize = std::max(9, fontSize - 2);
    for (int i = 0; i < (int)kLayers.size(); ++i) {
        const float rowTop = y;
        Rect checkRect{x0, rowTop + (rowH - 15.0f) * 0.5f, 15.0f, 15.0f};
        const bool enabled = !ui.blockInput;
        if (ui.checkbox(checkRect, app.layerVisible[i], th.accent, th.line, th.panel3, enabled)) {
            app.toggleLayer(i);
        }
        const float swatchX = x0 + 23.0f;
        const float swatchH = std::min(24.0f, rowH - 10.0f);
        ui.dl->AddRectFilled(ImVec2(swatchX, rowTop + (rowH - swatchH) * 0.5f),
                             ImVec2(swatchX + 4.0f, rowTop + (rowH + swatchH) * 0.5f),
                             withAlpha(hexColor(layerColorFor(layout, i)), app.layerVisible[i] ? 1.0f : 0.42f), 2.0f);
        const float textX = swatchX + 14.0f;
        const float textW = x1 - textX - (showCounts ? 48.0f : 0.0f);
        const bool twoLines = rowH >= 34.0f;
        const ImU32 nameColor = app.layerVisible[i] ? th.ink : withAlpha(th.muted, 0.86f);
        if (twoLines) {
            ui.dl->PushClipRect(ImVec2(textX, rowTop), ImVec2(textX + textW, rowTop + rowH), true);
            const ImVec2 nameMetrics = ui.measure(kLayers[i].name, nameSize, true);
            const ImVec2 subMetrics = ui.measure(kLayers[i].gds, subSize, false);
            const float gap = 1.0f;
            const float textTop = rowTop + std::max(0.0f, (rowH - nameMetrics.y - gap - subMetrics.y) * 0.5f);
            ui.text(textX, textTop, kLayers[i].name, nameColor, nameSize, true);
            ui.text(textX, textTop + nameMetrics.y + gap, kLayers[i].gds,
                    withAlpha(th.dim, app.layerVisible[i] ? 1.0f : 0.6f), subSize, false);
            ui.dl->PopClipRect();
        } else {
            const ImVec2 ts = ui.measure(kLayers[i].name, nameSize, true);
            ui.text(textX, rowTop + (rowH - ts.y) * 0.5f, kLayers[i].name, nameColor, nameSize, true);
        }
        if (showCounts) {
            char buffer[32];
            std::snprintf(buffer, sizeof(buffer), "%d", app.layerCount(i));
            const ImVec2 cs = ui.measure(buffer, std::max(9, nameSize - 3), false);
            ui.text(x1 - cs.x, rowTop + (rowH - cs.y) * 0.5f, buffer, withAlpha(th.muted, app.layerVisible[i] ? 1.0f : 0.55f), std::max(9, nameSize - 3), false);
        }
        ui.lineH(x0, x1, rowTop + rowH, withAlpha(th.lineSoft, 0.85f), 1.0f);
        y += rowH;
    }
    if (showHint && body.bottom() - y > 18.0f) {
        const float hintY = y + 2.0f;
        ui.dl->AddCircleFilled(ImVec2(x0 + 4.0f, hintY + 13.0f), 2.6f, hexColor(0xFF687C));
        ui.text(x0, hintY + 6.0f, "VDD", th.muted, 10, false);
        ui.dl->AddCircleFilled(ImVec2(x0 + 48.0f, hintY + 13.0f), 2.6f, hexColor(0x40E39C));
        ui.text(x0 + 44.0f, hintY + 6.0f, "GND", th.muted, 10, false);
        const char* hint = "цвет = питание";
        const ImVec2 hs = ui.measure(hint, 10, false);
        ui.text(x1 - hs.x, hintY + 6.0f, hint, th.dim, 10, false);
    }
}

void drawMonitorList(UI& ui, Rect body, int layout, float rowH, int nameSize, int maxRows, bool showType) {
    App& app = *ui.app;
    const Theme& th = *ui.th;
    auto monitored = app.monitoredSignals();
    if (monitored.empty()) {
        ui.text(body.x + 12.0f, body.y + 10.0f, "Монитор пуст", th.muted, 11, false);
        return;
    }
    const int count = (int)monitored.size();
    const int rows = std::max(0, maxRows);
    const bool overflow = count > rows;
    const int visible = overflow ? std::max(0, rows - 1) : count;
    const float x0 = body.x + 12.0f;
    const float x1 = body.right() - 12.0f;
    float y = body.y;
    auto drawRow = [&](SignalDef* signal) {
        if (signal->monitored) {
            const float cy = y + rowH * 0.5f;
            ui.dl->AddCircleFilled(ImVec2(x0 + 3.0f, cy), 2.6f, withAlpha(hexColor(signal->color), 1.0f));
            ui.text(x0 + 12.0f, cy - nameSize * 0.8f, signal->name.c_str(), th.ink, nameSize, true);
            if (showType) {
                ui.text(x0 + 12.0f + 46.0f, cy - 9.0f, signal->kind.c_str(), th.dim, std::max(9, nameSize - 3), false);
            }
            drawSignalPill(ui, x1, cy, signal->now, 0.86f, true, true);
        }
        ui.lineH(x0, x1, y + rowH, withAlpha(th.lineSoft, 0.7f), 1.0f);
    };
    for (int i = 0; i < visible; ++i) {
        drawRow(monitored[i]);
        y += rowH;
    }
    if (overflow && rows > 0) {
        const float cy = y + rowH * 0.5f;
        char buffer[64];
        std::snprintf(buffer, sizeof(buffer), "+ ещё %d", count - visible);
        ui.text(x0 + 8.0f, cy - 8.0f, buffer, th.muted, 10, true);
        ui.lineH(x0, x1, y + rowH, withAlpha(th.lineSoft, 0.7f), 1.0f);
    }
}

void drawWavesPanel(UI& ui, Rect body, int layout) {
    App& app = *ui.app;
    const Theme& th = *ui.th;
    auto monitored = app.monitoredSignals();
    const float headerH = layout == 2 ? 44.0f : 40.0f;
    const float footerH = layout == 2 ? 28.0f : 0.0f;
    ui.panel(body, th.panel, th.radiusPanel, th.line, 1.0f);
    ui.dl->PushClipRect(body.min(), body.max(), true);
    const float headerY = body.y;
    const float headerCenterY = headerY + headerH * 0.5f;
    if (layout == 0) {
        ui.icon(Icon::Activity, {body.x + 12.0f, headerCenterY - 8.0f, 16.0f, 16.0f}, th.muted, 1.6f);
        ui.text(body.x + 35.0f, headerCenterY - 9.0f, "Волны", th.ink, 12, true);
        const ImVec2 ts = ui.measure("Волны", 12, true);
        char count[64];
        std::snprintf(count, sizeof(count), trFmt("%d сигналов"), (int)monitored.size());
        ui.text(body.x + 35.0f + ts.x + 10.0f, headerCenterY - 8.0f, count, th.dim, 10, false);
    } else {
        const Rect mark{body.x + 14.0f, headerCenterY - 13.0f, 26.0f, 26.0f};
        ui.panel(mark, layout == 1 ? th.chipCoralBg : th.accentSoft, 8.0f, layout == 1 ? th.chipCoralLine : th.accentLine, 1.0f);
        ui.icon(Icon::Activity, {mark.x + 6.0f, mark.y + 6.0f, 14.0f, 14.0f}, layout == 1 ? th.chipCoralFg : th.accent, 1.6f);
        ui.text(mark.right() + 9.0f, headerCenterY - 9.0f, "Волны", th.ink, 13, true);
        const ImVec2 ts = ui.measure("Волны", 13, true);
        char count[64];
        std::snprintf(count, sizeof(count), trFmt("%d сигналов"), (int)monitored.size());
        ui.text(mark.right() + 9.0f + ts.x + 10.0f, headerCenterY - 8.0f, count, th.dim, 10, false);
    }
    const float btnW = layout == 2 ? 112.0f : 114.0f;
    const float btnH = layout == 2 ? 27.0f : 26.0f;
    const Rect vcdRect{body.right() - 12.0f - btnW, headerCenterY - btnH * 0.5f, btnW, btnH};
    if (ui.button(vcdRect, "Экспорт VCD", layout == 1 ? ButtonStyle::Default : ButtonStyle::Primary, Icon::Download, true, 10, true)) {
        exportVcd(ui);
    }
    ui.lineH(body.x, body.right(), body.y + headerH, withAlpha(th.lineSoft, 0.9f), 1.0f);

    float labelsW = layout == 0 ? 118.0f : layout == 2 ? 100.0f : 104.0f;
    const float widestPill = ui.valuePillSize(LogicVal::HighZ, true, 0.82f).x;
    for (const SignalDef* sig : monitored) {
        labelsW = std::max(labelsW, ui.measure(sig->name.c_str(), 11, true).x + widestPill + 36.0f);
    }
    const float padTop = 6.0f;
    const float padBottom = 8.0f;
    const float rulerH = 22.0f;
    const float lanesTop = body.y + headerH + padTop + rulerH;
    const float lanesBottom = body.bottom() - footerH - padBottom;
    const float plotX = body.x + labelsW + 12.0f;
    const float plotRight = body.right() - 14.0f;
    const float plotW = std::max(10.0f, plotRight - plotX);
    const float lanesH = std::max(10.0f, lanesBottom - lanesTop);
    const int window = 8;
    int start = 0;
    int end = window;
    if (monitored.empty()) {
        ui.text(plotX, lanesTop + 16.0f, "Добавьте сигнал в монитор, чтобы увидеть волны", th.muted, 12, false);
    } else {
        const int n = (int)monitored.size();
        const float laneH = lanesH / (float)n;
        start = app.settings.autoScrollWaves ? std::max(0, app.step - window) : 0;
        end = start + window;
        const float dx = plotW / (float)window;
        auto xAt = [&](int value) { return plotX + (float)(value - start) * dx; };

        // Ruler and grid.
        for (int t = 0; t <= window; ++t) {
            const int value = start + t;
            const float x = xAt(value);
            ui.lineV(x, lanesTop - rulerH + 14.0f, lanesBottom, withAlpha(th.line, 0.55f), 1.0f);
            char tick[12];
            std::snprintf(tick, sizeof(tick), "%d", value);
            const ImVec2 ts = ui.measure(tick, 9, value == app.step);
            const float tx = (t == 0) ? x : (t == window ? x - ts.x : x - ts.x * 0.5f);
            const ImU32 color = value == app.step ? th.accent : (value > app.step ? th.dim : th.muted);
            ui.text(tx, lanesTop - rulerH + 2.0f, tick, color, 9, value == app.step);
        }
        ui.dl->PushClipRect(ImVec2(body.x, lanesTop), ImVec2(body.right(), lanesBottom), true);
        for (int i = 0; i < n; ++i) {
            const SignalDef* sig = monitored[i];
            const Rect row{plotX, lanesTop + i * laneH, plotW, laneH};
            if (i % 2 == 1) ui.dl->AddRectFilled(ImVec2(plotX, row.y), ImVec2(plotRight, row.y + laneH), withAlpha(th.panel3, layout == 1 ? 0.34f : 0.40f));
            ui.lineH(plotX, plotRight, row.y + laneH, withAlpha(th.lineSoft, 0.75f), 1.0f);

            const float high = row.y + laneH * 0.29f;
            const float low = row.y + laneH * 0.73f;
            const float mid = (high + low) * 0.5f;
            const ImU32 color = hexColor(sig->color);
            const int first = std::max(start + 1, 1);
            const int last = std::min(end, app.step);
            for (int j = first; j <= last; ++j) {
                if (j >= (int)sig->history.size()) break;
                const LogicVal v = sig->history[j];
                const float x0 = xAt(j - 1);
                const float x1 = xAt(j);
                const float y = v == LogicVal::One ? high : v == LogicVal::Zero ? low : mid;
                if (v == LogicVal::HighZ) dashedHorizontal(ui.dl, x0, x1, mid, color, 1.7f);
                else ui.dl->AddLine(ImVec2(x0, y), ImVec2(x1, y), color, 1.7f);
                if (j > first && j - 1 < (int)sig->history.size()) {
                    const LogicVal pv = sig->history[j - 1];
                    if (pv != v) {
                        const float py = pv == LogicVal::One ? high : pv == LogicVal::Zero ? low : mid;
                        if (pv == LogicVal::HighZ || v == LogicVal::HighZ) {
                            dashedHorizontal(ui.dl, x0, x0 + 0.1f, py, withAlpha(color, 0.8f), 1.3f);
                        } else {
                            ui.dl->AddLine(ImVec2(x0, py), ImVec2(x0, y), color, 1.6f);
                        }
                    }
                }
            }
            if (app.step == 0 && !sig->history.empty()) {
                const LogicVal v = sig->history[0];
                const float y = v == LogicVal::One ? high : v == LogicVal::Zero ? low : mid;
                ui.dl->AddLine(ImVec2(xAt(0), y), ImVec2(xAt(1), y), color, 1.7f);
            }
        }
        ui.dl->PopClipRect();

        // Labels and current values.
        for (int i = 0; i < n; ++i) {
            const SignalDef* sig = monitored[i];
            const float rowY = lanesTop + i * laneH;
            const float barH = std::max(10.0f, laneH - 8.0f);
            ui.dl->AddRectFilled(ImVec2(body.x + 10.0f, rowY + (laneH - barH) * 0.5f),
                                 ImVec2(body.x + 12.0f, rowY + (laneH + barH) * 0.5f),
                                 hexColor(sig->color), 1.0f);
            const ImVec2 nameMetrics = ui.measure(sig->name.c_str(), 11, true);
            ui.text(body.x + 19.0f, rowY + (laneH - nameMetrics.y) * 0.5f, sig->name.c_str(), th.ink, 11, true);
            const ImVec2 ps = ui.valuePillSize(sig->now, true, 0.82f);
            ui.valuePill(ImVec2(body.x + labelsW - 6.0f - ps.x * 0.5f, rowY + laneH * 0.5f), sig->now, true, 0.82f);
        }
        // Label area bottom separator.
        ui.lineH(body.x, body.right(), body.y + headerH + padTop, withAlpha(th.lineSoft, 0.5f), 1.0f);

        const float playX = plotX + clampf((float)(app.step - start) / (float)window, 0.0f, 1.0f) * plotW;
        ui.dl->AddLine(ImVec2(playX, lanesTop - rulerH + 18.0f), ImVec2(playX, lanesBottom), th.accent, 1.4f);
        ui.dl->AddCircleFilled(ImVec2(playX, lanesBottom - 1.0f), 3.0f, th.accent);
    }
    if (layout == 2) {
        const float footY = body.bottom() - footerH;
        ui.lineH(body.x, body.right(), footY, th.lineSoft, 1.0f);
        char left[96];
        std::snprintf(left, sizeof(left), trFmt("2-value · окно %d–%d"), start, end);
        ui.icon(Icon::Activity, {body.x + 12.0f, footY + 7.0f, 13.0f, 13.0f}, th.muted, 1.4f);
        ui.text(body.x + 31.0f, footY + 7.0f, left, th.muted, 9, false);
        char right[96];
        std::snprintf(right, sizeof(right), trFmt("0 изменений · %d конфликтов"), app.conflicts);
        const ImVec2 rs = ui.measure(right, 9, false);
        ui.text(body.right() - 12.0f - rs.x, footY + 7.0f, right, th.muted, 9, false);
    }
    ui.dl->PopClipRect();
}

void drawStimulusPanel(UI& ui, Rect body, int layout) {
    App& app = *ui.app;
    const Theme& th = *ui.th;
    const float headerH = layout == 2 ? 44.0f : 40.0f;
    const float footerH = layout == 2 ? 33.0f : 31.0f;
    ui.panel(body, th.panel, th.radiusPanel, th.line, 1.0f);
    ui.dl->PushClipRect(body.min(), body.max(), true);
    const float centerY = body.y + headerH * 0.5f;
    if (layout == 1) {
        const Rect mark{body.x + 14.0f, centerY - 12.0f, 25.0f, 24.0f};
        ui.panel(mark, th.chipGreenBg, 8.0f, th.chipGreenLine, 1.0f);
        ui.icon(Icon::Sliders, {mark.x + 6.0f, mark.y + 6.0f, 13.0f, 13.0f}, th.chipGreenFg, 1.6f);
        ui.text(mark.right() + 8.0f, centerY - 9.0f, "Воздействия", th.ink, 13, true);
        const ImVec2 ts = ui.measure("Воздействия", 13, true);
        ui.text(mark.right() + 8.0f + ts.x + 8.0f, centerY - 8.0f, ruleCountText(app).c_str(), th.dim, 10, false);
    } else {
        const Rect mark{body.x + 14.0f, centerY - 12.0f, 25.0f, 24.0f};
        if (layout == 2) {
            ui.panel(mark, th.chipAmberBg, 8.0f, th.chipAmberLine, 1.0f);
            ui.icon(Icon::Sliders, {mark.x + 6.0f, mark.y + 6.0f, 13.0f, 13.0f}, th.chipAmberFg, 1.6f);
        } else {
            ui.icon(Icon::Sliders, {mark.x + 4.0f, mark.y + 4.0f, 16.0f, 16.0f}, th.muted, 1.6f);
        }
        const float titleX = mark.right() + 9.0f;
        ui.text(titleX, centerY - 9.0f, layout == 2 ? "Воздействия" : "Сценарий воздействий", th.ink, layout == 2 ? 13 : 12, true);
        const ImVec2 ts = ui.measure(layout == 2 ? "Воздействия" : "Сценарий воздействий", layout == 2 ? 13 : 12, true);
        ui.text(titleX + ts.x + 9.0f, centerY - 8.0f, ruleCountText(app).c_str(), th.dim, 10, false);
    }
    const float editW = 74.0f;
    const Rect editRect{body.right() - 12.0f - editW, centerY - 13.0f, editW, 26.0f};
    if (ui.button(editRect, "Редактор", ButtonStyle::Default, Icon::Sliders, true, 10, true)) {
        app.modal = ModalKind::Scenario;
    }
    ui.lineH(body.x, body.right(), body.y + headerH, withAlpha(th.lineSoft, 0.9f), 1.0f);
    const float bodyTop = body.y + headerH + 5.0f;
    const float footY = body.bottom() - footerH;
    const int n = (int)app.rules.size();
    if (n > 0) {
        const float rowH = std::min(48.0f, (footY - bodyTop - 2.0f) / (float)n);
        float y = bodyTop;
        for (int i = 0; i < n; ++i) {
            ScenarioRule& rule = app.rules[i];
            const float cy = y + rowH * 0.5f;
            Rect toggleRect{body.x + 12.0f, cy - 8.0f, 30.0f, 16.0f};
            if (ui.toggle(toggleRect, rule.enabled, true)) {
                rule.enabled = !rule.enabled;
            }
            const Rect timeRect{body.right() - 12.0f - 54.0f, cy - 10.0f, 54.0f, 20.0f};
            ui.chipCentered(timeRect, ruleTimeText(rule).c_str(), th.panel3, th.muted, th.lineSoft, 9);
            if (layout == 2) {
                const Rect iconRect{body.x + 50.0f, cy - 13.0f, 26.0f, 26.0f};
                ImU32 iconBg = th.accentSoft, iconLine = th.accentLine, iconFg = th.accent;
                if (rule.id == "clk") { iconBg = th.chipAmberBg; iconLine = th.chipAmberLine; iconFg = th.chipAmberFg; }
                else if (rule.id == "reset") { iconBg = th.chipBlueBg; iconLine = th.chipBlueLine; iconFg = th.chipBlueFg; }
                else if (rule.id == "pa") { iconBg = th.accentSoft; iconLine = th.accentLine; iconFg = th.chipCoralFg; }
                else if (rule.id == "nmi") { iconBg = th.chipCoralBg; iconLine = th.chipCoralLine; iconFg = th.chipCoralFg; }
                ui.panel(iconRect, iconBg, 8.0f, iconLine, 1.0f);
                ui.icon(ruleIcon(rule), {iconRect.x + 6.0f, iconRect.y + 6.0f, 14.0f, 14.0f}, iconFg, 1.5f);
                const float textX = iconRect.right() + 9.0f;
                const float textW = timeRect.x - 8.0f - textX;
                ui.dl->PushClipRect(ImVec2(textX, y), ImVec2(textX + textW, y + rowH), true);
                ui.text(textX, cy - 17.0f, (rule.name + " · " + rule.kind).c_str(), th.ink, 11, true);
                ui.text(textX, cy + 1.0f, rule.desc.c_str(), th.muted, 9, false);
                ui.dl->PopClipRect();
            } else {
                const float textX = body.x + 50.0f;
                const float nameW = 66.0f;
                ui.text(textX, cy - 14.0f, rule.name.c_str(), th.ink, layout == 1 ? 11 : 11, true);
                ui.text(textX, cy + 2.0f, rule.kind.c_str(), th.dim, 9, false);
                const float descX = textX + nameW;
                const float descW = timeRect.x - 6.0f - descX;
                ui.dl->PushClipRect(ImVec2(descX, y), ImVec2(descX + descW, y + rowH), true);
                const ImVec2 ds = ui.measure(rule.desc.c_str(), layout == 1 ? 10 : 10, false);
                ui.text(descX, cy - ds.y * 0.5f, rule.desc.c_str(), th.muted, 10, false);
                ui.dl->PopClipRect();
            }
            ui.lineH(body.x + 12.0f, body.right() - 12.0f, y + rowH, withAlpha(th.lineSoft, 0.7f), 1.0f);
            y += rowH;
        }
    }
    if (n == 0) {
        // Empty stimulus model: nudge the user to add rules or load a .stim file.
        const float cx = body.x + body.w * 0.5f;
        const float cy0 = bodyTop + (footY - bodyTop) * 0.5f;
        ui.icon(Icon::Sliders, {cx - 8.0f, cy0 - 62.0f, 16.0f, 16.0f}, th.muted, 1.6f);
        ui.textAligned({body.x, cy0 - 40.0f, body.w, 18.0f}, tr("Модель воздействия пуста"), th.ink, 11, true, 0.5f, 0.5f);
        ui.textAligned({body.x + 6.0f, cy0 - 18.0f, body.w - 12.0f, 32.0f},
                       tr("Добавьте правила вручную или загрузите их из файла .stim."), th.muted, 9, false, 0.5f, 0.5f);
        const float bw = std::max(90.0f, (body.w - 36.0f) * 0.5f);
        if (ui.button({cx - bw - 3.0f, cy0 + 24.0f, bw, 26.0f}, tr("Добавить правило"), ButtonStyle::Default, Icon::None, true, 9, true)) {
            app.addScenarioRule();
        }
        if (ui.button({cx + 3.0f, cy0 + 24.0f, bw, 26.0f}, tr("Загрузить из файла…"), ButtonStyle::Default, Icon::None, true, 9, true)) {
            const std::filesystem::path path = gdsio::pickStimulusFile();
            if (!path.empty()) {
                std::string skipped;
                if (app.loadScenario(path, skipped)) {
                    app.showToast(skipped.empty()
                                      ? trf("Сценарий загружен: %s", path.filename().string().c_str())
                                      : trf("Сценарий загружен; пропущено правил: %s", skipped.c_str()));
                } else {
                    app.showToast(tr("Не удалось загрузить сценарий"));
                }
            }
        }
    }
    ui.lineH(body.x, body.right(), footY, th.lineSoft, 1.0f);
    const std::string stimName = app.scenarioFile.empty() ? std::string() : app.scenarioFile.filename().string();
    ui.icon(Icon::CheckCircle, {body.x + 12.0f, footY + (footerH - 13.0f) * 0.5f, 13.0f, 13.0f},
            stimName.empty() ? th.muted : th.chipGreenFg, 1.5f);
    if (stimName.empty()) {
        ui.text(body.x + 31.0f, footY + (footerH - 14.0f) * 0.5f, tr("Сценарий не сохранён в файл"), th.muted, 9, false);
    } else {
        const ImVec2 f1 = ui.measure(stimName.c_str(), 10, true);
        const float footTextY = footY + (footerH - f1.y) * 0.5f;
        ui.text(body.x + 31.0f, footTextY, stimName.c_str(), th.ink2, 10, true);
        ui.text(body.x + 31.0f + f1.x + 7.0f, footY + (footerH - 14.0f) * 0.5f, tr("сохранён"), th.dim, 9, false);
    }
    const float addW = 68.0f;
    const Rect addRect{body.right() - 12.0f - addW, footY + (footerH - 24.0f) * 0.5f, addW, 24.0f};
    if (ui.button(addRect, "＋ Правило", ButtonStyle::Link, Icon::None, (int)app.rules.size() < 4, 10, true)) {
        app.addScenarioRule();
    }
    ui.dl->PopClipRect();
}

void drawCanvasBody(UI& ui, Rect body, int layout) {
    App& app = *ui.app;
    const Theme& th = *ui.th;
    if (body.w < 80.0f || body.h < 80.0f) return;
    const int sw = std::max(1, ui.res->sceneWidth(layout));
    const int sh = std::max(1, ui.res->sceneHeight(layout));

    const float labelsW = layout == 1 ? 176.0f : 0.0f;
    const float pad = 14.0f;
    const bool isLight = th.light;
    const Rect paletteRect{body.x + 14.0f, body.y + 14.0f, 176.0f, 203.0f};
    const Rect topStrip{body.x + 8.0f, body.y + 8.0f, body.w - 16.0f, 42.0f};
    const Rect bottomStrip{body.x + 8.0f, body.bottom() - 50.0f, body.w - 16.0f, 44.0f};

    auto computeGeometry = [&](float& zoom, float& panX, float& panY, ImVec2& imagePos, ImVec2& imageSize) {
        zoom = clampf(zoom, 1.0f, 6.0f);
        const float base = std::max(body.w / (float)sw, body.h / (float)sh);
        const float scale = base * zoom;
        imageSize = ImVec2(sw * scale, sh * scale);
        const float maxPanX = std::max(0.0f, (imageSize.x - body.w) * 0.5f);
        const float maxPanY = std::max(0.0f, (imageSize.y - body.h) * 0.5f);
        panX = clampf(panX, -maxPanX, maxPanX);
        panY = clampf(panY, -maxPanY, maxPanY);
        imagePos = ImVec2(body.x + body.w * 0.5f - imageSize.x * 0.5f + panX,
                          body.y + body.h * 0.5f - imageSize.y * 0.5f + panY);
    };

    float zoom = app.zoom[layout];
    float panX = app.panX[layout];
    float panY = app.panY[layout];
    ImVec2 imagePos, imageSize;
    computeGeometry(zoom, panX, panY, imagePos, imageSize);

    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool overBody = body.contains(mouse);
    const bool overPalette = layout == 1 && paletteRect.contains(mouse);
    const bool overHud = topStrip.contains(mouse) || bottomStrip.contains(mouse);
    const bool overTopPills = layout == 1 ? (mouse.y <= body.y + 52.0f && mouse.x >= body.x + 198.0f)
                                            : (mouse.y <= body.y + 52.0f && mouse.x <= body.x + 370.0f);

    if (!ui.blockInput && overBody) {
        const float wheel = ImGui::GetIO().MouseWheel;
        if (wheel != 0.0f && !overPalette) {
            zoom = clampf(zoom * std::pow(1.14f, wheel), 1.0f, 6.0f);
            computeGeometry(zoom, panX, panY, imagePos, imageSize);
        }
        if (ImGui::IsMouseDown(ImGuiMouseButton_Right) && !overPalette) {
            const ImVec2 delta = ImGui::GetIO().MouseDelta;
            panX += delta.x;
            panY += delta.y;
            computeGeometry(zoom, panX, panY, imagePos, imageSize);
        }
        app.zoom[layout] = zoom;
        app.panX[layout] = panX;
        app.panY[layout] = panY;
    }

    const float baseScale = std::max(body.w / (float)sw, body.h / (float)sh);
    auto imageToScreen = [&](float u, float v) {
        return ImVec2(imagePos.x + u * sw * baseScale * zoom, imagePos.y + v * sh * baseScale * zoom);
    };

    const float selCoords[3][4] = {
        {0.254f, 0.504f, 0.073f, 0.096f},
        {0.452f, 0.370f, 0.075f, 0.104f},
        {0.440f, 0.365f, 0.082f, 0.106f},
    };
    ImVec2 selMin = imageToScreen(selCoords[layout][0], selCoords[layout][1]);
    ImVec2 selMax = imageToScreen(selCoords[layout][0] + selCoords[layout][2], selCoords[layout][1] + selCoords[layout][3]);
    Rect selRect{selMin.x, selMin.y, selMax.x - selMin.x, selMax.y - selMin.y};
    const char* objectName = App::objectName((LayoutMode)layout);
    const ImVec2 nameSize = ui.measure(objectName, 11, true);
    const ImVec2 nmosSize = ui.measure("nMOS", 10, false);
    const ImVec2 addTextSize = ui.measure("В монитор", 10, true);
    const float addW = addTextSize.x + 25.0f;
    const float tooltipW = 12.0f + nameSize.x + 7.0f + nmosSize.x + 8.0f + addW + 5.0f;
    const float tooltipH = 32.0f;
    Rect tooltipRect{selRect.x - 2.0f, selRect.y - tooltipH - 12.0f, tooltipW, tooltipH};
    tooltipRect.x = clampf(tooltipRect.x, body.x + 8.0f, body.right() - tooltipW - 8.0f);
    if (tooltipRect.y < body.y + 8.0f) tooltipRect.y = selRect.bottom() + 12.0f;
    const Rect addRect{tooltipRect.right() - addW - 5.0f, tooltipRect.y + 4.0f, addW, 24.0f};

    auto inExcludedZone = [&](const ImVec2& p) {
        if (topStrip.contains(p) || bottomStrip.contains(p) || overTopPills) return true;
        if (layout == 1 && paletteRect.contains(p)) return true;
        if (app.objectSelected && tooltipRect.contains(p)) return true;
        return false;
    };
    if (!ui.blockInput && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && overBody && !overPalette && !overHud && !overTopPills) {
        if (!(app.objectSelected && tooltipRect.contains(mouse))) {
            app.objectSelected = selRect.contains(mouse);
        }
    }

    // Background and image layers.
    ui.dl->AddRectFilled(body.min(), body.max(), layout == 1 ? hexColor(0xFBF8F2) : hexColor(0x060F1A));
    if (app.settings.showGrid) {
        const float spacing = 18.0f;
        const ImU32 dot = isLight ? IM_COL32(120, 105, 88, 38) : IM_COL32(108, 150, 196, 34);
        for (float y = body.y + 9.0f; y < body.bottom(); y += spacing) {
            for (float x = body.x + 9.0f; x < body.right(); x += spacing) {
                ui.dl->AddRectFilled(ImVec2(x, y), ImVec2(x + 1.5f, y + 1.5f), dot);
            }
        }
    }
    ui.dl->PushClipRect(body.min(), body.max(), true);
    for (int slot : kDrawOrder) {
        if (!app.layerVisible[slot]) continue;
        SDL_Texture* texture = ui.res->layerTexture(layout, slot);
        if (texture) ui.dl->AddImage(texId(texture), imagePos, ImVec2(imagePos.x + imageSize.x, imagePos.y + imageSize.y));
    }
    if (!isLight) {
        ui.dl->AddRectFilledMultiColor(ImVec2(body.x, body.y), ImVec2(body.right(), body.y + 86.0f),
                                       IM_COL32(4, 9, 15, 190), IM_COL32(4, 9, 15, 190), IM_COL32(4, 9, 15, 0), IM_COL32(4, 9, 15, 0));
        ui.dl->AddRectFilledMultiColor(ImVec2(body.x, body.bottom() - 88.0f), ImVec2(body.right(), body.bottom()),
                                       IM_COL32(4, 9, 15, 0), IM_COL32(4, 9, 15, 0), IM_COL32(4, 9, 15, 205), IM_COL32(4, 9, 15, 205));
    } else {
        ui.dl->AddRectFilledMultiColor(ImVec2(body.x, body.y), ImVec2(body.right(), body.y + 86.0f),
                                       IM_COL32(255, 253, 249, 180), IM_COL32(255, 253, 249, 180), IM_COL32(255, 253, 249, 0), IM_COL32(255, 253, 249, 0));
        ui.dl->AddRectFilledMultiColor(ImVec2(body.x, body.bottom() - 88.0f), ImVec2(body.right(), body.bottom()),
                                       IM_COL32(255, 253, 249, 0), IM_COL32(255, 253, 249, 0), IM_COL32(255, 253, 249, 195), IM_COL32(255, 253, 249, 195));
    }

    // Logic marks.
    if (app.settings.showLogic) {
        for (const MarkerDef& marker : App::markersFor((LayoutMode)layout)) {
            const ImVec2 p = imageToScreen(marker.x, marker.y);
            if (!body.contains(p)) continue;
            const LogicVal value = app.value(marker.signal);
            const char* label = logicLabel(value);
            const ImVec2 ts = ui.measure(label, 11, true);
            const Rect pill{p.x - (ts.x + 16.0f) * 0.5f, p.y - 12.0f, ts.x + 16.0f, 24.0f};
            if (!body.contains(ImVec2(pill.x, pill.y)) || pill.bottom() > body.bottom()) continue;
            const int idx = (int)value;
            if (value == LogicVal::HighZ) {
                ui.panel(pill, th.valueBg[idx], 7.0f, th.valueLine[idx], 1.3f);
            } else {
                ui.panel(pill, th.valueBg[idx], 7.0f, th.valueLine[idx], 1.0f);
            }
            ui.textAligned(pill, label, th.valueFg[idx], 11, true, 0.5f, 0.5f);
            ui.lineV(p.x, pill.bottom(), pill.bottom() + 8.0f, withAlpha(th.valueFg[idx], 0.7f), 1.1f);
        }
    }

    // Selection and its floating action card.
    if (app.objectSelected) {
        ui.panel(selRect, withAlpha(th.accent, 0.07f), 0.0f, th.accent, 1.8f);
        const int handle = 6;
        for (int k = 0; k < 4; ++k) {
            const float hx = (k % 2 == 0) ? selRect.x - handle * 0.5f : selRect.right() - handle * 0.5f;
            const float hy = (k < 2) ? selRect.y - handle * 0.5f : selRect.bottom() - handle * 0.5f;
            ui.panel({hx, hy, (float)handle, (float)handle}, th.bg, 1.5f, th.accent, 1.2f);
        }
        ui.panel(tooltipRect, withAlpha(th.panel2, 0.98f), 8.0f, th.accentLine, 1.0f);
        ui.dl->AddCircleFilled(ImVec2(tooltipRect.x + 12.0f, tooltipRect.center().y), 3.0f, th.accent);
        ui.text(tooltipRect.x + 20.0f, tooltipRect.center().y - 8.0f, objectName, th.ink, 11, true);
        ui.text(tooltipRect.x + 20.0f + nameSize.x + 7.0f, tooltipRect.center().y - 8.0f, "nMOS", th.dim, 10, false);
        if (ui.button(addRect, "В монитор", ButtonStyle::Primary, Icon::Plus, true, 10, true)) {
            app.addSelectedToMonitor();
        }
    }
    ui.dl->PopClipRect();

    // V2 floating layer palette.
    if (layout == 1) {
        ui.panel(paletteRect, withAlpha(th.panel, 0.96f), 13.0f, th.line, 1.0f);
        ui.icon(Icon::Layers, {paletteRect.x + 13.0f, paletteRect.y + 10.0f, 14.0f, 14.0f}, th.muted, 1.5f);
        ui.text(paletteRect.x + 33.0f, paletteRect.y + 9.0f, "Слои", th.ink, 12, true);
        int visibleLayers = 0;
        for (bool v : app.layerVisible) if (v) ++visibleLayers;
        char count[16];
        std::snprintf(count, sizeof(count), "%d / %d", visibleLayers, (int)kLayers.size());
        const ImVec2 cs = ui.measure(count, 10, false);
        ui.text(paletteRect.right() - 32.0f - cs.x, paletteRect.y + 10.0f, count, th.dim, 10, false);
        ui.icon(Icon::Eye, {paletteRect.right() - 28.0f, paletteRect.y + 10.0f, 14.0f, 14.0f}, th.muted, 1.5f);
        drawLayersList(ui, {paletteRect.x - 3.0f, paletteRect.y + 31.0f, paletteRect.w, paletteRect.h - 34.0f},
                       1, 23.0f, 11, true, false);
    }

    // Top-left view pill and top-right coordinate pill.
    const std::string zoomTxt = zoomLabel(zoom);
    if (app.settings.showHints) {
        const std::string viewText = layout == 0 ? "SM83 · Регистровый файл" : layout == 1 ? "SM83 · Блок управления" : "SM83 · module5";
        const ImVec2 viewSize = ui.measure(viewText.c_str(), 10, true);
        const float viewW = 12.0f + 12.0f + 8.0f + viewSize.x + 8.0f + 8.0f + ui.measure(zoomTxt.c_str(), 10, false).x + 9.0f;
        const float viewX = layout == 1 ? body.x + 204.0f : body.x + 14.0f;
        const Rect viewPill{viewX, body.y + 14.0f, viewW, 28.0f};
        glassPanel(ui, viewPill);
        ui.icon(Icon::Target, {viewPill.x + 9.0f, viewPill.y + 8.0f, 12.0f, 12.0f}, th.accent, 1.5f);
        ui.text(viewPill.x + 28.0f, viewPill.y + 7.0f, viewText.c_str(), th.ink, 10, true);
        ui.lineV(viewPill.x + 28.0f + viewSize.x + 7.0f, viewPill.y + 8.0f, viewPill.bottom() - 8.0f, th.line, 1.0f);
        ui.text(viewPill.x + 28.0f + viewSize.x + 13.0f, viewPill.y + 7.0f, zoomTxt.c_str(), th.muted, 10, false);

        const std::string coordText = App::objectCoords((LayoutMode)layout);
        const ImVec2 coordSize = ui.measure(coordText.c_str(), 10, false);
        const Rect coordPill{body.right() - 14.0f - (coordSize.x + 36.0f), body.y + 14.0f, coordSize.x + 36.0f, 28.0f};
        glassPanel(ui, coordPill);
        ui.icon(Icon::Move, {coordPill.x + 9.0f, coordPill.y + 8.0f, 12.0f, 12.0f}, th.muted, 1.5f);
        ui.text(coordPill.x + 26.0f, coordPill.y + 7.0f, coordText.c_str(), th.muted, 10, false);
    }

    // Bottom HUD: legend, settled state, zoom stack.
    if (app.settings.showHints) {
        float legendW = 66.0f;
        const ImVec2 s0 = ui.valuePillSize(LogicVal::Zero, true, 0.86f);
        const ImVec2 s1 = ui.valuePillSize(LogicVal::One, true, 0.86f);
        const ImVec2 s2 = ui.valuePillSize(LogicVal::HighZ, true, 0.86f);
        legendW += s0.x + s1.x + s2.x + 16.0f;
        const Rect legendRect{body.x + 14.0f, body.bottom() - 44.0f, legendW, 30.0f};
        glassPanel(ui, legendRect);
        ui.text(legendRect.x + 10.0f, legendRect.y + 9.0f, "Лог. уровни", th.ink2, 10, true);
        float pillX = legendRect.x + 76.0f;
        for (LogicVal v : {LogicVal::Zero, LogicVal::One, LogicVal::HighZ}) {
            const ImVec2 ps = ui.valuePillSize(v, true, 0.86f);
            ui.valuePill(ImVec2(pillX + ps.x * 0.5f, legendRect.center().y), v, true, 0.86f);
            pillX += ps.x + 4.0f;
        }
    }
    char stepText[96];
    std::snprintf(stepText, sizeof(stepText), trFmt("Шаг %d · значения устоялись"), app.step);
    const ImVec2 stepSize = ui.measure(stepText, 10, true);
    const Rect stepPill{body.x + body.w * 0.5f - (stepSize.x + 36.0f) * 0.5f, body.bottom() - 44.0f, stepSize.x + 36.0f, 30.0f};
    glassPanel(ui, stepPill);
    ui.icon(Icon::CheckCircle, {stepPill.x + 10.0f, stepPill.y + 9.0f, 12.0f, 12.0f}, th.accent, 1.5f);
    ui.text(stepPill.x + 27.0f, stepPill.y + 8.0f, stepText, th.ink2, 10, true);

    const Rect zoomRect{body.right() - 14.0f - 126.0f, body.bottom() - 44.0f, 126.0f, 30.0f};
    glassPanel(ui, zoomRect);
    const float zoomPercentW = ui.measure(zoomTxt.c_str(), 10, true).x;
    ui.lineV(zoomRect.x + 29.0f, zoomRect.y + 7.0f, zoomRect.bottom() - 7.0f, th.line, 1.0f);
    ui.lineV(zoomRect.right() - 59.0f, zoomRect.y + 7.0f, zoomRect.bottom() - 7.0f, th.line, 1.0f);
    ui.lineV(zoomRect.right() - 29.0f, zoomRect.y + 7.0f, zoomRect.bottom() - 7.0f, th.line, 1.0f);
    if (ui.iconButton({zoomRect.x, zoomRect.y, 29.0f, 30.0f}, Icon::Minus, th.muted, th.hover, true, 0.45f)) {
        app.zoom[layout] = clampf(app.zoom[layout] * 0.82f, 1.0f, 6.0f);
    }
    ui.textAligned({zoomRect.x + 29.0f, zoomRect.y, 38.0f, 30.0f}, zoomTxt.c_str(), th.muted, 9, true, 0.5f, 0.5f);
    if (ui.iconButton({zoomRect.right() - 59.0f, zoomRect.y, 30.0f, 30.0f}, Icon::Plus, th.muted, th.hover, true, 0.45f)) {
        app.zoom[layout] = clampf(app.zoom[layout] * 1.22f, 1.0f, 6.0f);
    }
    if (ui.iconButton({zoomRect.right() - 29.0f, zoomRect.y, 29.0f, 30.0f}, Icon::Grid, th.muted, th.hover, true, 0.45f)) {
        app.zoom[layout] = 1.0f;
        app.panX[layout] = 0.0f;
        app.panY[layout] = 0.0f;
    }
}
