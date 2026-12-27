#include "i18n.h"

#include <array>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>

namespace {

int g_langIndex = 0; // Lang::En

using TrMap = std::unordered_map<std::string, const char*>;

// Built once on first tr(); single-threaded UI/engine usage.
const std::array<TrMap, 5>& trMaps() {
    static const std::array<TrMap, 5> maps = [] {
        std::array<TrMap, 5> built;
        for (int s = 0; s < trTableSpanCount(); ++s) {
            const TrSpan span = trTableSpan(s);
            for (int i = 0; i < span.size; ++i) {
                const TrEntry& e = span.data[i];
                if (!e.ru || !*e.ru) continue;
                if (e.en && *e.en) built[0].emplace(e.ru, e.en);
                if (e.ru && *e.ru) built[1].emplace(e.ru, e.ru);
                if (e.de && *e.de) built[2].emplace(e.ru, e.de);
                if (e.zh && *e.zh) built[3].emplace(e.ru, e.zh);
                if (e.kk && *e.kk) built[4].emplace(e.ru, e.kk);
            }
        }
        return built;
    }();
    return maps;
}

constexpr std::array<LangMeta, 5> kLangs{{
    {"en", "English"},
    {"ru", "Русский"},
    {"de", "Deutsch"},
    {"zh", "中文"},
    {"kk", "Қазақша"},
}};

} // namespace

Lang i18nLang() {
    return static_cast<Lang>(g_langIndex);
}

void i18nSetLang(Lang lang) {
    const int index = static_cast<int>(lang);
    if (index >= 0 && index < (int)kLangs.size()) g_langIndex = index;
}

int i18nLangIndex() {
    return g_langIndex;
}

const char* tr(const char* ru) {
    if (!ru || !*ru) return ru;
    const auto& maps = trMaps();
    const auto& map = maps[(size_t)g_langIndex];
    const auto it = map.find(ru);
    return it != map.end() ? it->second : ru;
}

std::string trf(const char* ruFormat, ...) {
    const char* fmt = tr(ruFormat);
    if (!fmt || !*fmt) return {};
    va_list args;
    va_start(args, ruFormat);
    va_list copy;
    va_copy(copy, args);
    const int n = std::vsnprintf(nullptr, 0, fmt, copy);
    va_end(copy);
    std::string out(n > 0 ? (size_t)n : 0, '\0');
    if (n > 0) std::vsnprintf(out.data(), (size_t)n + 1u, fmt, args);
    va_end(args);
    return out;
}

int langCount() {
    return (int)kLangs.size();
}

const LangMeta& langMeta(int index) {
    return kLangs[(size_t)(index >= 0 && index < (int)kLangs.size() ? index : 0)];
}

int langFromCode(const char* code) {
    if (!code || !*code) return 0;
    for (int i = 0; i < (int)kLangs.size(); ++i) {
        if (std::strcmp(code, kLangs[(size_t)i].code) == 0) return i;
    }
    return 0;
}
