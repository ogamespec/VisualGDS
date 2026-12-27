#include "ui_core.h"

#include "gds.h"
#include "gds_reader.h"
#include "i18n.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace {

float clampf(float v, float lo, float hi) { return std::max(lo, std::min(hi, v)); }

void scrim(UI& ui) {
    ui.dl->AddRectFilled(ImVec2(0, 0), ImVec2(ui.W, ui.H), ui.th->scrim);
}

Rect centeredRect(UI& ui, float width, float height) {
    return {(ui.W - width) * 0.5f, (ui.H - height) * 0.5f, width, height};
}

void textMid(UI& ui, float x, float centerY, const char* text, ImU32 color, int size, bool semi = false) {
    const ImVec2 ts = ui.measure(text, size, semi);
    ui.text(x, centerY - ts.y * 0.5f, text, color, size, semi);
}

void textRightMid(UI& ui, float rightX, float centerY, const char* text, ImU32 color, int size, bool semi = false) {
    const ImVec2 ts = ui.measure(text, size, semi);
    ui.text(rightX - ts.x, centerY - ts.y * 0.5f, text, color, size, semi);
}

void drawCover(UI& ui, SDL_Texture* texture, Rect r, ImU32 tint = IM_COL32(255, 255, 255, 255)) {
    if (!texture) {
        ui.panel(r, ui.th->panel3, 6.0f, 0, 0);
        ui.icon(Icon::Cpu, {r.x + r.w * 0.5f - 16.0f, r.y + r.h * 0.5f - 16.0f, 32.0f, 32.0f}, ui.th->dim, 1.5f);
        return;
    }
    float tw = 1.0f, th = 1.0f;
    SDL_GetTextureSize(texture, &tw, &th);
    if (tw <= 0.0f || th <= 0.0f) return;
    const float imageAspect = tw / th;
    const float targetAspect = r.w / r.h;
    ImVec2 uv0(0.0f, 0.0f), uv1(1.0f, 1.0f);
    if (imageAspect > targetAspect) {
        const float visible = targetAspect / imageAspect;
        uv0.x = (1.0f - visible) * 0.5f;
        uv1.x = uv0.x + visible;
    } else {
        const float visible = imageAspect / targetAspect;
        uv0.y = (1.0f - visible) * 0.5f;
        uv1.y = uv0.y + visible;
    }
    ui.dl->AddImage((ImTextureID)(intptr_t)texture, r.min(), r.max(), uv0, uv1, tint);
}

void drawChipInRow(UI& ui, float& x, float cy, const char* text, ImU32 bg, ImU32 fg, ImU32 border, int font = 9, float height = 20.0f, float gap = 5.0f) {
    const ImVec2 ts = ui.measure(text, font, true);
    const Rect r{x, cy - height * 0.5f, ts.x + 14.0f, height};
    ui.chipCentered(r, text, bg, fg, border, font);
    x += r.w + gap;
}

bool toggleRow(UI& ui, Rect row, const char* title, const char* desc, bool& value, bool enabled = true) {
    const ImVec2 titleSize = ui.measure(title, 11, true);
    const ImVec2 descSize = (desc && *desc) ? ui.measure(desc, 9, false) : ImVec2(0.0f, 0.0f);
    const float gap = 1.0f;
    const float total = titleSize.y + ((desc && *desc) ? gap + descSize.y : 0.0f);
    const float top = row.y + std::max(2.0f, (row.h - total) * 0.5f);
    ui.text(row.x, top, title, ui.th->ink, 11, true);
    if (desc && *desc) ui.text(row.x, top + titleSize.y + gap, desc, ui.th->muted, 9, false);
    const Rect toggleRect{row.right() - 34.0f, row.y + (row.h - 18.0f) * 0.5f, 30.0f, 18.0f};
    if (ui.toggle(toggleRect, value, enabled)) {
        value = !value;
        return true;
    }
    return false;
}

void closeModal(UI& ui) {
    ui.app->modal = ModalKind::None;
    ui.app->saveSettings();
}

float drawModalHeader(UI& ui, Rect modal, const char* kicker, const char* title, const char* subtitle, Icon iconValue,
                      const char* rightChip = nullptr) {
    const float headerH = 78.0f;
    const float textX = modal.x + 24.0f + 36.0f + 13.0f;
    ui.dl->AddRectFilled(ImVec2(modal.x + 1.0f, modal.y + 1.0f), ImVec2(modal.right() - 1.0f, modal.y + headerH),
                         ui.th->panel2, 17.0f, ImDrawFlags_RoundCornersTop);
    // Round top corners are handled by the modal frame; draw the header below it.
    const Rect mark{modal.x + 24.0f, modal.y + 21.0f, 36.0f, 36.0f};
    ui.panel(mark, ui.th->accent, 11.0f, 0, 0);
    ui.icon(iconValue, {mark.x + 8.0f, mark.y + 8.0f, 20.0f, 20.0f}, ui.th->accentInk, 1.8f);
    const ImVec2 kickerSize = ui.measure(kicker, 9, true);
    const ImVec2 titleSize = ui.measure(title, 20, true);
    const ImVec2 subtitleSize = ui.measure(subtitle, 10, false);
    const float gap = 1.0f;
    const float textH = kickerSize.y + gap + titleSize.y + gap + subtitleSize.y;
    const float chipWidth = rightChip ? (ui.measure(rightChip, 9, true).x + 16.0f) : 0.0f;
    const float textRight = modal.right() - 24.0f - 32.0f - 12.0f - (rightChip ? chipWidth + 12.0f : 0.0f);
    ui.dl->PushClipRect(ImVec2(textX, modal.y + 4.0f), ImVec2(textRight, modal.y + headerH - 4.0f), true);
    float textY = modal.y + std::max(4.0f, (headerH - textH) * 0.5f);
    ui.text(textX, textY, kicker, ui.th->dim, 9, true);
    textY += kickerSize.y + gap;
    ui.text(textX, textY, title, ui.th->ink, 20, true);
    textY += titleSize.y + gap;
    ui.text(textX, textY, subtitle, ui.th->muted, 10, false);
    ui.dl->PopClipRect();
    if (rightChip) {
        const float cw = ui.measure(rightChip, 9, true).x + 16.0f;
        const Rect chip{modal.right() - 24.0f - 32.0f - 12.0f - cw, modal.y + 30.0f, cw, 21.0f};
        ui.panel(chip, ui.th->agentBg, 6.0f, ui.th->agentLine, 1.0f);
        ui.dl->AddCircleFilled(ImVec2(chip.x + 8.0f, chip.center().y), 2.4f, ui.th->accent);
        ui.text(chip.x + 14.0f, chip.center().y - 6.0f, rightChip, ui.th->agentFg, 9, true);
    }
    const Rect close{modal.right() - 24.0f - 32.0f, modal.y + 23.0f, 32.0f, 32.0f};
    if (ui.button(close, "", ButtonStyle::Default, Icon::X, true, 11, true)) {
        closeModal(ui);
    }
    ui.lineH(modal.x, modal.right(), modal.y + headerH, ui.th->lineSoft, 1.0f);
    return headerH;
}

void drawStepper(UI& ui, float rightX, float centerY, int activeStep, bool allDone) {
    const char* labels[4] = {"Файлы", "Слои и уровни", "Проверка", "Готово"};
    const ImVec2 labelSize[4] = {
        ui.measure(labels[0], 10, false), ui.measure(labels[1], 10, true),
        ui.measure(labels[2], 10, false), ui.measure(labels[3], 10, false)};
    const float circle = 21.0f;
    const float stepGap = 22.0f;
    float total = 0.0f;
    for (int i = 0; i < 4; ++i) total += circle + 6.0f + labelSize[i].x + (i < 3 ? stepGap : 0.0f);
    float x = rightX - total;
    for (int i = 0; i < 4; ++i) {
        const bool done = i < activeStep || allDone;
        const bool active = i == activeStep && !allDone;
        const Rect c{x, centerY - circle * 0.5f, circle, circle};
        ui.panel(c, done || active ? ui.th->accent : ui.th->panel, circle * 0.5f,
                 done || active ? ui.th->accent : ui.th->line, 1.0f);
        if (done) ui.icon(Icon::Check, {c.x + 6.0f, c.y + 6.0f, 9.0f, 9.0f}, ui.th->accentInk, 1.8f);
        else ui.textAligned(c, std::to_string(i + 1).c_str(), active ? ui.th->accentInk : ui.th->muted, 9, true, 0.5f, 0.5f);
        const ImU32 color = (done || active) ? ui.th->ink : ui.th->dim;
        textMid(ui, x + circle + 6.0f, centerY, labels[i], color, 10, active);
        x += circle + 6.0f + labelSize[i].x;
        if (i < 3) {
            ui.lineH(x + 7.0f, x + stepGap - 7.0f, centerY, ui.th->line, 1.0f);
            x += stepGap;
        }
    }
}

} // namespace

// -----------------------------------------------------------------------------
// Settings
// -----------------------------------------------------------------------------

static int gSettingsTab = 0;

static void drawSettingsModal(UI& ui) {
    App& app = *ui.app;
    const Theme& th = *ui.th;
    const float mw = std::min(ui.W - 80.0f, 1120.0f);
    const float mh = std::min(ui.H - 70.0f, 700.0f);
    const Rect modal = centeredRect(ui, mw, mh);
    scrim(ui);
    ui.panel(modal, th.panel, 18.0f, th.line, 1.0f);
    ui.dl->PushClipRect(modal.min(), modal.max(), true);
    const float headerH = drawModalHeader(ui, modal, "VISUALGDS · НАСТРОЙКИ", "Настройки",
                                          "Схема интерфейса, отображение и параметры симулятора", Icon::Gear);

    // Tabs.
    const char* tabs[3] = {"Интерфейс", "Симулятор", "Агенты"};
    const float tabsY = modal.y + headerH;
    const float tabsH = 43.0f;
    ui.lineH(modal.x, modal.right(), tabsY + tabsH, th.lineSoft, 1.0f);
    float tabX = modal.x + 24.0f;
    for (int i = 0; i < 3; ++i) {
        const ImVec2 ts = ui.measure(tabs[i], 12, true);
        const Rect tab{tabX, tabsY + 8.0f, ts.x + 22.0f, 28.0f};
        if (gSettingsTab == i) {
            ui.panel(tab, th.panel3, 8.0f, th.lineSoft, 1.0f);
            ui.lineH(tab.x + 8.0f, tab.right() - 8.0f, tabsY + tabsH - 1.0f, th.accent, 2.0f);
        }
        textMid(ui, tab.x + 11.0f, tab.center().y, tabs[i], gSettingsTab == i ? th.ink : th.muted, 12, true);
        if (ui.hit(tab, true)) gSettingsTab = i;
        tabX += tab.w + 6.0f;
    }

    const float footerH = 58.0f;
    const float bodyX = modal.x + 24.0f;
    const float bodyY = tabsY + tabsH + 18.0f;
    const float bodyW = modal.w - 48.0f;
    const float bodyBottom = modal.bottom() - footerH - 14.0f;

    if (gSettingsTab == 0) {
        ui.text(bodyX, bodyY, "Схема интерфейса", th.ink, 13, true);
        ui.text(bodyX + ui.measure("Схема интерфейса", 13, true).x + 10.0f, bodyY + 3.0f,
                "одни и те же данные — три разных приоритета компоновки", th.muted, 10, false);
        const float gap = 14.0f;
        const float cardW = (bodyW - gap * 2.0f) / 3.0f;
        const float cardH = 224.0f;
        const float cardsY = bodyY + 28.0f;
        const char* names[3] = {"Пульт инженера", "Поток", "Студия сигналов"};
        const char* subs[3] = {"Cockpit · тёмная, плотная", "Flow · светлая, читаемая", "Signal Studio · таймлайн-первый"};
        for (int i = 0; i < 3; ++i) {
            const Rect card{bodyX + i * (cardW + gap), cardsY, cardW, cardH};
            bool hovered = false;
            const bool clicked = ui.hit(card, true, &hovered);
            const bool selected = (int)app.layout == i;
            const ImU32 border = selected ? th.accent : (hovered ? mixColor(th.line, th.accent, 0.45f) : th.line);
            ui.panel(card, selected ? th.accentSoft : th.panel2, 14.0f, border, selected ? 2.0f : 1.0f);
            const Rect preview{card.x + 6.0f, card.y + 6.0f, card.w - 12.0f, 152.0f};
            drawCover(ui, ui.res->previewTexture(i), preview, IM_COL32(255, 255, 255, 255));
            ui.panel(preview, 0, 9.0f, withAlpha(th.line, 0.7f), 1.0f);
            ui.text(card.x + 13.0f, card.y + cardH - 53.0f, names[i], th.ink, 13, true);
            ui.text(card.x + 13.0f, card.y + cardH - 32.0f, subs[i], th.muted, 9, false);
            if (selected) {
                const Rect badge{card.right() - 32.0f, card.y + 14.0f, 22.0f, 22.0f};
                ui.dl->AddCircleFilled(ImVec2(badge.center().x, badge.center().y), 11.0f, th.accent);
                ui.icon(Icon::Check, {badge.x + 5.0f, badge.y + 5.0f, 12.0f, 12.0f}, th.accentInk, 2.0f);
            }
            const char* number = i == 0 ? "01" : i == 1 ? "02" : "03";
            const ImVec2 ns = ui.measure(number, 9, true);
            const Rect numberBadge{card.x + 14.0f, card.y + 14.0f, ns.x + 16.0f, 22.0f};
            ui.panel(numberBadge, withAlpha(th.panel, 0.85f), 6.0f, th.line, 1.0f);
            ui.textAligned(numberBadge, number, th.ink, 9, true, 0.5f, 0.5f);
            if (clicked) {
                app.layout = (LayoutMode)i;
                app.settings.layout = i;
                app.settingsDirty = true;
                ui.res->loadScene(i);
            }
        }

        const float displayY = cardsY + cardH + 22.0f;
        ui.text(bodyX, displayY, "Отображение", th.ink, 13, true);
        const float colW = 500.0f;
        const float rowH = 42.0f;
        float y = displayY + 26.0f;
        toggleRow(ui, {bodyX, y, colW, rowH}, "Логические уровни на канве",
                  "Метки 0, 1 и High-Z поверх топологии", app.settings.showLogic);
        y += rowH;
        toggleRow(ui, {bodyX, y, colW, rowH}, "Сетка канвы", "Точечная сетка под слоями", app.settings.showGrid);
        y += rowH;
        toggleRow(ui, {bodyX, y, colW, rowH}, "Подсказки на канве",
                  "Плавающие плашки с масштабом, координатами и легендой", app.settings.showHints);
        y += rowH;

        // Language picker: flag chips with self-names; applies immediately.
        const float langY = y + 16.0f;
        ui.text(bodyX, langY, "Язык интерфейса", th.ink, 13, true);
        float langX = bodyX;
        const int currentLang = std::clamp(app.settings.language, 0, langCount() - 1);
        for (int i = 0; i < langCount(); ++i) {
            const Rect chip{langX, langY + 26.0f, 94.0f, 46.0f};
            bool hovered = false;
            const bool clicked = ui.hit(chip, true, &hovered);
            const bool selected = currentLang == i;
            const ImU32 border = selected ? th.accent : (hovered ? mixColor(th.line, th.accent, 0.45f) : th.line);
            ui.panel(chip, selected ? th.accentSoft : th.panel2, 9.0f, border, selected ? 2.0f : 1.0f);
            drawFlag(ui.dl, {chip.x + 9.0f, chip.y + (chip.h - 15.0f) * 0.5f, 24.0f, 15.0f}, (Lang)i, 3.0f);
            ui.textAligned({chip.x + 40.0f, chip.y, chip.w - 46.0f, chip.h}, langMeta(i).native, th.ink, 10, false,
                           0.0f, 0.5f);
            if (clicked) {
                app.settings.language = i;
                i18nSetLang((Lang)i);
                app.settingsDirty = true;
            }
            langX += chip.w + 6.0f;
        }

        const float rightCol = bodyX + 544.0f;
        ui.text(rightCol, displayY, "Текущее расположение", th.ink, 13, true);
        const Rect info{rightCol, displayY + 26.0f, bodyW - 544.0f, 126.0f};
        ui.panel(info, th.panel2, 12.0f, th.lineSoft, 1.0f);
        int visible = 0;
        for (bool v : app.layerVisible) if (v) ++visible;
        ui.icon(Icon::Info, {info.x + 14.0f, info.y + 16.0f, 15.0f, 15.0f}, th.accent, 1.5f);
        ui.paragraph({info.x + 38.0f, info.y + 12.0f, info.w - 54.0f, 96.0f},
                     "Раскладка меняется сразу после выбора карточки. Данные симуляции, монитор, слои и очередь агентов сохраняются. Настройки записываются в data/settings.ini.",
                     th.muted, 11, false);
        ui.text(info.x + 14.0f, info.y + 92.0f, trf("Видимых слоёв: %d из 7", visible).c_str(), th.dim, 10, false);
    } else if (gSettingsTab == 1) {
        ui.text(bodyX, bodyY, "Симулятор", th.ink, 13, true);
        const float colW = 500.0f;
        float y = bodyY + 28.0f;
        ui.text(bodyX, y, "Интервал шага при запуске", th.ink, 11, true);
        textMid(ui, bodyX + colW - 120.0f, y + 9.0f, trf("%d мс", app.settings.runDelayMs).c_str(), th.muted, 10, false);
        y += 22.0f;
        ImGui::PushID("speedDelay");
        ImGui::SetCursorScreenPos(ImVec2(bodyX, y));
        ImGui::SetNextItemWidth(colW - 20.0f);
        if (ImGui::SliderInt("##delay", &app.settings.runDelayMs, 60, 1200, " ")) {
            app.settingsDirty = true;
        }
        ImGui::PopID();
        y += 44.0f;
        ui.text(bodyX, y, "Множитель скорости", th.ink, 11, true);
        y += 22.0f;
        const int mults[3] = {1, 2, 4};
        float bx = bodyX;
        for (int m : mults) {
            const Rect br{bx, y, 58.0f, 28.0f};
            const bool active = app.settings.runMultiplier == m;
            const std::string label = "×" + std::to_string(m);
            if (ui.button(br, label.c_str(), active ? ButtonStyle::Primary : ButtonStyle::Default, Icon::None, true, 10, true)) {
                app.setRunMultiplier(m);
                app.settingsDirty = true;
            }
            bx += 64.0f;
        }
        y += 42.0f;
        toggleRow(ui, {bodyX, y, colW, 42.0f}, "Автопрокрутка окна волн",
                  "Показывать последние 8 шагов и следовать за симуляцией", app.settings.autoScrollWaves);
        y += 46.0f;
        if (ui.button({bodyX, y, 270.0f, 34.0f},
                      app.netSimActive ? "Сбросить нетлист к шагу 42" : "Сбросить демо-схему к шагу 42",
                      ButtonStyle::Default, Icon::Reset, true, 10, true)) {
            app.resetSim(true);
            app.showToast(app.netSimActive ? "Симуляция нетлиста сброшена к шагу 42"
                                           : "Демо-схема сброшена к шагу 42");
        }
        const float rx = bodyX + 544.0f;
        const Rect info{rx, bodyY + 28.0f, bodyW - 544.0f, 178.0f};
        ui.panel(info, th.panel2, 12.0f, th.lineSoft, 1.0f);
        ui.icon(Icon::Cpu, {info.x + 14.0f, info.y + 16.0f, 16.0f, 16.0f}, th.accent, 1.5f);
        ui.text(info.x + 38.0f, info.y + 14.0f,
                app.netSimActive ? "Движок 2-value · нетлист GDS" : "Движок 2-value · демо-схема",
                th.ink, 11, true);
        ui.paragraph({info.x + 14.0f, info.y + 44.0f, info.w - 28.0f, 116.0f},
                     app.netSimActive
                         ? "Сигналы приходят из извлечённого нетлиста: питание и входы задаются в «Подключениях», отсутствующие узлы остаются High-Z, сценарий управляет CLK/RESET/NMI/PA. Ошибки и висячие элементы не блокируют расчёт."
                         : "Сигналы генерирует встроенная учебная схема: счётчик команд, регистр-аккумулятор, шина данных с High-Z и сценарий воздействий. Для GDS симулятор работает по извлечённому нетлисту.",
                     th.muted, 10, false);
    } else {
        ui.text(bodyX, bodyY, "Очередь агентов", th.ink, 13, true);
        const Rect info{bodyX, bodyY + 28.0f, bodyW, 174.0f};
        ui.panel(info, th.panel2, 12.0f, th.lineSoft, 1.0f);
        ui.icon(Icon::Bot, {info.x + 16.0f, info.y + 16.0f, 18.0f, 18.0f}, th.accent, 1.6f);
        ui.text(info.x + 42.0f, info.y + 14.0f, "Локальная очередь", th.ink, 12, true);
        ui.paragraph({info.x + 16.0f, info.y + 44.0f, info.w - 32.0f, 70.0f},
                     "Заметки пользователя сохраняются в data/agent_queue.txt и доступны в окне очереди. Статусы: в работе, в очереди, готово. Внешний HTTP-интерфейс для подключения агентов появится в следующей итерации.",
                     th.muted, 11, false);
        int work = app.taskCount("work");
        int queue = app.taskCount("queue");
        int done = app.taskCount("done");
        char buf[128];
        std::snprintf(buf, sizeof(buf), trFmt("В работе: %d   ·   в очереди: %d   ·   готово: %d"), work, queue, done);
        ui.text(info.x + 16.0f, info.y + 126.0f, buf, th.dim, 10, false);
        if (ui.button({bodyX, info.bottom() + 16.0f, 230.0f, 34.0f}, "Открыть очередь агентов", ButtonStyle::Default, Icon::Bot, true, 11, true)) {
            app.modal = ModalKind::Agents;
            app.saveSettings();
        }
        ui.text(bodyX, info.bottom() + 64.0f, "API-слой: следующий этап", th.dim, 10, true);
        ui.paragraph({bodyX, info.bottom() + 82.0f, bodyW, 80.0f},
                     "Очередь и заметки уже отделены от интерфейса и хранятся на диске. Это позволяет подключить к ним HTTP/WebSocket-сервер без изменения моделей данных.",
                     th.muted, 11, false);
    }

    // Footer.
    const float footY = modal.bottom() - footerH;
    ui.lineH(modal.x, modal.right(), footY, th.lineSoft, 1.0f);
    ui.icon(Icon::Info, {modal.x + 24.0f, footY + 23.0f, 13.0f, 13.0f}, th.muted, 1.3f);
    ui.text(modal.x + 43.0f, footY + 21.0f, "Изменения сохраняются при закрытии окна", th.muted, 10, false);
    if (ui.button({modal.right() - 24.0f - 92.0f, footY + 12.0f, 92.0f, 34.0f}, "Сбросить", ButtonStyle::Default, Icon::Reset, true, 10, true)) {
        app.settings = Settings{};
        app.layout = LayoutMode::Cockpit;
        app.settings.layout = 0;
        app.settingsDirty = true;
        ui.res->loadScene(0);
        app.showToast("Настройки сброшены");
    }
    if (ui.button({modal.right() - 24.0f - 92.0f - 10.0f - 98.0f, footY + 12.0f, 98.0f, 34.0f}, "Готово", ButtonStyle::Primary, Icon::Check, true, 11, true)) {
        closeModal(ui);
    }
    ui.dl->PopClipRect();
}

// -----------------------------------------------------------------------------
// PNG -> GDS wizard
// -----------------------------------------------------------------------------

namespace {

// Combo items mirror gds::kMaskTypes (stack order, bottom → top).
const std::vector<const char*>& wizardTypeItems() {
    static const std::vector<const char*> items = [] {
        std::vector<const char*> out;
        out.reserve(gds::kMaskTypes.size());
        for (const gds::MaskTypeSpec& spec : gds::kMaskTypes) out.push_back(spec.title);
        return out;
    }();
    return items;
}

int wizardTypeIndex(const std::string& type) {
    for (int i = 0; i < (int)gds::kMaskTypes.size(); ++i) {
        if (type == gds::kMaskTypes[(size_t)i].title) return i;
    }
    return 0;
}

int layerIndexForKey(const std::string& key) {
    for (int i = 0; i < (int)kLayers.size(); ++i) if (key == kLayers[i].key) return i;
    return -1;
}

} // namespace

static void drawWizardModal(UI& ui) {
    App& app = *ui.app;
    const Theme& th = *ui.th;
    const float mw = std::min(ui.W - 70.0f, 1380.0f);
    const float mh = std::min(ui.H - 64.0f, 760.0f);
    const Rect modal = centeredRect(ui, mw, mh);
    scrim(ui);
    ui.panel(modal, th.panel, 18.0f, th.line, 1.0f);
    ui.dl->PushClipRect(modal.min(), modal.max(), true);

    bool hasSm83 = false, has2A03 = false, has2C02 = false, has6502 = false;
    std::set<int> uniqueLevels;
    for (const auto& source : app.wizardSources) {
        const std::string name = toLowerCopy(source.fileName);
        hasSm83 |= name.find("sm83") != std::string::npos;
        has2A03 |= name.find("2a03") != std::string::npos;
        has2C02 |= name.find("2c02") != std::string::npos;
        has6502 |= name.find("6502") != std::string::npos;
        uniqueLevels.insert(source.level);
    }
    const char* setLabel = hasSm83 ? "SM83 · Topo rev. B16"
        : has2A03 ? "2A03G · Topo"
        : has2C02 ? "2C02G · Topo"
        : has6502 ? "6502 · Topo"
        : "PNG-маски";
    char subtitle[180];
    std::snprintf(subtitle, sizeof(subtitle), trFmt("%s · %d исходников PNG · GDS II"), setLabel,
                  (int)app.wizardSources.size());
    const float headerH = drawModalHeader(ui, modal, "PNG → GDS II", "Мастер конвертации",
                                          subtitle, Icon::Wand);
    drawStepper(ui, modal.right() - 24.0f - 32.0f - 16.0f, modal.y + headerH * 0.5f,
                app.wizardDone ? 4 : 1, app.wizardDone);

    const float footerH = 58.0f;
    const float bodyX = modal.x + 24.0f;
    const float bodyY = modal.y + headerH + 18.0f;
    const float sideW = 380.0f;
    const float gap = 20.0f;
    const float mainW = modal.w - 48.0f - sideW - gap;
    const float sideX = bodyX + mainW + gap;

    // Toolbar above the source table.
    ui.text(bodyX, bodyY, "Исходные маски", th.ink, 13, true);
    const float titleW = ui.measure("Исходные маски", 13, true).x;
    const std::string countText = std::to_string(app.wizardSources.size()) + " PNG";
    const float countW = ui.measure(countText.c_str(), 9, true).x + 16.0f;
    const Rect countChip{bodyX + titleW + 9.0f, bodyY + 1.0f, countW, 21.0f};
    ui.panel(countChip, th.panel3, 6.0f, th.lineSoft, 1.0f);
    ui.textAligned(countChip, countText.c_str(), th.muted, 9, true, 0.5f, 0.5f);
    ui.text(countChip.right() + 10.0f, bodyY + 3.0f, "новый набор → «Очистить» · меньше уровень — ниже слой", th.dim, 10, false);
    const Rect addButton{bodyX + mainW - 116.0f, bodyY - 3.0f, 116.0f, 28.0f};
    const Rect clearButton{addButton.x - 10.0f - 90.0f, bodyY - 3.0f, 90.0f, 28.0f};
    if (ui.button(clearButton, "Очистить", ButtonStyle::Default, Icon::None, true, 9, true)) {
        app.wizardSources.clear();
        app.wizardDone = false;
        app.wizardWarning.clear();
        app.wizardSkipped = 0;
        app.wizardColorGroups = 0;
        ++app.wizardPreviewStamp;
        app.showToast("Список масок очищен");
    }
    if (ui.button(addButton, "Добавить PNG", ButtonStyle::Default, Icon::Plus, true, 10, true)) {
        if (app.addWizardSourceFromDialog()) {
            app.showToast("PNG-маски добавлены");
        }
    }
    const float tableY = bodyY + 36.0f;
    const float headerRowH = 28.0f;
    const float rowH = 48.0f;
    const int totalSources = (int)app.wizardSources.size();
    const int maxRows = std::min(std::max(1, totalSources), 8);
    const float tableH = headerRowH + maxRows * rowH;
    const Rect table{bodyX, tableY, mainW, tableH};
    ui.panel(table, th.panel, 10.0f, th.lineSoft, 1.0f);
    ui.dl->PushClipRect(table.min(), table.max(), true);
    ui.dl->AddRectFilled(ImVec2(table.x, table.y), ImVec2(table.right(), table.y + headerRowH), withAlpha(th.panel3, 0.9f));
    const float orderW = 24.0f;
    const float fileW = 270.0f;
    const float typeW = 180.0f;
    const float levelW = 76.0f;
    const float colorW = 150.0f;
    const float fileX = table.x + orderW;
    const float typeX = fileX + fileW;
    const float levelX = typeX + typeW;
    const float colorX = levelX + levelW;
    const float statusX = colorX + colorW;
    const float statusW = table.right() - statusX;
    auto headerLabel = [&](float x, float width, const char* text) {
        ui.dl->PushClipRect(ImVec2(x, table.y), ImVec2(x + width, table.y + headerRowH), true);
        ui.text(x + (x == table.x ? 0.0f : 8.0f), table.y + 8.0f, text, th.dim, 8, true);
        ui.dl->PopClipRect();
    };
    headerLabel(table.x + 2.0f, orderW, "№");
    headerLabel(fileX, fileW, "ФАЙЛ");
    headerLabel(typeX, typeW, "ТИП СЛОЯ");
    headerLabel(levelX, levelW, "УРОВЕНЬ");
    headerLabel(colorX, colorW, "ЦВЕТ / ЗАЛИВКА");
    headerLabel(statusX, statusW, "СТАТУС");
    ui.lineH(table.x, table.right(), table.y + headerRowH, th.lineSoft, 1.0f);

    float rowY = table.y + headerRowH;
    const int shown = std::min(totalSources, maxRows);
    for (int i = 0; i < shown; ++i) {
        WizardSource& src = app.wizardSources[i];
        const float cy = rowY + rowH * 0.5f;
        // Order dots.
        for (int d = 0; d < 3; ++d) {
            ui.dl->AddCircleFilled(ImVec2(table.x + 9.0f + (d % 2) * 5.0f, rowY + rowH * 0.5f - 6.0f + d * 5.0f), 1.4f, th.dim);
            ui.dl->AddCircleFilled(ImVec2(table.x + 14.0f + (d % 2) * 0.0f, rowY + rowH * 0.5f - 6.0f + d * 5.0f), 0.0f, th.dim);
        }
        // File cell.
        const int layerIdx = layerIndexForKey(src.layerKey);
        const Rect thumb{fileX + 8.0f, cy - 15.0f, 44.0f, 30.0f};
        ui.panel(thumb, th.panel3, 6.0f, th.line, 1.0f);
        if (layerIdx >= 0) {
            SDL_Texture* tex = ui.res->layerTexture((int)app.layout, layerIdx);
            if (tex) ui.dl->AddImage((ImTextureID)(intptr_t)tex, ImVec2(thumb.x + 1.0f, thumb.y + 1.0f),
                                     ImVec2(thumb.right() - 1.0f, thumb.bottom() - 1.0f));
        } else {
            ui.icon(Icon::File, {thumb.x + 14.0f, thumb.y + 7.0f, 15.0f, 15.0f}, th.muted, 1.4f);
        }
        ui.dl->PushClipRect(ImVec2(fileX + 60.0f, rowY), ImVec2(fileX + fileW - 4.0f, rowY + rowH), true);
        ui.text(fileX + 60.0f, cy - 12.0f, src.fileName.c_str(), th.ink, 11, true);
        char fileMeta[96];
        if (src.width > 0 && src.height > 0) std::snprintf(fileMeta, sizeof(fileMeta), "%d × %d px", src.width, src.height);
        else if (layerIdx >= 0) std::snprintf(fileMeta, sizeof(fileMeta), trFmt("%d фигур · PNG"), kLayers[layerIdx].count);
        else std::snprintf(fileMeta, sizeof(fileMeta), trFmt("PNG-маска"));
        ui.text(fileX + 60.0f, cy + 3.0f, fileMeta, th.dim, 9, false);
        ui.dl->PopClipRect();

        // Type selector (ImGui Combo for real editing).
        ImGui::PushID(i);
        ImGui::SetCursorScreenPos(ImVec2(typeX + 6.0f, rowY + 12.0f));
        ImGui::SetNextItemWidth(typeW - 12.0f);
        int typeIdx = wizardTypeIndex(src.type);
        if (ImGui::Combo("##type", &typeIdx, wizardTypeItems().data(), (int)wizardTypeItems().size())) {
            const gds::MaskTypeSpec& spec = gds::kMaskTypes[(size_t)typeIdx];
            src.type = spec.title;
            src.level = spec.level;
            src.datatype = spec.datatype;
            src.isPattern = std::strncmp(src.type.c_str(), "Виас", 8) == 0;
            src.auxiliary = spec.auxiliary;
            src.splitColors = !src.auxiliary;
            app.wizardDone = false;
            app.wizardWarning.clear();
            app.wizardSkipped = 0;
            app.wizardColorGroups = 0;
            ++app.wizardPreviewStamp;
        }
        ImGui::PopID();

        // Level spinner with custom -/+ buttons.
        const Rect minusRect{levelX + 5.0f, cy - 12.0f, 20.0f, 24.0f};
        if (ui.button(minusRect, "", ButtonStyle::Default, Icon::Minus, true, 9, true)) {
            src.level = std::max(0, src.level - 1);
            app.wizardDone = false;
            app.wizardWarning.clear();
            app.wizardSkipped = 0;
            app.wizardColorGroups = 0;
            ++app.wizardPreviewStamp;
        }
        const Rect plusRect{levelX + levelW - 25.0f, cy - 12.0f, 20.0f, 24.0f};
        if (ui.button(plusRect, "", ButtonStyle::Default, Icon::Plus, true, 9, true)) {
            src.level = std::min(255, src.level + 1);
            app.wizardDone = false;
            app.wizardWarning.clear();
            app.wizardSkipped = 0;
            app.wizardColorGroups = 0;
            ++app.wizardPreviewStamp;
        }
        char levelText[8];
        std::snprintf(levelText, sizeof(levelText), "%d", src.level);
        textMid(ui, levelX + levelW * 0.5f - ui.measure(levelText, 11, true).x * 0.5f, cy, levelText, th.ink, 11, true);

        // Colour / fill pattern.
        const Rect swatch{colorX + 8.0f, cy - 12.0f, 24.0f, 24.0f};
        if (src.isPattern) {
            ui.panel(swatch, th.panel3, 6.0f, th.line, 1.0f);
            ui.dl->AddRectFilled(ImVec2(swatch.x + 2.0f, swatch.y + 2.0f), ImVec2(swatch.x + 8.0f, swatch.bottom() - 2.0f), hexColor(0xFF687C), 1.0f);
            ui.dl->AddRectFilled(ImVec2(swatch.x + 8.0f, swatch.y + 2.0f), ImVec2(swatch.x + 16.0f, swatch.bottom() - 2.0f), hexColor(0x40E29C), 1.0f);
            ui.dl->AddRectFilled(ImVec2(swatch.x + 16.0f, swatch.y + 2.0f), ImVec2(swatch.right() - 2.0f, swatch.bottom() - 2.0f), hexColor(0x96BEE8), 1.0f);
        } else {
            ui.panel(swatch, hexColor(src.color), 6.0f, withAlpha(mixColor(hexColor(src.color), th.line, 0.5f), 0.9f), 1.0f);
        }
        char colorHex[16];
        std::snprintf(colorHex, sizeof(colorHex), "#%06X", src.color & 0xFFFFFFu);
        ui.text(colorX + 39.0f, cy - 10.0f, src.isPattern ? "VDD / GND" : colorHex, th.ink2, 9, true);
        ui.text(colorX + 39.0f, cy + 3.0f, src.isPattern ? "по цвету" : "сплошная", th.dim, 8, false);

        // Status chips.
        const float chipH = 20.0f;
        const float okW = ui.measure("OK", 8, true).x + 23.0f;
        const Rect okRect{statusX + 6.0f, cy - chipH * 0.5f, okW, chipH};
        ui.chipCentered(okRect, "OK", th.chipGreenBg, th.chipGreenFg, th.chipGreenLine, 8);
        const char* extra = src.isPattern ? "VDD/GND" : (src.fromPreset ? "PNG" : "новый");
        const float extraW = ui.measure(extra, 8, true).x + 14.0f;
        const Rect extraRect{okRect.right() + 5.0f, cy - chipH * 0.5f, extraW, chipH};
        if (extraRect.right() < table.right() - 4.0f) {
            ui.chipCentered(extraRect, extra, th.panel3, th.muted, th.lineSoft, 8);
        }
        ui.lineH(table.x, table.right(), rowY + rowH, withAlpha(th.lineSoft, 0.75f), 1.0f);
        rowY += rowH;
    }
    if (totalSources == 0) {
        ui.icon(Icon::Upload, {table.x + table.w * 0.5f - 16.0f, table.y + 64.0f, 32.0f, 32.0f}, th.dim, 1.5f);
        textMid(ui, table.x + table.w * 0.5f, table.y + 112.0f, "Добавьте PNG-маски слоёв", th.muted, 12, true);
    } else if (totalSources > shown) {
        char more[64];
        std::snprintf(more, sizeof(more), trFmt("+ ещё %d источник(ов)"), totalSources - shown);
        ui.text(table.x + 12.0f, table.bottom() - 20.0f, more, th.muted, 9, false);
    }
    ui.dl->PopClipRect();
    ui.stroke(table, th.lineSoft, 10.0f, 1.0f);

    const float noteY = table.bottom() + 10.0f;
    const Rect note{bodyX, noteY, mainW, 48.0f};
    ui.panel(note, th.panel2, 10.0f, th.lineSoft, 1.0f);
    const bool converting = app.wizardConversionRunning();
    if (converting) {
        ui.icon(Icon::Clock, {note.x + 11.0f, note.y + 9.0f, 14.0f, 14.0f}, th.accent, 1.5f);
        ui.text(note.x + 32.0f, note.y + 8.0f, "Конвертация PNG-масок в GDS…", th.ink2, 10, true);
        const float fraction = std::clamp(app.wizardProgress, 0.0f, 1.0f);
        const Rect barBg{note.x + 32.0f, note.y + 28.0f, note.w - 96.0f, 8.0f};
        ui.panel(barBg, th.panel3, 4.0f, th.lineSoft, 1.0f);
        if (fraction > 0.0f) {
            ui.dl->AddRectFilled(ImVec2(barBg.x, barBg.y),
                                 ImVec2(barBg.x + (barBg.w - 2.0f) * fraction, barBg.bottom() - 1.0f),
                                 th.accent, 3.0f);
        }
        char percent[16];
        std::snprintf(percent, sizeof(percent), "%d%%", (int)std::lround(fraction * 100.0f));
        ui.text(barBg.right() + 10.0f, note.y + 23.0f, percent, th.muted, 9, true);
    } else if (app.wizardDone) {
        ui.icon(Icon::CheckCircle, {note.x + 11.0f, note.y + 9.0f, 14.0f, 14.0f}, th.chipGreenFg, 1.5f);
        std::string text;
        text = trf("GDS сохранён: %d полигонов", app.wizardPolygons);
        if (app.wizardAngleCount > 0) {
            text += trf(", диагональных рёбер %d", app.wizardAngleCount);
        }
        if (app.wizardSkipped > 0) text += trf(", пропущено %d", app.wizardSkipped);
        text += ".";
        if (app.wizardVddVias > 0 || app.wizardGndVias > 0) {
            text += "  ·  виасы по цвету: VDD " + std::to_string(app.wizardVddVias) +
                    ", GND " + std::to_string(app.wizardGndVias);
        }
        ui.text(note.x + 32.0f, note.y + 8.0f, text.c_str(), th.ink2, 10, true);
        ui.dl->PushClipRect(ImVec2(note.x + 32.0f, note.y), ImVec2(note.right() - 10.0f, note.bottom()), true);
        ui.text(note.x + 32.0f, note.y + 24.0f, app.wizardOutput.c_str(), th.dim, 9, false);
        ui.dl->PopClipRect();
    } else if (!app.wizardWarning.empty()) {
        ui.icon(Icon::Info, {note.x + 11.0f, note.y + 9.0f, 14.0f, 14.0f}, th.chipAmberFg, 1.5f);
        ui.paragraph({note.x + 32.0f, note.y + 6.0f, note.w - 42.0f, 36.0f},
                     ("Ошибка: " + app.wizardWarning).c_str(), th.chipAmberFg, 9, false);
    } else {
        ui.icon(Icon::Info, {note.x + 11.0f, note.y + 9.0f, 14.0f, 14.0f}, th.accent, 1.5f);
        ui.paragraph({note.x + 32.0f, note.y + 6.0f, note.w - 42.0f, 36.0f},
                     "Цвета внутри PNG делятся на группы и объединяются в GDS-слой выбранного типа. Отверстия сохраняются keyhole-разрезами; неровные края и диагонали переносятся полигонами без прямоугольного упрощения.",
                     th.muted, 9, false);
    }

    // Preview and summary on the right. The live preview is a composite of
    // the loaded mask PNGs, assembled on a worker thread; while it builds the
    // demo sample image stays visible.
    const float sideY = bodyY;
    const uint32_t previewBg = th.light ? 0xFBF8F2u : 0x060F1Au;
    ui.res->updateWizardPreview(app, previewBg);
    const bool previewLive = !app.wizardSources.empty() && ui.res->wizardPreview != nullptr &&
                             ui.res->wizardPreviewReadyStamp == app.wizardPreviewStamp;
    ui.text(sideX, sideY, "Предпросмотр", th.ink, 13, true);
    ui.dl->AddCircleFilled(ImVec2(sideX + sideW - 92.0f, sideY + 9.0f), 2.4f, th.accent);
    const char* previewLabel = ui.res->wizardPreviewBuilding ? "обновление…"
        : previewLive ? "маски" : "образец";
    ui.text(sideX + sideW - 85.0f, sideY + 2.0f, previewLabel, th.muted, 9, false);
    const Rect preview{sideX, sideY + 28.0f, sideW, 222.0f};
    drawCover(ui, previewLive ? ui.res->wizardPreview : ui.res->previewTexture((int)app.layout), preview);
    ui.stroke(preview, th.line, 12.0f, 1.0f);
    {
        const Rect tag{preview.x + 10.0f, preview.y + 10.0f, 58.0f, 22.0f};
        ui.panel(tag, withAlpha(th.panel, 0.88f), 6.0f, th.line, 1.0f);
        ui.textAligned(tag, "GDS II", th.ink2, 9, true, 0.5f, 0.5f);
        const Rect angle{preview.right() - 10.0f - 42.0f, preview.y + 10.0f, 42.0f, 22.0f};
        ui.panel(angle, th.chipAmberBg, 6.0f, th.chipAmberLine, 1.0f);
        ui.textAligned(angle, "45°", th.chipAmberFg, 9, true, 0.5f, 0.5f);
        char stack[48];
        std::snprintf(stack, sizeof(stack), trFmt("%d слоёв · PNG"), (int)uniqueLevels.size());
        const float sw = ui.measure(stack, 9, true).x + 16.0f;
        const Rect bottom{preview.x + 10.0f, preview.bottom() - 30.0f, sw, 22.0f};
        ui.panel(bottom, withAlpha(th.panel, 0.88f), 6.0f, th.line, 1.0f);
        ui.textAligned(bottom, stack, th.ink2, 9, true, 0.5f, 0.5f);
    }
    const float statsY = preview.bottom() + 12.0f;
    const float cellW = (sideW - 8.0f) * 0.5f;
    struct Stat { const char* value; const char* label; };
    char layerCount[16];
    std::snprintf(layerCount, sizeof(layerCount), "%d", (int)uniqueLevels.size());
    char sourceCount[16];
    std::snprintf(sourceCount, sizeof(sourceCount), "%d", (int)app.wizardSources.size());
    Stat stats[4] = {
        {layerCount, "слоёв в проекте"},
        {sourceCount, "PNG-источников"},
        {"GDS II", "формат результата"},
        {"45°", "диагональные контуры"},
    };
    for (int i = 0; i < 4; ++i) {
        const Rect cell{sideX + (i % 2) * (cellW + 8.0f), statsY + (i / 2) * 59.0f, cellW, 51.0f};
        ui.panel(cell, th.panel2, 10.0f, th.lineSoft, 1.0f);
        ui.text(cell.x + 10.0f, cell.y + 7.0f, stats[i].value, th.ink, 15, true);
        ui.text(cell.x + 10.0f, cell.y + 29.0f, stats[i].label, th.muted, 8, false);
    }
    const float proofY = statsY + 2.0f * 59.0f + 8.0f;
    const Rect proof{sideX, proofY, sideW, 58.0f};
    ui.panel(proof, th.panel2, 10.0f, th.lineSoft, 1.0f);
    if (app.wizardDone) {
        ui.icon(Icon::CheckCircle, {proof.x + 11.0f, proof.y + 11.0f, 14.0f, 14.0f}, th.chipGreenFg, 1.5f);
        ui.text(proof.x + 32.0f, proof.y + 9.0f, "GDS готов к записи", th.ink2, 10, true);
        ui.dl->PushClipRect(ImVec2(proof.x + 32.0f, proof.y), ImVec2(proof.right() - 10.0f, proof.bottom()), true);
        ui.text(proof.x + 32.0f, proof.y + 26.0f, app.wizardOutput.c_str(), th.dim, 8, false);
        ui.dl->PopClipRect();
    } else {
        ui.icon(Icon::Info, {proof.x + 11.0f, proof.y + 11.0f, 14.0f, 14.0f}, th.accent, 1.5f);
        ui.text(proof.x + 32.0f, proof.y + 9.0f,
                app.wizardOutputOverride.empty() ? "Сохранение: папка exports (авто)" : "Сохранение: путь задан",
                th.ink2, 10, true);
        const std::string target = "куда: " + app.wizardTargetPath().string();
        ui.dl->PushClipRect(ImVec2(proof.x + 32.0f, proof.y), ImVec2(proof.right() - 10.0f, proof.bottom()), true);
        ui.text(proof.x + 32.0f, proof.y + 26.0f, target.c_str(), th.dim, 8, false);
        ui.dl->PopClipRect();
        // Click anywhere on the panel to return to the automatic export name.
        if (ui.hit(proof, true)) {
            if (!app.wizardOutputOverride.empty()) {
                app.wizardOutputOverride.clear();
                app.showToast("Путь сброшен: снова папка exports");
            }
        }
    }
    const std::string simulatorNote = app.wizardColorGroups > 0
        ? ("Обработано цветовых групп: " + std::to_string(app.wizardColorGroups) +
           ". Нетлист из GDS извлекается кнопкой «GDS → нетлист» в шапке.")
        : "После сохранения GDS нажмите «GDS → нетлист» в шапке, откройте просмотрщик и запустите «Симуляцию» по извлечённому нетлисту.";
    ui.paragraph({sideX, proof.bottom() + 8.0f, sideW, 40.0f}, simulatorNote.c_str(), th.dim, 9, false);

    // Footer.
    const float footY = modal.bottom() - footerH;
    ui.lineH(modal.x, modal.right(), footY, th.lineSoft, 1.0f);
    ui.icon(Icon::Info, {modal.x + 24.0f, footY + 23.0f, 13.0f, 13.0f}, th.muted, 1.3f);
    ui.text(modal.x + 43.0f, footY + 21.0f, "1 PNG → 1 GDS-слой · отверстия сохраняются keyhole-разрезами.", th.muted, 10, false);
    if (ui.button({modal.right() - 24.0f - 96.0f, footY + 12.0f, 96.0f, 34.0f}, "Закрыть", ButtonStyle::Default, Icon::None, true, 10, true)) {
        closeModal(ui);
    }
    if (ui.button({modal.right() - 24.0f - 96.0f - 10.0f - 124.0f, footY + 12.0f, 124.0f, 34.0f}, "Сохранить как…",
                  ButtonStyle::Default, Icon::Save, true, 10, true)) {
        const std::filesystem::path chosen = gdsio::pickGdsSaveFile(app.wizardTargetPath());
        if (!chosen.empty()) {
            app.wizardOutputOverride = chosen;
            app.showToast("GDS будет сохранён: " + gdsio::pathToUtf8(chosen.filename()));
        }
    }
    char convertLabel[48];
    if (converting) {
        std::snprintf(convertLabel, sizeof(convertLabel), trFmt("Конвертация… %d%%"),
                      (int)std::lround(std::clamp(app.wizardProgress, 0.0f, 1.0f) * 100.0f));
    } else {
        std::snprintf(convertLabel, sizeof(convertLabel), "Конвертировать");
    }
    if (ui.button({modal.right() - 24.0f - 96.0f - 10.0f - 124.0f - 10.0f - 148.0f, footY + 12.0f, 148.0f, 34.0f},
                  convertLabel, ButtonStyle::Primary, Icon::Wand, !converting, 11, true)) {
        app.startWizardConversion(app.wizardTargetPath());
    }
    ui.dl->PopClipRect();
}

// -----------------------------------------------------------------------------
// Agent queue
// -----------------------------------------------------------------------------

static char gAgentNoteBuffer[1024] = "";
static bool gAgentNoteSeeded = false;
static int gAgentFilter = 0;

static const char* taskStatusLabel(const std::string& status) {
    if (status == "work") return "в работе";
    if (status == "queue") return "в очереди";
    return "готово";
}

static void shellOpenPath(const std::filesystem::path& path) {
    if (path.empty()) return;
#ifdef _WIN32
    const std::wstring wide = path.wstring();
    ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#else
    (void)path;
#endif
}

static void drawNetlistModal(UI& ui) {
    App& app = *ui.app;
    const Theme& th = *ui.th;
    const float mw = std::min(ui.W - 70.0f, 1240.0f);
    const float mh = std::min(ui.H - 64.0f, 790.0f);
    const Rect modal = centeredRect(ui, mw, mh);
    scrim(ui);
    ui.panel(modal, th.panel, 18.0f, th.line, 1.0f);
    ui.dl->PushClipRect(modal.min(), modal.max(), true);

    const std::string sourceName = app.gdsExtractionSource.empty()
        ? std::string("GDS не выбран")
        : app.gdsExtractionName;
    std::string subtitle;
    if (app.gdsExtractionDone) {
        subtitle = trf("%s · %s · %d транзисторов", sourceName.c_str(), app.gdsExtraction.cellName.c_str(),
                       app.gdsExtraction.counts.transistors);
    } else if (!app.gdsExtractionError.empty()) {
        subtitle = trf("%s · ошибка извлечения", sourceName.c_str());
    } else {
        subtitle = "Выберите GDSII-файл для извлечения транзисторов и связей";
    }
    char chipBuffer[64] = {};
    const char* chip = nullptr;
    if (app.gdsExtractionDone) {
        std::snprintf(chipBuffer, sizeof(chipBuffer), trFmt("ошибок %d"), app.gdsExtraction.counts.errors);
        chip = chipBuffer;
    } else if (!app.gdsExtractionError.empty()) {
        chip = "ошибка";
    }
    const float headerH = drawModalHeader(ui, modal, "GDS II → НЕТЛИСТ", "Извлечение транзисторов",
                                          subtitle.c_str(), Icon::Layers, chip);
    const float footerH = 58.0f;
    const float footY = modal.bottom() - footerH;
    const float bodyX = modal.x + 24.0f;
    const float bodyY = modal.y + headerH + 18.0f;
    const float bodyW = modal.w - 48.0f;
    const float bodyBottom = footY - 12.0f;
    bool openGds = false;
    bool showIssuesOnTopology = false;
    bool showSimulator = false;
    int showIssueIndex = -1;

    if (app.gdsExtractionDone) {
        const netlist::Extraction& ex = app.gdsExtraction;
        const float cardGap = 8.0f;
        const float cardW = (bodyW - cardGap * 4.0f) / 5.0f;
        const float cardH = 76.0f;
        struct CardData {
            std::string value;
            std::string label;
            std::string sub;
            ImU32 color;
        };
        CardData cards[5] = {
            {std::to_string(ex.counts.transistors), "ТРАНЗИСТОРЫ",
             "nMOS " + std::to_string(ex.counts.nmos) + " · pMOS " + std::to_string(ex.counts.pmos), th.ink},
            {std::to_string(ex.counts.nets), "ЦЕПИ",
             "buried: " + std::to_string(ex.counts.buriedContacts), th.ink},
            {std::to_string(ex.counts.errors), "ОШИБКИ", "проверить маски", th.chipCoralFg},
            {std::to_string(ex.counts.warnings), "ПРЕДУПРЕЖДЕНИЯ", "проверить вручную", th.chipAmberFg},
            {std::to_string(ex.counts.infos), "ПРИМЕЧАНИЯ", "допущения", th.chipBlueFg},
        };
        for (int i = 0; i < 5; ++i) {
            const Rect card{bodyX + (float)i * (cardW + cardGap), bodyY, cardW, cardH};
            ui.panel(card, th.panel2, 12.0f, th.lineSoft, 1.0f);
            ui.text(card.x + 14.0f, card.y + 9.0f, cards[i].value.c_str(), cards[i].color, 19, true);
            ui.text(card.x + 14.0f, card.y + 40.0f, cards[i].label.c_str(), th.muted, 8, true);
            ui.text(card.x + 14.0f, card.y + 55.0f, cards[i].sub.c_str(), th.dim, 8, false);
        }
        const float infoY = bodyY + cardH + 9.0f;
        char infoBuffer[640];
        std::snprintf(infoBuffer, sizeof(infoBuffer),
                      trFmt("GDS: %s · ячейка %s · %d×%d px · %.0f нм/px · слои diffusion %d, pockets %d, poly %d, metal %d, vias %d"),
                      sourceName.c_str(), ex.cellName.c_str(), ex.rasterWidth, ex.rasterHeight,
                      ex.nmPerPixel, ex.layers.diffusion, ex.layers.pockets, ex.layers.poly,
                      ex.layers.metal, ex.layers.via);
        ui.dl->PushClipRect(ImVec2(bodyX, infoY), ImVec2(bodyX + bodyW, infoY + 18.0f), true);
        ui.text(bodyX + 2.0f, infoY, infoBuffer, th.muted, 9, false);
        ui.dl->PopClipRect();

        const Rect issuePanel{bodyX, infoY + 24.0f, bodyW, bodyBottom - (infoY + 24.0f)};
        ui.panel(issuePanel, th.panel2, 12.0f, th.lineSoft, 1.0f);
        ui.text(issuePanel.x + 14.0f, issuePanel.y + 11.0f,
                app.gdsNetlistModalTab == 0 ? "Проблемные места" : "Сверка SPICE", th.ink, 12, true);
        // Tab switch: issues or the SPICE comparison.
        {
            const float tabH = 26.0f;
            const char* tabs[2] = {"Проблемные места", "Сверка SPICE"};
            float tabX = issuePanel.x + 14.0f + ui.measure("Проблемные места", 12, true).x + 22.0f;
            for (int i = 0; i < 2; ++i) {
                const float tabW = ui.measure(tabs[i], 9, true).x + 26.0f;
                const Rect tabRect{tabX, issuePanel.y + 9.0f, tabW, tabH};
                const bool active = app.gdsNetlistModalTab == i;
                std::string tabLabel = tabs[i];
                if (i == 1 && app.spiceLoaded) {
                    const spice::Comparison& tabComparison = app.spiceBinding.comparison();
                    const int problems = (int)tabComparison.conflicts.size() + tabComparison.wiringMismatches +
                                         tabComparison.typeMismatches;
                    if (problems > 0) tabLabel += " (" + std::to_string(problems) + ")";
                }
                if (ui.button(tabRect, tabLabel.c_str(), active ? ButtonStyle::Primary : ButtonStyle::Default,
                              Icon::None, true, 9, true)) {
                    app.gdsNetlistModalTab = i;
                }
                tabX += tabW + 8.0f;
            }
        }

        std::string filterLabels[4] = {
            "Ошибки " + std::to_string(ex.counts.errors),
            "Предупреждения " + std::to_string(ex.counts.warnings),
            "Примечания " + std::to_string(ex.counts.infos),
            "Все " + std::to_string((int)ex.issues.size()),
        };
        float filterW[4];
        float filterTotal = 0.0f;
        for (int i = 0; i < 4; ++i) {
            filterW[i] = ui.measure(filterLabels[i].c_str(), 9, true).x + 24.0f;
            filterTotal += filterW[i];
        }
        filterTotal += 3.0f * 6.0f;
        float filterX = issuePanel.right() - 14.0f - filterTotal;
        for (int i = 0; i < 4; ++i) {
            const Rect button{filterX, issuePanel.y + 7.0f, filterW[i], 26.0f};
            const bool active = app.gdsIssueFilter == i;
            if (ui.button(button, filterLabels[i].c_str(),
                          active ? ButtonStyle::Primary : ButtonStyle::Default, Icon::None,
                          app.gdsNetlistModalTab == 0, 9, true)) {
                app.gdsIssueFilter = i;
                app.gdsIssuePage = 0;
            }
            filterX += filterW[i] + 6.0f;
        }
        if (app.gdsNetlistModalTab == 0) {

        std::vector<const netlist::Issue*> visible;
        for (const netlist::Issue& issue : ex.issues) {
            const bool matches = app.gdsIssueFilter == 3 ||
                (app.gdsIssueFilter == 0 && issue.severity == netlist::Issue::Severity::Error) ||
                (app.gdsIssueFilter == 1 && issue.severity == netlist::Issue::Severity::Warning) ||
                (app.gdsIssueFilter == 2 && issue.severity == netlist::Issue::Severity::Info);
            if (matches) {
                visible.push_back(&issue);
            }
        }
        std::stable_sort(visible.begin(), visible.end(), [](const netlist::Issue* a, const netlist::Issue* b) {
            if (a->severity != b->severity) return (int)a->severity > (int)b->severity;
            if (a->category != b->category) return a->category < b->category;
            return false;
        });
        const float listTop = issuePanel.y + 44.0f;
        const float listBottom = issuePanel.bottom() - 38.0f;
        const float rowH = 56.0f;
        const int pageSize = std::max(1, (int)std::floor((listBottom - listTop) / rowH));
        const int pageCount = std::max(1, ((int)visible.size() + pageSize - 1) / pageSize);
        if (app.gdsIssuePage < 0) app.gdsIssuePage = 0;
        if (app.gdsIssuePage >= pageCount) app.gdsIssuePage = pageCount - 1;
        const int page = app.gdsIssuePage;
        if (visible.empty()) {
            textMid(ui, issuePanel.x + issuePanel.w * 0.5f, (listTop + listBottom) * 0.5f,
                    "Проблем этой категории нет.", th.muted, 11, false);
        } else {
            const int first = page * pageSize;
            const int count = std::min(pageSize, (int)visible.size() - first);
            for (int row = 0; row < count; ++row) {
                const netlist::Issue& issue = *visible[(size_t)(first + row)];
                const float rowY = listTop + (float)row * rowH;
                const Rect chipRect{issuePanel.x + 14.0f, rowY + 10.0f, 76.0f, 20.0f};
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
                ui.chipCentered(chipRect, severityText, chipBg, chipFg, chipLine, 8);
                const float textX = chipRect.right() + 10.0f;
                const float textRight = issuePanel.right() - 14.0f - (issue.gdsUm.valid ? 88.0f : 0.0f);
                const std::string label = issueCategoryRu(issue.category);
                ui.dl->PushClipRect(ImVec2(textX, rowY + 4.0f), ImVec2(textRight, rowY + 26.0f), true);
                ui.text(textX, rowY + 7.0f, label.c_str(), th.ink, 9, true);
                const float labelW = ui.measure(label.c_str(), 9, true).x;
                ui.text(textX + labelW + 8.0f, rowY + 7.0f, issue.message.c_str(), th.muted, 9, false);
                ui.dl->PopClipRect();
                char locationBuffer[240];
                if (issue.gdsUm.valid) {
                    std::snprintf(locationBuffer, sizeof(locationBuffer),
                                  trFmt("bbox x=%.2f..%.2f, y=%.2f..%.2f мкм"), issue.gdsUm.x0, issue.gdsUm.x1,
                                  issue.gdsUm.y0, issue.gdsUm.y1);
                } else {
                    std::snprintf(locationBuffer, sizeof(locationBuffer), trFmt("обобщённое замечание"));
                }
                if (issue.channel > 0) {
                    const size_t length = std::strlen(locationBuffer);
                    std::snprintf(locationBuffer + length, sizeof(locationBuffer) - length,
                                  trFmt(" · канал %d"), issue.channel);
                }
                if (issue.via > 0) {
                    const size_t length = std::strlen(locationBuffer);
                    std::snprintf(locationBuffer + length, sizeof(locationBuffer) - length,
                                  " · via %d", issue.via);
                }
                if (issue.device > 0) {
                    const size_t length = std::strlen(locationBuffer);
                    std::snprintf(locationBuffer + length, sizeof(locationBuffer) - length,
                                  trFmt(" · устройство %d"), issue.device);
                }
                ui.dl->PushClipRect(ImVec2(textX, rowY + 26.0f), ImVec2(textRight, rowY + 48.0f), true);
                ui.text(textX, rowY + 31.0f, locationBuffer, th.dim, 8, false);
                ui.dl->PopClipRect();
                if (issue.gdsUm.valid) {
                    const int globalIndex = (int)(&issue - ex.issues.data());
                    if (ui.button({issuePanel.right() - 14.0f - 76.0f, rowY + 16.0f, 76.0f, 24.0f}, "Показать",
                                  ButtonStyle::Subtle, Icon::Target, true, 8, true)) {
                        showIssueIndex = globalIndex;
                    }
                }
                if (row + 1 < count) {
                    ui.lineH(issuePanel.x + 12.0f, issuePanel.right() - 12.0f, rowY + rowH,
                             th.lineSoft, 1.0f);
                }
            }
        }
        char pageBuffer[128];
        if (visible.empty()) {
            std::snprintf(pageBuffer, sizeof(pageBuffer), trFmt("Нет записей"));
        } else {
            std::snprintf(pageBuffer, sizeof(pageBuffer), trFmt("Страница %d из %d · всего %d"), page + 1,
                          pageCount, (int)visible.size());
        }
        ui.text(issuePanel.x + 14.0f, listBottom + 12.0f, pageBuffer, th.muted, 9, false);
        if (!visible.empty()) {
            const float nextW = 78.0f;
            const Rect nextRect{issuePanel.right() - 14.0f - nextW, listBottom + 5.0f, nextW, 28.0f};
            const Rect prevRect{nextRect.x - 8.0f - nextW, listBottom + 5.0f, nextW, 28.0f};
            if (ui.button(prevRect, "Назад", ButtonStyle::Default, Icon::ChevronLeft, page > 0, 9, true)) {
                if (page > 0) app.gdsIssuePage = page - 1;
            }
            if (ui.button(nextRect, "Вперёд", ButtonStyle::Default, Icon::ChevronRight,
                          page + 1 < pageCount, 9, true)) {
                if (page + 1 < pageCount) app.gdsIssuePage = page + 1;
            }
        }
        } else {
            // SPICE comparison tab: binding state, conflicts, wiring mismatches.
            const float listTop = issuePanel.y + 44.0f;
            const float listBottom = issuePanel.bottom() - 38.0f;
            if (!app.spiceLoaded) {
                const Rect hint{issuePanel.x + 16.0f, listTop, issuePanel.w - 32.0f, 64.0f};
                ui.panel(hint, th.panel3, 10.0f, th.lineSoft, 1.0f);
                ui.text(hint.x + 14.0f, hint.y + 10.0f, "SPICE-нетлист не загружен", th.ink, 11, true);
                ui.paragraph({hint.x + 14.0f, hint.y + 30.0f, hint.w - 28.0f, 32.0f},
                             "Загрузите .sp/.cdl с транзисторами: имена M<id> привязываются автоматически, "
                             "остальные устройства привязываются вручную на топологии.",
                             th.muted, 9, false);
                if (ui.button({hint.right() - 176.0f, hint.bottom() + 10.0f, 176.0f, 30.0f}, "Загрузить SPICE…",
                              ButtonStyle::Primary, Icon::Upload, true, 9, true)) {
                    const std::filesystem::path path = gdsio::pickSpiceFile();
                    if (!path.empty()) app.loadSpiceForExtraction(path);
                }
            } else {
                const spice::Comparison& cmp = app.spiceBinding.comparison();
                char summaryBuffer[192];
                std::snprintf(summaryBuffer, sizeof(summaryBuffer),
                              trFmt("%s · устройств %d · привязано %d · имён цепей %d · конфликтов %d · "
                              "расхождений проводки %d · типов %d"),
                              app.spiceSourceName.c_str(), (int)app.spiceNetlist.devices.size(), cmp.matched,
                              cmp.adoptedNets, (int)cmp.conflicts.size(), cmp.wiringMismatches, cmp.typeMismatches);
                ui.dl->PushClipRect(ImVec2(issuePanel.x + 14.0f, listTop),
                                    ImVec2(issuePanel.right() - 14.0f, listTop + 20.0f), true);
                ui.text(issuePanel.x + 14.0f, listTop, summaryBuffer, th.muted, 9, false);
                ui.dl->PopClipRect();
                const Rect autoRect{issuePanel.right() - 14.0f - 128.0f, listTop + 24.0f, 128.0f, 28.0f};
                if (ui.button(autoRect, "Автоподбор", ButtonStyle::Default, Icon::Wand, true, 9, true)) {
                    app.autoBindSpice();
                }
                char unboundBuffer[128];
                std::snprintf(unboundBuffer, sizeof(unboundBuffer),
                              trFmt("Без привязки: внешних %d · извлечённых %d"), cmp.unboundExternal, cmp.unboundExtract);
                ui.text(issuePanel.x + 14.0f, listTop + 30.0f, unboundBuffer, th.dim, 9, false);

                struct Row {
                    ImU32 color;
                    std::string title;
                    std::string detail;
                };
                std::vector<Row> rows;
                for (const spice::NameConflict& conflict : cmp.conflicts) {
                    std::string detail;
                    for (size_t i = 0; i < conflict.names.size(); ++i) {
                        if (i > 0) detail += " / ";
                        detail += conflict.names[i];
                    }
                    rows.push_back({th.chipCoralFg,
                                    conflict.netId > 0 ? "конфликт имени цепи " + conflict.extractionName
                                                       : "одно имя у нескольких цепей",
                                    detail});
                }
                for (const std::string& note : cmp.notes) {
                    rows.push_back({th.chipAmberFg, "замечание", note});
                }
                if (!app.spiceNetlist.warnings.empty()) {
                    rows.push_back({th.chipAmberFg, "предупреждения загрузки",
                                    trf("%d карт пропущено (папка отчёта)", (int)app.spiceNetlist.warnings.size())});
                }
                const float rowTop = listTop + 58.0f;
                const float rowH = 44.0f;
                const int maxRows = std::max(1, (int)((listBottom - 30.0f - rowTop) / rowH));
                int drawn = 0;
                for (const Row& row : rows) {
                    if (drawn >= maxRows) break;
                    const float rowY = rowTop + (float)drawn * rowH;
                    ui.dl->AddCircleFilled(ImVec2(issuePanel.x + 22.0f, rowY + 12.0f), 3.0f, row.color);
                    ui.dl->PushClipRect(ImVec2(issuePanel.x + 34.0f, rowY),
                                        ImVec2(issuePanel.right() - 14.0f, rowY + 20.0f), true);
                    ui.text(issuePanel.x + 34.0f, rowY + 2.0f, row.title.c_str(), th.ink, 9, true);
                    ui.dl->PopClipRect();
                    ui.dl->PushClipRect(ImVec2(issuePanel.x + 34.0f, rowY + 20.0f),
                                        ImVec2(issuePanel.right() - 14.0f, rowY + rowH), true);
                    ui.text(issuePanel.x + 34.0f, rowY + 22.0f, row.detail.c_str(), th.muted, 8, false);
                    ui.dl->PopClipRect();
                    ++drawn;
                }
                if (rows.empty()) {
                    textMid(ui, issuePanel.x + issuePanel.w * 0.5f, rowTop + 24.0f,
                            "Конфликтов и расхождений нет: привязка согласована.", th.muted, 10, false);
                } else if ((int)rows.size() > drawn) {
                    char moreBuffer[64];
                    std::snprintf(moreBuffer, sizeof(moreBuffer), trFmt("и ещё %d записей"), (int)rows.size() - drawn);
                    ui.text(issuePanel.x + 14.0f, listBottom + 6.0f, moreBuffer, th.muted, 9, false);
                }
            }
        }
    } else {
        const Rect panel{bodyX, bodyY, bodyW, std::max(160.0f, bodyBottom - bodyY)};
        ui.panel(panel, th.panel2, 12.0f, th.lineSoft, 1.0f);
        if (!app.gdsExtractionError.empty()) {
            ui.icon(Icon::Alert, {panel.x + 24.0f, panel.y + 24.0f, 22.0f, 22.0f}, th.chipCoralFg, 1.7f);
            ui.text(panel.x + 58.0f, panel.y + 20.0f, "Извлечение не выполнено", th.ink, 15, true);
            ui.paragraph({panel.x + 58.0f, panel.y + 48.0f, panel.w - 90.0f, panel.h - 70.0f},
                         app.gdsExtractionError.c_str(), th.chipCoralFg, 10, false);
        } else {
            ui.icon(Icon::Layers, {panel.x + 24.0f, panel.y + 24.0f, 22.0f, 22.0f}, th.accent, 1.7f);
            ui.text(panel.x + 58.0f, panel.y + 20.0f, "Нет данных GDS", th.ink, 15, true);
            ui.paragraph({panel.x + 58.0f, panel.y + 48.0f, panel.w - 90.0f, 120.0f},
                         "Нажмите «Открыть GDS…» и выберите GDSII-файл. Для извлечения нужны слои "
                         "diffusion, poly, metal и vias; слой pockets необязателен.",
                         th.muted, 10, false);
        }
    }

    ui.lineH(modal.x, modal.right(), footY, th.lineSoft, 1.0f);
    ui.icon(Icon::Info, {modal.x + 24.0f, footY + 23.0f, 13.0f, 13.0f}, th.muted, 1.3f);
    std::string hint;
    if (app.gdsExtractionDone) {
        hint = "Нетлист, SPICE и отчёты сохранены в data\\exports.";
    } else if (!app.gdsExtractionError.empty()) {
        hint = "Проверьте GDS и повторите извлечение.";
    } else {
        hint = "Откройте GDSII-файл для извлечения транзисторов и связей.";
    }
    const float reservedFooter = app.gdsExtractionDone ? 804.0f : 252.0f;
    ui.dl->PushClipRect(ImVec2(modal.x + 43.0f, footY + 8.0f),
                        ImVec2(modal.right() - 24.0f - reservedFooter, footY + footerH - 8.0f), true);
    ui.text(modal.x + 43.0f, footY + 21.0f, hint.c_str(), th.muted, 9, false);
    ui.dl->PopClipRect();

    const float buttonH = 34.0f;
    const float buttonY = footY + 12.0f;
    const float closeW = 96.0f;
    const float closeX = modal.right() - 24.0f - closeW;
    if (ui.button({closeX, buttonY, closeW, buttonH}, "Закрыть", ButtonStyle::Default, Icon::None,
                  true, 10, true)) {
        closeModal(ui);
    }
    float nextX = closeX - 8.0f;
    if (app.gdsExtractionDone) {
        const float folderW = 96.0f;
        if (ui.button({nextX - folderW, buttonY, folderW, buttonH}, "Папка", ButtonStyle::Default,
                      Icon::Folder, true, 10, true)) {
            shellOpenPath(app.gdsOutputs.issuesText.parent_path());
        }
        nextX -= folderW + 8.0f;
        const float listW = 112.0f;
        if (ui.button({nextX - listW, buttonY, listW, buttonH}, "Список", ButtonStyle::Default,
                      Icon::File, true, 10, true)) {
            shellOpenPath(app.gdsOutputs.issuesText);
        }
        nextX -= listW + 8.0f;
        const float topologyW = 162.0f;
        if (ui.button({nextX - topologyW, buttonY, topologyW, buttonH}, "На топологию", ButtonStyle::Default,
                      Icon::Target, true, 10, true)) {
            showIssuesOnTopology = true;
        }
        nextX -= topologyW + 8.0f;
        const float simulatorW = 150.0f;
        if (ui.button({nextX - simulatorW, buttonY, simulatorW, buttonH}, "В симулятор", ButtonStyle::Primary,
                      Icon::Activity, true, 10, true)) {
            showSimulator = true;
        }
        nextX -= simulatorW + 8.0f;
    }
    const float openW = 148.0f;
    if (ui.button({nextX - openW, buttonY, openW, buttonH}, "Открыть GDS…", ButtonStyle::Default,
                  Icon::Upload, true, 10, true)) {
        openGds = true;
    }
    ui.dl->PopClipRect();
    if (openGds) {
        app.openGdsAndExtractFromDialog();
    } else if (showIssueIndex >= 0) {
        showGdsExtractionOnTopology(ui, showIssueIndex);
    } else if (showIssuesOnTopology) {
        showGdsExtractionOnTopology(ui, -1);
    } else if (showSimulator) {
        showGdsExtractionInSimulator(ui);
    }
}

static void drawAgentsModal(UI& ui) {
    App& app = *ui.app;
    const Theme& th = *ui.th;
    const float mw = std::min(ui.W - 80.0f, 1180.0f);
    const float mh = std::min(ui.H - 70.0f, 690.0f);
    const Rect modal = centeredRect(ui, mw, mh);
    scrim(ui);
    ui.panel(modal, th.panel, 18.0f, th.line, 1.0f);
    ui.dl->PushClipRect(modal.min(), modal.max(), true);
    const float headerH = drawModalHeader(ui, modal, "API-СЛОЙ · ОЧЕРЕДЬ ЗАПРОСОВ", "Очередь агентов",
                                          "Заметки пользователя становятся задачами и хранятся в локальной очереди",
                                          Icon::Bot, "локальная очередь");
    const float footerH = 56.0f;
    const float bodyX = modal.x + 24.0f;
    const float bodyY = modal.y + headerH + 16.0f;
    const float bodyW = modal.w - 48.0f;
    const float bodyBottom = modal.bottom() - footerH - 12.0f;
    const float rightW = 360.0f;
    const float leftW = bodyW - rightW - 20.0f;
    const float rightX = bodyX + leftW + 20.0f;

    // Filter tabs.
    const char* tabNames[4] = {"Все", "В работе", "В очереди", "Готово"};
    const int tabCounts[4] = {(int)app.tasks.size(), app.taskCount("work"), app.taskCount("queue"), app.taskCount("done")};
    float tx = bodyX;
    const float tabsY = bodyY;
    for (int i = 0; i < 4; ++i) {
        char label[64];
        std::snprintf(label, sizeof(label), "%s %d", tabNames[i], tabCounts[i]);
        const float w = ui.measure(label, 10, true).x + 22.0f;
        const Rect tab{tx, tabsY, w, 28.0f};
        if (gAgentFilter == i) {
            ui.panel(tab, th.accentSoft, 8.0f, th.accentLine, 1.0f);
            ui.lineH(tab.x + 9.0f, tab.right() - 9.0f, tab.bottom() - 1.0f, th.accent, 2.0f);
        }
        textMid(ui, tab.x + 11.0f, tab.center().y, label, gAgentFilter == i ? th.ink : th.muted, 10, true);
        if (ui.hit(tab, true)) gAgentFilter = i;
        tx += tab.w + 5.0f;
    }
    textRightMid(ui, bodyX + leftW, tabsY + 14.0f, "локальная очередь", th.dim, 9, false);

    // Task list.
    const float listY = tabsY + 36.0f;
    const float itemH = 82.0f;
    const float itemGap = 8.0f;
    const int capacity = std::max(1, (int)std::floor((bodyBottom - listY + itemGap) / (itemH + itemGap)));
    std::vector<const AgentTask*> visible;
    for (const auto& task : app.tasks) {
        const bool match = gAgentFilter == 0 ||
            (gAgentFilter == 1 && task.status == "work") ||
            (gAgentFilter == 2 && task.status == "queue") ||
            (gAgentFilter == 3 && task.status == "done");
        if (match) visible.push_back(&task);
    }
    float iy = listY;
    int drawn = 0;
    for (const AgentTask* task : visible) {
        if (drawn >= capacity - 1 && (int)visible.size() > capacity) break;
        if (iy + itemH > bodyBottom) break;
        const Rect item{bodyX, iy, leftW, itemH};
        const bool work = task->status == "work";
        const bool done = task->status == "done";
        const ImU32 lineColor = work ? th.chipGreenLine : done ? th.lineSoft : th.chipAmberLine;
        const ImU32 bg = done ? withAlpha(th.panel3, 0.6f) : th.panel2;
        const ImU32 fg = done ? th.muted : th.ink;
        ui.panel(item, bg, 11.0f, th.lineSoft, 1.0f);
        ui.dl->AddRectFilled(ImVec2(item.x, item.y + 11.0f), ImVec2(item.x + 3.0f, item.bottom() - 11.0f),
                             work ? th.chipGreenFg : done ? th.line : th.chipAmberFg, 1.5f);
        const ImU32 statusBg = work ? th.chipGreenBg : done ? th.chipGrayBg : th.chipAmberBg;
        const ImU32 statusFg = work ? th.chipGreenFg : done ? th.chipGrayFg : th.chipAmberFg;
        const ImU32 statusLine = work ? th.chipGreenLine : done ? th.chipGrayLine : th.chipAmberLine;
        const char* label = taskStatusLabel(task->status);
        const float tagW = ui.measure(label, 8, true).x + 22.0f;
        const Rect statusRect{item.x + 11.0f, item.y + 8.0f, tagW, 19.0f};
        ui.panel(statusRect, statusBg, 5.0f, statusLine, 1.0f);
        ui.dl->AddCircleFilled(ImVec2(statusRect.x + 8.0f, statusRect.center().y), 2.0f, statusFg);
        textMid(ui, statusRect.x + 14.0f, statusRect.center().y, label, statusFg, 8, true);
        char idText[24];
        std::snprintf(idText, sizeof(idText), "#A-%d", task->id);
        textMid(ui, statusRect.right() + 8.0f, statusRect.center().y, idText, th.dim, 9, true);
        textRightMid(ui, item.right() - 12.0f, statusRect.center().y, task->time.c_str(), th.dim, 9, false);
        ui.dl->PushClipRect(ImVec2(item.x + 11.0f, item.y + 28.0f), ImVec2(item.right() - 10.0f, item.y + 48.0f), true);
        ui.text(item.x + 11.0f, item.y + 29.0f, tr(task->title.c_str()), fg, 12, true);
        ui.dl->PopClipRect();
        ui.dl->PushClipRect(ImVec2(item.x + 11.0f, item.y + 45.0f), ImVec2(item.right() - 10.0f, item.y + 64.0f), true);
        ui.text(item.x + 11.0f, item.y + 47.0f, tr(task->desc.c_str()), th.muted, 9, false);
        ui.dl->PopClipRect();
        float mx = item.x + 11.0f;
        if (!task->tag.empty()) {
            const char* tag = task->tag.c_str();
            const float tw = ui.measure(tag, 8, true).x + 14.0f;
            ui.chipCentered({mx, item.y + 62.0f, tw, 17.0f}, tag, th.panel3, th.muted, th.lineSoft, 8);
            mx += tw + 5.0f;
        }
        if (!task->context.empty()) {
            // Machine contexts (netlist references) show a compact hint; the
            // full JSON stays in data/agent_queue.txt for the agent.
            const bool machineContext = task->context.rfind("{\"schema\"", 0) == 0;
            ui.dl->PushClipRect(ImVec2(mx, item.y + 60.0f), ImVec2(item.right() - 100.0f, item.y + 80.0f), true);
            textMid(ui, mx, item.y + 70.0f,
                    machineContext ? "прикреплена ссылка на элемент нетлиста (JSON в очереди)"
                                   : task->context.c_str(),
                    th.dim, 8, false);
            ui.dl->PopClipRect();
        }
        if (!task->agent.empty() && task->agent != "—") {
            textRightMid(ui, item.right() - 10.0f, item.y + 70.0f, task->agent.c_str(), th.dim, 8, false);
        }
        (void)lineColor;
        iy += itemH + itemGap;
        ++drawn;
    }
    if (visible.empty()) {
        ui.icon(Icon::Queue, {bodyX + leftW * 0.5f - 16.0f, listY + 34.0f, 32.0f, 32.0f}, th.dim, 1.5f);
        textMid(ui, bodyX + leftW * 0.5f, listY + 82.0f, "В этой категории пока нет задач", th.muted, 11, true);
    } else if ((int)visible.size() > drawn) {
        char more[64];
        std::snprintf(more, sizeof(more), trFmt("и ещё %d задач(и) в очереди"), (int)visible.size() - drawn);
        ui.text(bodyX + 8.0f, bodyBottom - 18.0f, more, th.dim, 9, false);
    }

    // New note composer.
    ui.text(rightX, bodyY, "Новая заметка", th.ink, 13, true);
    const ImVec2 nt = ui.measure("Новая заметка", 13, true);
    ui.text(rightX + nt.x + 9.0f, bodyY + 4.0f, "попадёт в очередь", th.dim, 9, false);
    const float composerY = bodyY + 27.0f;
    const float composerH = 242.0f;
    const Rect composer{rightX, composerY, rightW, composerH};
    ui.panel(composer, th.panel2, 12.0f, th.line, 1.0f);
    {
        const float ix = composer.x + 11.0f;
        const float iw = composer.w - 22.0f;
        float y = composer.y + 10.0f;
        float chipX = ix;
        drawChipInRow(ui, chipX, y + 10.0f, App::objectName(app.layout), th.panel3, th.muted, th.lineSoft, 8, 20.0f, 4.0f);
        drawChipInRow(ui, chipX, y + 10.0f, App::objectCoords(app.layout), th.panel3, th.muted, th.lineSoft, 8, 20.0f, 4.0f);
        y += 27.0f;
        ImGui::PushID("agentNote");
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f, 7.0f));
        ImGui::SetCursorScreenPos(ImVec2(ix, y));
        if (!gAgentNoteSeeded) {
            std::snprintf(gAgentNoteBuffer, sizeof(gAgentNoteBuffer), "%s",
                          tr("Проверить, что DB0 соединён с pad через via на m1. Отметить все переходы, где цвет виаса не совпадает с VDD/GND."));
            gAgentNoteSeeded = true;
        }
        ImGui::InputTextMultiline("##note", gAgentNoteBuffer, sizeof(gAgentNoteBuffer), ImVec2(iw, 82.0f));
        ImGui::PopStyleVar();
        ImGui::PopID();
        y += 90.0f;
        // Task type cycler.
        static const char* types[4] = {"идентификация слоя", "проверка соединений", "проверка карманов", "своя задача"};
        textMid(ui, ix, y + 14.0f, "Тип", th.muted, 9, false);
        const Rect typeRect{ix + 34.0f, y, iw - 34.0f, 29.0f};
        const bool typeClicked = ui.button(typeRect, app.agentType.c_str(), ButtonStyle::Default, Icon::ChevronDown, true, 9, true);
        if (typeClicked) {
            int idx = 0;
            for (int i = 0; i < 4; ++i) if (app.agentType == types[i]) idx = i;
            app.agentType = types[(idx + 1) % 4];
        }
        (void)types;
        y += 37.0f;
        const Rect checkRect{ix, y + 3.0f, 15.0f, 15.0f};
        if (ui.checkbox(checkRect, app.agentAttach, th.accent, th.line, th.panel3, true)) {
            app.agentAttach = !app.agentAttach;
        }
        textMid(ui, ix + 23.0f, y + 11.0f, "Прикрепить выделенный элемент", th.muted, 9, false);
        y += 28.0f;
        if (ui.button({ix, y, iw, 34.0f}, "Поставить в очередь", ButtonStyle::Primary, Icon::Plus, true, 11, true)) {
            const std::string text = trimCopy(gAgentNoteBuffer);
            if (text.empty()) {
                app.showToast("Введите текст заметки");
            } else {
                app.agentNote = text;
                app.addAgentNote();
                gAgentNoteBuffer[0] = '\0';
            }
        }
        app.agentAttach = app.agentAttach; // state is intentionally kept between additions
    }

    // Local queue / API info.
    const float infoY = composer.bottom() + 12.0f;
    const float infoH = std::min(bodyBottom - infoY, 174.0f);
    const Rect api{rightX, infoY, rightW, std::max(80.0f, infoH)};
    ui.panel(api, th.panel, 12.0f, th.lineSoft, 1.0f);
    {
        const float ix = api.x + 12.0f;
        const Rect mark{ix, api.y + 11.0f, 27.0f, 27.0f};
        ui.panel(mark, th.chipBlueBg, 8.0f, th.chipBlueLine, 1.0f);
        ui.icon(Icon::Bot, {mark.x + 7.0f, mark.y + 7.0f, 13.0f, 13.0f}, th.chipBlueFg, 1.5f);
        ui.text(mark.right() + 8.0f, api.y + 10.0f, "Очередь хранится локально", th.ink, 11, true);
        ui.text(mark.right() + 8.0f, api.y + 25.0f, "data/agent_queue.txt · без внешнего агента", th.dim, 8, false);
        const float rowY = api.y + 48.0f;
        auto infoRow = [&](float y, const char* k, const char* v) {
            ui.lineH(ix, api.right() - 12.0f, y, th.lineSoft, 1.0f);
            textMid(ui, ix, y + 13.0f, k, th.dim, 9, false);
            textRightMid(ui, api.right() - 12.0f, y + 13.0f, v, th.muted, 9, true);
        };
        infoRow(rowY, "Всего задач", std::to_string(app.tasks.size()).c_str());
        infoRow(rowY + 25.0f, "В работе / в очереди", (std::to_string(app.taskCount("work")) + " / " + std::to_string(app.taskCount("queue"))).c_str());
        infoRow(rowY + 50.0f, "HTTP API", "следующий этап");
        ui.text(ix, api.bottom() - 20.0f, "Заметка сохраняется сразу и видна в файле очереди.", th.dim, 8, false);
    }

    // Footer.
    const float footY = modal.bottom() - footerH;
    ui.lineH(modal.x, modal.right(), footY, th.lineSoft, 1.0f);
    ui.icon(Icon::Info, {modal.x + 24.0f, footY + 21.0f, 13.0f, 13.0f}, th.muted, 1.3f);
    ui.text(modal.x + 43.0f, footY + 19.0f, "Заметка = задача. Она остаётся в очереди до выполнения.", th.muted, 10, false);
    textRightMid(ui, modal.right() - 24.0f - 146.0f - 12.0f, footY + 26.0f,
                 trf("%d в работе · %d в очереди", app.taskCount("work"), app.taskCount("queue")).c_str(),
                 th.muted, 10, false);
    if (ui.button({modal.right() - 24.0f - 146.0f, footY + 11.0f, 146.0f, 34.0f}, "Очистить выполненные",
                  ButtonStyle::Default, Icon::Trash, app.taskCount("done") > 0, 10, true)) {
        app.tasks.erase(std::remove_if(app.tasks.begin(), app.tasks.end(),
                                       [](const AgentTask& t) { return t.status == "done"; }), app.tasks.end());
        app.saveQueue();
        app.showToast("Выполненные задачи удалены");
    }
    ui.dl->PopClipRect();
}

// -----------------------------------------------------------------------------
// Scenario editor
// -----------------------------------------------------------------------------

static void drawScenarioModal(UI& ui) {
    App& app = *ui.app;
    const Theme& th = *ui.th;
    const float mw = std::min(ui.W - 100.0f, 700.0f);
    const float mh = std::min(ui.H - 80.0f, 650.0f);
    const Rect modal = centeredRect(ui, mw, mh);
    scrim(ui);
    ui.panel(modal, th.panel, 18.0f, th.line, 1.0f);
    ui.dl->PushClipRect(modal.min(), modal.max(), true);
    const float headerH = drawModalHeader(ui, modal, "ИСТОЧНИКИ ВОЗДЕЙСТВИЙ", "Сценарий воздействий",
                                          app.netSimActive
                                              ? "CLK / RESET / NMI / PA управляют узлами, выбранными в «Подключениях»"
                                              : "Правила применяются с шага симуляции. Модель можно сохранить в файл .stim и загрузить обратно.",
                                          Icon::Sliders);
    const float footerH = 56.0f;
    const float bodyX = modal.x + 24.0f;
    const float bodyW = modal.w - 48.0f;
    float y = modal.y + headerH + 16.0f;
    const float footY = modal.bottom() - footerH;
    auto slider = [&](float x, float yy, float w, int* value, int lo, int hi, const char* id) {
        ImGui::PushID(id);
        ImGui::SetCursorScreenPos(ImVec2(x, yy));
        ImGui::SetNextItemWidth(w);
        const bool changed = ImGui::SliderInt("##s", value, lo, hi, "%d");
        ImGui::PopID();
        return changed;
    };
    if (app.rules.empty()) {
        // Empty stimulus model: prompt to add rules or load a .stim file.
        const float cx = modal.x + modal.w * 0.5f;
        const float ey = y + 48.0f;
        ui.icon(Icon::Sliders, {cx - 9.0f, ey, 18.0f, 18.0f}, th.muted, 1.7f);
        ui.textAligned({modal.x + 24.0f, ey + 32.0f, modal.w - 48.0f, 22.0f}, tr("Модель воздействия пуста"), th.ink, 12, true, 0.5f, 0.5f);
        ui.paragraph({modal.x + 70.0f, ey + 62.0f, modal.w - 140.0f, 40.0f},
                     tr("Добавьте правила вручную или загрузите их из файла .stim."), th.muted, 10, false);
        const float bw = 210.0f;
        if (ui.button({cx - bw - 5.0f, ey + 108.0f, bw, 34.0f}, tr("Добавить правило"), ButtonStyle::Primary, Icon::None, true, 10, true)) {
            app.addScenarioRule();
        }
        if (ui.button({cx + 5.0f, ey + 108.0f, bw, 34.0f}, tr("Загрузить из файла…"), ButtonStyle::Default, Icon::None, true, 10, true)) {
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
    for (auto& rule : app.rules) {
        const bool twoRows = rule.id == "pa" || rule.id == "nmi";
        const float cardH = twoRows ? 100.0f : 72.0f;
        const Rect card{bodyX, y, bodyW, cardH};
        ui.panel(card, th.panel2, 11.0f, th.lineSoft, 1.0f);
        const Rect toggleRect{card.x + 13.0f, card.y + 12.0f, 30.0f, 18.0f};
        if (ui.toggle(toggleRect, rule.enabled, true)) {
            rule.enabled = !rule.enabled;
        }
        ui.text(card.x + 53.0f, card.y + 10.0f, (rule.name + " · " + rule.kind).c_str(), th.ink, 11, true);
        ui.text(card.x + 53.0f, card.y + 27.0f, rule.desc.c_str(), th.muted, 9, false);
        // Time pill and the per-rule remove button at the right.
        std::string time = rule.id == "clk" ? "∞" : ("шаг " + std::to_string(rule.step));
        const float tw = ui.measure(time.c_str(), 9, true).x + 14.0f;
        ui.chipCentered({card.right() - 12.0f - tw - 30.0f, card.y + 12.0f, tw, 20.0f}, time.c_str(), th.panel3, th.muted, th.lineSoft, 9);
        if (ui.iconButton({card.right() - 12.0f - 26.0f, card.y + 10.0f, 26.0f, 26.0f}, Icon::Trash, th.muted, th.hover)) {
            app.removeScenarioRule(rule.id);
            break; // the rules vector changed — leave the loop this frame
        }
        bool changed = false;
        const float ctrlY = card.y + (twoRows ? 45.0f : 48.0f);
        if (rule.id == "clk") {
            textMid(ui, card.x + 53.0f, ctrlY + 7.0f, "Период", th.dim, 9, false);
            changed |= slider(card.x + 110.0f, ctrlY - 3.0f, 190.0f, &rule.period, 1, 8, "clkPeriod");
            textMid(ui, card.x + 312.0f, ctrlY + 7.0f, trf("%d %s", rule.period, rule.period % 10 == 1 && rule.period % 100 != 11
                                                     ? tr("шаг")
                                                     : (rule.period % 10 >= 2 && rule.period % 10 <= 4 &&
                                                                (rule.period % 100 < 10 || rule.period % 100 >= 20)
                                                             ? tr("шага")
                                                             : tr("шагов")))
                         .c_str(), th.muted, 9, false);
        } else if (rule.id == "reset") {
            textMid(ui, card.x + 53.0f, ctrlY + 7.0f, "Снять на шаге", th.dim, 9, false);
            changed |= slider(card.x + 150.0f, ctrlY - 3.0f, 190.0f, &rule.step, 0, 30, "resetStep");
        } else if (rule.id == "pa") {
            textMid(ui, card.x + 53.0f, ctrlY + 7.0f, "Шаг", th.dim, 9, false);
            changed |= slider(card.x + 90.0f, ctrlY - 3.0f, 190.0f, &rule.step, 0, 40, "paStep");
            textMid(ui, card.x + 53.0f, ctrlY + 35.0f, "Значение", th.dim, 9, false);
            changed |= slider(card.x + 110.0f, ctrlY + 25.0f, 190.0f, &rule.value, 0, 255, "paValue");
            char hex[16];
            std::snprintf(hex, sizeof(hex), "0x%02X", rule.value & 0xFF);
            textMid(ui, card.x + 312.0f, ctrlY + 35.0f, hex, th.muted, 9, false);
        } else if (rule.id == "nmi") {
            textMid(ui, card.x + 53.0f, ctrlY + 7.0f, "Шаг", th.dim, 9, false);
            changed |= slider(card.x + 90.0f, ctrlY - 3.0f, 190.0f, &rule.step, 0, 80, "nmiStep");
            textMid(ui, card.x + 53.0f, ctrlY + 35.0f, "Длительность", th.dim, 9, false);
            changed |= slider(card.x + 140.0f, ctrlY + 25.0f, 190.0f, &rule.duration, 1, 4, "nmiDuration");
        }
        if (changed) app.refreshScenarioDescriptions();
        y += cardH + 10.0f;
    }
    const Rect note{bodyX, y, bodyW, 44.0f};
    if (note.bottom() < footY - 6.0f) {
        ui.panel(note, th.panel3, 10.0f, th.lineSoft, 1.0f);
        ui.icon(Icon::Info, {note.x + 11.0f, note.y + 14.0f, 14.0f, 14.0f}, th.accent, 1.4f);
        ui.text(note.x + 33.0f, note.y + 13.0f,
                app.netSimActive ? tr("Изменения вступают в силу со следующего шага. Сопоставление входов — в «Подключениях».")
                                 : tr("Изменения вступают в силу со следующего шага."),
                th.muted, 9, false);
    }
    ui.lineH(modal.x, modal.right(), footY, th.lineSoft, 1.0f);
    if (ui.button({modal.x + 24.0f, footY + 11.0f, 132.0f, 34.0f}, "Сбросить сценарий", ButtonStyle::Default, Icon::Reset, true, 10, true)) {
        app.resetScenario();
        app.refreshScenarioDescriptions();
        app.showToast("Сценарий сброшен");
    }
    if (ui.button({modal.x + 24.0f + 136.0f, footY + 11.0f, 96.0f, 34.0f}, "Очистить", ButtonStyle::Default, Icon::Trash,
                  !app.rules.empty(), 10, true)) {
        app.rules.clear();
        app.refreshScenarioDescriptions();
    }
    if (ui.button({modal.right() - 24.0f - 92.0f - 8.0f - 150.0f - 8.0f - 150.0f, footY + 11.0f, 150.0f, 34.0f},
                  "Загрузить из файла…", ButtonStyle::Default, Icon::None, true, 10, true)) {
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
    if (ui.button({modal.right() - 24.0f - 92.0f - 8.0f - 150.0f, footY + 11.0f, 150.0f, 34.0f},
                  "Сохранить в файл…", ButtonStyle::Default, Icon::Save, true, 10, true)) {
        const std::filesystem::path suggested = app.scenarioFile.empty()
            ? std::filesystem::path("scenario.stim")
            : app.scenarioFile;
        const std::filesystem::path path = gdsio::pickStimulusSaveFile(suggested);
        if (!path.empty()) {
            if (app.saveScenario(path)) {
                app.showToast(trf("Сценарий сохранён: %s", path.filename().string().c_str()));
            } else {
                app.showToast(tr("Не удалось сохранить сценарий"));
            }
        }
    }
    if (ui.button({modal.right() - 24.0f - 92.0f, footY + 11.0f, 92.0f, 34.0f}, "Готово", ButtonStyle::Primary, Icon::Check, true, 10, true)) {
        closeModal(ui);
    }
    ui.dl->PopClipRect();
}

// -----------------------------------------------------------------------------
// Netlist runtime connection (power / inputs)
// -----------------------------------------------------------------------------

static void drawNetlistMappingModal(UI& ui) {
    App& app = *ui.app;
    const Theme& th = *ui.th;
    const float mw = std::min(ui.W - 70.0f, 1040.0f);
    const float mh = std::min(ui.H - 64.0f, 800.0f);
    const Rect modal = centeredRect(ui, mw, mh);
    scrim(ui);
    ui.panel(modal, th.panel, 18.0f, th.line, 1.0f);
    ui.dl->PushClipRect(modal.min(), modal.max(), true);

    if (app.netInputCandidates.empty() && app.gdsExtractionDone) {
        app.refreshNetlistMappingCandidates();
    }
    const netlist::Extraction& ex = app.gdsExtraction;
    char subtitle[256] = {};
    std::snprintf(subtitle, sizeof(subtitle), trFmt("%s · %s · %d транзисторов · подключение эвристическое"),
                  app.gdsExtractionName.c_str(), ex.cellName.c_str(), ex.counts.transistors);
    const float headerH = drawModalHeader(ui, modal, "СИМУЛЯЦИЯ НЕТЛИСТА", "Подключение питания и входов",
                                          subtitle, Icon::Sliders, "эвристика");
    const float footerH = 58.0f;
    const float footY = modal.bottom() - footerH;
    const float bodyX = modal.x + 24.0f;
    const float bodyW = modal.w - 48.0f;
    float y = modal.y + headerH + 12.0f;

    netsim::Mapping& draft = app.netMappingDraft;
    int* fields[13] = {
        &draft.vddNet, &draft.vssNet, &draft.clkNet, &draft.resetNet, &draft.nmiNet,
        &draft.busNets[0], &draft.busNets[1], &draft.busNets[2], &draft.busNets[3],
        &draft.busNets[4], &draft.busNets[5], &draft.busNets[6], &draft.busNets[7],
    };
    const char* labels[13] = {
        "VDD (+)", "VSS (−)", "CLK", "RESET", "NMI",
        "PA0", "PA1", "PA2", "PA3", "PA4", "PA5", "PA6", "PA7",
    };
    const std::vector<netsim::Candidate>* lists[13] = {
        &app.netVddCandidates, &app.netVssCandidates,
        &app.netInputCandidates, &app.netInputCandidates, &app.netInputCandidates,
        &app.netInputCandidates, &app.netInputCandidates, &app.netInputCandidates,
        &app.netInputCandidates, &app.netInputCandidates, &app.netInputCandidates,
        &app.netInputCandidates, &app.netInputCandidates,
    };

    auto usedByOtherRole = [&](int net, const int* field) {
        if (net <= 0) return false;
        for (int* other : fields) {
            if (other != field && *other == net) return true;
        }
        return false;
    };
    auto cycleField = [&](int index, int direction) {
        int* field = fields[index];
        const std::vector<netsim::Candidate>& list = *lists[index];
        if (list.empty()) return;
        int owner = -1;
        for (int i = 0; i < (int)list.size(); ++i) {
            if (list[(size_t)i].net == *field) {
                owner = i;
                break;
            }
        }
        const int size = (int)list.size();
        for (int attempt = 0; attempt < size; ++attempt) {
            if (owner < 0) owner = direction > 0 ? 0 : size - 1;
            else owner = (owner + direction + size) % size;
            const int net = list[(size_t)owner].net;
            if (!usedByOtherRole(net, field)) {
                *field = net;
                return;
            }
        }
    };
    auto drawRoleRow = [&](int index, float rowY) {
        const float rowH = 28.0f;
        const Rect row{bodyX, rowY, bodyW, rowH};
        const bool selected = app.netMappingRole == index;
        ui.panel(row, selected ? th.accentSoft : th.panel2, 7.0f,
                 selected ? th.accentLine : th.lineSoft, 1.0f);
        if (ui.hit({row.x, row.y, row.w - 78.0f, row.h}, true)) {
            app.netMappingRole = index;
            app.netMappingEntry = *fields[index];
        }
        ui.text(row.x + 11.0f, row.y + 8.0f, labels[index], th.ink2, 10, true);
        const int net = *fields[index];
        char netBuffer[24];
        if (net > 0) {
            std::snprintf(netBuffer, sizeof(netBuffer), "N%d", net);
        } else {
            std::snprintf(netBuffer, sizeof(netBuffer), "—");
        }
        ui.text(row.x + 100.0f, row.y + 8.0f, netBuffer, net > 0 ? th.accent : th.dim, 10, true);
        const netsim::Candidate* chosen = nullptr;
        for (const netsim::Candidate& candidate : *lists[index]) {
            if (candidate.net == net) {
                chosen = &candidate;
                break;
            }
        }
        if (chosen) {
            char statsBuffer[128];
            std::snprintf(statsBuffer, sizeof(statsBuffer), "S/D %d · G %d · n %d · p %d · taps %d",
                          chosen->terminals, chosen->gates, chosen->nmos, chosen->pmos, chosen->taps);
            ui.dl->PushClipRect(ImVec2(row.x + 170.0f, row.y + 2.0f),
                                ImVec2(row.right() - 96.0f, row.bottom() - 2.0f), true);
            ui.text(row.x + 170.0f, row.y + 9.0f, statsBuffer, th.muted, 9, false);
            ui.dl->PopClipRect();
        } else if (net > 0) {
            ui.text(row.x + 170.0f, row.y + 9.0f, "вне списка кандидатов", th.dim, 9, false);
        } else {
            ui.text(row.x + 170.0f, row.y + 9.0f, "не задано", th.dim, 9, false);
        }
        const Rect prevRect{row.right() - 68.0f, row.y + 2.0f, 28.0f, 24.0f};
        const Rect nextRect{row.right() - 36.0f, row.y + 2.0f, 28.0f, 24.0f};
        if (ui.button(prevRect, "", ButtonStyle::Default, Icon::ChevronLeft, true, 9, true)) {
            cycleField(index, -1);
            app.netMappingRole = index;
            app.netMappingEntry = *fields[index];
        }
        if (ui.button(nextRect, "", ButtonStyle::Default, Icon::ChevronRight, true, 9, true)) {
            cycleField(index, 1);
            app.netMappingRole = index;
            app.netMappingEntry = *fields[index];
        }
    };

    ui.text(modal.x + 24.0f, y, "ПИТАНИЕ", th.dim, 9, true);
    y += 18.0f;
    drawRoleRow(0, y);
    y += 30.0f;
    drawRoleRow(1, y);
    y += 38.0f;
    ui.text(modal.x + 24.0f, y, "ВХОДЫ СЦЕНАРИЯ", th.dim, 9, true);
    y += 18.0f;
    for (int i = 2; i < 13; ++i) {
        drawRoleRow(i, y);
        y += 30.0f;
    }
    y += 8.0f;

    if (y + 42.0f < footY - 4.0f) {
        const Rect toggle1{bodyX, y, bodyW, 40.0f};
        toggleRow(ui, toggle1, "Незаданные gate-only входы притягивать к 0",
                  "Затворы без роли получают сильный 0; выключите, чтобы оставить их плавающими.",
                  draft.tieUnmappedInputsLow);
        y += 44.0f;
    }
    if (y + 42.0f < footY - 4.0f) {
        const Rect toggle2{bodyX, y, bodyW, 40.0f};
        toggleRow(ui, toggle2, "Gate-tied NMOS как depletion-нагрузки",
                  "Считать такие транзисторы слабыми pull-up/pull-down к выбранному питанию.",
                  draft.depletionLoads);
        y += 44.0f;
    }
    y += 12.0f;
    if (y + 34.0f < footY - 4.0f) {
        char entryLabel[96];
        std::snprintf(entryLabel, sizeof(entryLabel), trFmt("Узел для %s (1…%d):"), labels[app.netMappingRole],
                      app.netSim.netCount());
        ui.text(bodyX, y + 6.0f, entryLabel, th.muted, 9, false);
        ImGui::PushID("netMappingEntry");
        ImGui::SetCursorScreenPos(ImVec2(bodyX + 210.0f, y - 1.0f));
        ImGui::SetNextItemWidth(96.0f);
        ImGui::InputInt("##net", &app.netMappingEntry, 1, 16);
        ImGui::PopID();
        if (ui.button({bodyX + 316.0f, y, 112.0f, 28.0f}, "Назначить", ButtonStyle::Default, Icon::Check, true, 9, true)) {
            const int net = app.netMappingEntry;
            if (net < 0 || net > app.netSim.netCount()) {
                app.showToast("Номер узла вне диапазона нетлиста");
            } else if (usedByOtherRole(net, fields[app.netMappingRole])) {
                app.showToast("Этот узел уже назначен другой роли");
            } else {
                *fields[app.netMappingRole] = net;
                app.showToast(net > 0 ? trf("Узел N%d назначен", net) : "Роль очищена");
            }
        }
        y += 34.0f;
    }
    if (y + 32.0f < footY - 4.0f) {
        ui.text(bodyX, y + 2.0f, "Клик по строке выбирает роль; зонды волн подбираются автоматически по активности.",
                th.dim, 9, false);
        ui.text(bodyX, y + 16.0f, "Число 0 в поле номера узла очищает роль.", th.dim, 9, false);
        y += 36.0f;
    }

    ui.lineH(modal.x, modal.right(), footY, th.lineSoft, 1.0f);
    if (ui.button({modal.x + 24.0f, footY + 11.0f, 150.0f, 34.0f}, "Автоподбор", ButtonStyle::Default,
                  Icon::Wand, true, 10, true)) {
        app.netMappingDraft = netsim::autoMapping(app.gdsExtraction);
        app.netMappingEntry = *fields[app.netMappingRole];
        app.showToast("Питание и входы выбраны автоматически");
    }
    if (ui.button({modal.right() - 24.0f - 114.0f, footY + 11.0f, 114.0f, 34.0f}, "Применить",
                  ButtonStyle::Primary, Icon::Check, true, 10, true)) {
        std::string error;
        if (!app.applyNetlistMapping(app.netMappingDraft, error)) {
            app.showToast(error.empty() ? "Не удалось применить подключение" : error);
        } else {
            app.showToast("Подключение применено; симуляция перезапущена");
            closeModal(ui);
        }
    }
    if (ui.button({modal.right() - 24.0f - 114.0f - 8.0f - 90.0f, footY + 11.0f, 90.0f, 34.0f}, "Отмена",
                  ButtonStyle::Default, Icon::None, true, 10, true)) {
        closeModal(ui);
    }
    ui.dl->PopClipRect();
}

void drawModal(UI& ui) {
    if (!ui.app) return;
    switch (ui.app->modal) {
        case ModalKind::Settings: drawSettingsModal(ui); break;
        case ModalKind::Wizard: drawWizardModal(ui); break;
        case ModalKind::Agents: drawAgentsModal(ui); break;
        case ModalKind::Scenario: drawScenarioModal(ui); break;
        case ModalKind::Netlist: drawNetlistModal(ui); break;
        case ModalKind::SimMapping: drawNetlistMappingModal(ui); break;
        default: break;
    }
}
