#pragma once
// UI language layer. Russian literals in the sources act as lookup keys;
// tr() returns the active language's translation or the key itself when
// no entry (or formatted runtime text) misses the table. English is the
// default language, so every visible string needs a table entry.

#include <string>

enum class Lang { En = 0, Ru = 1, De = 2, Zh = 3, Kk = 4 };

Lang i18nLang();
void i18nSetLang(Lang lang);
int i18nLangIndex(); // 0..4, mirrors Lang

// Translates a Russian source string (label, hint, full sentence or a
// printf-style format). Idempotent: already-translated/runtime-composed
// text simply misses the table and comes back unchanged.
const char* tr(const char* ru);
inline const char* trFmt(const char* ruFormat) { return tr(ruFormat); }

// printf-style helper: translates the format string, then formats the
// arguments into it (replaces hand-rolled concatenations of fragments).
std::string trf(const char* ruFormat, ...);

struct LangMeta {
    const char* code;   // settings.ini value, ASCII
    const char* native; // self-name shown in the language picker
};

int langCount();                       // 5
const LangMeta& langMeta(int index);   // 0..4
// Parses a settings.ini value ("en"/"ru"/"de"/"zh"/"kk"); unknown -> 0 (En).
int langFromCode(const char* code);

// One table row: Russian key + a translation per language (same order as
// Lang). The table is split across i18n_tables_*.cpp parts.
struct TrEntry {
    const char* ru;
    const char* en;
    const char* de;
    const char* zh;
    const char* kk;
};

struct TrSpan {
    const TrEntry* data;
    int size;
};

int trTableSpanCount();          // number of table parts
TrSpan trTableSpan(int index);   // 0..trTableSpanCount()-1
