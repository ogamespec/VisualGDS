#include "ui_core.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

float clampf(float v, float lo, float hi) { return std::max(lo, std::min(hi, v)); }

void textMid(UI& ui, float x, float centerY, const char* text, ImU32 color, int size, bool semi = false) {
    const ImVec2 ts = ui.measure(text, size, semi);
    ui.text(x, centerY - ts.y * 0.5f, text, color, size, semi);
}

void textRightMid(UI& ui, float rightX, float centerY, const char* text, ImU32 color, int size, bool semi = false) {
    const ImVec2 ts = ui.measure(text, size, semi);
    ui.text(rightX - ts.x, centerY - ts.y * 0.5f, text, color, size, semi);
}

void drawChipLeft(UI& ui, float& x, float centerY, const char* text, ImU32 bg, ImU32 fg, ImU32 border,
                  int fontSize = 9, float height = 20.0f, float gap = 5.0f) {
    const ImVec2 ts = ui.measure(text, fontSize, true);
    const Rect r{x, centerY - height * 0.5f, ts.x + 14.0f, height};
    ui.chipCentered(r, text, bg, fg, border, fontSize);
    x += r.w + gap;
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

void cycleMultiplier(App& app) {
    const int v = app.settings.runMultiplier;
    app.setRunMultiplier(v == 1 ? 2 : v == 2 ? 4 : 1);
}

std::string monitoredCountText(const App& app) {
    const int n = (int)app.monitoredSignals().size();
    return trf("%d %s", n, n == 1 ? tr("сигнал") : (n >= 2 && n <= 4 ? tr("сигнала") : tr("сигналов")));
}

} // namespace

void layoutCockpit(UI& ui);
void layoutFlow(UI& ui);
void layoutStudio(UI& ui);

void drawLayout(UI& ui) {
    App& app = *ui.app;
    if (app.project.mode == ProjectMode::None) {
        drawWelcomeScreen(ui);
        return;
    }
    if (app.project.mode == ProjectMode::Gds) {
        drawGdsViewer(ui);
        return;
    }
    if (app.layout == LayoutMode::Flow) layoutFlow(ui);
    else if (app.layout == LayoutMode::Studio) layoutStudio(ui);
    else layoutCockpit(ui);
}

// -----------------------------------------------------------------------------
// Layout 01 — Cockpit (dark, dense EDA workspace)
// -----------------------------------------------------------------------------

void layoutCockpit(UI& ui) {
    App& app = *ui.app;
    const Theme& th = *ui.th;
    const float W = ui.W;
    const float H = ui.H;
    const float topH = 48.0f;
    const float toolH = 44.0f;
    const float bottomH = 218.0f;
    const float leftW = 232.0f;
    const float rightW = 286.0f;
    const float workspaceTop = topH + toolH;
    const float workspaceBottom = H - bottomH;
    const float workspaceH = workspaceBottom - workspaceTop;

    // Top bar.
    ui.dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, topH), th.topbar);
    ui.lineH(0, W, topH, th.line, 1.0f);
    const float topCY = topH * 0.5f;
    {
        const Rect mark{14.0f, (topH - 27.0f) * 0.5f, 27.0f, 27.0f};
        ui.panel(mark, th.accent, 8.0f, 0, 0);
        ui.icon(Icon::Cpu, {mark.x + 5.5f, mark.y + 5.5f, 16.0f, 16.0f}, th.accentInk, 1.9f);
        ui.text(mark.right() + 9.0f, topCY - 10.0f, "VisualGDS", th.ink, 16, true);
        if (ui.hit({14.0f, topCY - 18.0f, mark.right() + 9.0f + ui.measure("VisualGDS", 16, true).x - 14.0f, 36.0f}, true)) {
            showProjectChooser(ui);
        }
        float x = mark.right() + 9.0f + ui.measure("VisualGDS", 16, true).x + 15.0f;
        ui.lineV(x, topCY - 13.0f, topCY + 13.0f, th.line, 1.0f);
        x += 15.0f;
        textMid(ui, x, topCY, "SM83", th.ink, 12, true);
        x += ui.measure("SM83", 12, true).x;
        textMid(ui, x, topCY, " · Topo rev. B16", th.dim, 11, false);
        x += ui.measure(" · Topo rev. B16", 11, false).x + 6.0f;
        ui.icon(Icon::ChevronDown, {x, topCY - 6.0f, 12.0f, 12.0f}, th.dim, 1.5f);
        x += 25.0f;

        // File pill.
        const char* fileName = "sm83.gds";
        const char* fileMeta = " · 18 452 полигона";
        const float fw = ui.measure(fileName, 11, true).x + ui.measure(fileMeta, 10, false).x +
                         12.0f + 5.0f + 8.0f + 5.0f + 16.0f + 12.0f;
        const Rect fileRect{x, topCY - 14.0f, fw, 28.0f};
        ui.panel(fileRect, th.panel3, 7.0f, th.line, 1.0f);
        ui.icon(Icon::File, {fileRect.x + 9.0f, topCY - 6.5f, 13.0f, 13.0f}, th.chipBlueFg, 1.5f);
        textMid(ui, fileRect.x + 27.0f, topCY, fileName, th.ink2, 11, true);
        textMid(ui, fileRect.x + 27.0f + ui.measure(fileName, 11, true).x, topCY, fileMeta, th.dim, 10, false);
        ui.dl->AddCircleFilled(ImVec2(fileRect.right() - 12.0f, topCY), 2.6f, th.accent);
    }

    // Top-right actions.
    {
        float rx = W - 14.0f;
        const Rect avatar{rx - 30.0f, topCY - 15.0f, 30.0f, 30.0f};
        ui.panel(avatar, th.panel2, 9.0f, th.line, 1.0f);
        ui.textAligned(avatar, "АК", th.ink2, 10, true, 0.5f, 0.5f);
        rx = avatar.x - 8.0f;

        const std::string agentsLabel = trf("Агенты %d", app.activeTaskCount());
        const float agentsW = 92.0f;
        if (ui.button({rx - agentsW, topCY - 15.0f, agentsW, 30.0f}, agentsLabel.c_str(), ButtonStyle::Agent, Icon::Bot, true, 11, true)) {
            app.modal = ModalKind::Agents;
        }
        rx -= agentsW + 8.0f;
        if (ui.button({rx - 132.0f, topCY - 15.0f, 132.0f, 30.0f}, "GDS → нетлист", ButtonStyle::Default, Icon::Layers, true, 11, true)) {
            app.openGdsAndExtractFromDialog();
        }
        rx -= 132.0f + 8.0f;
        if (ui.button({rx - 122.0f, topCY - 15.0f, 122.0f, 30.0f}, "Маски → GDS", ButtonStyle::Default, Icon::Wand, true, 11, true)) {
            app.modal = ModalKind::Wizard;
        }
        rx -= 122.0f + 8.0f;
        if (ui.button({rx - 112.0f, topCY - 15.0f, 112.0f, 30.0f}, "Настройки", ButtonStyle::Default, Icon::Gear, true, 11, true)) {
            app.modal = ModalKind::Settings;
        }
        rx -= 112.0f + 8.0f;
        if (ui.button({rx - 132.0f, topCY - 15.0f, 132.0f, 30.0f}, "Открыть GDS", ButtonStyle::Default, Icon::Upload, true, 11, true)) {
            openGdsProjectFromDialog(ui);
        }
        rx -= 132.0f + 8.0f;
        const float searchW = 190.0f;
        const Rect search{rx - searchW, topCY - 15.0f, searchW, 30.0f};
        ui.panel(search, th.panel3, 8.0f, th.line, 1.0f);
        ui.icon(Icon::Search, {search.x + 9.0f, topCY - 6.5f, 13.0f, 13.0f}, th.dim, 1.5f);
        textMid(ui, search.x + 28.0f, topCY, "Поиск по цепи", th.dim, 10, false);
        const Rect kbd{search.right() - 48.0f, topCY - 10.0f, 40.0f, 20.0f};
        ui.panel(kbd, th.panel2, 4.0f, th.line, 1.0f);
        ui.textAligned(kbd, "Ctrl K", th.muted, 9, false, 0.5f, 0.5f);
    }

    // Toolbar.
    const float toolCY = topH + toolH * 0.5f;
    ui.dl->AddRectFilled(ImVec2(0, topH), ImVec2(W, workspaceTop), th.toolbar);
    ui.lineH(0, W, workspaceTop, th.line, 1.0f);
    {
        float x = 12.0f;
        if (ui.button({x, toolCY - 15.0f, 30.0f, 30.0f}, "", ButtonStyle::Default, Icon::Reset, true, 11, true)) {
            app.setRunning(false);
            app.resetSim(false);
            app.showToast("Симуляция сброшена к шагу 0");
        }
        x += 36.0f;
        if (ui.button({x, toolCY - 15.0f, 68.0f, 30.0f}, "Шаг", ButtonStyle::Default, Icon::Step, true, 12, true)) {
            app.setRunning(false);
            app.stepSim();
        }
        x += 74.0f;
        if (ui.button({x, toolCY - 15.0f, 84.0f, 30.0f}, app.running ? "Пауза" : "Бег", ButtonStyle::Primary,
                      app.running ? Icon::Pause : Icon::Play, true, 12, true)) {
            app.setRunning(!app.running);
        }
        x += 90.0f;
        if (ui.button({x, toolCY - 15.0f, 72.0f, 30.0f}, "Стоп", ButtonStyle::Danger, Icon::Stop, true, 12, true)) {
            app.setRunning(false);
        }
        x += 78.0f;
        std::string speed = "×" + std::to_string(app.settings.runMultiplier);
        if (ui.button({x, toolCY - 15.0f, 38.0f, 30.0f}, speed.c_str(), ButtonStyle::TopGhost, Icon::None, true, 10, true)) {
            cycleMultiplier(app);
        }
        x += 50.0f;

        // Status pill.
        char stepTxt[32];
        std::snprintf(stepTxt, sizeof(stepTxt), trFmt("Шаг %d"), app.step);
        const char* st1 = stepTxt;
        const char* st2 = app.settled ? "схема устоялась" : "не устоялась";
        char c1[32];
        std::snprintf(c1, sizeof(c1), trFmt("%d изменений"), app.lastChanges);
        char c2[32];
        std::snprintf(c2, sizeof(c2), trFmt("%d конфликтов"), app.conflicts);
        const float statusW = 27.0f + ui.measure(st1, 11, true).x + 16.0f + ui.measure(st2, 11, false).x +
                              16.0f + ui.measure(c1, 10, false).x + 16.0f + ui.measure(c2, 10, false).x + 15.0f;
        const Rect status{x, toolCY - 14.0f, statusW, 28.0f};
        ui.panel(status, th.panel3, 14.0f, th.line, 1.0f);
        float sx = status.x + 12.0f;
        ui.dl->AddCircleFilled(ImVec2(sx, toolCY), 2.8f, th.accent);
        sx += 11.0f;
        textMid(ui, sx, toolCY, st1, th.ink, 11, true);
        sx += ui.measure(st1, 11, true).x + 7.0f;
        ui.lineV(sx, toolCY - 6.0f, toolCY + 6.0f, th.line, 1.0f);
        sx += 8.0f;
        textMid(ui, sx, toolCY, st2, app.settled ? th.successFg : th.danger, 11, false);
        sx += ui.measure(st2, 11, false).x + 7.0f;
        ui.lineV(sx, toolCY - 6.0f, toolCY + 6.0f, th.line, 1.0f);
        sx += 8.0f;
        textMid(ui, sx, toolCY, c1, th.muted, 10, false);
        sx += ui.measure(c1, 10, false).x + 7.0f;
        ui.lineV(sx, toolCY - 6.0f, toolCY + 6.0f, th.line, 1.0f);
        sx += 8.0f;
        textMid(ui, sx, toolCY, c2, th.muted, 10, false);

        float rx = W - 14.0f;
        const char* chips[3] = {"Сетка 5 нм", "Демо-схема", "Движок 2-value"};
        const ImU32 chipBg[3] = {th.panel3, th.chipAmberBg, th.panel3};
        const ImU32 chipFg[3] = {th.muted, th.chipAmberFg, th.muted};
        const ImU32 chipLn[3] = {th.lineSoft, th.chipAmberLine, th.lineSoft};
        for (int i = 0; i < 3; ++i) {
            const float cw = ui.measure(chips[i], 9, true).x + 14.0f;
            ui.chipCentered({rx - cw, toolCY - 11.0f, cw, 22.0f}, chips[i], chipBg[i], chipFg[i], chipLn[i], 9);
            rx -= cw + 7.0f;
        }
    }

    // Workspace background.
    const float centerX = leftW;
    const float centerW = W - leftW - rightW;
    ui.dl->AddRectFilled(ImVec2(0, workspaceTop), ImVec2(leftW, workspaceBottom), th.panel);
    ui.dl->AddRectFilled(ImVec2(W - rightW, workspaceTop), ImVec2(W, workspaceBottom), th.panel);
    ui.dl->AddRectFilled(ImVec2(leftW, workspaceTop), ImVec2(W - rightW, workspaceBottom), th.bg);
    ui.lineV(leftW, workspaceTop, workspaceBottom, th.line, 1.0f);
    ui.lineV(W - rightW, workspaceTop, workspaceBottom, th.line, 1.0f);

    // Left dock.
    {
        const float x0 = 0.0f;
        float y = workspaceTop;
        ui.text(x0 + 12.0f, y + 14.0f, "Слои", th.ink, 12, true);
        textMid(ui, x0 + 12.0f + ui.measure("Слои", 12, true).x + 7.0f, y + 21.0f, std::to_string(kLayers.size()).c_str(), th.dim, 10, false);
        if (ui.iconButton({leftW - 36.0f, y + 10.0f, 24.0f, 24.0f}, Icon::Sliders, th.muted, th.hover)) {
            app.modal = ModalKind::Settings;
        }
        ui.lineH(x0, leftW, y + 42.0f, th.lineSoft, 1.0f);
        y += 42.0f;
        const float layerRowH = clampf((workspaceH - 208.0f - 150.0f) / (float)kLayers.size(), 28.0f, 40.0f);
        const bool showHint = workspaceH > 560.0f;
        const float listH = (float)kLayers.size() * layerRowH + (showHint ? 28.0f : 0.0f);
        drawLayersList(ui, {x0, y, leftW, listH}, 0, layerRowH, 12, true, showHint);
        y += listH;

        // Logic levels header and legend.
        ui.lineH(x0, leftW, y, th.line, 1.0f);
        ui.lineH(x0, leftW, y + 36.0f, th.lineSoft, 1.0f);
        ui.text(x0 + 12.0f, y + 12.0f, "Логические уровни", th.ink, 12, true);
        if (ui.toggle({leftW - 42.0f, y + 10.0f, 30.0f, 16.0f}, app.settings.showLogic, true)) {
            app.settings.showLogic = !app.settings.showLogic;
            app.settingsDirty = true;
        }
        y += 36.0f;
        {
            const float cy = y + 17.0f;
            float vx = x0 + 14.0f;
            for (LogicVal v : {LogicVal::Zero, LogicVal::One, LogicVal::HighZ}) {
                const ImVec2 ps = ui.valuePillSize(v, true, 1.0f);
                ui.valuePill(ImVec2(vx + ps.x * 0.5f, cy), v, true, 1.0f);
                vx += ps.x + 6.0f;
            }
            textRightMid(ui, leftW - 12.0f, cy, "поверх топологии", th.dim, 9, false);
        }
        y += 34.0f;
        ui.lineH(x0, leftW, y, th.line, 1.0f);
        ui.lineH(x0, leftW, y + 36.0f, th.lineSoft, 1.0f);
        ui.text(x0 + 12.0f, y + 12.0f, "Монитор", th.ink, 12, true);
        textMid(ui, x0 + 12.0f + ui.measure("Монитор", 12, true).x + 7.0f, y + 18.0f, monitoredCountText(app).c_str(), th.dim, 10, false);
        if (ui.iconButton({leftW - 36.0f, y + 8.0f, 24.0f, 24.0f}, Icon::Plus, th.muted, th.hover)) {
            addNextMonitor(app);
        }
        y += 36.0f;
        const float addY = workspaceBottom - 40.0f;
        const float avail = std::max(24.0f, addY - y - 4.0f);
        const int count = (int)app.monitoredSignals().size();
        float rowH = 34.0f;
        int maxRows = 1;
        if (count > 0) {
            rowH = clampf(avail / (float)count, 24.0f, 34.0f);
            maxRows = std::max(1, (int)std::floor(avail / rowH + 0.001f));
        }
        drawMonitorList(ui, {x0, y, leftW, avail}, 0, rowH, 12, maxRows, true);
        if (ui.button({10.0f, addY, leftW - 20.0f, 32.0f}, "Добавить из выделения", ButtonStyle::Subtle, Icon::Plus, true, 10, true)) {
            app.addSelectedToMonitor();
        }
    }

    // Center head and canvas.
    {
        const float headH = 44.0f;
        ui.dl->AddRectFilled(ImVec2(centerX, workspaceTop), ImVec2(centerX + centerW, workspaceTop + headH), th.topbar);
        ui.lineH(centerX, centerX + centerW, workspaceTop + headH, th.line, 1.0f);
        float x = centerX + 14.0f;
        const float cy = workspaceTop + headH * 0.5f;
        textMid(ui, x, cy, "SM83", th.muted, 11, false); x += ui.measure("SM83", 11, false).x + 6.0f;
        ui.icon(Icon::ChevronRight, {x, cy - 5.0f, 10.0f, 10.0f}, th.dim, 1.4f); x += 17.0f;
        textMid(ui, x, cy, "Регистровый файл", th.muted, 11, false); x += ui.measure("Регистровый файл", 11, false).x + 6.0f;
        ui.icon(Icon::ChevronRight, {x, cy - 5.0f, 10.0f, 10.0f}, th.dim, 1.4f); x += 17.0f;
        textMid(ui, x, cy, "Reg 1", th.ink, 11, true); x += ui.measure("Reg 1", 11, true).x + 8.0f;
        drawChipLeft(ui, x, cy, "выбор", th.chipBlueBg, th.chipBlueFg, th.chipBlueLine, 9, 21.0f);
        {
            int vc = 0;
            for (bool v : app.layerVisible) if (v) ++vc;
            char buf[64];
            std::snprintf(buf, sizeof(buf), trFmt("Показано %d из 7 слоёв"), vc);
            textRightMid(ui, centerX + centerW - 100.0f, cy, buf, th.dim, 10, false);
        }
        if (ui.button({centerX + centerW - 88.0f, cy - 13.0f, 76.0f, 26.0f}, "Вписать", ButtonStyle::Default, Icon::Target, true, 10, true)) {
            app.zoom[0] = 1.0f; app.panX[0] = 0.0f; app.panY[0] = 0.0f;
        }
        drawCanvasBody(ui, {centerX, workspaceTop + headH, centerW, workspaceH - headH}, 0);
    }

    // Right dock.
    {
        const float dockX = W - rightW;
        float y = workspaceTop;
        const float tabH = 42.0f;
        ui.dl->AddRectFilled(ImVec2(dockX, y), ImVec2(W, y + tabH), th.topbar);
        ui.lineH(dockX, W, y + tabH, th.line, 1.0f);
        const float tabCY = y + tabH * 0.5f;
        ui.text(dockX + 14.0f, tabCY - 9.0f, "Объект", th.ink, 12, true);
        ui.lineH(dockX + 14.0f, dockX + 14.0f + ui.measure("Объект", 12, true).x, y + tabH - 1.0f, th.accent, 2.0f);
        textMid(ui, dockX + 72.0f, tabCY, "Связи", th.muted, 12, false);
        const std::string agentsTab = trf("Агенты %d", app.activeTaskCount());
        textMid(ui, dockX + 126.0f, tabCY, agentsTab.c_str(), th.muted, 12, false);
        if (ui.hit({dockX + 122.0f, y, 90.0f, tabH}, true)) app.modal = ModalKind::Agents;
        y += tabH + 12.0f;

        const float agentH = 90.0f;
        const Rect agentRect{dockX + 14.0f, workspaceBottom - 14.0f - agentH, rightW - 28.0f, agentH};
        const float x = dockX + 14.0f;
        const float contentW = rightW - 28.0f;

        if (app.objectSelected) {
            ui.text(x, y, "ВЫДЕЛЕННЫЙ ЭЛЕМЕНТ", th.dim, 9, true);
            y += 16.0f;
            const char* objectName = App::objectName(LayoutMode::Cockpit);
            ui.text(x, y, objectName, th.ink, 20, true);
            float chipX = x + ui.measure(objectName, 20, true).x + 8.0f;
            const LogicVal gate = app.value("d0");
            const bool open = gate == LogicVal::One;
            drawChipLeft(ui, chipX, y + 14.0f, "n-канал", th.chipBlueBg, th.chipBlueFg, th.chipBlueLine, 9, 21.0f);
            drawChipLeft(ui, chipX, y + 14.0f, open ? "открыт" : "закрыт", open ? th.chipGreenBg : th.chipGrayBg,
                         open ? th.chipGreenFg : th.chipGrayFg, open ? th.chipGreenLine : th.chipGrayLine, 9, 21.0f);
            y += 28.0f;
            textMid(ui, x, y + 6.0f, App::objectRegion(LayoutMode::Cockpit), th.muted, 11, false);
            y += 24.0f;
            ui.valuePill(ImVec2(x + 12.0f, y + 10.0f), gate, false, 1.0f);
            char gateLine[96];
            std::snprintf(gateLine, sizeof(gateLine), trFmt("затвор /D0 = %s, канал %s"), open ? "1" : "0", open ? tr("проводит") : tr("не проводит"));
            textMid(ui, x + 32.0f, y + 10.0f, gateLine, th.muted, 10, false);
            y += 28.0f;
            ui.lineH(x, x + contentW, y, th.lineSoft, 1.0f);
            y += 12.0f;
            ui.text(x, y, "КОНТАКТЫ", th.dim, 9, true);
            textRightMid(ui, x + contentW, y + 5.0f, "2-value", th.dim, 9, false);
            y += 21.0f;
            auto contactRow = [&](const char* role, const char* net, const char* note, LogicVal value) {
                textMid(ui, x, y + 16.0f, role, th.muted, 11, false);
                ui.text(x + 55.0f, y + 6.0f, net, th.ink, 11, true);
                if (note) textMid(ui, x + 55.0f + ui.measure(net, 11, true).x + 5.0f, y + 16.0f, note, th.dim, 9, false);
                const ImVec2 ps = ui.valuePillSize(value, true, 0.92f);
                ui.valuePill(ImVec2(x + contentW - ps.x * 0.5f, y + 16.0f), value, true, 0.92f);
                ui.lineH(x, x + contentW, y + 31.0f, withAlpha(th.lineSoft, 0.7f), 1.0f);
                y += 31.0f;
            };
            contactRow("Затвор", App::objectGate(LayoutMode::Cockpit), "poly", gate);
            contactRow("Исток", "GND", "via → m1", LogicVal::Zero);
            contactRow("Сток", "DB0", "m1 → pad", app.value("db0"));
            y += 10.0f;
            ui.lineH(x, x + contentW, y, th.lineSoft, 1.0f);
            y += 11.0f;
            if (workspaceH >= 640.0f) {
                ui.text(x, y, "ПАРАМЕТРЫ", th.dim, 9, true);
                y += 20.0f;
                const char* keys[4] = {"Тип", "Затвор", "Слои", "Координаты"};
                const char* vals[4] = {"n-канал · p-карман", "poly × diffusion", "GDS 4/0 · GDS 1/0", App::objectCoords(LayoutMode::Cockpit)};
                for (int i = 0; i < 4; ++i) {
                    textMid(ui, x, y + 9.0f, keys[i], th.muted, 10, false);
                    textMid(ui, x + 92.0f, y + 9.0f, vals[i], th.ink2, 10, false);
                    y += 22.0f;
                }
                y += 4.0f;
            }
            const Rect twoVal{x, y, contentW, 46.0f};
            const LogicVal previousGate = app.previous("d0");
            ui.panel(twoVal, th.panel3, 8.0f, th.line, 1.0f);
            ui.text(x + 8.0f, y + 8.0f, "Переход шага", th.ink2, 9, true);
            ui.text(x + 8.0f, y + 23.0f, "было → стало", th.dim, 8, false);
            const ImVec2 p0 = ui.valuePillSize(previousGate, true, 1.0f);
            const ImVec2 p1 = ui.valuePillSize(gate, true, 1.0f);
            ui.valuePill(ImVec2(x + contentW - 48.0f - p1.x * 0.5f, y + 23.0f), gate, true, 1.0f);
            ui.icon(Icon::ArrowRight, {x + contentW - 38.0f, y + 17.0f, 11.0f, 11.0f}, th.muted, 1.3f);
            ui.valuePill(ImVec2(x + contentW - 62.0f - p0.x * 0.5f, y + 23.0f), previousGate, true, 1.0f);
            y += 56.0f;
            const float actionY = y;
            if (ui.button({x, actionY, contentW - 78.0f, 32.0f}, "В монитор", ButtonStyle::Primary, Icon::Plus, true, 11, true)) {
                app.addSelectedToMonitor();
            }
            if (ui.iconButton({x + contentW - 70.0f, actionY, 32.0f, 32.0f}, Icon::Activity, th.muted, th.hover)) {
                app.showToast("Цепь выделенного FET подсвечена");
            }
            if (ui.iconButton({x + contentW - 34.0f, actionY, 32.0f, 32.0f}, Icon::Copy, th.muted, th.hover)) {
                ImGui::SetClipboardText(objectName);
                app.showToast("ID элемента скопирован");
            }
        } else {
            ui.text(x, y, "ВЫДЕЛЕННЫЙ ЭЛЕМЕНТ", th.dim, 9, true);
            y += 24.0f;
            ui.text(x, y, "Ничего не выбрано", th.ink, 16, true);
            y += 28.0f;
            ui.icon(Icon::Info, {x, y, 14.0f, 14.0f}, th.accent, 1.4f);
            ui.paragraph({x + 22.0f, y - 2.0f, contentW - 22.0f, 80.0f},
                         "Кликните по рамке FET на канве, чтобы увидеть контакты, 2-value переход и добавить затвор в монитор.",
                         th.muted, 11, false);
        }

        // Agent card pinned to the bottom.
        ui.panel(agentRect, th.agentBg, 9.0f, th.agentLine, 1.0f);
        ui.dl->AddCircleFilled(ImVec2(agentRect.x + 13.0f, agentRect.y + 17.0f), 3.0f, th.accent);
        textMid(ui, agentRect.x + 22.0f, agentRect.y + 17.0f, "Локальная очередь агентов", th.agentFg, 10, false);
        ui.icon(Icon::ArrowRight, {agentRect.right() - 25.0f, agentRect.y + 10.0f, 12.0f, 12.0f}, th.agentFg, 1.4f);
        const std::string queueTitle = trf("Очередь агентов · %d", app.activeTaskCount());
        ui.text(agentRect.x + 11.0f, agentRect.y + 31.0f, queueTitle.c_str(), th.ink, 11, true);
        const AgentTask* firstWork = nullptr;
        const AgentTask* firstQueue = nullptr;
        for (const auto& task : app.tasks) {
            if (task.status == "work" && !firstWork) firstWork = &task;
            if (task.status == "queue" && !firstQueue) firstQueue = &task;
        }
        const AgentTask* current = firstWork ? firstWork : firstQueue;
        if (current) {
            const char* tagText = current->status == "work" ? "в работе" : "в очереди";
            const ImVec2 tsz = ui.measure(tagText, 8, true);
            const Rect tagRect{agentRect.x + 11.0f, agentRect.y + 51.0f, tsz.x + 12.0f, 18.0f};
            ui.chipCentered(tagRect, tagText, current->status == "work" ? th.chipGreenBg : th.chipAmberBg,
                            current->status == "work" ? th.chipGreenFg : th.chipAmberFg,
                            current->status == "work" ? th.chipGreenLine : th.chipAmberLine, 8);
            ui.dl->PushClipRect(ImVec2(tagRect.right() + 6.0f, agentRect.y + 50.0f), ImVec2(agentRect.right() - 8.0f, agentRect.y + 72.0f), true);
            textMid(ui, tagRect.right() + 6.0f, agentRect.y + 60.0f, current->title.c_str(), th.agentFg, 10, false);
            ui.dl->PopClipRect();
        }
        if (ui.hit(agentRect, true)) app.modal = ModalKind::Agents;
    }

    // Bottom row.
    const float wavesW = W - 530.0f;
    drawWavesPanel(ui, {0.0f, workspaceBottom, wavesW, bottomH}, 0);
    drawStimulusPanel(ui, {wavesW, workspaceBottom, 530.0f, bottomH}, 0);
}

void layoutFlow(UI& ui) {
    App& app = *ui.app;
    const Theme& th = *ui.th;
    const float W = ui.W;
    const float H = ui.H;
    const float topH = 60.0f;
    const float padX = 16.0f;
    const float padTop = 14.0f;
    const float padBottom = 16.0f;
    const float headerH = 80.0f;
    const float gap = 12.0f;
    const float bottomH = 218.0f;
    const float sideW = 400.0f;
    const float mainH = H - topH - padTop - headerH - gap - gap - bottomH - padBottom;
    const float contentX = padX;
    const float contentW = W - padX * 2.0f;
    const float canvasW = contentW - 16.0f - sideW;
    const float headerY = topH + padTop;
    const float mainY = headerY + headerH + gap;
    const float bottomY = mainY + mainH + gap;

    // Top bar.
    ui.dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, topH), th.topbar);
    ui.lineH(0, W, topH, th.line, 1.0f);
    const float topCY = topH * 0.5f;
    {
        const Rect mark{18.0f, topCY - 14.0f, 28.0f, 28.0f};
        ui.panel(mark, th.accent, 9.0f, 0, 0);
        ui.icon(Icon::Cpu, {mark.x + 6.0f, mark.y + 6.0f, 16.0f, 16.0f}, th.accentInk, 1.9f);
        ui.text(mark.right() + 9.0f, topCY - 11.0f, "VisualGDS", th.ink, 17, true);
        if (ui.hit({18.0f, topCY - 19.0f, mark.right() + 9.0f + ui.measure("VisualGDS", 17, true).x - 18.0f, 38.0f}, true)) {
            showProjectChooser(ui);
        }
        float navX = mark.right() + 9.0f + ui.measure("VisualGDS", 17, true).x + 28.0f;
        textMid(ui, navX, topCY, "Топология", th.muted, 11, false);
        navX += ui.measure("Топология", 11, false).x + 18.0f;
        const float masksW = ui.measure("Маски", 11, false).x + 20.0f;
        if (ui.hit({navX, topCY - 17.0f, masksW, 34.0f}, true)) app.modal = ModalKind::Wizard;
        textMid(ui, navX + 10.0f, topCY, "Маски", th.muted, 11, false);
        navX += masksW + 4.0f;
        const float simW = ui.measure("Симуляция", 11, true).x + 24.0f;
        ui.panel({navX, topCY - 17.0f, simW, 34.0f}, th.panel, 9.0f, th.line, 1.0f);
        textMid(ui, navX + 12.0f, topCY, "Симуляция", th.ink, 11, true);
    }
    {
        float rx = W - 18.0f;
        const Rect avatar{rx - 34.0f, topCY - 17.0f, 34.0f, 34.0f};
        ui.panel(avatar, hexColor(0x34465B), 17.0f, th.line, 1.0f);
        ui.textAligned(avatar, "АК", hexColor(0xF5F8FC), 10, true, 0.5f, 0.5f);
        rx = avatar.x - 8.0f;
        if (ui.button({rx - 118.0f, topCY - 17.0f, 118.0f, 34.0f}, "Настройки", ButtonStyle::Default, Icon::Gear, true, 11, true)) {
            app.modal = ModalKind::Settings;
        }
        rx -= 118.0f + 8.0f;
        if (ui.button({rx - 132.0f, topCY - 17.0f, 132.0f, 34.0f}, "GDS → нетлист", ButtonStyle::Default, Icon::Layers, true, 11, true)) {
            app.openGdsAndExtractFromDialog();
        }
        rx -= 132.0f + 8.0f;
        if (ui.button({rx - 116.0f, topCY - 17.0f, 116.0f, 34.0f}, "PNG → GDS", ButtonStyle::Default, Icon::Wand, true, 11, true)) {
            app.modal = ModalKind::Wizard;
        }
        rx -= 116.0f + 8.0f;
        const std::string online = trf("Агенты %d", app.activeTaskCount());
        if (ui.button({rx - 104.0f, topCY - 17.0f, 104.0f, 34.0f}, online.c_str(), ButtonStyle::Agent, Icon::Bot, true, 11, true)) {
            app.modal = ModalKind::Agents;
        }
        rx -= 104.0f + 8.0f;
        if (ui.button({rx - 132.0f, topCY - 17.0f, 132.0f, 34.0f}, "Открыть GDS", ButtonStyle::Default, Icon::Upload, true, 11, true)) {
            openGdsProjectFromDialog(ui);
        }
    }

    // Page header.
    {
        const char* titleKicker = "ПРОЕКТ SM83 · TOPO REV. B16";
        const char* title = "Симуляция SM83";
        const char* subtitle = "sm83.gds · 18 452 полигона · 7 слоёв · демо-схема";
        const ImVec2 kickerSize = ui.measure(titleKicker, 9, true);
        const ImVec2 titleSize = ui.measure(title, 24, true);
        const ImVec2 subtitleSize = ui.measure(subtitle, 10, false);
        const float gap = 2.0f;
        const float textH = kickerSize.y + gap + titleSize.y + gap + subtitleSize.y;
        float textY = headerY + std::max(0.0f, (headerH - textH) * 0.5f);
        ui.text(contentX, textY, titleKicker, th.dim, 9, true);
        textY += kickerSize.y + gap;
        ui.text(contentX, textY, title, th.ink, 24, true);
        textY += titleSize.y + gap;
        ui.text(contentX, textY, subtitle, th.muted, 10, false);

        char stepTxt[32];
        std::snprintf(stepTxt, sizeof(stepTxt), trFmt("Шаг %d"), app.step);
        const char* st1 = stepTxt;
        const char* st2 = app.settled ? "схема устоялась" : "не устоялась";
        char c2[32];
        std::snprintf(c2, sizeof(c2), trFmt("%d конфликтов"), app.conflicts);
        const float statusW = 30.0f + ui.measure(st1, 10, true).x + 14.0f + ui.measure(st2, 10, false).x +
                              14.0f + ui.measure(c2, 10, false).x + 13.0f;
        const float resetW = 34.0f, stepW = 64.0f, runW = 78.0f, stopW = 68.0f, speedW = 36.0f;
        const float controlsW = statusW + 7.0f + resetW + 6.0f + stepW + 6.0f + runW + 6.0f + stopW + 4.0f + speedW;
        float cx = contentX + contentW - controlsW;
        const float cy = headerY + headerH * 0.5f;
        const Rect status{cx, cy - 16.0f, statusW, 32.0f};
        ui.panel(status, th.successBg, 16.0f, th.successLine, 1.0f);
        float sx = status.x + 12.0f;
        ui.dl->AddCircleFilled(ImVec2(sx, cy), 2.8f, th.successFg);
        sx += 11.0f;
        textMid(ui, sx, cy, st1, th.ink, 10, true);
        sx += ui.measure(st1, 10, true).x + 7.0f;
        ui.lineV(sx, cy - 6.0f, cy + 6.0f, th.successLine, 1.0f);
        sx += 7.0f;
        textMid(ui, sx, cy, st2, th.successFg, 10, false);
        sx += ui.measure(st2, 10, false).x + 7.0f;
        ui.lineV(sx, cy - 6.0f, cy + 6.0f, th.successLine, 1.0f);
        sx += 7.0f;
        textMid(ui, sx, cy, c2, th.muted, 10, false);
        cx += statusW + 7.0f;
        if (ui.button({cx, cy - 17.0f, resetW, 34.0f}, "", ButtonStyle::Default, Icon::Reset, true, 11, true)) {
            app.setRunning(false);
            app.resetSim(false);
            app.showToast("Симуляция сброшена к шагу 0");
        }
        cx += resetW + 6.0f;
        if (ui.button({cx, cy - 17.0f, stepW, 34.0f}, "Шаг", ButtonStyle::Default, Icon::Step, true, 11, true)) {
            app.setRunning(false);
            app.stepSim();
        }
        cx += stepW + 6.0f;
        if (ui.button({cx, cy - 17.0f, runW, 34.0f}, app.running ? "Пауза" : "Бег", ButtonStyle::Primary,
                      app.running ? Icon::Pause : Icon::Play, true, 11, true)) {
            app.setRunning(!app.running);
        }
        cx += runW + 6.0f;
        if (ui.button({cx, cy - 17.0f, stopW, 34.0f}, "Стоп", ButtonStyle::Danger, Icon::Stop, true, 11, true)) {
            app.setRunning(false);
        }
        cx += stopW + 4.0f;
        std::string sp = "×" + std::to_string(app.settings.runMultiplier);
        if (ui.button({cx, cy - 15.0f, speedW, 30.0f}, sp.c_str(), ButtonStyle::TopGhost, Icon::None, true, 10, true)) {
            cycleMultiplier(app);
        }
    }

    // Main row — canvas card.
    const Rect canvasCard{contentX, mainY, canvasW, mainH};
    ui.panel(canvasCard, th.panel, th.radiusPanel, th.line, 1.0f);
    {
        const float headH = 46.0f;
        const float headCY = mainY + headH * 0.5f;
        float x = contentX + 16.0f;
        ui.icon(Icon::File, {x, headCY - 7.0f, 14.0f, 14.0f}, th.muted, 1.5f);
        x += 21.0f;
        textMid(ui, x, headCY, "sm83.gds", th.muted, 11, false);
        x += ui.measure("sm83.gds", 11, false).x + 7.0f;
        ui.icon(Icon::ChevronRight, {x, headCY - 5.0f, 10.0f, 10.0f}, th.dim, 1.4f); x += 16.0f;
        textMid(ui, x, headCY, "Блок управления", th.muted, 11, false);
        x += ui.measure("Блок управления", 11, false).x + 7.0f;
        ui.icon(Icon::ChevronRight, {x, headCY - 5.0f, 10.0f, 10.0f}, th.dim, 1.4f); x += 16.0f;
        textMid(ui, x, headCY, "module5", th.ink, 11, true);
        x += ui.measure("module5", 11, true).x + 7.0f;
        drawChipLeft(ui, x, headCY, "выбор", th.chipCoralBg, th.chipCoralFg, th.chipCoralLine, 9, 21.0f);

        float rx = contentX + canvasW - 16.0f;
        const float logicLabelW = ui.measure("Логические уровни", 10, false).x;
        textRightMid(ui, rx - 38.0f, headCY, "Логические уровни", th.muted, 10, false);
        const Rect toggleRect{rx - 34.0f, headCY - 8.0f, 30.0f, 16.0f};
        if (ui.toggle(toggleRect, app.settings.showLogic, true)) {
            app.settings.showLogic = !app.settings.showLogic;
            app.settingsDirty = true;
        }
        char zoomBuf[16];
        std::snprintf(zoomBuf, sizeof(zoomBuf), "%d%%", (int)std::lround(app.zoom[1] * 100.0f));
        const float zw = ui.measure(zoomBuf, 10, true).x + 28.0f;
        const Rect zoomChip{rx - 48.0f - logicLabelW - zw, headCY - 13.0f, zw, 26.0f};
        ui.panel(zoomChip, th.panel3, 7.0f, th.lineSoft, 1.0f);
        ui.textAligned(zoomChip, zoomBuf, th.muted, 10, true, 0.5f, 0.5f);
        ui.lineH(contentX, contentX + canvasW, mainY + headH, th.lineSoft, 1.0f);
        drawCanvasBody(ui, {contentX, mainY + headH, canvasW, mainH - headH}, 1);
    }

    // Right companion card.
    const Rect sideCard{contentX + canvasW + 16.0f, mainY, sideW, mainH};
    ui.panel(sideCard, th.panel, th.radiusPanel, th.line, 1.0f);
    {
        const float sx = sideCard.x + 16.0f;
        const float sw = sideCard.w - 32.0f;
        float y = sideCard.y + 10.0f;
        auto sectionHead = [&](const char* title, const char* countText, bool plus) -> bool {
            ui.text(sx, y + 2.0f, title, th.ink, 12, true);
            const ImVec2 ts = ui.measure(title, 12, true);
            if (countText && *countText) textMid(ui, sx + ts.x + 7.0f, y + 11.0f, countText, th.dim, 9, false);
            bool plusClicked = false;
            if (plus) {
                const Rect pr{sx + sw - 24.0f, y, 24.0f, 24.0f};
                ui.panel(pr, th.panel2, 7.0f, th.lineSoft, 1.0f);
                if (ui.iconButton(pr, Icon::Plus, th.muted, th.hover, true, 0.45f)) plusClicked = true;
            }
            y += 26.0f;
            return plusClicked;
        };

        // Monitor section.
        const int monitorCount = (int)app.monitoredSignals().size();
        const int maxVisible = mainH >= 590.0f ? 6 : 5;
        const float rowH = (monitorCount >= 6) ? 27.0f : 29.0f;
        const int usedRows = monitorCount > 0 ? std::min(monitorCount, maxVisible) : 1;
        const float monitorH = 10.0f + 26.0f + usedRows * rowH + 31.0f + 8.0f;
        if (sectionHead("Монитор", monitoredCountText(app).c_str(), true)) {
            addNextMonitor(app);
        }
        drawMonitorList(ui, {sideCard.x + 4.0f, y, sideCard.w - 8.0f, usedRows * rowH}, 1, rowH, 12, maxVisible, true);
        y += usedRows * rowH + 4.0f;
        if (ui.button({sx, y, sw, 27.0f}, "Добавить из выделения", ButtonStyle::Subtle, Icon::Plus, true, 10, true)) {
            app.addSelectedToMonitor();
        }
        y = sideCard.y + monitorH;
        ui.lineH(sideCard.x, sideCard.right(), y, th.lineSoft, 1.0f);
        y += 10.0f;

        // Selected object section.
        sectionHead("Выбранный объект", "", false);
        {
            const float chW = 46.0f;
            const Rect twoChip{sx + sw - chW - 1.0f, y - 25.0f, chW, 19.0f};
            ui.panel(twoChip, th.chipBlueBg, 5.0f, th.chipBlueLine, 1.0f);
            ui.textAligned(twoChip, "2-value", th.chipBlueFg, 9, true, 0.5f, 0.5f);
        }
        const float cardTop = y;
        const float cardH = 154.0f;
        ui.panel({sx, cardTop, sw, cardH}, th.panel2, 12.0f, th.lineSoft, 1.0f);
        if (app.objectSelected) {
            const float ix = sx + 12.0f;
            float iy = cardTop + 10.0f;
            const char* objectName = App::objectName(LayoutMode::Flow);
            const LogicVal gate = app.value("d0");
            const bool open = gate == LogicVal::One;
            ui.text(ix, iy, objectName, th.ink, 18, true);
            float chipX = ix + ui.measure(objectName, 18, true).x + 8.0f;
            drawChipLeft(ui, chipX, iy + 12.0f, "n-канал", th.chipBlueBg, th.chipBlueFg, th.chipBlueLine, 9, 20.0f, 4.0f);
            drawChipLeft(ui, chipX, iy + 12.0f, open ? "открыт" : "закрыт", open ? th.chipGreenBg : th.chipGrayBg,
                         open ? th.chipGreenFg : th.chipGrayFg, open ? th.chipGreenLine : th.chipGrayLine, 9, 20.0f, 4.0f);
            iy += 23.0f;
            textMid(ui, ix, iy + 7.0f, App::objectRegion(LayoutMode::Flow), th.muted, 10, false);
            iy += 23.0f;
            ui.lineH(ix, sx + sw - 12.0f, iy, th.lineSoft, 1.0f);
            iy += 8.0f;
            const float colW = (sw - 24.0f) / 3.0f;
            const char* roles[3] = {"ЗАТВОР", "ИСТОК", "СТОК"};
            const char* nets[3] = {"/D0", "GND", "DB0"};
            const LogicVal vals[3] = {gate, LogicVal::Zero, app.value("db0")};
            for (int i = 0; i < 3; ++i) {
                const float cxp = ix + i * colW;
                if (i > 0) ui.lineV(cxp - 5.0f, iy, iy + 48.0f, th.lineSoft, 1.0f);
                ui.text(cxp, iy, roles[i], th.dim, 8, true);
                ui.text(cxp, iy + 12.0f, nets[i], th.ink, 11, true);
                const ImVec2 ps = ui.valuePillSize(vals[i], true, 0.90f);
                ui.valuePill(ImVec2(cxp + ps.x * 0.5f, iy + 38.0f), vals[i], true, 0.90f);
            }
            iy += 53.0f;
            ui.lineH(ix, sx + sw - 12.0f, iy - 3.0f, th.lineSoft, 1.0f);
            const LogicVal previousGate = app.previous("d0");
            textMid(ui, ix, iy + 14.0f, "Шаг", th.dim, 9, false);
            const ImVec2 p0 = ui.valuePillSize(previousGate, true, 0.86f);
            ui.valuePill(ImVec2(ix + 26.0f + p0.x * 0.5f, iy + 14.0f), previousGate, true, 0.86f);
            ui.icon(Icon::ArrowRight, {ix + 32.0f + p0.x, iy + 9.0f, 10.0f, 10.0f}, th.dim, 1.2f);
            ui.valuePill(ImVec2(ix + 48.0f + p0.x + p0.x * 0.5f, iy + 14.0f), gate, true, 0.86f);
            if (ui.button({sx + sw - 12.0f - 98.0f, iy + 1.0f, 98.0f, 26.0f}, "В монитор", ButtonStyle::Default, Icon::Plus, true, 10, true)) {
                app.addSelectedToMonitor();
            }
        } else {
            ui.icon(Icon::Info, {sx + 12.0f, cardTop + 18.0f, 14.0f, 14.0f}, th.accent, 1.4f);
            ui.paragraph({sx + 34.0f, cardTop + 16.0f, sw - 46.0f, 120.0f},
                         "Кликните по рамке FET на канве, чтобы увидеть контакты и добавить затвор в монитор.",
                         th.muted, 11, false);
        }
        y = cardTop + cardH + 10.0f;
        ui.lineH(sideCard.x, sideCard.right(), y, th.lineSoft, 1.0f);
        y += 10.0f;

        // Agents section.
        if (y + 104.0f < sideCard.bottom()) {
            if (sectionHead("Агенты", std::to_string(app.activeTaskCount()).c_str(), false)) {
                app.modal = ModalKind::Agents;
            }
            const Rect agentBox{sx, y, sw, std::min(88.0f, sideCard.bottom() - y - 10.0f)};
            ui.panel(agentBox, th.agentBg, 12.0f, th.agentLine, 1.0f);
            ui.dl->AddCircleFilled(ImVec2(agentBox.x + 12.0f, agentBox.y + 15.0f), 2.8f, th.accent);
            textMid(ui, agentBox.x + 21.0f, agentBox.y + 15.0f, "Локальная очередь", th.agentFg, 10, false);
            textRightMid(ui, agentBox.right() - 11.0f, agentBox.y + 15.0f, "data/agent_queue.txt", th.chipGreenFg, 8, true);
            const AgentTask* task = nullptr;
            for (const auto& t : app.tasks) if (t.status == "work") { task = &t; break; }
            if (!task) for (const auto& t : app.tasks) if (t.status == "queue") { task = &t; break; }
            if (task) {
                const Rect tag{agentBox.x + 10.0f, agentBox.y + 31.0f, 55.0f, 20.0f};
                ui.chipCentered(tag, task->status == "work" ? "в работе" : "в очереди",
                                task->status == "work" ? th.chipGreenBg : th.chipAmberBg,
                                task->status == "work" ? th.chipGreenFg : th.chipAmberFg,
                                task->status == "work" ? th.chipGreenLine : th.chipAmberLine, 8);
                ui.dl->PushClipRect(ImVec2(tag.right() + 6.0f, agentBox.y + 30.0f), ImVec2(agentBox.right() - 10.0f, agentBox.y + 52.0f), true);
                textMid(ui, tag.right() + 6.0f, agentBox.y + 41.0f, task->title.c_str(), th.agentFg, 10, false);
                ui.dl->PopClipRect();
            }
            if (agentBox.h > 68.0f) {
                const AgentTask* queued = nullptr;
                for (const auto& t : app.tasks) if (t.status == "queue") { queued = &t; break; }
                std::string line = "Очередь: ";
                line += queued ? queued->title.substr(0, 26) : "нет задач";
                ui.text(agentBox.x + 10.0f, agentBox.y + 58.0f, line.c_str(), th.agentFg, 9, false);
            }
            if (ui.hit(agentBox, true)) app.modal = ModalKind::Agents;
        }
    }

    // Bottom row.
    const float stimW = 436.0f;
    const float wavesW = contentW - 16.0f - stimW;
    drawWavesPanel(ui, {contentX, bottomY, wavesW, bottomH}, 1);
    drawStimulusPanel(ui, {contentX + wavesW + 16.0f, bottomY, stimW, bottomH}, 1);
}

void layoutStudio(UI& ui) {
    App& app = *ui.app;
    const Theme& th = *ui.th;
    const float W = ui.W;
    const float H = ui.H;
    const float railW = 58.0f;
    const float topH = 64.0f;
    const float pad = 16.0f;
    const float gap = 14.0f;
    const float topRowH = 300.0f;
    const float stimW = 364.0f;
    const float dockW = 328.0f;
    const float stageX = railW + pad;
    const float stageY = topH + pad;
    const float stageW = W - railW - pad * 2.0f;
    const float stageH = H - topH - pad * 2.0f;
    const float wavesW = stageW - gap - stimW;
    const float canvasW = stageW - gap - dockW;
    const float bottomY = stageY + topRowH + gap;
    const float bottomH = stageH - topRowH - gap;
    const ImU32 railBg = hexColor(0x06101D);

    // Left rail.
    ui.dl->AddRectFilled(ImVec2(0, 0), ImVec2(railW, H), railBg);
    ui.lineV(railW, 0, H, th.line, 1.0f);
    {
        const Rect mark{13.0f, 16.0f, 31.0f, 31.0f};
        ui.panel(mark, th.accent, 10.0f, 0, 0);
        ui.icon(Icon::Cpu, {mark.x + 6.0f, mark.y + 6.0f, 18.0f, 18.0f}, th.accentInk, 1.9f);
        if (ui.hit(mark, true)) {
            showProjectChooser(ui);
        }
        const Icon icons[5] = {Icon::Grid, Icon::Wand, Icon::Activity, Icon::Bot, Icon::Sliders};
        float y = 78.0f;
        for (int i = 0; i < 5; ++i) {
            const Rect item{10.0f, y, 38.0f, 38.0f};
            const bool active = i == 2;
            const bool hovered = item.contains(ImGui::GetIO().MousePos) && !ui.blockInput;
            if (active) {
                ui.panel(item, th.accentSoft, 11.0f, th.accentLine, 1.0f);
                ui.dl->AddRectFilled(ImVec2(0, y + 9.0f), ImVec2(3.0f, y + 29.0f), th.accent, 1.5f);
            } else if (hovered) {
                ui.panel(item, th.panel2, 11.0f, 0, 0);
            }
            ui.icon(icons[i], {item.center().x - 9.0f, item.center().y - 9.0f, 18.0f, 18.0f}, active ? th.accent : th.muted, 1.6f);
            if (i == 3) {
                char b[8];
                std::snprintf(b, sizeof(b), "%d", app.activeTaskCount());
                const float bw = std::max(15.0f, ui.measure(b, 8, true).x + 8.0f);
                ui.chipCentered({item.right() - bw + 2.0f, item.y + 1.0f, bw, 15.0f}, b, th.chipBlueBg, th.chipBlueFg, th.chipBlueLine, 8);
            }
            if (ui.hit(item, true)) {
                if (i == 1) app.modal = ModalKind::Wizard;
                else if (i == 3 || i == 4) app.modal = ModalKind::Agents;
                else if (i == 0) app.showToast("Режим топологии: просмотр без симуляции");
            }
            y += 45.0f;
        }
        const float by = H - 112.0f;
        if (ui.iconButton({10.0f, by, 38.0f, 38.0f}, Icon::Gear, th.muted, th.hover)) app.modal = ModalKind::Settings;
        ui.icon(Icon::Info, {22.0f, by + 49.0f, 15.0f, 15.0f}, th.dim, 1.5f);
        const Rect avatar{14.0f, H - 42.0f, 30.0f, 30.0f};
        ui.panel(avatar, th.panel2, 9.0f, th.line, 1.0f);
        ui.textAligned(avatar, "АК", th.ink2, 10, true, 0.5f, 0.5f);
    }

    // Top bar.
    const float topCY = topH * 0.5f;
    ui.dl->AddRectFilled(ImVec2(railW, 0), ImVec2(W, topH), th.topbar);
    ui.lineH(railW, W, topH, th.line, 1.0f);
    {
        const float x = railW + 16.0f;
        textMid(ui, x, topCY - 10.0f, "SM83", th.ink, 15, true);
        textMid(ui, x + ui.measure("SM83", 15, true).x + 5.0f, topCY - 10.0f, "· Topo rev. B16", th.muted, 10, false);
        ui.icon(Icon::File, {x, topCY + 6.0f, 11.0f, 11.0f}, th.chipBlueFg, 1.4f);
        textMid(ui, x + 16.0f, topCY + 12.0f, "sm83.gds · 18 452 полигона · 7 слоёв · демо-схема", th.dim, 9, false);
    }
    {
        float rx = W - 16.0f;
        const Rect avatar{rx - 32.0f, topCY - 16.0f, 32.0f, 32.0f};
        ui.panel(avatar, th.panel2, 10.0f, th.line, 1.0f);
        ui.textAligned(avatar, "АК", th.ink2, 10, true, 0.5f, 0.5f);
        rx = avatar.x - 8.0f;
        if (ui.button({rx - 108.0f, topCY - 16.0f, 108.0f, 32.0f}, "Настройки", ButtonStyle::Default, Icon::Gear, true, 11, true)) {
            app.modal = ModalKind::Settings;
        }
        rx -= 108.0f + 8.0f;
        const std::string agents = trf("Агенты %d", app.activeTaskCount());
        if (ui.button({rx - 92.0f, topCY - 16.0f, 92.0f, 32.0f}, agents.c_str(), ButtonStyle::Agent, Icon::Bot, true, 10, true)) {
            app.modal = ModalKind::Agents;
        }
        rx -= 92.0f + 10.0f;
        if (ui.button({rx - 132.0f, topCY - 16.0f, 132.0f, 32.0f}, "GDS → нетлист", ButtonStyle::Default, Icon::Layers, true, 10, true)) {
            app.openGdsAndExtractFromDialog();
        }
        rx -= 132.0f + 8.0f;
        if (ui.button({rx - 132.0f, topCY - 16.0f, 132.0f, 32.0f}, "Открыть GDS", ButtonStyle::Default, Icon::Upload, true, 10, true)) {
            openGdsProjectFromDialog(ui);
        }
        rx -= 132.0f + 8.0f;
        char stepBuf[16];
        std::snprintf(stepBuf, sizeof(stepBuf), "%d", app.step);
        const float numW = ui.measure(stepBuf, 24, true).x;
        const float counterW = 38.0f + numW;
        const Rect counter{rx - counterW, topCY - 19.0f, counterW, 38.0f};
        textMid(ui, counter.x, topCY + 1.0f, "ШАГ", th.dim, 8, true);
        ui.text(counter.x + 36.0f, topCY - 15.0f, stepBuf, th.ink, 24, true);
    }
    {
        float x = railW + 300.0f;
        const float cy = topCY;
        if (ui.button({x, cy - 16.0f, 32.0f, 32.0f}, "", ButtonStyle::Default, Icon::Reset, true, 11, true)) {
            app.setRunning(false);
            app.resetSim(false);
            app.showToast("Симуляция сброшена к шагу 0");
        }
        x += 38.0f;
        if (ui.button({x, cy - 16.0f, 68.0f, 32.0f}, "Шаг", ButtonStyle::Default, Icon::Step, true, 11, true)) {
            app.setRunning(false);
            app.stepSim();
        }
        x += 74.0f;
        if (ui.button({x, cy - 16.0f, 86.0f, 32.0f}, app.running ? "Пауза" : "Бег", ButtonStyle::Primary,
                      app.running ? Icon::Pause : Icon::Play, true, 11, true)) {
            app.setRunning(!app.running);
        }
        x += 92.0f;
        if (ui.button({x, cy - 16.0f, 72.0f, 32.0f}, "Стоп", ButtonStyle::Danger, Icon::Stop, true, 11, true)) {
            app.setRunning(false);
        }
        x += 78.0f;
        std::string speed = "×" + std::to_string(app.settings.runMultiplier);
        if (ui.button({x, cy - 14.0f, 36.0f, 28.0f}, speed.c_str(), ButtonStyle::TopGhost, Icon::None, true, 10, true)) {
            cycleMultiplier(app);
        }
        x += 44.0f;
        ui.lineV(x, cy - 13.0f, cy + 13.0f, th.line, 1.0f);
        x += 10.0f;
        const char* st = app.settled ? "схема устоялась" : "не устоялась";
        const float sw = 28.0f + ui.measure(st, 10, false).x + 14.0f;
        const Rect settled{x, cy - 14.0f, sw, 28.0f};
        ui.panel(settled, th.successBg, 14.0f, th.successLine, 1.0f);
        ui.dl->AddCircleFilled(ImVec2(settled.x + 12.0f, cy), 2.8f, th.successFg);
        textMid(ui, settled.x + 21.0f, cy, st, th.successFg, 10, false);
    }

    // Top row cards.
    drawWavesPanel(ui, {stageX, stageY, wavesW, topRowH}, 2);
    drawStimulusPanel(ui, {stageX + wavesW + gap, stageY, stimW, topRowH}, 2);

    // Canvas card.
    ui.panel({stageX, bottomY, canvasW, bottomH}, th.panel, th.radiusPanel, th.line, 1.0f);
    {
        const float headH = 44.0f;
        const float cy = bottomY + headH * 0.5f;
        float x = stageX + 14.0f;
        ui.text(x, cy - 9.0f, "Топология", th.ink, 13, true);
        x += ui.measure("Топология", 13, true).x + 10.0f;
        ui.lineV(x, cy - 8.0f, cy + 8.0f, th.line, 1.0f);
        x += 10.0f;
        textMid(ui, x, cy, "SM83", th.muted, 11, false); x += ui.measure("SM83", 11, false).x + 6.0f;
        ui.icon(Icon::ChevronRight, {x, cy - 5.0f, 10.0f, 10.0f}, th.dim, 1.4f); x += 16.0f;
        textMid(ui, x, cy, "Блок управления", th.muted, 11, false); x += ui.measure("Блок управления", 11, false).x + 6.0f;
        ui.icon(Icon::ChevronRight, {x, cy - 5.0f, 10.0f, 10.0f}, th.dim, 1.4f); x += 16.0f;
        textMid(ui, x, cy, "module5", th.ink, 11, true); x += ui.measure("module5", 11, true).x + 8.0f;
        drawChipLeft(ui, x, cy, "выбор", th.chipBlueBg, th.chipBlueFg, th.chipBlueLine, 9, 21.0f);
        const float rx = stageX + canvasW - 14.0f;
        textRightMid(ui, rx - 42.0f, cy, "Лог. уровни", th.muted, 10, false);
        if (ui.toggle({rx - 45.0f, cy - 8.0f, 30.0f, 16.0f}, app.settings.showLogic, true)) {
            app.settings.showLogic = !app.settings.showLogic;
            app.settingsDirty = true;
        }
        ui.lineH(stageX, stageX + canvasW, bottomY + headH, th.lineSoft, 1.0f);
        drawCanvasBody(ui, {stageX, bottomY + headH, canvasW, bottomH - headH}, 2);
    }

    // Inspector dock.
    const Rect dockCard{stageX + canvasW + gap, bottomY, dockW, bottomH};
    ui.panel(dockCard, th.panel, th.radiusPanel, th.line, 1.0f);
    {
        const bool compact = bottomH < 560.0f;
        const float layerRowH = compact ? 22.0f : 25.0f;
        const float monRowH = compact ? 22.0f : 24.0f;
        const float padS = 8.0f;
        float y = bottomY + padS;
        const float tx = dockCard.x + 12.0f;

        ui.text(tx, y + 4.0f, "Слои", th.ink, 12, true);
        int visibleLayers = 0;
        for (bool v : app.layerVisible) if (v) ++visibleLayers;
        char cnt[16];
        std::snprintf(cnt, sizeof(cnt), "%d / %d", visibleLayers, (int)kLayers.size());
        textMid(ui, tx + ui.measure("Слои", 12, true).x + 7.0f, y + 11.0f, cnt, th.dim, 9, false);
        ui.icon(Icon::Eye, {dockCard.right() - 28.0f, y + 4.0f, 14.0f, 14.0f}, th.muted, 1.5f);
        y += 26.0f;
        drawLayersList(ui, {dockCard.x, y, dockCard.w, (float)kLayers.size() * layerRowH}, 2, layerRowH, 11, true, false);
        y += (float)kLayers.size() * layerRowH + 4.0f;
        ui.lineH(dockCard.x, dockCard.right(), y, th.lineSoft, 1.0f);
        y += padS;

        ui.text(tx, y + 4.0f, "Монитор", th.ink, 12, true);
        textMid(ui, tx + ui.measure("Монитор", 12, true).x + 7.0f, y + 11.0f, monitoredCountText(app).c_str(), th.dim, 9, false);
        const Rect plusRect{dockCard.right() - 33.0f, y, 24.0f, 24.0f};
        ui.panel(plusRect, th.panel2, 7.0f, th.lineSoft, 1.0f);
        if (ui.iconButton(plusRect, Icon::Plus, th.muted, th.hover)) addNextMonitor(app);
        y += 26.0f;
        const int monCount = (int)app.monitoredSignals().size();
        const int maxMonRows = compact ? 4 : 5;
        const int usedMonRows = monCount > 0 ? std::min(monCount, maxMonRows) : 1;
        drawMonitorList(ui, {dockCard.x, y, dockCard.w, usedMonRows * monRowH}, 2, monRowH, 11, maxMonRows, true);
        y += usedMonRows * monRowH + 3.0f;
        ui.lineH(dockCard.x, dockCard.right(), y, th.lineSoft, 1.0f);
        y += padS;

        ui.text(tx, y + 4.0f, "Агенты", th.ink, 12, true);
        textMid(ui, tx + ui.measure("Агенты", 12, true).x + 7.0f, y + 11.0f, std::to_string(app.activeTaskCount()).c_str(), th.dim, 9, false);
        const Rect agentPlus{dockCard.right() - 33.0f, y, 24.0f, 24.0f};
        ui.panel(agentPlus, th.panel2, 7.0f, th.lineSoft, 1.0f);
        if (ui.iconButton(agentPlus, Icon::Plus, th.muted, th.hover)) app.modal = ModalKind::Agents;
        y += 26.0f;
        ui.dl->AddCircleFilled(ImVec2(tx + 3.0f, y + 7.0f), 2.6f, th.successFg);
        textMid(ui, tx + 12.0f, y + 7.0f, "локальная очередь", th.muted, 9, false);
        textRightMid(ui, dockCard.right() - 12.0f, y + 7.0f, "data/agent_queue.txt", th.chipBlueFg, 8, true);
        y += 18.0f;
        const int agentRows = compact ? 1 : 2;
        int drawn = 0;
        for (const auto& task : app.tasks) {
            if (task.status == "done") continue;
            if (drawn >= agentRows) break;
            const bool work = task.status == "work";
            const char* label = work ? "в работе" : "в очереди";
            const float tagW = ui.measure(label, 8, true).x + 12.0f;
            const Rect tag{tx, y + 2.0f, tagW, 18.0f};
            ui.chipCentered(tag, label, work ? th.chipGreenBg : th.chipAmberBg,
                            work ? th.chipGreenFg : th.chipAmberFg, work ? th.chipGreenLine : th.chipAmberLine, 8);
            ui.dl->PushClipRect(ImVec2(tag.right() + 6.0f, y), ImVec2(dockCard.right() - 12.0f, y + 22.0f), true);
            textMid(ui, tag.right() + 6.0f, y + 11.0f, task.title.c_str(), th.ink2, 10, false);
            ui.dl->PopClipRect();
            ui.lineH(tx, dockCard.right() - 12.0f, y + 23.0f, withAlpha(th.lineSoft, 0.7f), 1.0f);
            y += 26.0f;
            ++drawn;
        }
        if (y + 28.0f < bottomY + bottomH - (compact ? 0.0f : 30.0f)) {
            if (ui.button({tx, y + 2.0f, dockCard.w - 24.0f, 26.0f}, "Заметка агенту", ButtonStyle::Ghost, Icon::Plus, true, 9, true)) {
                app.modal = ModalKind::Agents;
            }
        }
        if (compact) {
            // No footer in compact mode; keep the API hint in the agent section title area.
        } else {
            const float footY = bottomY + bottomH - 30.0f;
            ui.lineH(dockCard.x, dockCard.right(), footY, th.lineSoft, 1.0f);
            ui.icon(Icon::CheckCircle, {tx, footY + 8.0f, 12.0f, 12.0f}, th.successFg, 1.4f);
            textMid(ui, tx + 18.0f, footY + 14.0f, "data/agent_queue.txt", th.muted, 9, false);
            textRightMid(ui, dockCard.right() - 12.0f, footY + 14.0f, "очередь сохранена", th.dim, 8, false);
        }
    }
}
