#include "app.h"

#include "gds.h"
#include "i18n.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <functional>
#include <iomanip>
#include <sstream>

const std::array<LayerMeta, 13> kLayers = {{
    {"labels",    "Метки",       "GDS 10/0 · labels",    "Метки",              1284, 10, 0, 0xDCE7F5, 0x1B2333, 0xDCE7F5, true},
    {"modules",   "Модули",      "GDS 11/0 · regions",   "Модули",               96, 11, 0, 0x7C92B2, 0x657B95, 0x7C92B2, false},
    {"vias",      "Виасы",       "GDS 6/0 · vias",       "Виасы",             22140,  6, 0, 0x44E3A1, 0x11A37F, 0x44E3A1, true},
    {"metal",     "Металл 1",    "GDS 5/0 · m1",         "Металл 1",           9812,  5, 0, 0x5CB8FF, 0x2F6FD8, 0x5CB8FF, true},
    {"poly",      "Поликремний", "GDS 4/0 · poly",       "Поликремний",        8641,  4, 0, 0xFF6FB5, 0xD1348C, 0xFF6FB5, true},
    {"pockets",   "Карманы",     "GDS 2/0 · wells",      "Карман (well)",        38,  2, 0, 0x6D62FF, 0x8F66E8, 0x6D62FF, true},
    {"diffusion", "Диффузия",    "GDS 1/0 · diffusion",  "Диффузия",           7436,  1, 0, 0xFFC857, 0xE3A41B, 0xFFC857, true},
    {"metal2",    "Металл 2",    "GDS 7/0 · m2",         "Металл 2",              0,  7, 0, 0xFFB65C, 0xD98A1B, 0xFFB65C, true},
    {"metal3",    "Металл 3",    "GDS 9/0 · m3",         "Металл 3",              0,  9, 0, 0xB48CFF, 0x8A5CD9, 0xB48CFF, true},
    {"vias2",     "Виасы 2",     "GDS 8/0 · vias2",      "Виасы 2",               0,  8, 0, 0x4CC9E3, 0x1B8FA3, 0x4CC9E3, true},
    {"vdd",       "Питание",     "GDS 5/1 · vdd",        "Питание (VDD)",         0,  5, 1, 0xFF687C, 0xD33A4B, 0xFF687C, true},
    {"gnd",       "Земля",       "GDS 5/2 · gnd",        "Земля (GND)",           0,  5, 2, 0x40E39C, 0x0B8B5E, 0x40E39C, true},
    {"buried",    "Buried-контакты", "GDS 3/0 · buried", "Buried",                0,  3, 0, 0xF2874C, 0x9C5A26, 0xF2874C, true},
}};

// Slot indices, bottom → top: diffusion, pockets, poly, metal, vdd, gnd,
// vias, metal2, vias2, metal3, modules, labels.
const std::array<int, 13> kDrawOrder = {{6, 5, 4, 3, 10, 11, 2, 12, 7, 9, 8, 1, 0}};

namespace {

uint32_t mixHex(uint32_t a, uint32_t b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    const uint32_t ar = (a >> 16) & 0xFF, ag = (a >> 8) & 0xFF, ab = a & 0xFF;
    const uint32_t br = (b >> 16) & 0xFF, bg = (b >> 8) & 0xFF, bb = b & 0xFF;
    const uint32_t r = uint32_t(ar + (br - ar) * t);
    const uint32_t g = uint32_t(ag + (bg - ag) * t);
    const uint32_t bl = uint32_t(ab + (bb - ab) * t);
    return (r << 16) | (g << 8) | bl;
}

std::string currentClock() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t tt = std::chrono::system_clock::to_time_t(now);
    std::tm local{};
    localtime_s(&local, &tt);
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%02d:%02d", local.tm_hour, local.tm_min);
    return buffer;
}

bool readBool(const std::string& v) {
    return v == "1" || v == "true" || v == "True" || v == "yes";
}

LogicVal logicFromNetValue(int value) {
    if (value == 1) return LogicVal::One;
    if (value == 0) return LogicVal::Zero;
    return LogicVal::HighZ;
}

std::string squeeze(std::string value) {
    for (char& ch : value) {
        if (ch == '\n' || ch == '\r' || ch == '\t') ch = ' ';
    }
    while (!value.empty() && value.back() == ' ') value.pop_back();
    return value;
}

} // namespace

const char* layoutName(int layout) {
    switch (layout) {
        case 1: return "Поток";
        case 2: return "Студия сигналов";
        default: return "Пульт инженера";
    }
}

const char* layoutKey(int layout) {
    switch (layout) {
        case 1: return "flow";
        case 2: return "studio";
        default: return "cockpit";
    }
}

const char* layoutLatin(int layout) {
    switch (layout) {
        case 1: return "Flow";
        case 2: return "Signal Studio";
        default: return "Cockpit";
    }
}

uint32_t layerColorFor(int layout, int layerIndex) {
    if (layerIndex < 0 || layerIndex >= (int)kLayers.size()) return 0xFFFFFF;
    if (layout == 1) return kLayers[layerIndex].colorV2;
    if (layout == 2) return kLayers[layerIndex].colorV3;
    return kLayers[layerIndex].colorV1;
}

std::string toLowerCopy(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return value;
}

std::string trimCopy(const std::string& value) {
    size_t first = 0;
    while (first < value.size() && std::isspace((unsigned char)value[first])) ++first;
    size_t last = value.size();
    while (last > first && std::isspace((unsigned char)value[last - 1])) --last;
    return value.substr(first, last - first);
}

bool sameSourcePath(const std::filesystem::path& a, const std::filesystem::path& b) {
    if (a.empty() || b.empty()) return false;
    std::error_code ec;
    if (std::filesystem::equivalent(a, b, ec)) return true;
    ec.clear();
    const std::filesystem::path canonicalA = std::filesystem::weakly_canonical(a, ec);
    if (ec) return false;
    const std::filesystem::path canonicalB = std::filesystem::weakly_canonical(b, ec);
    return !ec && canonicalA == canonicalB;
}

App::App() = default;

App::~App() {
    if (wizardJobThread.joinable()) wizardJobThread.join();
}

void App::init(const std::filesystem::path& dataDirectory) {
    dataDir = dataDirectory;
    exportDir = dataDir / "exports";
    std::error_code ec;
    std::filesystem::create_directories(dataDir, ec);
    std::filesystem::create_directories(exportDir, ec);
    loadSettings();
    i18nSetLang(static_cast<Lang>(std::clamp(settings.language, 0, langCount() - 1)));
    seedContent();
    for (int i = 0; i < (int)kLayers.size(); ++i) layerVisible[i] = kLayers[i].visibleByDefault;
    loadQueue();
    layout = (LayoutMode)std::clamp(settings.layout, 0, 2);
    resetSim(true);
    objectSelected = true;
}

int App::layerCount(int index) const {
    if (index < 0 || index >= (int)kLayers.size()) return 0;
    if (project.mode == ProjectMode::Gds) return project.layerCounts[(size_t)index];
    if (project.mode == ProjectMode::Demo) return kLayers[(size_t)index].count;
    return 0;
}

void App::setGdsProject(const std::filesystem::path& sourcePath, const std::string& cellName,
                        int polygons, int layerCountValue, const std::array<int, 13>& layerCounts,
                        int ignoredLayerCount, const std::string& ignoredLayers,
                        double dbuMeters, double widthUm, double heightUm,
                        double previewOriginXnm, double previewTopYnm, double previewNmPerPixel) {
    stopNetlistSimulation();
    project = ProjectInfo{};
    project.mode = ProjectMode::Gds;
    project.sourcePath = sourcePath;
    project.fileName = gdsio::pathToUtf8(sourcePath.filename());
    project.cellName = cellName;
    project.polygons = polygons;
    project.layerCount = layerCountValue;
    project.layerCounts = layerCounts;
    project.ignoredLayerCount = ignoredLayerCount;
    project.ignoredLayers = ignoredLayers;
    project.dbuMeters = dbuMeters;
    project.widthUm = widthUm;
    project.heightUm = heightUm;
    project.previewOriginXnm = previewOriginXnm;
    project.previewTopYnm = previewTopYnm;
    project.previewNmPerPixel = previewNmPerPixel;
    project.error.clear();
    setRunning(false);
    const bool hasPhysicalGeometry = layerCounts[6] > 0 || layerCounts[4] > 0 || layerCounts[3] > 0 ||
                                      layerCounts[2] > 0;
    for (int i = 0; i < (int)kLayers.size(); ++i) {
        const bool auxiliaryLabels = i == 0 && hasPhysicalGeometry;
        layerVisible[i] = layerCounts[(size_t)i] > 0 && kLayers[i].visibleByDefault && !auxiliaryLabels;
    }
    objectSelected = false;
    gdsIssuesMatchProject = gdsExtractionDone && sameSourcePath(project.sourcePath, gdsExtractionPath);
    gdsSelectedIssue = -1;
    gdsIssueFocusPending = false;
    gdsShowIssueOverlay = true;
    for (int i = 0; i < 3; ++i) {
        zoom[i] = 1.0f;
        panX[i] = 0.0f;
        panY[i] = 0.0f;
        gdsView[i] = GdsView{};
    }
}

void App::activateDemoProject() {
    stopNetlistSimulation();
    project = ProjectInfo{};
    project.mode = ProjectMode::Demo;
    project.fileName = "sm83.gds";
    project.cellName = "TOP";
    for (int i = 0; i < (int)kLayers.size(); ++i) {
        project.layerCounts[(size_t)i] = kLayers[(size_t)i].count;
        layerVisible[(size_t)i] = kLayers[(size_t)i].visibleByDefault;
    }
    project.layerCount = (int)kLayers.size();
    objectSelected = true;
    gdsIssuesMatchProject = false;
    gdsSelectedIssue = -1;
    gdsIssueFocusPending = false;
    for (int i = 0; i < 3; ++i) {
        zoom[i] = 1.0f;
        panX[i] = 0.0f;
        panY[i] = 0.0f;
        gdsView[i] = GdsView{};
    }
    resetSim(true);
}

void App::closeProject() {
    stopNetlistSimulation();
    project = ProjectInfo{};
    for (bool& visible : layerVisible) visible = false;
    objectSelected = false;
    gdsIssuesMatchProject = false;
    gdsSelectedIssue = -1;
    gdsIssueFocusPending = false;
    setRunning(false);
}

std::string App::windowTitle() const {
    if (project.mode == ProjectMode::Gds && !project.fileName.empty()) {
        if (netSimActive && gdsSimScreen) return "VisualGDS — " + project.fileName + " (" + tr("симуляция") + ")";
        return "VisualGDS — " + project.fileName;
    }
    if (project.mode == ProjectMode::Demo) return "VisualGDS — SM83 (" + std::string(tr("демо")) + ")";
    return "VisualGDS";
}

void App::seedContent() {
    signals.clear();
    auto add = [&](const char* id, const char* name, const char* kind, uint32_t color, bool monitored) {
        SignalDef s;
        s.id = id;
        s.name = name;
        s.kind = kind;
        s.color = color;
        s.monitored = monitored;
        signals.push_back(std::move(s));
    };
    add("clk", "CLK", tr("такт"), 0xFFC857, true);
    add("reset", "RESET", tr("сброс"), 0x9FB3C8, false);
    add("a15", "A15", tr("адрес"), 0x5CB8FF, true);
    add("rd", "/RD", tr("чтение"), 0xFF6FB5, true);
    add("db0", "DB0", tr("данные"), 0x44E3A1, true);
    add("nmi", "NMI", tr("вход"), 0xB7A1FF, true);
    add("d0", "/D0", tr("затвор"), 0xF2C66D, false);
    add("q0", "Q0", tr("регистр"), 0x7CD7FF, false);

    rules = {
        {"clk", "CLK", tr("генератор"), tr("Меандр · период 2 шага · 50%"), true, 0, 1, 2, 0},
        {"reset", "RESET", tr("уровень"), tr("Снять 1 → 0, удерживать 1 шаг"), true, 4, 1, 1, 0},
        {"pa", "PA[7:0]", tr("шина"), tr("Установить значение 0x42"), true, 12, 1, 1, 0x42},
        {"nmi", "NMI", tr("импульс"), tr("Активный 0 · длительность 1 шаг"), true, 43, 1, 1, 0},
    };

    tasks = {
        {1042, tr("Разметить слой vias в ROM"), tr("VDD/GND по цвету: 24 зелёных, 6 красных. Проверить пересечения с m1."), "work", "agent-sm83-01", "14:32", "vias", "ROM · X 4 820 · Y 1 940"},
        {1041, tr("Проверить карманы в блоке ALU"), tr("Сверить p-карманы с диффузией по периметру, отметить спорные участки."), "queue", "—", "14:18", "pockets", "ALU · 31 фигура"},
        {1040, tr("Уточнить метку module5"), tr("Найти границу модуля и предложить имя для слоя подсветки."), "queue", "—", "14:05", "modules", "module5 · регион"},
        {1039, tr("Сверить 3via-переходы"), tr("Отчёт: 118 переходов, 0 разрывов, 2 кандидата на ручную проверку."), "done", "agent-sm83-01", "13:48", "vias", "отчёт · 118 переходов"},
    };
    nextTaskId = 1043;
}

void App::loadSettings() {
    settings = Settings{};
    std::ifstream in(dataDir / "settings.ini");
    if (!in) return;
    std::string line;
    while (std::getline(in, line)) {
        const size_t pos = line.find('=');
        if (pos == std::string::npos) continue;
        const std::string key = trimCopy(line.substr(0, pos));
        const std::string value = trimCopy(line.substr(pos + 1));
        if (key == "layout") settings.layout = std::clamp(std::atoi(value.c_str()), 0, 2);
        else if (key == "language") settings.language = langFromCode(value.c_str());
        else if (key == "showLogic") settings.showLogic = readBool(value);
        else if (key == "showGrid") settings.showGrid = readBool(value);
        else if (key == "autoScrollWaves") settings.autoScrollWaves = readBool(value);
        else if (key == "showHints") settings.showHints = readBool(value);
        else if (key == "pixelSnap") settings.pixelSnap = readBool(value);
        else if (key == "runDelayMs") settings.runDelayMs = std::clamp(std::atoi(value.c_str()), 40, 2000);
        else if (key == "runMultiplier") {
            int v = std::atoi(value.c_str());
            settings.runMultiplier = (v == 2 || v == 4) ? v : 1;
        } else if (key == "apiEnabled") settings.apiEnabled = readBool(value);
        else if (key == "apiPort") settings.apiPort = std::clamp(std::atoi(value.c_str()), 1024, 65535);
    }
}

void App::saveSettings() const {
    std::ofstream out(dataDir / "settings.ini");
    if (!out) return;
    out << "layout=" << (int)layout << '\n';
    out << "language=" << langMeta(settings.language).code << '\n';
    out << "showLogic=" << (settings.showLogic ? 1 : 0) << '\n';
    out << "showGrid=" << (settings.showGrid ? 1 : 0) << '\n';
    out << "autoScrollWaves=" << (settings.autoScrollWaves ? 1 : 0) << '\n';
    out << "showHints=" << (settings.showHints ? 1 : 0) << '\n';
    out << "pixelSnap=" << (settings.pixelSnap ? 1 : 0) << '\n';
    out << "runDelayMs=" << settings.runDelayMs << '\n';
    out << "runMultiplier=" << settings.runMultiplier << '\n';
    out << "apiEnabled=" << (settings.apiEnabled ? 1 : 0) << '\n';
    out << "apiPort=" << settings.apiPort << '\n';
}

void App::loadQueue() {
    std::ifstream in(dataDir / "agent_queue.txt");
    if (!in) return;
    std::vector<AgentTask> loaded;
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream ss(line);
        AgentTask t;
        if (!(ss >> t.id >> std::quoted(t.title) >> std::quoted(t.desc) >> std::quoted(t.status)
                 >> std::quoted(t.agent) >> std::quoted(t.time) >> std::quoted(t.tag) >> std::quoted(t.context))) continue;
        loaded.push_back(std::move(t));
    }
    if (!loaded.empty()) {
        tasks = std::move(loaded);
        nextTaskId = 0;
        for (const auto& t : tasks) nextTaskId = std::max(nextTaskId, t.id + 1);
    }
}

void App::saveQueue() const {
    std::ofstream out(dataDir / "agent_queue.txt");
    if (!out) return;
    out << "# VisualGDS agent queue v1\n";
    for (const auto& t : tasks) {
        out << t.id << ' ' << std::quoted(t.title) << ' ' << std::quoted(t.desc) << ' '
            << std::quoted(t.status) << ' ' << std::quoted(t.agent) << ' '
            << std::quoted(t.time) << ' ' << std::quoted(t.tag) << ' '
            << std::quoted(t.context) << '\n';
    }
}

void App::resetCpu() {
    pc = 0;
    acc = 0;
    nmiPending = false;
    previousClk = LogicVal::Zero;
    for (auto& s : signals) {
        s.now = LogicVal::Zero;
        s.prev = LogicVal::Zero;
        s.history.clear();
    }
}

void App::resetSim(bool preRoll) {
    if (netSimActive) {
        resetNetlistSimulation(preRoll);
        return;
    }
    running = false;
    runAccum = 0.0f;
    step = 0;
    conflicts = 0;
    lastChanges = 0;
    settled = true;
    resetCpu();
    evaluateStep(true);
    if (preRoll) {
        while (step < 42) stepSim();
    }
    objectSelected = true;
}

ScenarioRule* App::rule(const std::string& id) {
    for (auto& r : rules) if (r.id == id) return &r;
    return nullptr;
}

const ScenarioRule* App::rule(const std::string& id) const {
    for (const auto& r : rules) if (r.id == id) return &r;
    return nullptr;
}

void App::resetScenario() {
    rules = {
        defaultScenarioRule("clk"),
        defaultScenarioRule("reset"),
        defaultScenarioRule("pa"),
        defaultScenarioRule("nmi"),
    };
}

ScenarioRule App::defaultScenarioRule(const std::string& id) const {
    if (id == "reset") {
        return {"reset", "RESET", tr("уровень"), tr("Снять 1 → 0, удерживать 1 шаг"), true, 4, 1, 1, 0};
    }
    if (id == "pa") {
        return {"pa", "PA[7:0]", tr("шина"), tr("Установить значение 0x42"), true, 12, 1, 1, 0x42};
    }
    if (id == "nmi") {
        return {"nmi", "NMI", tr("импульс"), tr("Активный 0 · длительность 1 шаг"), true, 43, 1, 1, 0};
    }
    return {"clk", "CLK", tr("генератор"), tr("Меандр · период 2 шага · 50%"), true, 0, 1, 2, 0};
}

bool App::addScenarioRule() {
    static const char* kOrder[] = {"clk", "reset", "pa", "nmi"};
    for (const char* id : kOrder) {
        if (!rule(id)) {
            rules.push_back(defaultScenarioRule(id));
            refreshScenarioDescriptions();
            return true;
        }
    }
    return false;
}

void App::removeScenarioRule(const std::string& id) {
    rules.erase(std::remove_if(rules.begin(), rules.end(),
                               [&id](const ScenarioRule& r) { return r.id == id; }),
                rules.end());
    refreshScenarioDescriptions();
}

int App::scenarioActiveCount() const {
    int n = 0;
    for (const ScenarioRule& r : rules) if (r.enabled) ++n;
    return n;
}

namespace {

// Skips whitespace starting at i; returns the advanced position.
size_t stimSkipSpace(const std::string& src, size_t i) {
    while (i < src.size() && (src[i] == ' ' || src[i] == '\t' || src[i] == '\r' || src[i] == '\n')) ++i;
    return i;
}

// Locates the value of "key" inside src[start..end) and returns its first
// character position; npos when the key is absent. Tolerant scanner for the
// small .stim schema — no full JSON grammar needed.
size_t stimFindValue(const std::string& src, size_t start, size_t end, const std::string& key) {
    const std::string needle = "\"" + key + "\"";
    size_t i = start;
    while (true) {
        i = src.find(needle, i);
        if (i == std::string::npos || i >= end) return std::string::npos;
        i += needle.size();
        i = stimSkipSpace(src, i);
        if (i < end && src[i] == ':') {
            return stimSkipSpace(src, i + 1);
        }
    }
}

std::string stimReadString(const std::string& src, size_t& i, size_t end) {
    std::string out;
    if (i >= end || src[i] != '"') return out;
    ++i;
    while (i < end && src[i] != '"') {
        char c = src[i];
        if (c == '\\' && i + 1 < end) {
            ++i;
            const char e = src[i];
            switch (e) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'n': out.push_back('\n'); break;
                case 't': out.push_back('\t'); break;
                case 'r': out.push_back('\r'); break;
                case 'u': {
                    if (i + 4 < end) {
                        const long code = std::strtol(src.substr(i + 1, 4).c_str(), nullptr, 16);
                        if (code >= 32 && code < 127) out.push_back((char)code);
                        i += 4;
                    }
                    break;
                }
                default: out.push_back(e); break;
            }
        } else {
            out.push_back(c);
        }
        ++i;
    }
    if (i < end) ++i; // closing quote
    return out;
}

long stimReadNumber(const std::string& src, size_t i, size_t end) {
    const size_t start = i;
    while (i < end && (std::isdigit((unsigned char)src[i]) || src[i] == '-' || src[i] == '+')) ++i;
    return start < i ? std::strtol(src.substr(start, i - start).c_str(), nullptr, 10) : 0;
}

// Finds the matching closer for the bracket at src[open] (quote-aware).
size_t stimMatchBracket(const std::string& src, size_t open, char openCh, char closeCh) {
    int depth = 0;
    bool inString = false;
    for (size_t i = open; i < src.size(); ++i) {
        const char c = src[i];
        if (inString) {
            if (c == '\\') { ++i; continue; }
            if (c == '"') inString = false;
            continue;
        }
        if (c == '"') inString = true;
        else if (c == openCh) ++depth;
        else if (c == closeCh) {
            --depth;
            if (depth == 0) return i;
        }
    }
    return std::string::npos;
}

// One object of the "rules" array -> a ScenarioRule; false when unusable.
bool stimParseRule(const std::string& src, size_t objStart, size_t objEnd, ScenarioRule& out) {
    const size_t idPos = stimFindValue(src, objStart, objEnd, "id");
    if (idPos == std::string::npos) return false;
    size_t i = idPos;
    const std::string id = stimReadString(src, i, objEnd);
    if (id.empty()) return false;
    out = ScenarioRule{};
    out.id = id;
    if (id == "clk") out.period = 2;
    if (id == "reset") out.step = 4;
    if (id == "pa") { out.step = 12; out.value = 0x42; }
    if (id == "nmi") { out.step = 43; out.duration = 1; }
    if (const size_t p = stimFindValue(src, objStart, objEnd, "enabled"); p != std::string::npos) {
        out.enabled = src.compare(p, 4, "true") == 0;
    }
    if (const size_t p = stimFindValue(src, objStart, objEnd, "step"); p != std::string::npos) {
        out.step = (int)std::clamp(stimReadNumber(src, p, objEnd), 0L, 9999L);
    }
    if (const size_t p = stimFindValue(src, objStart, objEnd, "duration"); p != std::string::npos) {
        out.duration = (int)std::clamp(stimReadNumber(src, p, objEnd), 1L, 999L);
    }
    if (const size_t p = stimFindValue(src, objStart, objEnd, "period"); p != std::string::npos) {
        out.period = (int)std::clamp(stimReadNumber(src, p, objEnd), 1L, 999L);
    }
    if (const size_t p = stimFindValue(src, objStart, objEnd, "value"); p != std::string::npos) {
        out.value = (int)std::clamp(stimReadNumber(src, p, objEnd), 0L, 255L);
    }
    return true;
}

} // namespace

bool App::saveScenario(const std::filesystem::path& path) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    auto kindAscii = [](const std::string& id) {
        if (id == "reset") return "level";
        if (id == "pa") return "bus";
        if (id == "nmi") return "pulse";
        return "clock";
    };
    out << "{\n  \"schema\": 1,\n  \"application\": \"VisualGDS\",\n  \"rules\": [";
    for (size_t i = 0; i < rules.size(); ++i) {
        const ScenarioRule& r = rules[i];
        out << (i ? ",\n" : "\n");
        out << "    {\"id\": \"" << r.id << "\", \"kind\": \"" << kindAscii(r.id) << "\", \"enabled\": "
            << (r.enabled ? "true" : "false");
        if (r.id != "clk") out << ", \"step\": " << r.step;
        if (r.id == "nmi") out << ", \"duration\": " << r.duration;
        if (r.id == "clk") out << ", \"period\": " << r.period;
        if (r.id == "pa") out << ", \"value\": " << (r.value & 0xFF);
        out << "}";
    }
    out << (rules.empty() ? "]\n" : "\n  ]\n");
    out << "}\n";
    if (!out) return false;
    scenarioFile = path;
    return true;
}

bool App::loadScenario(const std::filesystem::path& path, std::string& skippedNote) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream buffer;
    buffer << in.rdbuf();
    const std::string src = buffer.str();

    const size_t rulesKey = src.find("\"rules\"");
    if (rulesKey == std::string::npos) return false;
    const size_t arrayOpen = stimFindValue(src, rulesKey, src.size(), "rules");
    if (arrayOpen == std::string::npos || arrayOpen >= src.size() || src[arrayOpen] != '[') return false;
    const size_t arrayClose = stimMatchBracket(src, arrayOpen, '[', ']');
    if (arrayClose == std::string::npos) return false;

    std::vector<ScenarioRule> loaded;
    int unknown = 0;
    size_t cursor = arrayOpen + 1;
    while (cursor < arrayClose) {
        const size_t objOpen = src.find('{', cursor);
        if (objOpen == std::string::npos || objOpen > arrayClose) break;
        const size_t objClose = stimMatchBracket(src, objOpen, '{', '}');
        if (objClose == std::string::npos || objClose > arrayClose) break;
        ScenarioRule parsed;
        if (stimParseRule(src, objOpen, objClose + 1, parsed)) {
            if (parsed.id == "clk" || parsed.id == "reset" || parsed.id == "pa" || parsed.id == "nmi") {
                loaded.push_back(parsed);
            } else {
                ++unknown;
            }
        }
        cursor = objClose + 1;
    }

    rules = std::move(loaded);
    refreshScenarioDescriptions();
    scenarioFile = path;
    skippedNote = unknown > 0 ? std::to_string(unknown) : std::string();
    return true;
}

void App::refreshScenarioDescriptions() {
    auto pluralSteps = [](int n) -> const char* {
        const int mod100 = n % 100;
        const int mod10 = n % 10;
        if (mod100 >= 11 && mod100 <= 14) return tr("шагов");
        if (mod10 == 1) return tr("шаг");
        if (mod10 >= 2 && mod10 <= 4) return tr("шага");
        return tr("шагов");
    };
    for (auto& r : rules) {
        if (r.id == "clk") {
            r.desc = trf("Меандр · период %d %s · 50%", std::max(1, r.period), pluralSteps(std::max(1, r.period)));
        } else if (r.id == "reset") {
            r.desc = trf("Снять 1 → 0 на шаге %d", r.step);
        } else if (r.id == "pa") {
            char buf[64];
            std::snprintf(buf, sizeof(buf), trFmt("Установить значение 0x%02X на шаге %d"), r.value & 0xFF, r.step);
            r.desc = buf;
        } else if (r.id == "nmi") {
            r.desc = trf("Активный 0 · длительность %d %s · шаг %d", std::max(1, r.duration),
                         pluralSteps(std::max(1, r.duration)), r.step);
        }
    }
}

void App::applyScenarioInputs(int atStep, bool& clk, bool& reset, bool& nmi, int& pa) const {
    const ScenarioRule* c = rule("clk");
    const ScenarioRule* r = rule("reset");
    const ScenarioRule* n = rule("nmi");
    const ScenarioRule* p = rule("pa");

    clk = false;
    if (c && c->enabled) {
        const int period = std::max(1, c->period);
        const int half = std::max(1, period / 2);
        clk = ((atStep / half) % 2) == 0;
    }
    reset = false;
    if (r && r->enabled) reset = atStep < r->step;
    nmi = true;
    if (n && n->enabled) nmi = !(atStep >= n->step && atStep < n->step + std::max(1, n->duration));
    pa = 0;
    if (p && p->enabled && atStep >= p->step) pa = p->value & 0xFF;
}

uint8_t App::dataByte(int pa) const {
    return (uint8_t)((pc * 3 + pa) & 0xFF);
}

void App::evaluateStep(bool initial) {
    if (!initial) {
        for (auto& s : signals) s.prev = s.now;
    }

    bool clk = false, reset = false, nmi = true;
    int pa = 0;
    applyScenarioInputs(step, clk, reset, nmi, pa);
    const bool rising = !initial && previousClk == LogicVal::Zero && clk;
    const bool prevWasZero = previousClk == LogicVal::Zero;

    if (reset) {
        pc = 0;
        acc = 0;
        nmiPending = false;
    } else {
        if (!nmi) nmiPending = true;
        if (rising && prevWasZero) {
            if (nmiPending) {
                pc = 0x20;
                nmiPending = false;
            } else {
                pc = (uint8_t)(pc + 1);
            }
            const int phase = pc & 3;
            const bool readActive = (phase == 1 || phase == 2);
            if (readActive) acc = dataByte(pa);
        }
    }

    const int phase = pc & 3;
    const bool readActive = !reset && (phase == 1 || phase == 2);
    const bool a15 = (((uint16_t)(0x7FE0 + pc)) & 0x8000) != 0;
    const LogicVal rd = readActive ? LogicVal::Zero : LogicVal::One;
    const uint8_t data = dataByte(pa);
    const LogicVal db0 = readActive ? ((data & 1) ? LogicVal::One : LogicVal::Zero) : LogicVal::HighZ;
    const LogicVal d0 = (pc & 2) ? LogicVal::One : LogicVal::Zero;
    const LogicVal q0 = (acc & 1) ? LogicVal::One : LogicVal::Zero;

    auto set = [&](const std::string& id, LogicVal value) {
        SignalDef* s = findSignal(id);
        if (!s) return;
        s->now = value;
        s->history.push_back(value);
        if (initial) s->prev = value;
    };

    set("clk", clk ? LogicVal::One : LogicVal::Zero);
    set("reset", reset ? LogicVal::One : LogicVal::Zero);
    set("nmi", nmi ? LogicVal::One : LogicVal::Zero);
    set("a15", a15 ? LogicVal::One : LogicVal::Zero);
    set("rd", rd);
    set("db0", db0);
    set("d0", d0);
    set("q0", q0);

    previousClk = clk ? LogicVal::One : LogicVal::Zero;
    settled = true;
    lastChanges = 0;
    // The demo engine resolves a step in one delta; conflicts are counted by the
    // bus resolver when two active drivers disagree (not triggered by the demo program).
    conflicts = 0;
}

void App::stepSim() {
    if (netSimActive) {
        ++step;
        evaluateNetlistStep(false);
        return;
    }
    ++step;
    evaluateStep(false);
}

void App::tick(float dt) {
    if (toastTimer > 0.0f) toastTimer = std::max(0.0f, toastTimer - dt);
    if (settingsSavedFlash > 0.0f) settingsSavedFlash = std::max(0.0f, settingsSavedFlash - dt);
    drainWizardJob();
    if (!running) return;
    const float interval = std::max(0.03f, settings.runDelayMs / 1000.0f) / std::max(1, settings.runMultiplier);
    runAccum += dt;
    int guard = 0;
    while (runAccum >= interval && guard < 5) {
        stepSim();
        runAccum -= interval;
        ++guard;
    }
    if (guard == 5) runAccum = 0.0f;
}

SignalDef* App::findSignal(const std::string& id) {
    for (auto& s : signals) if (s.id == id) return &s;
    return nullptr;
}

const SignalDef* App::findSignal(const std::string& id) const {
    for (const auto& s : signals) if (s.id == id) return &s;
    return nullptr;
}

LogicVal App::value(const std::string& id) const {
    const SignalDef* s = findSignal(id);
    return s ? s->now : LogicVal::HighZ;
}

LogicVal App::previous(const std::string& id) const {
    const SignalDef* s = findSignal(id);
    return s ? s->prev : LogicVal::HighZ;
}

bool App::addMonitor(const std::string& id) {
    SignalDef* s = findSignal(id);
    if (!s || !s->canMonitor) return false;
    if (s->monitored) return false;
    s->monitored = true;
    return true;
}

std::vector<SignalDef*> App::monitoredSignals() {
    std::vector<SignalDef*> out;
    for (auto& s : signals) if (s.monitored) out.push_back(&s);
    return out;
}

std::vector<const SignalDef*> App::monitoredSignals() const {
    std::vector<const SignalDef*> out;
    for (const auto& s : signals) if (s.monitored) out.push_back(&s);
    return out;
}

const std::vector<const SignalDef*> App::allSignals() const {
    std::vector<const SignalDef*> out;
    for (const auto& s : signals) out.push_back(&s);
    return out;
}

void App::toggleLayer(int index) {
    if (index < 0 || index >= (int)layerVisible.size()) return;
    layerVisible[index] = !layerVisible[index];
}

std::array<MarkerDef, 5> App::markersFor(LayoutMode mode) {
    if (mode == LayoutMode::Flow) {
        return {{{0.220f, 0.294f, "clk"}, {0.340f, 0.320f, "a15"}, {0.616f, 0.288f, "rd"}, {0.862f, 0.316f, "db0"}, {0.678f, 0.504f, "nmi"}}};
    }
    if (mode == LayoutMode::Studio) {
        return {{{0.184f, 0.294f, "clk"}, {0.306f, 0.424f, "a15"}, {0.632f, 0.442f, "rd"}, {0.804f, 0.420f, "db0"}, {0.462f, 0.576f, "nmi"}}};
    }
    return {{{0.174f, 0.466f, "a15"}, {0.373f, 0.420f, "clk"}, {0.698f, 0.439f, "rd"}, {0.832f, 0.306f, "db0"}, {0.620f, 0.554f, "nmi"}}};
}

const char* App::objectName(LayoutMode mode) {
    return mode == LayoutMode::Flow ? "FET M21" : mode == LayoutMode::Studio ? "FET M33" : "FET M12";
}

const char* App::objectRegion(LayoutMode mode) {
    return mode == LayoutMode::Cockpit ? tr("Регистровый файл · ячейка Reg 1") : tr("Блок управления · module5");
}

const char* App::objectCoords(LayoutMode mode) {
    return mode == LayoutMode::Flow ? "X 4 120 · Y 1 860" : mode == LayoutMode::Studio ? "X 4 820 · Y 1 940" : "X 2 415 · Y 3 380";
}

const char* App::objectGate(LayoutMode) {
    return "/D0";
}

void App::addSelectedToMonitor() {
    if (addMonitor("d0")) {
        showToast("Сигнал /D0 добавлен в монитор");
    } else {
        showToast("Сигнал /D0 уже в мониторе");
    }
}

int App::activeTaskCount() const {
    int count = 0;
    for (const auto& t : tasks) if (t.status != "done") ++count;
    return count;
}

int App::taskCount(const std::string& status) const {
    int count = 0;
    for (const auto& t : tasks) if (t.status == status) ++count;
    return count;
}

void App::addAgentNote() {
    std::string body = trimCopy(agentNote);
    if (body.empty()) return;
    AgentTask task;
    task.id = nextTaskId++;
    std::string firstLine = body;
    const size_t lineEnd = firstLine.find('\n');
    if (lineEnd != std::string::npos) firstLine = firstLine.substr(0, lineEnd);
    firstLine = trimCopy(firstLine);
    if (firstLine.size() > 58) firstLine = firstLine.substr(0, 55) + "...";
    task.title = firstLine.empty() ? tr("Заметка агенту") : firstLine;
    task.desc = squeeze(body);
    task.status = "queue";
    task.agent = "—";
    task.time = currentClock();
    task.tag = agentType;
    task.context = std::string(objectName(layout)) + " · " + objectCoords(layout);
    tasks.insert(tasks.begin(), task);
    agentNote.clear();
    saveQueue();
    showToast("Заметка добавлена в очередь агентов");
}

// ---- Netlist overlay on the GDS canvas ------------------------------------

namespace {

std::string escapeJsonString(const std::string& value) {
    std::string out;
    out.reserve(value.size() + 8);
    char buffer[8];
    for (char c : value) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if ((unsigned char)c < 0x20) {
                    std::snprintf(buffer, sizeof(buffer), "\\u%04x", (unsigned char)c);
                    out += buffer;
                } else {
                    out.push_back(c);
                }
        }
    }
    return out;
}

std::string jsonNumber(double value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.4g", value);
    return buffer;
}

} // namespace

bool App::loadSpiceForExtraction(const std::filesystem::path& path) {
    spiceError.clear();
    spiceLoaded = false;
    spiceSourceName.clear();
    spiceBindInput.clear();
    spiceNetlist = spice::Netlist{};
    spiceBinding = spice::Binding{};
    if (!gdsExtractionDone || gdsExtraction.devices.empty()) {
        spiceError = "Сначала извлеките нетлист из GDS.";
        return false;
    }
    std::string error;
    if (!spiceNetlist.load(path, error)) {
        spiceError = error;
        return false;
    }
    spiceBinding.reset(gdsExtraction, spiceNetlist);
    spiceBinding.autoBindById();
    spiceLoaded = true;
    spiceSourceName = gdsio::pathToUtf8(path.filename());
    return true;
}

void App::autoBindSpice() {
    if (!spiceLoaded) return;
    spiceBinding.reset(gdsExtraction, spiceNetlist);
    spiceBinding.autoBindById();
}

bool App::bindSpiceDevice(int deviceId, const std::string& externalName) {
    if (!spiceLoaded) return false;
    return spiceBinding.bind(deviceId, externalName);
}

bool App::unbindSpiceDevice(int deviceId) {
    if (!spiceLoaded) return false;
    return spiceBinding.unbind(deviceId);
}

void App::requestNetlistFocus(double x0Um, double y0Um, double x1Um, double y1Um) {
    gdsFocusRectUm[0] = x0Um;
    gdsFocusRectUm[1] = y0Um;
    gdsFocusRectUm[2] = x1Um;
    gdsFocusRectUm[3] = y1Um;
    gdsNetlistFocusPending = true;
}

void App::selectNetlistDevice(int deviceId, bool focus) {
    if (deviceId < 1 || deviceId > (int)gdsExtraction.devices.size()) deviceId = -1;
    gdsSelectedDevice = deviceId;
    if (!focus || deviceId < 0) return;
    const netlist::Device& device = gdsExtraction.devices[(size_t)deviceId - 1u];
    if (!device.bboxUm.valid) return;
    requestNetlistFocus(device.bboxUm.x0, device.bboxUm.y0, device.bboxUm.x1, device.bboxUm.y1);
}

void App::selectNetlistDeviceExclusive(int deviceId, bool focus) {
    gdsSelectedNet = -1;
    refreshNetHighlightMask();
    selectNetlistDevice(deviceId, focus);
}

void App::selectNetlistNet(int netId, bool focus) {
    if (netId < 1 || netId > (int)gdsExtraction.nets.size()) netId = -1;
    gdsSelectedNet = netId;
    refreshNetHighlightMask();
    if (!focus || netId < 0) return;
    const netlist::Net& net = gdsExtraction.nets[(size_t)netId - 1u];
    if (!net.bboxPx.valid) return;
    // Raster pixels -> GDS micrometres (rows run downwards from the top edge).
    const double nmpp = gdsExtraction.nmPerPixel;
    const double x0 = (gdsExtraction.originXnm + net.bboxPx.x0 * nmpp) * 1e-3;
    const double x1 = (gdsExtraction.originXnm + (net.bboxPx.x1 + 1.0) * nmpp) * 1e-3;
    const double y0 = (gdsExtraction.originYnm - (net.bboxPx.y1 + 1.0) * nmpp) * 1e-3;
    const double y1 = (gdsExtraction.originYnm - net.bboxPx.y0 * nmpp) * 1e-3;
    requestNetlistFocus(x0, y0, x1, y1);
}

void App::clearNetlistSelection() {
    gdsSelectedDevice = -1;
    gdsSelectedNet = -1;
    gdsNetlistFocusPending = false;
    refreshNetHighlightMask();
}

void App::selectNetlistNetExclusive(int netId, bool focus) {
    gdsSelectedDevice = -1;
    selectNetlistNet(netId, focus);
}

int App::netPickAt(int pixelX, int pixelY) const {
    if (netPickMap.empty() || pixelX < 0 || pixelY < 0 || pixelX >= netPickMapWidth ||
        pixelY >= netPickMapHeight) {
        return -1;
    }
    return netPickMap[(size_t)pixelY * (size_t)netPickMapWidth + (size_t)pixelX];
}

void App::buildNetPickMap() {
    netPickMap.clear();
    netPickMapWidth = 0;
    netPickMapHeight = 0;
    if (!gdsExtractionDone || !gdsExtraction.netGeometryCaptured) return;
    const size_t pixels = (size_t)gdsExtraction.rasterWidth * (size_t)gdsExtraction.rasterHeight;
    if (pixels == 0 || pixels > 90000000u) return;
    netPickMap.assign(pixels, 0);
    for (const netlist::Net& net : gdsExtraction.nets) {
        if (net.runs.empty() || net.id < 1 || net.id > 65535) continue;
        for (const netlist::NetRun& run : net.runs) {
            uint16_t* row = netPickMap.data() + (size_t)run.y * (size_t)gdsExtraction.rasterWidth;
            std::fill(row + run.x0, row + run.x1 + 1, (uint16_t)net.id);
        }
    }
    netPickMapWidth = gdsExtraction.rasterWidth;
    netPickMapHeight = gdsExtraction.rasterHeight;
}

void App::refreshNetHighlightMask() {
    netHighlightMask.clear();
    netHighlightMaskWidth = 0;
    netHighlightMaskHeight = 0;
    ++netHighlightStamp;
    if (gdsSelectedNet < 1 || gdsSelectedNet > (int)gdsExtraction.nets.size()) return;
    if (!gdsExtraction.netGeometryCaptured) return;
    const netlist::Net& net = gdsExtraction.nets[(size_t)gdsSelectedNet - 1u];
    if (net.runs.empty()) return;
    const size_t pixels = (size_t)gdsExtraction.rasterWidth * (size_t)gdsExtraction.rasterHeight;
    if (pixels == 0 || pixels > 80000000u) return;
    netHighlightMask.assign(pixels, 0);
    for (const netlist::NetRun& run : net.runs) {
        uint8_t* row = netHighlightMask.data() + (size_t)run.y * (size_t)gdsExtraction.rasterWidth;
        std::fill(row + run.x0, row + run.x1 + 1, 255);
    }
    netHighlightMaskWidth = gdsExtraction.rasterWidth;
    netHighlightMaskHeight = gdsExtraction.rasterHeight;
}

std::string App::netlistDeviceLabel(int deviceId) const {
    if (spiceLoaded) {
        const std::string name = spiceBinding.deviceName(deviceId);
        if (!name.empty()) return name;
    }
    return "M" + std::to_string(deviceId);
}

std::string App::netlistNetLabel(int netId) const {
    if (netId < 1 || netId > (int)gdsExtraction.nets.size()) return {};
    if (spiceLoaded) {
        const std::string& name = spiceBinding.netName(netId);
        if (!name.empty()) return name;
    }
    return gdsExtraction.nets[(size_t)netId - 1u].name;
}

std::vector<NetlistSearchResult> App::netlistSearch(const std::string& query) const {
    std::vector<NetlistSearchResult> results;
    const std::string needle = toLowerCopy(trimCopy(query));
    if (needle.empty() || !gdsExtractionDone) return results;
    constexpr int kMaxResults = 200;
    auto matches = [&](const std::string& text) { return toLowerCopy(text).find(needle) != std::string::npos; };
    for (const netlist::Device& device : gdsExtraction.devices) {
        if (matches("M" + std::to_string(device.id)) ||
            (spiceLoaded && matches(spiceBinding.deviceName(device.id)))) {
            results.push_back({false, device.id});
            if ((int)results.size() >= kMaxResults) return results;
        }
    }
    for (const netlist::Net& net : gdsExtraction.nets) {
        if (matches(net.name) || (spiceLoaded && matches(spiceBinding.netName(net.id)))) {
            results.push_back({true, net.id});
            if ((int)results.size() >= kMaxResults) return results;
        }
    }
    return results;
}

std::string App::netlistElementContextJson() const {
    if (!gdsExtractionDone) return {};
    std::string json = "{\"schema\":\"visualgds.netlist_ref.v1\"";
    json += ",\"gds\":\"" + escapeJsonString(gdsExtractionSource) + "\"";
    json += ",\"cell\":\"" + escapeJsonString(gdsExtraction.cellName) + "\"";
    if (!gdsOutputs.netlistJson.empty()) {
        json += ",\"netlist_json\":\"" + escapeJsonString(gdsio::pathToUtf8(gdsOutputs.netlistJson)) + "\"";
    }
    if (!gdsOutputs.spice.empty()) {
        json += ",\"netlist_spice\":\"" + escapeJsonString(gdsio::pathToUtf8(gdsOutputs.spice)) + "\"";
    }
    if (spiceLoaded && !spiceSourceName.empty()) {
        json += ",\"spice_imported\":\"" + escapeJsonString(spiceSourceName) + "\"";
    }
    if (gdsSelectedDevice > 0 && gdsSelectedDevice <= (int)gdsExtraction.devices.size()) {
        const netlist::Device& device = gdsExtraction.devices[(size_t)gdsSelectedDevice - 1u];
        json += ",\"element\":{\"kind\":\"device\",\"id\":" + std::to_string(device.id);
        json += ",\"label\":\"" + escapeJsonString(netlistDeviceLabel(device.id)) + "\"";
        json += ",\"type\":\"" + escapeJsonString(device.type) + "\"";
        json += ",\"gate\":" + std::to_string(device.gate);
        json += ",\"source\":" + std::to_string(device.source);
        json += ",\"drain\":" + std::to_string(device.drain);
        json += ",\"nets\":{\"gate\":\"" + escapeJsonString(netlistNetLabel(device.gate)) + "\"";
        json += ",\"source\":\"" + escapeJsonString(netlistNetLabel(device.source)) + "\"";
        json += ",\"drain\":\"" + escapeJsonString(netlistNetLabel(device.drain)) + "\"}";
        if (device.bboxUm.valid) {
            json += ",\"bbox_um\":[" + jsonNumber(device.bboxUm.x0) + "," + jsonNumber(device.bboxUm.y0) +
                    "," + jsonNumber(device.bboxUm.x1) + "," + jsonNumber(device.bboxUm.y1) + "]";
        }
        json += ",\"flags\":{";
        json += "\"gate_tied\":" + std::string(device.gateTied ? "true" : "false");
        json += ",\"source_drain_tied\":" + std::string(device.sourceDrainTied ? "true" : "false");
        json += ",\"depletion_candidate\":" + std::string(device.depletionCandidate ? "true" : "false");
        json += ",\"pullup\":" + std::string(device.pullupLoad ? "true" : "false");
        json += "}}";
    } else if (gdsSelectedNet > 0 && gdsSelectedNet <= (int)gdsExtraction.nets.size()) {
        const netlist::Net& net = gdsExtraction.nets[(size_t)gdsSelectedNet - 1u];
        json += ",\"element\":{\"kind\":\"net\",\"id\":" + std::to_string(net.id);
        json += ",\"label\":\"" + escapeJsonString(netlistNetLabel(net.id)) + "\"";
        json += ",\"extraction_name\":\"" + escapeJsonString(net.name) + "\"";
        json += ",\"terminal_count\":" + std::to_string(net.terminalCount);
        json += ",\"gate_count\":" + std::to_string(net.gateCount);
        json += ",\"tap_count\":" + std::to_string(net.tapCount);
        if (net.bboxPx.valid) {
            json += ",\"bbox_px\":[" + jsonNumber(net.bboxPx.x0) + "," + jsonNumber(net.bboxPx.y0) +
                    "," + jsonNumber(net.bboxPx.x1) + "," + jsonNumber(net.bboxPx.y1) + "]";
        }
        json += "}}";
    } else if (gdsSelectedIssue >= 0 && gdsSelectedIssue < (int)gdsExtraction.issues.size()) {
        const netlist::Issue& issue = gdsExtraction.issues[(size_t)gdsSelectedIssue];
        json += ",\"element\":{\"kind\":\"issue\",\"id\":" + std::to_string(gdsSelectedIssue);
        json += ",\"category\":\"" + escapeJsonString(issue.category) + "\"";
        json += ",\"message\":\"" + escapeJsonString(issue.message) + "\"";
        json += ",\"severity\":\"" +
                std::string(issue.severity == netlist::Issue::Severity::Error
                                ? "error"
                                : issue.severity == netlist::Issue::Severity::Warning ? "warning" : "info") +
                "\"";
        if (issue.gdsUm.valid) {
            json += ",\"bbox_um\":[" + jsonNumber(issue.gdsUm.x0) + "," + jsonNumber(issue.gdsUm.y0) +
                    "," + jsonNumber(issue.gdsUm.x1) + "," + jsonNumber(issue.gdsUm.y1) + "]";
        }
        if (issue.device > 0) json += ",\"device\":" + std::to_string(issue.device);
        if (issue.net > 0) json += ",\"net\":" + std::to_string(issue.net);
        json += "}}";
    } else {
        return {};
    }
    return json;
}

void App::addNetlistAgentTask() {
    if (!gdsExtractionDone) return;
    std::string title;
    std::string desc;
    if (gdsSelectedDevice > 0) {
        const netlist::Device& device = gdsExtraction.devices[(size_t)gdsSelectedDevice - 1u];
        title = trf("Нетлист: %s (%s)", netlistDeviceLabel(device.id).c_str(), device.type.c_str());
        desc = trf("Транзистор %s: затвор %s, исток %s, сток %s. Контекст содержит точные координаты и файлы нетлиста.",
                   netlistDeviceLabel(device.id).c_str(), netlistNetLabel(device.gate).c_str(),
                   netlistNetLabel(device.source).c_str(), netlistNetLabel(device.drain).c_str());
    } else if (gdsSelectedNet > 0) {
        title = trf("Нетлист: цепь %s", netlistNetLabel(gdsSelectedNet).c_str());
        desc = trf("Цепь %s: %d затворов, %d терминалов.", netlistNetLabel(gdsSelectedNet).c_str(),
                   gdsExtraction.nets[(size_t)gdsSelectedNet - 1u].gateCount,
                   gdsExtraction.nets[(size_t)gdsSelectedNet - 1u].terminalCount);
    } else if (gdsSelectedIssue >= 0) {
        const netlist::Issue& issue = gdsExtraction.issues[(size_t)gdsSelectedIssue];
        title = trf("Проблема: %s", issue.category.c_str());
        desc = issue.message;
    } else {
        return;
    }
    AgentTask task;
    task.id = nextTaskId++;
    task.title = title.substr(0, 58);
    task.desc = desc;
    task.status = "queue";
    task.agent = "—";
    task.time = currentClock();
    task.tag = "нетлист";
    task.context = netlistElementContextJson();
    tasks.insert(tasks.begin(), task);
    saveQueue();
    showToast("Задание добавлено в очередь агентов");
}

void App::setRunMultiplier(int value) {
    if (value != 1 && value != 2 && value != 4) value = 1;
    settings.runMultiplier = value;
}

void App::showToast(const std::string& text, float seconds) {
    toast = tr(text.c_str());
    toastTimer = seconds;
}

bool App::exportVCD(const std::filesystem::path& path) const {
    const auto monitored = monitoredSignals();
    if (monitored.empty()) return false;
    std::error_code ec;
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    out << "$date\n\t" << currentClock() << " local time\n$end\n";
    out << "$version\n\tVisualGDS 0.6.3\n$end\n";
    out << "$timescale\n\t1 step\n$end\n";
    out << "$scope module visualgds $end\n";
    const std::string symbols = "!\"#$%&'()*+,-./0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_`abcdefghijklmnopqrstuvwxyz";
    for (size_t i = 0; i < monitored.size(); ++i) {
        const char symbol = i < symbols.size() ? symbols[i] : '?';
        std::string ref = monitored[i]->id;
        std::replace(ref.begin(), ref.end(), ' ', '_');
        out << "$var wire 1 " << symbol << " " << ref << " $end\n";
    }
    out << "$upscope $end\n$enddefinitions $end\n";
    auto emit = [&](int at, bool all) {
        out << '#' << at << '\n';
        for (size_t i = 0; i < monitored.size(); ++i) {
            const SignalDef* s = monitored[i];
            if (s->history.empty()) continue;
            const size_t index = (size_t)std::min<int>(at, (int)s->history.size() - 1);
            const LogicVal v = s->history[index];
            if (!all && index > 0) {
                const LogicVal p = s->history[index - 1];
                if (p == v) continue;
            }
            const char symbol = i < symbols.size() ? symbols[i] : '?';
            char val = v == LogicVal::Zero ? '0' : v == LogicVal::One ? '1' : 'z';
            out << val << symbol << '\n';
        }
    };
    emit(0, true);
    for (int at = 1; at <= step; ++at) {
        bool any = false;
        for (const SignalDef* s : monitored) {
            if (!s->history.empty() && (size_t)at < s->history.size() && at > 0 &&
                s->history[at] != s->history[at - 1]) {
                any = true;
                break;
            }
        }
        if (any || (at % 10) == 0) emit(at, false);
    }
    return true;
}

namespace {

// Auto output name: the recovered Topo sets are recognized by a filename
// substring so repeated conversions overwrite their own previous result.
std::filesystem::path wizardAutoOutputPath(const App& app) {
    bool hasSm83 = false, has2A03 = false, has2C02 = false, has6502 = false;
    for (const WizardSource& source : app.wizardSources) {
        const std::string name = toLowerCopy(source.fileName);
        hasSm83 |= name.find("sm83") != std::string::npos;
        has2A03 |= name.find("2a03") != std::string::npos;
        has2C02 |= name.find("2c02") != std::string::npos;
        has6502 |= name.find("6502") != std::string::npos;
    }
    const char* outputName = hasSm83 ? "sm83_from_png.gds"
        : has2A03 ? "2A03G_from_png.gds"
        : has2C02 ? "2C02G_from_png.gds"
        : has6502 ? "6502_from_png.gds"
        : "masks_from_png.gds";
    return app.exportDir / outputName;
}

} // namespace

std::filesystem::path App::wizardTargetPath() const {
    if (!wizardOutputOverride.empty()) return wizardOutputOverride;
    return wizardAutoOutputPath(*this);
}

bool App::addWizardSourceFromDialog() {
    const auto files = gds::pickPngFiles();
    if (files.empty()) return false;
    int added = 0;
    for (const auto& path : files) {
        bool duplicate = false;
        for (const auto& existing : wizardSources) {
            std::error_code equivalentError;
            if (std::filesystem::equivalent(path, existing.path, equivalentError)) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) continue;
        WizardSource src;
        std::string error;
        if (!gds::makeWizardSource(path, src, error)) continue;
        wizardSources.push_back(std::move(src));
        ++added;
    }
    if (added == 0) {
        showToast("Не удалось добавить PNG-маски");
        return false;
    }
    wizardDone = false;
    wizardSkipped = 0;
    wizardColorGroups = 0;
    wizardWarning.clear();
    ++wizardPreviewStamp;
    return true;
}

bool App::runWizardConversion() {
    if (wizardSources.empty()) {
        showToast("Добавьте PNG-маски для конвертации");
        return false;
    }
    std::error_code ec;
    std::filesystem::create_directories(exportDir, ec);
    const std::filesystem::path output = wizardAutoOutputPath(*this);
    gds::ConvertStats stats;
    const bool ok = gds::convertSourcesToGds(wizardSources, output, stats);
    WizardJobResult result;
    result.ok = ok;
    result.output = output;
    result.polygons = stats.polygons;
    result.angleCount = stats.angleCount;
    result.skipped = stats.skipped;
    result.colorGroups = stats.colorGroups;
    result.vddVias = stats.vddVias;
    result.gndVias = stats.gndVias;
    result.warning = stats.warnings.empty() ? std::string() : stats.warnings.front();
    result.error = stats.error;
    applyWizardJobResult(result);
    return ok;
}

bool App::startWizardConversion(const std::filesystem::path& output) {
    if (wizardSources.empty()) {
        showToast("Добавьте PNG-маски для конвертации");
        return false;
    }
    int expected = 0;
    if (!wizardJobState.compare_exchange_strong(expected, 1)) return false;
    if (wizardJobThread.joinable()) wizardJobThread.join();
    const std::vector<WizardSource> snapshot = wizardSources;
    std::error_code ec;
    std::filesystem::create_directories(output.parent_path(), ec);
    wizardProgress = 0.0f;
    wizardJobProgress = 0.0f;
    wizardDone = false;
    wizardWarning.clear();
    wizardJobThread = std::thread([this, snapshot, output]() {
        gds::ConvertStats stats;
        std::function<void(float)> progress = [this](float value) {
            wizardJobProgress.store(value, std::memory_order_relaxed);
        };
        const bool ok = gds::convertSourcesToGds(snapshot, output, stats, gds::ConvertOptions{}, &progress);
        WizardJobResult result;
        result.ok = ok;
        result.output = output;
        result.polygons = stats.polygons;
        result.angleCount = stats.angleCount;
        result.skipped = stats.skipped;
        result.colorGroups = stats.colorGroups;
        result.vddVias = stats.vddVias;
        result.gndVias = stats.gndVias;
        result.warning = stats.warnings.empty() ? std::string() : stats.warnings.front();
        result.error = stats.error;
        {
            std::lock_guard<std::mutex> lock(wizardJobMutex);
            wizardJobResult = std::move(result);
        }
        wizardJobState.store(2, std::memory_order_release);
    });
    return true;
}

void App::drainWizardJob() {
    const int state = wizardJobState.load(std::memory_order_acquire);
    if (state == 1) {
        wizardProgress = wizardJobProgress.load(std::memory_order_relaxed);
        return;
    }
    if (state != 2) return;
    if (wizardJobThread.joinable()) wizardJobThread.join();
    WizardJobResult result;
    {
        std::lock_guard<std::mutex> lock(wizardJobMutex);
        result = std::move(wizardJobResult);
        wizardJobResult = WizardJobResult{};
    }
    wizardJobState.store(0, std::memory_order_relaxed);
    wizardProgress = 0.0f;
    applyWizardJobResult(result);
}

void App::applyWizardJobResult(const WizardJobResult& result) {
    if (result.ok) {
        wizardDone = true;
        wizardOutput = result.output.string();
        wizardPolygons = result.polygons;
        wizardAngleCount = result.angleCount;
        wizardSkipped = result.skipped;
        wizardColorGroups = result.colorGroups;
        wizardVddVias = result.vddVias;
        wizardGndVias = result.gndVias;
        wizardWarning = result.warning;
        wizardProgress = 1.0f;
        if (result.skipped > 0) {
            showToast(trf("GDS сохранён, но пропущено контуров: %d", result.skipped));
        } else {
            showToast(trf("GDS сохранён: %s", result.output.filename().string().c_str()));
        }
    } else {
        wizardDone = false;
        wizardWarning = result.error.empty() ? tr("не удалось прочитать PNG") : result.error;
        showToast(trf("Не удалось конвертировать: %s", wizardWarning.c_str()));
    }
}

bool App::extractGds(const std::filesystem::path& path) {
    stopNetlistSimulation();
    gdsExtractionDone = false;
    gdsExtractionError.clear();
    gdsExtractionSource = gdsio::pathToUtf8(path);
    gdsExtractionName = gdsio::pathToUtf8(path.filename());
    gdsExtractionPath = path;
    gdsIssuesMatchProject = false;
    gdsSelectedIssue = -1;
    gdsIssueFocusPending = false;
    clearNetlistSelection();
    gdsNetlistSearch.clear();
    spiceLoaded = false;
    spiceSourceName.clear();
    spiceError.clear();
    spiceBindInput.clear();
    spiceNetlist = spice::Netlist{};
    spiceBinding = spice::Binding{};
    netHighlightMask.clear();
    netHighlightMaskWidth = 0;
    netHighlightMaskHeight = 0;
    ++netHighlightStamp;
    netPickMap.clear();
    netPickMapWidth = 0;
    netPickMapHeight = 0;
    gdsExtraction = netlist::Extraction{};
    gdsOutputs = netlist::OutputPaths{};
    netMapping = netsim::Mapping{};
    netMappingDraft = netsim::Mapping{};
    netVddCandidates.clear();
    netVssCandidates.clear();
    netInputCandidates.clear();

    gdsio::Library library;
    gdsio::LoadOptions loadOptions;
    std::string error;
    if (!gdsio::load(path, library, loadOptions, error)) {
        gdsExtractionError = trf("Не удалось загрузить GDS: %s", error.c_str());
        modal = ModalKind::Netlist;
        showToast("GDS не загружен");
        return false;
    }

    netlist::Options options;
    options.sourcePath = gdsExtractionSource;
    netlist::Extraction extraction;
    if (!netlist::extract(library, options, extraction, error)) {
        gdsExtractionError = trf("Не удалось извлечь нетлист: %s", error.c_str());
        modal = ModalKind::Netlist;
        showToast("Извлечение нетлиста не выполнено");
        return false;
    }

    std::error_code ec;
    std::filesystem::create_directories(exportDir, ec);
    const std::filesystem::path basePath = exportDir / path.stem();
    netlist::OutputPaths outputs;
    if (!netlist::writeOutputs(extraction, basePath, outputs, error)) {
        gdsExtractionError = trf("Не удалось записать результаты: %s", error.c_str());
        modal = ModalKind::Netlist;
        showToast("Не удалось записать нетлист");
        return false;
    }

    gdsExtraction = std::move(extraction);
    gdsOutputs = std::move(outputs);
    gdsExtractionDone = true;
    buildNetPickMap();
    gdsExtractionError.clear();
    gdsIssueFilter = 3;
    gdsIssuePage = 0;
    gdsTopologyFilter = gdsExtraction.counts.errors > 0 ? 0
        : gdsExtraction.counts.warnings > 0 ? 1
        : gdsExtraction.counts.infos > 0 ? 2 : 3;
    gdsSelectedIssue = -1;
    gdsIssueFocusPending = false;
    gdsShowIssueOverlay = true;
    gdsIssuesMatchProject = project.mode == ProjectMode::Gds &&
                            sameSourcePath(project.sourcePath, gdsExtractionPath);
    netMapping = netsim::autoMapping(gdsExtraction);
    netMappingDraft = netMapping;
    netlistProbesChosen = false;
    netSimConfigured = false;
    refreshNetlistMappingCandidates();
    modal = ModalKind::Netlist;
    if (gdsExtraction.counts.errors > 0) {
        showToast(trf("Нетлист извлечён; ошибок: %d", gdsExtraction.counts.errors));
    } else {
        showToast(trf("Нетлист извлечён: %d транзисторов", gdsExtraction.counts.transistors));
    }
    return true;
}

bool App::openGdsAndExtractFromDialog() {
    const std::filesystem::path path = gdsio::pickGdsFile();
    if (path.empty()) return false;
    return extractGds(path);
}

// -----------------------------------------------------------------------------
// Extracted-netlist simulation (GDS projects)
// -----------------------------------------------------------------------------

bool App::netlistSimulationReady() const {
    return gdsExtractionDone && gdsIssuesMatchProject && gdsExtraction.counts.transistors > 0;
}

void App::refreshNetlistMappingCandidates() {
    netVddCandidates.clear();
    netVssCandidates.clear();
    netInputCandidates.clear();
    if (!gdsExtractionDone) return;
    netVddCandidates = netsim::candidates(gdsExtraction, netsim::RoleKind::Vdd);
    netVssCandidates = netsim::candidates(gdsExtraction, netsim::RoleKind::Vss);
    netInputCandidates = netsim::candidates(gdsExtraction, netsim::RoleKind::Input);
}

void App::saveDemoSimulationState() {
    if (demoSimulationSaved) return;
    demoSavedSignals = signals;
    demoSavedRules = rules;
    demoSimulationSaved = true;
}

void App::restoreDemoSimulationState() {
    if (!demoSimulationSaved) return;
    signals = std::move(demoSavedSignals);
    rules = std::move(demoSavedRules);
    demoSavedSignals.clear();
    demoSavedRules.clear();
    demoSimulationSaved = false;
}

void App::stopNetlistSimulation() {
    restoreDemoSimulationState();
    running = false;
    runAccum = 0.0f;
    netSimActive = false;
    netSimConfigured = false;
    gdsSimScreen = false;
    netlistProbesChosen = false;
    netSignalNets.clear();
}

void App::buildNetlistSignals() {
    signals.clear();
    netSignalNets.clear();
    auto add = [&](const std::string& id, const std::string& name, const std::string& kind, uint32_t color,
                   int net, bool valid) {
        if (!valid) return;
        SignalDef s;
        s.id = id;
        s.name = name;
        s.kind = kind;
        s.color = color;
        s.monitored = true;
        s.now = LogicVal::HighZ;
        s.prev = LogicVal::HighZ;
        signals.push_back(std::move(s));
        netSignalNets.push_back(net);
    };
    auto netName = [](int net) {
        return net > 0 ? std::string("N") + std::to_string(net) : std::string("—");
    };
    add("clk", "CLK · " + netName(netMapping.clkNet), tr("такт"), 0xFFC857, netMapping.clkNet, true);
    add("reset", "RESET · " + netName(netMapping.resetNet), tr("сброс"), 0x9FB3C8, netMapping.resetNet, true);
    add("nmi", "NMI · " + netName(netMapping.nmiNet), tr("вход"), 0xB7A1FF, netMapping.nmiNet, true);
    const uint32_t probeColors[5] = {0x5CB8FF, 0xFF6FB5, 0x44E3A1, 0xF2C66D, 0x7CD7FF};
    int probeIndex = 0;
    for (int net : netMapping.probeNets) {
        if (net <= 0) continue;
        add("probe" + std::to_string(probeIndex), netName(net), tr("узел"), probeColors[probeIndex % 5], net, true);
        ++probeIndex;
    }
}

void App::evaluateNetlistStep(bool initial) {
    if (!initial) {
        for (SignalDef& signal : signals) signal.prev = signal.now;
    }
    bool clk = false;
    bool reset = false;
    bool nmi = true;
    int pa = 0;
    applyScenarioInputs(step, clk, reset, nmi, pa);
    netSim.setInputs(clk, reset, nmi, pa);
    netSim.step();
    const netsim::Stats& stats = netSim.stats();
    for (std::size_t i = 0; i < signals.size(); ++i) {
        SignalDef& signal = signals[i];
        const int net = i < netSignalNets.size() ? netSignalNets[i] : 0;
        const LogicVal value = net > 0 ? logicFromNetValue(netSim.netValue(net)) : LogicVal::HighZ;
        signal.now = value;
        signal.history.push_back(value);
        if (initial) signal.prev = value;
    }
    previousClk = clk ? LogicVal::One : LogicVal::Zero;
    settled = stats.settled;
    conflicts = stats.conflicts;
    lastChanges = stats.changes;
}

void App::resetNetlistSimulation(bool preRoll) {
    running = false;
    runAccum = 0.0f;
    step = 0;
    conflicts = 0;
    lastChanges = 0;
    settled = true;
    for (SignalDef& signal : signals) {
        signal.now = LogicVal::HighZ;
        signal.prev = LogicVal::HighZ;
        signal.history.clear();
    }
    netSim.reset();
    evaluateNetlistStep(true);
    if (preRoll) {
        while (step < 42) stepSim();
    }
}

void App::configureNetlistProbes() {
    if (!gdsExtractionDone) return;
    if (netSim.netCount() <= 0) return;
    const int count = netSim.netCount();

    std::vector<int> terminalCount((std::size_t)count + 1, 0);
    std::vector<int> gateCount((std::size_t)count + 1, 0);
    for (const netlist::Net& net : gdsExtraction.nets) {
        if (net.id <= 0 || net.id > count) continue;
        terminalCount[(std::size_t)net.id] = net.terminalCount;
        gateCount[(std::size_t)net.id] = net.gateCount;
    }

    // Run a short trial through the first reset/PA/NMI events and prefer
    // nodes that actually toggle late in that run.  This avoids monitors that
    // are structurally large but completely static.
    netSim.reset();
    std::vector<uint8_t> previous((std::size_t)count + 1, 2);
    std::vector<int> transitionsAll((std::size_t)count + 1, 0);
    std::vector<int> transitionsLate((std::size_t)count + 1, 0);
    std::vector<int> transitionsVisible((std::size_t)count + 1, 0);
    bool havePrevious = false;
    constexpr int kTrialEnd = 56;
    constexpr int kLateStart = 30;
    for (int at = 0; at <= kTrialEnd; ++at) {
        bool clk = false, reset = false, nmi = true;
        int pa = 0;
        applyScenarioInputs(at, clk, reset, nmi, pa);
        netSim.setInputs(clk, reset, nmi, pa);
        netSim.step();
        for (int net = 1; net <= count; ++net) {
            const uint8_t value = (uint8_t)netSim.netValue(net);
            if (havePrevious && previous[(std::size_t)net] != value) {
                ++transitionsAll[(std::size_t)net];
                if (at >= kLateStart) ++transitionsLate[(std::size_t)net];
                if (at >= 34 && at <= 42) ++transitionsVisible[(std::size_t)net];
            }
            previous[(std::size_t)net] = value;
        }
        havePrevious = true;
    }
    netSim.reset();

    std::vector<int> excluded;
    excluded.push_back(netMapping.vddNet);
    excluded.push_back(netMapping.vssNet);
    excluded.push_back(netMapping.clkNet);
    excluded.push_back(netMapping.resetNet);
    excluded.push_back(netMapping.nmiNet);
    for (int net : netMapping.busNets) excluded.push_back(net);
    auto excludedNet = [&](int net) {
        return net <= 0 || std::find(excluded.begin(), excluded.end(), net) != excluded.end();
    };

    auto pick = [&](const std::vector<int>& transitions, std::vector<int>& chosen) {
        std::vector<int> ids;
        for (int net = 1; net <= count; ++net) {
            if (excludedNet(net)) continue;
            if (transitions[(std::size_t)net] <= 0) continue;
            ids.push_back(net);
        }
        std::sort(ids.begin(), ids.end(), [&](int a, int b) {
            const int ta = transitions[(std::size_t)a];
            const int tb = transitions[(std::size_t)b];
            if (ta != tb) return ta > tb;
            const int sa = terminalCount[(std::size_t)a] + gateCount[(std::size_t)a];
            const int sb = terminalCount[(std::size_t)b] + gateCount[(std::size_t)b];
            if (sa != sb) return sa > sb;
            return a < b;
        });
        for (int net : ids) {
            if (chosen.size() >= netMapping.probeNets.size()) break;
            if (std::find(chosen.begin(), chosen.end(), net) != chosen.end()) continue;
            chosen.push_back(net);
        }
    };

    std::vector<int> chosen;
    pick(transitionsVisible, chosen);
    if (chosen.empty()) pick(transitionsLate, chosen);
    if (chosen.empty()) pick(transitionsAll, chosen);
    const std::array<int, 5> fallback = netMapping.probeNets;
    for (int net : fallback) {
        if (chosen.size() >= netMapping.probeNets.size()) break;
        if (excludedNet(net)) continue;
        if (std::find(chosen.begin(), chosen.end(), net) != chosen.end()) continue;
        chosen.push_back(net);
    }

    netMapping.probeNets.fill(0);
    for (std::size_t i = 0; i < chosen.size() && i < netMapping.probeNets.size(); ++i) {
        netMapping.probeNets[i] = chosen[i];
    }
    netlistProbesChosen = true;
}

bool App::startNetlistSimulation(std::string& error) {
    error.clear();
    if (!netlistSimulationReady()) {
        error = "Сначала извлеките нетлист для открытого GDS.";
        return false;
    }
    if (netSimActive) return true;

    std::string configureError;
    if (!netSim.configure(gdsExtraction, netMapping, configureError)) {
        error = configureError;
        return false;
    }
    netMapping = netSim.mapping();
    netlistProbesChosen = false;
    configureNetlistProbes();
    saveDemoSimulationState();
    buildNetlistSignals();
    netSimActive = true;
    netSimConfigured = true;
    resetNetlistSimulation(true);
    if (rules.empty() || scenarioActiveCount() == 0) {
        showToast(tr("Модель воздействия пуста — добавьте правила или загрузите их из файла .stim"));
    }
    return true;
}

bool App::applyNetlistMapping(const netsim::Mapping& mapping, std::string& error) {
    error.clear();
    if (!gdsExtractionDone) {
        error = "Нет извлечённого нетлиста.";
        return false;
    }
    netsim::Simulator candidate;
    std::string configureError;
    if (!candidate.configure(gdsExtraction, mapping, configureError)) {
        error = configureError;
        return false;
    }
    if (!netSimActive) {
        netMapping = candidate.mapping();
        netMappingDraft = netMapping;
        netlistProbesChosen = false;
        netSimConfigured = false;
        return true;
    }
    netSim = std::move(candidate);
    netMapping = netSim.mapping();
    netlistProbesChosen = false;
    configureNetlistProbes();
    netMappingDraft = netMapping;
    buildNetlistSignals();
    resetNetlistSimulation(true);
    netSimConfigured = true;
    return true;
}
