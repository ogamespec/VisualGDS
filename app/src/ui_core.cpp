#include "ui_core.h"

#include "gds.h"
#include "gds_view.h"
#include "i18n.h"

#include <algorithm>
#include <cmath>
#include <cfloat>
#include <cstdlib>
#include <cstring>
#include <vector>

// The layouts are authored in compact logical pixels. Rasterise and draw every
// text style a little larger so labels stay readable on laptop displays while
// keeping the existing geometry and hit targets unchanged.
static int fontPixelSize(int designSize) {
    return designSize + 3;
}

ImU32 hexColor(uint32_t rgb, int alpha) {
    return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, alpha);
}

ImU32 withAlpha(ImU32 color, float factor) {
    factor = std::clamp(factor, 0.0f, 1.0f);
    const int a = (int)(((color >> 24) & 0xFF) * factor);
    return (color & 0x00FFFFFFu) | ((ImU32)a << 24);
}

ImU32 mixColor(ImU32 a, ImU32 b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    const int ar = a & 0xFF, ag = (a >> 8) & 0xFF, ab = (a >> 16) & 0xFF, aa = (a >> 24) & 0xFF;
    const int br = b & 0xFF, bg = (b >> 8) & 0xFF, bb = (b >> 16) & 0xFF, ba = (b >> 24) & 0xFF;
    return IM_COL32((int)(ar + (br - ar) * t), (int)(ag + (bg - ag) * t),
                    (int)(ab + (bb - ab) * t), (int)(aa + (ba - aa) * t));
}

std::string issueCategoryRu(const std::string& category) {
    if (category == "gds_loader") return tr("Загрузчик GDS");
    if (category == "text_labels_unmapped") return tr("Текстовые метки GDS");
    if (category == "layer_missing") return tr("Отсутствует слой");
    if (category == "channel_terminal_count") return tr("Неверное число областей diffusion");
    if (category == "channel_without_poly") return tr("Канал без poly");
    if (category == "via_unconnected") return tr("Via без проводящих слоёв");
    if (category == "via_channel_overlap") return tr("Metal-via частично на канале");
    if (category == "via_poly_diffusion") return tr("Контакт poly-diffusion без metal");
    if (category == "via_poly_only") return tr("Via только на poly");
    if (category == "via_metal_only") return tr("Via только на metal");
    if (category == "via_ambiguous") return tr("Неоднозначный контакт via");
    if (category == "via_rail_conflict") return tr("Контакт под VDD и GND");
    if (category == "vdd_gnd_short") return tr("Замыкание VDD–GND");
    if (category == "device_source_drain_tied") return tr("Исток и сток в одной цепи");
    if (category == "buried_contacts") return tr("Buried-контакты");
    if (category == "metal_contacts") return tr("Metal-контакты");
    if (category == "diffusion_taps") return tr("Контакты только к diffusion");
    if (category == "poly_diffusion_contacts") return tr("Контакты poly-diffusion");
    if (category == "gate_tied_devices") return tr("Затвор соединён с истоком/стоком");
    if (category == "depletion_candidates") return tr("Кандидаты в depletion");
    if (category == "depletion_pullups") return tr("Depletion-подтяжки (резисторы)");
    if (category == "supplies_and_ports") return tr("VDD/VSS и порты");
    if (category == "isolated_nets") return tr("Изолированные цепи");
    return category;
}

Theme themeFor(int layout) {
    Theme t;
    if (layout == 1) {
        t.light = true;
        t.bg = hexColor(0xF2EEE7);
        t.topbar = hexColor(0xFAF7F2);
        t.toolbar = hexColor(0xFBF9F5);
        t.panel = hexColor(0xFFFFFF);
        t.panel2 = hexColor(0xFBF9F5);
        t.panel3 = hexColor(0xF6F2EB);
        t.line = hexColor(0xE3DDD2);
        t.lineSoft = hexColor(0xEFEAE1);
        t.ink = hexColor(0x1F2633);
        t.ink2 = hexColor(0x4B5360);
        t.muted = hexColor(0x7E7A70);
        t.dim = hexColor(0xA29A8C);
        t.accent = hexColor(0xE05A30);
        t.accentInk = hexColor(0xFFFAF7);
        t.accentSoft = hexColor(0xFDF0E9);
        t.accentLine = hexColor(0xF1D1C1);
        t.hover = hexColor(0xFAF6F0);
        t.danger = hexColor(0xC9472F);
        t.dangerSoft = hexColor(0xFFF1EB);
        t.scrim = IM_COL32(232, 225, 214, 196);
        t.previewBg = hexColor(0xFBF8F2);
        t.gridDot = IM_COL32(120, 110, 98, 32);
        t.valueBg[0] = hexColor(0xF3F4F6); t.valueFg[0] = hexColor(0x5D6675); t.valueLine[0] = hexColor(0xE0E4E9);
        t.valueBg[1] = hexColor(0xE9F6F1); t.valueFg[1] = hexColor(0x0B7A68); t.valueLine[1] = hexColor(0xC9E5DA);
        t.valueBg[2] = hexColor(0xFFF5E3); t.valueFg[2] = hexColor(0xA46709); t.valueLine[2] = hexColor(0xDFB263);
        t.chipBlueBg = hexColor(0xEEF3FC); t.chipBlueFg = hexColor(0x2255A5); t.chipBlueLine = hexColor(0xD3E0F5);
        t.chipGreenBg = hexColor(0xEDF7F3); t.chipGreenFg = hexColor(0x0D6C5A); t.chipGreenLine = hexColor(0xCCE6DC);
        t.chipAmberBg = hexColor(0xFFF4E2); t.chipAmberFg = hexColor(0x9B6106); t.chipAmberLine = hexColor(0xEFD5A9);
        t.chipGrayBg = hexColor(0xF4F3F0); t.chipGrayFg = hexColor(0x6B7079); t.chipGrayLine = hexColor(0xE5E1D9);
        t.chipCoralBg = hexColor(0xFDF0E9); t.chipCoralFg = hexColor(0xB4421F); t.chipCoralLine = hexColor(0xF5D8C9);
        t.agentBg = hexColor(0xF6FBF9); t.agentLine = hexColor(0xD3E9DF); t.agentFg = hexColor(0x3B5F56);
        t.successBg = hexColor(0xEAF6F1); t.successFg = hexColor(0x136F5B); t.successLine = hexColor(0xC5E4D9);
        t.radiusPanel = 16.0f; t.radiusCard = 16.0f; t.radiusButton = 10.0f;
    } else if (layout == 2) {
        t.bg = hexColor(0x050D18);
        t.topbar = hexColor(0x07111E);
        t.toolbar = hexColor(0x07111E);
        t.panel = hexColor(0x0A1828);
        t.panel2 = hexColor(0x0D2033);
        t.panel3 = hexColor(0x071421);
        t.line = hexColor(0x183149);
        t.lineSoft = hexColor(0x11263A);
        t.ink = hexColor(0xE8F2FC);
        t.ink2 = hexColor(0xC4D9EA);
        t.muted = hexColor(0x7F9BB4);
        t.dim = hexColor(0x57758F);
        t.accent = hexColor(0x45E2FF);
        t.accentInk = hexColor(0x03151D);
        t.accentSoft = hexColor(0x0C293A);
        t.accentLine = hexColor(0x1E4A61);
        t.hover = hexColor(0x102B40);
        t.danger = hexColor(0xFF8599);
        t.dangerSoft = hexColor(0x2A1520);
        t.scrim = IM_COL32(2, 7, 13, 190);
        t.previewBg = hexColor(0x060F1A);
        t.gridDot = IM_COL32(100, 150, 195, 30);
        t.valueBg[0] = hexColor(0x132333); t.valueFg[0] = hexColor(0xB1C5D8); t.valueLine[0] = hexColor(0x284257);
        t.valueBg[1] = hexColor(0x0D2E3E); t.valueFg[1] = hexColor(0x6FF0FF); t.valueLine[1] = hexColor(0x1D586E);
        t.valueBg[2] = hexColor(0x211B10); t.valueFg[2] = hexColor(0xF3C677); t.valueLine[2] = hexColor(0x765A2A);
        t.chipBlueBg = hexColor(0x0F2A3E); t.chipBlueFg = hexColor(0x8FDDFF); t.chipBlueLine = hexColor(0x1F4F68);
        t.chipGreenBg = hexColor(0x0C2A27); t.chipGreenFg = hexColor(0x80E6D0); t.chipGreenLine = hexColor(0x1C544D);
        t.chipAmberBg = hexColor(0x2B2211); t.chipAmberFg = hexColor(0xF0C57B); t.chipAmberLine = hexColor(0x5E4A22);
        t.chipGrayBg = hexColor(0x132434); t.chipGrayFg = hexColor(0xA9BFD3); t.chipGrayLine = hexColor(0x29435B);
        t.chipCoralBg = hexColor(0x301C26); t.chipCoralFg = hexColor(0xF3A7C3); t.chipCoralLine = hexColor(0x5A3447);
        t.agentBg = hexColor(0x0A2221); t.agentLine = hexColor(0x1C4A48); t.agentFg = hexColor(0x9EE7D6);
        t.successBg = hexColor(0x0C2A22); t.successFg = hexColor(0x8CE7CA); t.successLine = hexColor(0x1E5647);
        t.radiusPanel = 16.0f; t.radiusCard = 16.0f; t.radiusButton = 9.0f;
    } else {
        t.bg = hexColor(0x070B12);
        t.topbar = hexColor(0x0B111A);
        t.toolbar = hexColor(0x0B111B);
        t.panel = hexColor(0x0C121C);
        t.panel2 = hexColor(0x101825);
        t.panel3 = hexColor(0x0A1019);
        t.line = hexColor(0x1D2A3D);
        t.lineSoft = hexColor(0x142032);
        t.ink = hexColor(0xE7EEF8);
        t.ink2 = hexColor(0xC7D6E7);
        t.muted = hexColor(0x8B9BB1);
        t.dim = hexColor(0x61728A);
        t.accent = hexColor(0x3EE0A1);
        t.accentInk = hexColor(0x031B12);
        t.accentSoft = hexColor(0x0C2A21);
        t.accentLine = hexColor(0x1F5D4A);
        t.hover = hexColor(0x142235);
        t.danger = hexColor(0xFF7B8E);
        t.dangerSoft = hexColor(0x25141A);
        t.scrim = IM_COL32(3, 7, 12, 186);
        t.previewBg = hexColor(0x070C13);
        t.gridDot = IM_COL32(104, 145, 190, 30);
        t.valueBg[0] = hexColor(0x131D2B); t.valueFg[0] = hexColor(0xB5C5D9); t.valueLine[0] = hexColor(0x2A3C53);
        t.valueBg[1] = hexColor(0x0D2D23); t.valueFg[1] = hexColor(0x73F3C2); t.valueLine[1] = hexColor(0x1C604A);
        t.valueBg[2] = hexColor(0x1B1710); t.valueFg[2] = hexColor(0xE8B866); t.valueLine[2] = hexColor(0x6A5027);
        t.chipBlueBg = hexColor(0x0F2834); t.chipBlueFg = hexColor(0x7CE3FF); t.chipBlueLine = hexColor(0x1E4758);
        t.chipGreenBg = hexColor(0x0D2C22); t.chipGreenFg = hexColor(0x7EF0C6); t.chipGreenLine = hexColor(0x1B5946);
        t.chipAmberBg = hexColor(0x231B0E); t.chipAmberFg = hexColor(0xF0C477); t.chipAmberLine = hexColor(0x594521);
        t.chipGrayBg = hexColor(0x151F2C); t.chipGrayFg = hexColor(0xA5B4C8); t.chipGrayLine = hexColor(0x2A3A4E);
        t.chipCoralBg = hexColor(0x2C1A1D); t.chipCoralFg = hexColor(0xFFA6B4); t.chipCoralLine = hexColor(0x5A3038);
        t.agentBg = hexColor(0x0D1D19); t.agentLine = hexColor(0x1D3E33); t.agentFg = hexColor(0x88BFA9);
        t.successBg = hexColor(0x0D2C22); t.successFg = hexColor(0x7EF0C6); t.successLine = hexColor(0x1B5946);
        t.radiusPanel = 12.0f; t.radiusCard = 12.0f; t.radiusButton = 8.0f;
    }
    return t;
}

void applyImGuiTheme(const Theme& t) {
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 10.0f;
    s.ChildRounding = 10.0f;
    s.PopupRounding = 10.0f;
    s.FrameRounding = 7.0f;
    s.GrabRounding = 6.0f;
    s.ScrollbarRounding = 8.0f;
    s.FramePadding = ImVec2(8.0f, 5.0f);
    s.ItemSpacing = ImVec2(8.0f, 6.0f);
    s.ScrollbarSize = 8.0f;
    s.WindowPadding = ImVec2(12.0f, 12.0f);
    auto set = [&](ImGuiCol index, ImU32 color) { s.Colors[index] = ImGui::ColorConvertU32ToFloat4(color); };
    set(ImGuiCol_Text, t.ink);
    set(ImGuiCol_TextDisabled, t.dim);
    set(ImGuiCol_WindowBg, t.panel);
    set(ImGuiCol_ChildBg, t.panel);
    set(ImGuiCol_PopupBg, t.panel2);
    set(ImGuiCol_Border, t.line);
    set(ImGuiCol_BorderShadow, IM_COL32(0, 0, 0, 0));
    set(ImGuiCol_FrameBg, t.panel3);
    set(ImGuiCol_FrameBgHovered, t.hover);
    set(ImGuiCol_FrameBgActive, t.panel2);
    set(ImGuiCol_TitleBg, t.panel2);
    set(ImGuiCol_TitleBgActive, t.panel2);
    set(ImGuiCol_MenuBarBg, t.panel2);
    set(ImGuiCol_ScrollbarBg, IM_COL32(0, 0, 0, 0));
    set(ImGuiCol_ScrollbarGrab, t.line);
    set(ImGuiCol_ScrollbarGrabHovered, t.muted);
    set(ImGuiCol_ScrollbarGrabActive, t.accent);
    set(ImGuiCol_CheckMark, t.accent);
    set(ImGuiCol_SliderGrab, t.accent);
    set(ImGuiCol_SliderGrabActive, t.accent);
    set(ImGuiCol_Button, t.panel2);
    set(ImGuiCol_ButtonHovered, t.hover);
    set(ImGuiCol_ButtonActive, t.accentSoft);
    set(ImGuiCol_Header, t.panel3);
    set(ImGuiCol_HeaderHovered, t.hover);
    set(ImGuiCol_HeaderActive, t.accentSoft);
    set(ImGuiCol_Separator, t.lineSoft);
    set(ImGuiCol_SeparatorHovered, t.accent);
    set(ImGuiCol_SeparatorActive, t.accent);
    set(ImGuiCol_ResizeGrip, t.line);
    set(ImGuiCol_ResizeGripHovered, t.muted);
    set(ImGuiCol_ResizeGripActive, t.accent);
    set(ImGuiCol_TextSelectedBg, withAlpha(t.accent, 0.28f));
    set(ImGuiCol_NavCursor, t.accent);
    set(ImGuiCol_ModalWindowDimBg, t.scrim);
}

ImFont* FontSet::get(int size, bool semi) const {
    const auto& map = semi ? semibold : regular;
    if (map.empty()) return nullptr;
    auto it = map.find(size);
    if (it != map.end()) return it->second;
    int best = -1;
    int bestDistance = 100000;
    for (const auto& [px, font] : map) {
        if (!font) continue;
        const int distance = std::abs(px - size);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = px;
        }
    }
    return best < 0 ? nullptr : map.at(best);
}

static ImVector<ImWchar> gGlyphRanges;
static ImVector<ImWchar> gCjkRanges;
static const char* gCjkFontPath = nullptr;

// Collects every CJK-range codepoint (>= 0x2000) used by the Chinese column
// of the translation table, so the atlas bakes only the hanzi actually drawn.
static void buildCjkRanges(ImVector<ImWchar>& out) {
    std::vector<unsigned int> cps;
    for (int s = 0; s < trTableSpanCount(); ++s) {
        const TrSpan span = trTableSpan(s);
        for (int i = 0; i < span.size; ++i) {
            const char* str = span.data[i].zh;
            while (str && *str) {
                const unsigned char b0 = (unsigned char)*str;
                int len = 0;
                unsigned int cp = b0;
                if (b0 < 0x80) {
                    str += 1;
                    continue;
                } else if ((b0 & 0xE0) == 0xC0) {
                    len = 2;
                    cp = b0 & 0x1Fu;
                } else if ((b0 & 0xF0) == 0xE0) {
                    len = 3;
                    cp = b0 & 0x0Fu;
                } else if ((b0 & 0xF8) == 0xF0) {
                    len = 4;
                    cp = b0 & 0x07u;
                }
                if (len == 0) {
                    str += 1;
                    continue;
                }
                bool ok = true;
                for (int k = 1; k < len; ++k) {
                    const unsigned char b = (unsigned char)str[k];
                    if ((b & 0xC0) != 0x80) {
                        ok = false;
                        break;
                    }
                    cp = (cp << 6) | (unsigned int)(b & 0x3Fu);
                }
                if (ok && cp >= 0x2000 && cp < 0x10000u) cps.push_back(cp);
                str += len;
            }
        }
    }
    std::sort(cps.begin(), cps.end());
    cps.erase(std::unique(cps.begin(), cps.end()), cps.end());
    out.clear();
    for (size_t i = 0; i < cps.size();) {
        size_t j = i;
        while (j + 1 < cps.size() && cps[j + 1] == cps[j] + 1) ++j;
        out.push_back((ImWchar)cps[i]);
        out.push_back((ImWchar)cps[j]);
        i = j + 1;
    }
    out.push_back(0);
}

void loadFonts(ImGuiIO& io, FontSet& fonts) {
    ImFontGlyphRangesBuilder builder;
    builder.AddRanges(io.Fonts->GetGlyphRangesCyrillic());
    builder.AddText("→←↑↓·×—–…•✓∞°№");
    builder.BuildRanges(&gGlyphRanges);
    // Chinese needs a CJK-capable face; merge it into every size over the
    // exact codepoints the UI uses. Skipped silently when no system font.
    buildCjkRanges(gCjkRanges);
    for (const char* candidate : {"C:/Windows/Fonts/msyh.ttc", "C:/Windows/Fonts/simsun.ttc"}) {
        std::error_code ec;
        if (std::filesystem::exists(candidate, ec)) {
            gCjkFontPath = candidate;
            break;
        }
    }
    const char* regularPath = "C:/Windows/Fonts/segoeui.ttf";
    const char* semiboldPath = "C:/Windows/Fonts/seguisb.ttf";
    auto load = [&](const char* path, int size, bool semi) {
        const int pixelSize = fontPixelSize(size);
        ImFontConfig config;
        config.OversampleH = pixelSize <= 18 ? 2 : 1;
        config.OversampleV = 1;
        config.PixelSnapH = true;
        ImFont* font = io.Fonts->AddFontFromFileTTF(path, (float)pixelSize, &config, gGlyphRanges.Data);
        if (font && gCjkFontPath && gCjkRanges.Size > 1) {
            ImFontConfig cjk;
            cjk.MergeMode = true;
            cjk.OversampleH = 1;
            cjk.OversampleV = 1;
            cjk.PixelSnapH = true;
            io.Fonts->AddFontFromFileTTF(gCjkFontPath, (float)pixelSize, &cjk, gCjkRanges.Data);
        }
        if (!font) font = io.Fonts->AddFontDefault();
        if (semi) fonts.semibold[size] = font; else fonts.regular[size] = font;
    };
    const int sizes[] = {8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 22, 24, 28, 30, 32};
    for (int size : sizes) load(regularPath, size, false);
    for (int size : sizes) load(semiboldPath, size, true);
    io.Fonts->Build();
    const auto defaultFont = fonts.regular.find(10);
    if (defaultFont != fonts.regular.end()) io.FontDefault = defaultFont->second;
}

static SDL_Texture* loadPngTexture(SDL_Renderer* renderer, const std::string& path) {
    SDL_Surface* surface = SDL_LoadPNG(path.c_str());
    if (!surface) return nullptr;
    SDL_Texture* texture = SDL_CreateTextureFromSurface(renderer, surface);
    SDL_DestroySurface(surface);
    return texture;
}

void ResourceCache::loadScene(int layout) {
    if (layout < 0 || layout > 2) return;
    SceneTextures& scene = scenes[layout];
    if (scene.attempted) return;
    scene.attempted = true;
    if (!renderer || assetDir.empty()) return;
    const std::filesystem::path dir = assetDir / ("scene" + std::to_string(layout + 1));
    for (int i = 0; i < (int)kLayers.size(); ++i) {
        const auto path = dir / (std::string("layer-") + kLayers[i].key + ".png");
        scene.layers[i] = loadPngTexture(renderer, path.string());
        if (!scene.layers[i]) continue;
        float w = 0, h = 0;
        SDL_GetTextureSize(scene.layers[i], &w, &h);
        if (scene.width == 0) {
            scene.width = (int)w;
            scene.height = (int)h;
        }
    }
    scene.preview = loadPngTexture(renderer, (dir / "preview.png").string());
    if (scene.preview) {
        float w = 0, h = 0;
        SDL_GetTextureSize(scene.preview, &w, &h);
        if (scene.width == 0) { scene.width = (int)w; scene.height = (int)h; }
    }
    scene.loaded = true;
}

ResourceCache::~ResourceCache() {
    stopGdsWorker();
    if (wizardPreviewThread.joinable()) wizardPreviewThread.join();
    if (wizardPreview) SDL_DestroyTexture(wizardPreview);
    if (gdsViewportTexture) SDL_DestroyTexture(gdsViewportTexture);
    if (netHighlightTexture) SDL_DestroyTexture(netHighlightTexture);
}

bool ResourceCache::updateNetHighlight(const App& app) {
    if (netHighlightTextureStamp == app.netHighlightStamp) {
        return netHighlightTexture != nullptr;
    }
    netHighlightTextureStamp = app.netHighlightStamp;
    if (netHighlightTexture) {
        SDL_DestroyTexture(netHighlightTexture);
        netHighlightTexture = nullptr;
        netHighlightTextureWidth = 0;
        netHighlightTextureHeight = 0;
    }
    if (!renderer || app.netHighlightMask.empty() || app.netHighlightMaskWidth <= 0 ||
        app.netHighlightMaskHeight <= 0) {
        return false;
    }
    // White pixels with the mask as alpha; the canvas multiplies in the tint.
    const int width = app.netHighlightMaskWidth;
    const int height = app.netHighlightMaskHeight;
    std::vector<uint32_t> rgba((size_t)width * (size_t)height);
    for (size_t i = 0; i < rgba.size(); ++i) {
        const uint32_t alpha = app.netHighlightMask[i];
        rgba[i] = 0x00FFFFFFu | (alpha << 24u);
    }
    netHighlightTexture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC,
                                            width, height);
    if (!netHighlightTexture) return false;
    SDL_SetTextureBlendMode(netHighlightTexture, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(netHighlightTexture, SDL_SCALEMODE_LINEAR);
    SDL_UpdateTexture(netHighlightTexture, nullptr, rgba.data(), (size_t)width * 4u);
    netHighlightTextureWidth = width;
    netHighlightTextureHeight = height;
    return true;
}

void ResourceCache::updateWizardPreview(const App& app, uint32_t backgroundRgb) {
    const uint64_t stamp = app.wizardPreviewStamp;
    if (wizardPreviewBuilding) {
        bool done = false;
        {
            std::lock_guard<std::mutex> lock(wizardPreviewMutex);
            done = wizardPreviewJobDone;
        }
        if (done) {
            if (wizardPreviewThread.joinable()) wizardPreviewThread.join();
            wizardPreviewBuilding = false;
            std::lock_guard<std::mutex> lock(wizardPreviewMutex);
            wizardPreviewJobDone = false;
            const bool ok = !wizardPreviewPixels.empty() && wizardPreviewPendingWidth > 0 && renderer;
            if (ok) {
                if (wizardPreview) SDL_DestroyTexture(wizardPreview);
                wizardPreview = nullptr;
                SDL_Texture* texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32,
                                                         SDL_TEXTUREACCESS_STATIC,
                                                         wizardPreviewPendingWidth,
                                                         wizardPreviewPendingHeight);
                if (texture) {
                    SDL_UpdateTexture(texture, nullptr, wizardPreviewPixels.data(),
                                      wizardPreviewPendingWidth * 4);
                    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
                    wizardPreview = texture;
                    wizardPreviewWidth = wizardPreviewPendingWidth;
                    wizardPreviewHeight = wizardPreviewPendingHeight;
                    wizardPreviewReadyStamp = wizardPreviewPendingStamp;
                }
            } else {
                // Keep the previous picture; remember the stamp so a failed
                // build is not retried until the sources change again.
                wizardPreviewReadyStamp = wizardPreviewPendingStamp;
            }
            wizardPreviewPixels.clear();
            wizardPreviewPendingWidth = 0;
            wizardPreviewPendingHeight = 0;
        }
    }
    if (!wizardPreviewBuilding && stamp != wizardPreviewReadyStamp && !app.wizardSources.empty()) {
        // Launch a composite job over a snapshot; further edits just move the
        // stamp and re-run once this job completes.
        const std::vector<WizardSource> snapshot = app.wizardSources;
        const uint64_t jobStamp = stamp;
        wizardPreviewBackground = backgroundRgb;
        wizardPreviewBuilding = true;
        wizardPreviewPixels.clear();
        wizardPreviewPendingStamp = jobStamp;
        wizardPreviewThread = std::thread([this, snapshot, jobStamp, backgroundRgb]() {
            std::vector<uint32_t> pixels;
            int width = 0;
            int height = 0;
            const bool ok = gds::composePreviewRaster(snapshot, 760, backgroundRgb, pixels, width, height);
            std::lock_guard<std::mutex> lock(wizardPreviewMutex);
            wizardPreviewPixels.clear();
            if (ok) {
                wizardPreviewPixels = std::move(pixels);
                wizardPreviewPendingWidth = width;
                wizardPreviewPendingHeight = height;
            } else {
                wizardPreviewPendingWidth = 0;
                wizardPreviewPendingHeight = 0;
            }
            wizardPreviewPendingStamp = jobStamp;
            wizardPreviewJobDone = true;
        });
    }
}

namespace {

bool sameGdsJob(const ResourceCache::GdsJob& a, const ResourceCache::GdsJob& b) {
    const pixel::View& x = a.view;
    const pixel::View& y = b.view;
    return x.width == y.width && x.height == y.height && x.leftNm == y.leftNm && x.topNm == y.topNm &&
           x.nmPerPixel == y.nmPerPixel && a.order == b.order && a.styles == b.styles;
}

} // namespace

bool ResourceCache::loadGdsProject(const std::filesystem::path& path, App& app, std::string& error) {
    if (!renderer) {
        error = "нет SDL-рендерера для просмотра GDS";
        return false;
    }
    gdsview::Preview preview;
    preview.keepPolygons = true;
    preview.rasterizeMasks = false; // the canvas rasterizes its visible window itself
    if (!gdsview::loadPreview(path, preview, error)) return false;

    clearGdsProject();
    gdsDbuToNm = preview.dbuMeters * 1e9;
    gdsScene.setDbuToNm(gdsDbuToNm);
    for (int slot = 0; slot < (int)kLayers.size(); ++slot) {
        gdsScene.setLayer(slot, std::move(preview.slotPolygons[(size_t)slot]));
    }
    gdsWidth = preview.width;
    gdsHeight = preview.height;
    gdsLoaded = true;
    app.setGdsProject(path, preview.cellName, preview.totalPolygons, preview.totalLayers,
                      preview.polygonCounts, preview.ignoredLayerCount, preview.ignoredLayers,
                      preview.dbuMeters, preview.widthUm, preview.heightUm, preview.originXnm,
                      preview.topYnm, preview.nmPerPixel);
    error.clear();
    return true;
}

void ResourceCache::clearGdsProject() {
    stopGdsWorker();
    if (gdsViewportTexture) {
        SDL_DestroyTexture(gdsViewportTexture);
        gdsViewportTexture = nullptr;
    }
    gdsViewportTextureWidth = 0;
    gdsViewportTextureHeight = 0;
    gdsScene.clear();
    for (GdsFrame& frame : gdsFrames) {
        frame.rgba.clear();
        frame.rgba.shrink_to_fit();
        frame.view = {};
    }
    gdsFrameStates.fill(GdsFrameState::Free);
    gdsReadyFrame = -1;
    gdsShownFrame = -1;
    gdsJobQueued = false;
    gdsQueuedFrame = -1;
    gdsRequestedValid = false;
    gdsLoaded = false;
    gdsWidth = 0;
    gdsHeight = 0;
    gdsDbuToNm = 1.0;
}

void ResourceCache::stopGdsWorker() {
    {
        std::lock_guard<std::mutex> lock(gdsWorkerMutex);
        gdsWorkerStop = true;
    }
    gdsWorkerCv.notify_all();
    if (gdsWorker.joinable()) gdsWorker.join();
    gdsWorkerStop = false;
}

void ResourceCache::gdsWorkerLoop() {
    std::unique_lock<std::mutex> lock(gdsWorkerMutex);
    for (;;) {
        gdsWorkerCv.wait(lock, [this] { return gdsWorkerStop || gdsJobQueued; });
        if (gdsWorkerStop) return;
        const GdsJob job = gdsQueuedJob;
        const int frame = gdsQueuedFrame;
        gdsJobQueued = false;
        lock.unlock();
        bool ok = true;
        try {
            gdsScene.render(job.view, job.order, job.styles.data(), gdsFrames[(size_t)frame].rgba);
        } catch (...) {
            ok = false;
        }
        lock.lock();
        if (ok) {
            gdsFrames[(size_t)frame].view = job.view;
            if (gdsReadyFrame >= 0) gdsFrameStates[(size_t)gdsReadyFrame] = GdsFrameState::Free;
            gdsReadyFrame = frame;
            gdsFrameStates[(size_t)frame] = GdsFrameState::Ready;
        } else {
            gdsFrameStates[(size_t)frame] = GdsFrameState::Free;
        }
    }
}

void ResourceCache::uploadGdsFrame(size_t frame) {
    const GdsFrame& data = gdsFrames[frame];
    if (data.rgba.empty() || !renderer) return;
    if (!gdsViewportTexture || gdsViewportTextureWidth != data.view.width ||
        gdsViewportTextureHeight != data.view.height) {
        if (gdsViewportTexture) SDL_DestroyTexture(gdsViewportTexture);
        gdsViewportTexture = nullptr;
        gdsViewportTextureWidth = data.view.width;
        gdsViewportTextureHeight = data.view.height;
        gdsViewportTexture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
                                               gdsViewportTextureWidth, gdsViewportTextureHeight);
        if (gdsViewportTexture) {
            // One texture pixel per screen pixel: never filtered.
            SDL_SetTextureBlendMode(gdsViewportTexture, SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(gdsViewportTexture, SDL_SCALEMODE_NEAREST);
        }
    }
    if (!gdsViewportTexture) return;
    void* pixels = nullptr;
    int pitch = 0;
    if (!SDL_LockTexture(gdsViewportTexture, nullptr, &pixels, &pitch)) return;
    const size_t rowBytes = (size_t)data.view.width * 4u;
    if ((size_t)pitch == rowBytes) {
        std::memcpy(pixels, data.rgba.data(), data.rgba.size() * sizeof(uint32_t));
    } else {
        for (int y = 0; y < data.view.height; ++y) {
            std::memcpy(static_cast<uint8_t*>(pixels) + (size_t)y * (size_t)pitch,
                        data.rgba.data() + (size_t)y * (size_t)data.view.width, rowBytes);
        }
    }
    SDL_UnlockTexture(gdsViewportTexture);
}

void ResourceCache::updateGdsViewport(const GdsJob& job) {
    if (!renderer || !gdsLoaded || gdsScene.empty()) return;
    if (job.view.width <= 0 || job.view.height <= 0) return;
    std::lock_guard<std::mutex> lock(gdsWorkerMutex);
    if (gdsReadyFrame >= 0) {
        const int ready = gdsReadyFrame;
        gdsReadyFrame = -1;
        uploadGdsFrame((size_t)ready);
        if (gdsShownFrame >= 0) gdsFrameStates[(size_t)gdsShownFrame] = GdsFrameState::Free;
        gdsShownFrame = ready;
        gdsFrameStates[(size_t)ready] = GdsFrameState::Shown;
    }
    if (gdsRequestedValid && sameGdsJob(job, gdsRequestedJob)) return;
    if (gdsJobQueued) {
        // Nothing has touched the waiting frame yet: just swap its job.
        gdsQueuedJob = job;
        gdsRequestedJob = job;
        gdsRequestedValid = true;
        return;
    }
    int free = -1;
    for (int i = 0; i < (int)gdsFrames.size(); ++i) {
        if (gdsFrameStates[(size_t)i] == GdsFrameState::Free) {
            free = i;
            break;
        }
    }
    if (free < 0) {
        gdsRequestedValid = false; // every frame is busy: ask again next frame
        return;
    }
    if (gdsShownFrame < 0 && !gdsWorker.joinable()) {
        // First frame of a project: render it now so the canvas never blanks.
        gdsScene.render(job.view, job.order, job.styles.data(), gdsFrames[(size_t)free].rgba);
        gdsFrames[(size_t)free].view = job.view;
        uploadGdsFrame((size_t)free);
        gdsShownFrame = free;
        gdsFrameStates[(size_t)free] = GdsFrameState::Shown;
        gdsRequestedJob = job;
        gdsRequestedValid = true;
        return;
    }
    gdsQueuedJob = job;
    gdsQueuedFrame = free;
    gdsJobQueued = true;
    gdsFrameStates[(size_t)free] = GdsFrameState::Rendering;
    gdsRequestedJob = job;
    gdsRequestedValid = true;
    if (!gdsWorker.joinable()) gdsWorker = std::thread([this] { gdsWorkerLoop(); });
    gdsWorkerCv.notify_all();
}

bool ResourceCache::gdsViewportPlacement(const pixel::View& now, int x0, int y0, ImVec2& pmin,
                                         ImVec2& pmax) const {
    if (!gdsViewportTexture || gdsShownFrame < 0) return false;
    const pixel::View& shown = gdsFrames[(size_t)gdsShownFrame].view;
    const double offsetX = (shown.leftNm - now.leftNm) / now.nmPerPixel;
    const double offsetY = (now.topNm - shown.topNm) / now.nmPerPixel;
    const double scaleX = shown.nmPerPixel / now.nmPerPixel;
    const double scaleY = shown.nmPerPixel / now.nmPerPixel;
    pmin = ImVec2((float)((double)x0 + offsetX), (float)((double)y0 + offsetY));
    pmax = ImVec2((float)((double)x0 + offsetX + (double)shown.width * scaleX),
                  (float)((double)y0 + offsetY + (double)shown.height * scaleY));
    return true;
}

SDL_Texture* ResourceCache::layerTexture(int layout, int layerIndex) {
    loadScene(layout);
    if (layout < 0 || layout > 2 || layerIndex < 0 || layerIndex >= (int)kLayers.size()) return nullptr;
    return scenes[layout].layers[layerIndex];
}

SDL_Texture* ResourceCache::previewTexture(int layout) {
    loadScene(layout);
    if (layout < 0 || layout > 2) return nullptr;
    return scenes[layout].preview;
}

int ResourceCache::sceneWidth(int layout) {
    if (gdsLoaded) return gdsWidth;
    loadScene(layout);
    return (layout >= 0 && layout <= 2) ? scenes[layout].width : 0;
}

int ResourceCache::sceneHeight(int layout) {
    if (gdsLoaded) return gdsHeight;
    loadScene(layout);
    return (layout >= 0 && layout <= 2) ? scenes[layout].height : 0;
}

ImFont* UI::font(int size, bool semi) const { return fonts ? fonts->get(size, semi) : nullptr; }

ImVec2 UI::measure(const char* text, int size, bool semi) const {
    ImFont* f = font(size, semi);
    if (!f || !text) return ImVec2(0, 0);
    return f->CalcTextSizeA((float)fontPixelSize(size), FLT_MAX, 0.0f, tr(text));
}

void UI::text(float x, float y, const char* text, ImU32 color, int size, bool semi) {
    if (!text || !*text) return;
    ImFont* f = font(size, semi);
    if (!f) return;
    dl->AddText(f, (float)fontPixelSize(size), ImVec2(x, y), color, tr(text));
}

void UI::textAligned(Rect r, const char* text, ImU32 color, int size, bool semi, float alignX, float alignY) {
    if (!text || !*text) return;
    text = tr(text);
    const ImVec2 s = measure(text, size, semi);
    const float x = r.x + (r.w - s.x) * alignX;
    const float y = r.y + (r.h - s.y) * alignY;
    ImFont* f = font(size, semi);
    if (f) dl->AddText(f, (float)fontPixelSize(size), ImVec2(x, y), color, text);
}

void UI::paragraph(Rect r, const char* text, ImU32 color, int size, bool semi, float lineFactor) {
    if (!text || !*text) return;
    ImFont* f = font(size, semi);
    if (!f) return;
    (void)lineFactor;
    dl->PushClipRect(r.min(), r.max(), true);
    dl->AddText(f, (float)fontPixelSize(size), ImVec2(r.x, r.y), color, tr(text), nullptr, r.w);
    dl->PopClipRect();
}

void UI::panel(Rect r, ImU32 fill, float radius, ImU32 border, float thickness) {
    if (r.w <= 0 || r.h <= 0) return;
    if (radius > 0) dl->AddRectFilled(r.min(), r.max(), fill, radius);
    else dl->AddRectFilled(r.min(), r.max(), fill);
    if (border && thickness > 0) dl->AddRect(r.min(), r.max(), border, radius, 0, thickness);
}

void UI::stroke(Rect r, ImU32 color, float radius, float thickness) {
    if (r.w <= 0 || r.h <= 0) return;
    if (radius > 0) dl->AddRect(r.min(), r.max(), color, radius, 0, thickness);
    else dl->AddRect(r.min(), r.max(), color, 0, 0, thickness);
}

void UI::lineH(float x1, float x2, float y, ImU32 color, float thickness) {
    dl->AddLine(ImVec2(x1, y), ImVec2(x2, y), color, thickness);
}

void UI::lineV(float x, float y1, float y2, ImU32 color, float thickness) {
    dl->AddLine(ImVec2(x, y1), ImVec2(x, y2), color, thickness);
}

bool UI::hit(Rect r, bool enabled, bool* hovered) {
    if (!enabled || blockInput || r.w <= 0.0f || r.h <= 0.0f) return false;
    ImGui::PushID(nextId++);
    ImGui::SetCursorScreenPos(ImVec2(r.x, r.y));
    const bool clicked = ImGui::InvisibleButton("##hit", ImVec2(r.w, r.h));
    if (hovered) *hovered = ImGui::IsItemHovered();
    ImGui::PopID();
    return clicked;
}

bool UI::button(Rect r, const char* label, ButtonStyle style, Icon iconValue, bool enabled, int fontSize, bool semi) {
    bool hovered = false;
    const bool clicked = hit(r, enabled, &hovered);
    label = tr(label);
    ImU32 bg = th->panel2, border = th->line, fg = th->ink2;
    switch (style) {
        case ButtonStyle::Primary:
            bg = th->accent; border = th->accent; fg = th->accentInk;
            if (hovered) bg = mixColor(th->accent, th->light ? IM_COL32(255,255,255,255) : IM_COL32(255,255,255,255), 0.12f);
            break;
        case ButtonStyle::Ghost:
            bg = 0; border = th->line; fg = th->ink2;
            if (hovered) bg = th->hover;
            break;
        case ButtonStyle::Subtle:
            bg = th->panel3; border = th->panel3; fg = th->ink2;
            if (hovered) { bg = th->hover; border = th->line; }
            break;
        case ButtonStyle::Danger:
            bg = th->dangerSoft; border = mixColor(th->danger, th->line, 0.45f); fg = th->danger;
            if (hovered) bg = mixColor(th->dangerSoft, th->danger, 0.1f);
            break;
        case ButtonStyle::Agent:
            bg = th->agentBg; border = th->agentLine; fg = th->agentFg;
            if (hovered) bg = mixColor(th->agentBg, th->accent, 0.08f);
            break;
        case ButtonStyle::TopGhost:
            bg = 0; border = 0; fg = th->ink2;
            if (hovered) bg = th->hover;
            break;
        case ButtonStyle::Link:
            bg = 0; border = 0; fg = th->muted;
            if (hovered) fg = th->accent;
            break;
        default:
            if (hovered) { bg = th->hover; border = mixColor(th->line, th->accent, 0.35f); fg = th->ink; }
            break;
    }
    if (!enabled) {
        bg = withAlpha(bg, 0.35f);
        border = withAlpha(border, 0.4f);
        fg = withAlpha(fg, 0.45f);
    }
    if (bg || style == ButtonStyle::Default || style == ButtonStyle::Ghost || style == ButtonStyle::Subtle) {
        if (style != ButtonStyle::Link) panel(r, bg, th->radiusButton, border, 1.0f);
    }
    const float iconSize = iconValue != Icon::None ? std::min((float)fontSize + 3.0f, r.h - 9.0f) : 0.0f;
    const ImVec2 labelSize = (label && *label) ? measure(label, fontSize, semi) : ImVec2(0, 0);
    const float gap = (iconValue != Icon::None && label && *label) ? 6.0f : 0.0f;
    const float contentWidth = iconSize + gap + labelSize.x;
    float cursor = r.x + (r.w - contentWidth) * 0.5f;
    if (iconValue != Icon::None) {
        const Rect ibox{cursor, r.y + (r.h - iconSize) * 0.5f, iconSize, iconSize};
        this->icon(iconValue, ibox, fg, 1.6f);
        cursor += iconSize + gap;
    }
    if (label && *label) {
        const float ty = r.y + (r.h - labelSize.y) * 0.5f;
        ImFont* f = font(fontSize, semi);
        if (f) dl->AddText(f, (float)fontPixelSize(fontSize), ImVec2(cursor, ty), fg, label);
    }
    return clicked;
}

bool UI::iconButton(Rect r, Icon iconValue, ImU32 color, ImU32 hoverBg, bool enabled, float iconScale) {
    bool hovered = false;
    const bool clicked = hit(r, enabled, &hovered);
    if (hovered) panel(r, hoverBg, th->radiusButton, 0);
    if (iconValue != Icon::None) {
        const float size = std::min(r.w, r.h) * iconScale;
        icon(iconValue, {r.x + (r.w - size) * 0.5f, r.y + (r.h - size) * 0.5f, size, size}, color, 1.6f);
    }
    return clicked;
}

bool UI::toggle(Rect r, bool value, bool enabled) {
    bool hovered = false;
    const bool clicked = hit(r, enabled, &hovered);
    const float trackH = std::min(r.h, 18.0f);
    const float trackY = r.y + (r.h - trackH) * 0.5f;
    const Rect track{r.x + (r.w - 30.0f) * 0.5f, trackY, 30.0f, trackH};
    const ImU32 bg = value ? th->accent : th->panel3;
    const ImU32 border = value ? th->accent : (hovered ? th->muted : th->line);
    panel(track, bg, trackH * 0.5f, border, 1.0f);
    const float knob = trackH - 5.0f;
    const float knobX = value ? track.right() - knob - 5.0f : track.x + 5.0f;
    dl->AddCircleFilled(ImVec2(knobX + knob * 0.5f, track.y + trackH * 0.5f), knob * 0.5f,
                        value ? th->accentInk : th->muted);
    return clicked;
}

bool UI::checkbox(Rect box, bool value, ImU32 accent, ImU32 border, ImU32 bg, bool enabled) {
    bool hovered = false;
    const bool clicked = hit(box, enabled, &hovered);
    const ImU32 fill = value ? accent : (hovered ? mixColor(bg, accent, 0.10f) : bg);
    const ImU32 strokeColor = value ? accent : (hovered ? accent : border);
    panel(box, fill, 4.0f, strokeColor, 1.2f);
    if (value) {
        const ImU32 checkColor = th->light ? IM_COL32(255, 255, 255, 255) : th->accentInk;
        ImVec2 p1(box.x + box.w * 0.24f, box.y + box.h * 0.52f);
        ImVec2 p2(box.x + box.w * 0.43f, box.y + box.h * 0.72f);
        ImVec2 p3(box.x + box.w * 0.78f, box.y + box.h * 0.28f);
        dl->PathLineTo(p1); dl->PathLineTo(p2); dl->PathLineTo(p3);
        dl->PathStroke(checkColor, 0, 1.8f);
    }
    return clicked;
}

void UI::icon(Icon ic, Rect b, ImU32 c, float t) {
    if (ic == Icon::None || b.w <= 0 || b.h <= 0) return;
    auto P = [&](float u, float v) { return ImVec2(b.x + u * b.w, b.y + v * b.h); };
    auto line = [&](float x1, float y1, float x2, float y2) { dl->AddLine(P(x1, y1), P(x2, y2), c, t); };
    auto tri = [&](float x1, float y1, float x2, float y2, float x3, float y3) {
        dl->AddTriangleFilled(P(x1, y1), P(x2, y2), P(x3, y3), c);
    };
    auto path = [&](std::initializer_list<ImVec2> pts, bool closed = false) {
        for (const ImVec2& p : pts) dl->PathLineTo(p);
        dl->PathStroke(c, closed ? ImDrawFlags_Closed : 0, t);
    };
    switch (ic) {
        case Icon::Play: tri(0.33f, 0.20f, 0.80f, 0.50f, 0.33f, 0.80f); break;
        case Icon::Pause:
            dl->AddRectFilled(P(0.28f, 0.22f), P(0.43f, 0.78f), c, 1.5f);
            dl->AddRectFilled(P(0.57f, 0.22f), P(0.72f, 0.78f), c, 1.5f);
            break;
        case Icon::Stop: dl->AddRectFilled(P(0.27f, 0.27f), P(0.73f, 0.73f), c, 2.0f); break;
        case Icon::Step:
            tri(0.25f, 0.22f, 0.62f, 0.50f, 0.25f, 0.78f);
            line(0.75f, 0.22f, 0.75f, 0.78f);
            break;
        case Icon::Reset: {
            const ImVec2 center = P(0.52f, 0.53f);
            const float radius = b.w * 0.30f;
            dl->PathArcTo(center, radius, -1.15f, 1.75f);
            dl->PathStroke(c, 0, t);
            const ImVec2 tip(center.x + std::cos(-1.15f) * radius, center.y + std::sin(-1.15f) * radius);
            dl->AddLine(tip, ImVec2(tip.x + b.w * 0.15f, tip.y - b.h * 0.02f), c, t);
            dl->AddLine(tip, ImVec2(tip.x + b.w * 0.02f, tip.y + b.h * 0.15f), c, t);
            break;
        }
        case Icon::Plus: line(0.50f, 0.22f, 0.50f, 0.78f); line(0.22f, 0.50f, 0.78f, 0.50f); break;
        case Icon::Minus: line(0.22f, 0.50f, 0.78f, 0.50f); break;
        case Icon::X: line(0.25f, 0.25f, 0.75f, 0.75f); line(0.75f, 0.25f, 0.25f, 0.75f); break;
        case Icon::Check: path({P(0.22f, 0.52f), P(0.42f, 0.72f), P(0.80f, 0.28f)}); break;
        case Icon::ChevronDown: path({P(0.25f, 0.38f), P(0.50f, 0.64f), P(0.75f, 0.38f)}); break;
        case Icon::ChevronRight: path({P(0.38f, 0.25f), P(0.64f, 0.50f), P(0.38f, 0.75f)}); break;
        case Icon::ChevronLeft: path({P(0.62f, 0.25f), P(0.36f, 0.50f), P(0.62f, 0.75f)}); break;
        case Icon::Search:
            dl->AddCircle(P(0.43f, 0.43f), b.w * 0.24f, c, 18, t);
            line(0.61f, 0.61f, 0.80f, 0.80f);
            break;
        case Icon::Download:
            line(0.50f, 0.15f, 0.50f, 0.65f);
            path({P(0.32f, 0.48f), P(0.50f, 0.66f), P(0.68f, 0.48f)});
            line(0.18f, 0.83f, 0.82f, 0.83f);
            break;
        case Icon::Upload:
            line(0.50f, 0.76f, 0.50f, 0.25f);
            path({P(0.32f, 0.43f), P(0.50f, 0.25f), P(0.68f, 0.43f)});
            line(0.18f, 0.83f, 0.82f, 0.83f);
            break;
        case Icon::Layers:
            path({P(0.16f, 0.38f), P(0.50f, 0.18f), P(0.84f, 0.38f), P(0.50f, 0.58f)}, true);
            path({P(0.18f, 0.56f), P(0.50f, 0.74f), P(0.82f, 0.56f)});
            path({P(0.18f, 0.72f), P(0.50f, 0.90f), P(0.82f, 0.72f)});
            break;
        case Icon::Eye:
            path({P(0.08f, 0.50f), P(0.28f, 0.25f), P(0.72f, 0.25f), P(0.92f, 0.50f), P(0.72f, 0.75f), P(0.28f, 0.75f)}, true);
            dl->AddCircle(P(0.50f, 0.50f), b.w * 0.13f, c, 14, t);
            break;
        case Icon::Sliders:
            line(0.16f, 0.28f, 0.84f, 0.28f); line(0.16f, 0.50f, 0.84f, 0.50f); line(0.16f, 0.72f, 0.84f, 0.72f);
            dl->AddCircleFilled(P(0.34f, 0.28f), b.w * 0.07f, c);
            dl->AddCircleFilled(P(0.64f, 0.50f), b.w * 0.07f, c);
            dl->AddCircleFilled(P(0.44f, 0.72f), b.w * 0.07f, c);
            break;
        case Icon::Wand:
            line(0.22f, 0.80f, 0.68f, 0.34f);
            line(0.64f, 0.20f, 0.82f, 0.38f);
            line(0.76f, 0.16f, 0.76f, 0.30f); line(0.69f, 0.23f, 0.83f, 0.23f);
            line(0.28f, 0.22f, 0.28f, 0.36f); line(0.21f, 0.29f, 0.35f, 0.29f);
            break;
        case Icon::Bot:
            dl->AddRect(P(0.18f, 0.32f), P(0.82f, 0.82f), c, 4.0f, 0, t);
            line(0.50f, 0.32f, 0.50f, 0.18f);
            dl->AddCircleFilled(P(0.50f, 0.15f), b.w * 0.045f, c);
            dl->AddCircleFilled(P(0.37f, 0.54f), b.w * 0.045f, c);
            dl->AddCircleFilled(P(0.63f, 0.54f), b.w * 0.045f, c);
            line(0.38f, 0.70f, 0.62f, 0.70f);
            line(0.18f, 0.52f, 0.09f, 0.52f); line(0.82f, 0.52f, 0.91f, 0.52f);
            break;
        case Icon::Activity: path({P(0.08f, 0.52f), P(0.28f, 0.52f), P(0.38f, 0.20f), P(0.55f, 0.82f), P(0.66f, 0.48f), P(0.92f, 0.48f)}); break;
        case Icon::Cpu:
            dl->AddRect(P(0.24f, 0.24f), P(0.76f, 0.76f), c, 3.0f, 0, t);
            dl->AddRect(P(0.38f, 0.38f), P(0.62f, 0.62f), c, 1.5f, 0, t);
            line(0.36f, 0.10f, 0.36f, 0.24f); line(0.64f, 0.10f, 0.64f, 0.24f);
            line(0.36f, 0.76f, 0.36f, 0.90f); line(0.64f, 0.76f, 0.64f, 0.90f);
            line(0.10f, 0.36f, 0.24f, 0.36f); line(0.10f, 0.64f, 0.24f, 0.64f);
            line(0.76f, 0.36f, 0.90f, 0.36f); line(0.76f, 0.64f, 0.90f, 0.64f);
            break;
        case Icon::Clock:
            dl->AddCircle(P(0.50f, 0.50f), b.w * 0.35f, c, 22, t);
            line(0.50f, 0.30f, 0.50f, 0.52f); line(0.50f, 0.52f, 0.66f, 0.60f);
            break;
        case Icon::Grid:
            dl->AddRect(P(0.18f, 0.18f), P(0.46f, 0.46f), c, 1.5f, 0, t);
            dl->AddRect(P(0.54f, 0.18f), P(0.82f, 0.46f), c, 1.5f, 0, t);
            dl->AddRect(P(0.18f, 0.54f), P(0.46f, 0.82f), c, 1.5f, 0, t);
            dl->AddRect(P(0.54f, 0.54f), P(0.82f, 0.82f), c, 1.5f, 0, t);
            break;
        case Icon::Target:
            dl->AddCircle(P(0.50f, 0.50f), b.w * 0.29f, c, 20, t);
            dl->AddCircle(P(0.50f, 0.50f), b.w * 0.09f, c, 12, t);
            line(0.50f, 0.10f, 0.50f, 0.26f); line(0.50f, 0.74f, 0.50f, 0.90f);
            line(0.10f, 0.50f, 0.26f, 0.50f); line(0.74f, 0.50f, 0.90f, 0.50f);
            break;
        case Icon::Move:
            line(0.50f, 0.12f, 0.50f, 0.88f); line(0.12f, 0.50f, 0.88f, 0.50f);
            path({P(0.38f, 0.24f), P(0.50f, 0.12f), P(0.62f, 0.24f)});
            path({P(0.38f, 0.76f), P(0.50f, 0.88f), P(0.62f, 0.76f)});
            path({P(0.24f, 0.38f), P(0.12f, 0.50f), P(0.24f, 0.62f)});
            path({P(0.76f, 0.38f), P(0.88f, 0.50f), P(0.76f, 0.62f)});
            break;
        case Icon::Copy:
            dl->AddRect(P(0.34f, 0.32f), P(0.84f, 0.82f), c, 2.0f, 0, t);
            line(0.24f, 0.68f, 0.16f, 0.68f); line(0.16f, 0.68f, 0.16f, 0.18f);
            line(0.16f, 0.18f, 0.66f, 0.18f); line(0.66f, 0.18f, 0.66f, 0.26f);
            break;
        case Icon::ArrowRight:
            line(0.16f, 0.50f, 0.82f, 0.50f);
            path({P(0.60f, 0.28f), P(0.83f, 0.50f), P(0.60f, 0.72f)});
            break;
        case Icon::Info:
            dl->AddCircle(P(0.50f, 0.50f), b.w * 0.34f, c, 20, t);
            line(0.50f, 0.46f, 0.50f, 0.68f); dl->AddCircleFilled(P(0.50f, 0.32f), b.w * 0.045f, c);
            break;
        case Icon::Alert:
            path({P(0.50f, 0.14f), P(0.90f, 0.84f), P(0.10f, 0.84f)}, true);
            line(0.50f, 0.36f, 0.50f, 0.62f); dl->AddCircleFilled(P(0.50f, 0.72f), b.w * 0.045f, c);
            break;
        case Icon::CheckCircle:
            dl->AddCircle(P(0.50f, 0.50f), b.w * 0.34f, c, 20, t);
            path({P(0.33f, 0.51f), P(0.46f, 0.64f), P(0.68f, 0.38f)});
            break;
        case Icon::External:
            line(0.50f, 0.50f, 0.84f, 0.16f); path({P(0.66f, 0.16f), P(0.84f, 0.16f), P(0.84f, 0.34f)});
            path({P(0.74f, 0.56f), P(0.74f, 0.82f), P(0.18f, 0.82f), P(0.18f, 0.26f), P(0.44f, 0.26f)});
            break;
        case Icon::File:
            path({P(0.26f, 0.12f), P(0.58f, 0.12f), P(0.76f, 0.30f), P(0.76f, 0.88f), P(0.26f, 0.88f)}, true);
            path({P(0.58f, 0.12f), P(0.58f, 0.30f), P(0.76f, 0.30f)});
            break;
        case Icon::Folder:
            path({P(0.12f, 0.28f), P(0.44f, 0.28f), P(0.52f, 0.38f), P(0.88f, 0.38f), P(0.88f, 0.80f), P(0.12f, 0.80f)}, true);
            break;
        case Icon::Gear:
            dl->AddCircle(P(0.50f, 0.50f), b.w * 0.20f, c, 16, t);
            dl->AddCircle(P(0.50f, 0.50f), b.w * 0.09f, c, 12, t);
            for (int i = 0; i < 8; ++i) {
                const float a = i * 0.785398f;
                line(0.50f + std::cos(a) * 0.28f, 0.50f + std::sin(a) * 0.28f,
                     0.50f + std::cos(a) * 0.41f, 0.50f + std::sin(a) * 0.41f);
            }
            break;
        case Icon::More:
            dl->AddCircleFilled(P(0.25f, 0.50f), b.w * 0.055f, c);
            dl->AddCircleFilled(P(0.50f, 0.50f), b.w * 0.055f, c);
            dl->AddCircleFilled(P(0.75f, 0.50f), b.w * 0.055f, c);
            break;
        case Icon::Bell:
            path({P(0.22f, 0.72f), P(0.22f, 0.48f), P(0.32f, 0.28f), P(0.50f, 0.20f), P(0.68f, 0.28f), P(0.78f, 0.48f), P(0.78f, 0.72f)}, false);
            line(0.14f, 0.72f, 0.86f, 0.72f);
            dl->AddCircleFilled(P(0.50f, 0.84f), b.w * 0.06f, c);
            break;
        case Icon::Save:
            path({P(0.20f, 0.14f), P(0.70f, 0.14f), P(0.84f, 0.28f), P(0.84f, 0.86f), P(0.20f, 0.86f)}, true);
            path({P(0.34f, 0.14f), P(0.34f, 0.38f), P(0.64f, 0.38f), P(0.64f, 0.14f)});
            path({P(0.34f, 0.86f), P(0.34f, 0.58f), P(0.70f, 0.58f), P(0.70f, 0.86f)});
            break;
        case Icon::Queue:
            line(0.28f, 0.24f, 0.84f, 0.24f); line(0.28f, 0.50f, 0.84f, 0.50f); line(0.28f, 0.76f, 0.84f, 0.76f);
            dl->AddCircleFilled(P(0.14f, 0.24f), b.w * 0.045f, c);
            dl->AddCircleFilled(P(0.14f, 0.50f), b.w * 0.045f, c);
            dl->AddCircleFilled(P(0.14f, 0.76f), b.w * 0.045f, c);
            break;
        case Icon::Trash:
            line(0.18f, 0.26f, 0.82f, 0.26f);
            path({P(0.38f, 0.26f), P(0.38f, 0.14f), P(0.62f, 0.14f), P(0.62f, 0.26f)});
            path({P(0.28f, 0.26f), P(0.34f, 0.84f), P(0.66f, 0.84f), P(0.72f, 0.26f)});
            line(0.42f, 0.44f, 0.44f, 0.68f); line(0.58f, 0.44f, 0.56f, 0.68f);
            break;
        default: break;
    }
}

// Procedural language flags: national colors in a rounded box, drawn with the
// same vector primitives as the icon set above (no textures, no atlas).
void drawFlag(ImDrawList* dl, Rect box, Lang lang, float radius) {
    if (box.w <= 1.0f || box.h <= 1.0f) return;
    const float x = box.x, y = box.y, w = box.w, h = box.h;
    auto band = [&](float v0, float v1, ImU32 col) { // horizontal stripe
        dl->AddRectFilled(ImVec2(x, y + v0 * h), ImVec2(x + w, y + v1 * h), col);
    };
    auto fill = [&](ImU32 col) { dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), col); };
    // Five-point star via center-fan triangles (the outline is concave).
    constexpr float kPi = 3.14159265358979323846f;
    auto star = [&](float cx, float cy, float rOuter, float rot, ImU32 col) {
        const float rInner = rOuter * 0.382f;
        ImVec2 pts[10];
        for (int i = 0; i < 10; ++i) {
            const float ang = rot + kPi * (float)i / 5.0f + kPi * 0.5f;
            const float r = (i % 2 == 0) ? rOuter : rInner;
            pts[i] = ImVec2(cx + std::cos(ang) * r, cy - std::sin(ang) * r);
        }
        for (int i = 0; i < 10; ++i) {
            const ImVec2& a = pts[i];
            const ImVec2& b2 = pts[(i + 1) % 10];
            dl->AddTriangleFilled(ImVec2(cx, cy), a, b2, col);
        }
    };
    switch (lang) {
        case Lang::Ru: // white / blue / red horizontal tricolor
            band(0.0f, 0.3334f, IM_COL32(255, 255, 255, 255));
            band(0.3334f, 0.6667f, IM_COL32(0, 57, 166, 255));
            band(0.6667f, 1.0f, IM_COL32(213, 43, 30, 255));
            break;
        case Lang::De: // black / red / gold horizontal tricolor
            band(0.0f, 0.3334f, IM_COL32(20, 20, 20, 255));
            band(0.3334f, 0.6667f, IM_COL32(221, 0, 0, 255));
            band(0.6667f, 1.0f, IM_COL32(255, 206, 0, 255));
            break;
        case Lang::En: { // simplified Union Jack
            const ImU32 navy = IM_COL32(1, 33, 105, 255);
            const ImU32 white = IM_COL32(255, 255, 255, 255);
            const ImU32 red = IM_COL32(200, 16, 46, 255);
            fill(navy);
            const float diagW = h * 0.22f;
            dl->AddLine(ImVec2(x, y), ImVec2(x + w, y + h), white, diagW);
            dl->AddLine(ImVec2(x + w, y), ImVec2(x, y + h), white, diagW);
            const float redDiagW = h * 0.08f;
            dl->AddLine(ImVec2(x, y), ImVec2(x + w, y + h), red, redDiagW);
            dl->AddLine(ImVec2(x + w, y), ImVec2(x, y + h), red, redDiagW);
            dl->AddRectFilled(ImVec2(x + w * 0.40f, y), ImVec2(x + w * 0.60f, y + h), white);
            dl->AddRectFilled(ImVec2(x, y + h * 0.30f), ImVec2(x + w, y + h * 0.70f), white);
            dl->AddRectFilled(ImVec2(x + w * 0.45f, y), ImVec2(x + w * 0.55f, y + h), red);
            dl->AddRectFilled(ImVec2(x, y + h * 0.42f), ImVec2(x + w, y + h * 0.58f), red);
            break;
        }
        case Lang::Zh: { // red field, one large + four small gold stars
            const ImU32 red = IM_COL32(222, 41, 16, 255);
            const ImU32 gold = IM_COL32(255, 222, 0, 255);
            fill(red);
            star(x + w * 0.22f, y + h * 0.50f, h * 0.24f, 0.0f, gold);
            star(x + w * 0.42f, y + h * 0.20f, h * 0.08f, 0.35f, gold);
            star(x + w * 0.50f, y + h * 0.38f, h * 0.08f, 0.35f, gold);
            star(x + w * 0.50f, y + h * 0.62f, h * 0.08f, 0.35f, gold);
            star(x + w * 0.42f, y + h * 0.80f, h * 0.08f, 0.35f, gold);
            break;
        }
        case Lang::Kk: { // sky-blue field, gold sun and hoist ornament band
            const ImU32 sky = IM_COL32(0, 175, 186, 255);
            const ImU32 gold = IM_COL32(254, 197, 12, 255);
            fill(sky);
            // National ornament: vertical band with two inset lines at the hoist.
            dl->AddRectFilled(ImVec2(x + w * 0.10f, y), ImVec2(x + w * 0.24f, y + h), gold);
            dl->AddRectFilled(ImVec2(x + w * 0.135f, y), ImVec2(x + w * 0.155f, y + h), sky);
            dl->AddRectFilled(ImVec2(x + w * 0.185f, y), ImVec2(x + w * 0.205f, y + h), sky);
            // Sun with short rays.
            const float cx = x + w * 0.60f, cy = y + h * 0.50f;
            const float rSun = h * 0.17f;
            for (int i = 0; i < 12; ++i) {
                const float ang = kPi * 2.0f * (float)i / 12.0f;
                dl->AddLine(ImVec2(cx + std::cos(ang) * rSun, cy + std::sin(ang) * rSun),
                            ImVec2(cx + std::cos(ang) * rSun * 1.55f, cy + std::sin(ang) * rSun * 1.55f), gold, 1.0f);
            }
            dl->AddCircleFilled(ImVec2(cx, cy), rSun, gold);
            break;
        }
        default:
            fill(IM_COL32(128, 128, 128, 255));
            break;
    }
    dl->AddRect(ImVec2(x, y), ImVec2(x + w, y + h), IM_COL32(0, 0, 0, 70), radius, 0, 1.0f);
}

ImVec2 UI::valuePillSize(LogicVal value, bool compact, float scale) const {
    const int size = compact ? 9 : 10;
    const float h = (compact ? 18.0f : 20.0f) * scale;
    const ImVec2 textSize = measure(logicLabel(value), size, true);
    return ImVec2(textSize.x + 12.0f * scale, h);
}

void UI::valuePill(ImVec2 center, LogicVal value, bool compact, float scale) {
    const ImVec2 s = valuePillSize(value, compact, scale);
    const Rect r{center.x - s.x * 0.5f, center.y - s.y * 0.5f, s.x, s.y};
    const int idx = (int)value;
    panel(r, th->valueBg[idx], 5.0f * scale, th->valueLine[idx], 1.0f);
    const int size = compact ? 9 : 10;
    textAligned(r, logicLabel(value), th->valueFg[idx], size, true, 0.5f, 0.5f);
}

float UI::chip(ImVec2 pos, const char* text, ImU32 bg, ImU32 fg, ImU32 border, int fontSize, float height) {
    const ImVec2 ts = measure(text, fontSize, true);
    const Rect r{pos.x, pos.y, ts.x + 14.0f, height};
    panel(r, bg, 5.0f, border, 1.0f);
    textAligned(r, text, fg, fontSize, true, 0.5f, 0.5f);
    return r.w;
}

void UI::chipCentered(Rect r, const char* text, ImU32 bg, ImU32 fg, ImU32 border, int fontSize) {
    panel(r, bg, 5.0f, border, 1.0f);
    textAligned(r, text, fg, fontSize, true, 0.5f, 0.5f);
}

void drawToast(UI& ui) {
    if (!ui.app || ui.app->toast.empty() || ui.app->toastTimer <= 0.0f) return;
    const float alpha = std::clamp(ui.app->toastTimer / 0.4f, 0.0f, 1.0f);
    const ImVec2 ts = ui.measure(ui.app->toast.c_str(), 12, true);
    const Rect r{ui.W * 0.5f - (ts.x + 54.0f) * 0.5f, 72.0f, ts.x + 54.0f, 36.0f};
    ui.panel(r, ui.th->panel2, 10.0f, ui.th->accentLine, 1.0f);
    ui.icon(Icon::CheckCircle, {r.x + 12.0f, r.y + 9.0f, 18.0f, 18.0f}, ui.th->accent, 1.6f);
    ui.text(r.x + 38.0f, r.y + (r.h - ts.y) * 0.5f, ui.app->toast.c_str(), withAlpha(ui.th->ink, alpha), 12, true);
}
