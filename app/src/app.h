#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "netlist_extract.h"
#include "netlist_sim.h"

enum class LayoutMode : int { Cockpit = 0, Flow = 1, Studio = 2 };
enum class ModalKind : int { None = 0, Settings = 1, Wizard = 2, Agents = 3, Scenario = 4, Netlist = 5, SimMapping = 6 };
enum class ProjectMode : int { None = 0, Demo = 1, Gds = 2 };
enum class LogicVal : uint8_t { Zero = 0, One = 1, HighZ = 2 };

inline const char* logicLabel(LogicVal value) {
    switch (value) {
        case LogicVal::Zero: return "0";
        case LogicVal::One: return "1";
        default: return "High-Z";
    }
}

struct LayerMeta {
    const char* key;
    const char* name;
    const char* gds;
    const char* type;
    int count;
    int level;
    uint32_t colorV1;
    uint32_t colorV2;
    uint32_t colorV3;
    bool visibleByDefault;
};

extern const std::array<LayerMeta, 7> kLayers;

struct SignalDef {
    std::string id;
    std::string name;
    std::string kind;
    uint32_t color = 0;
    bool monitored = false;
    bool canMonitor = true;
    LogicVal now = LogicVal::Zero;
    LogicVal prev = LogicVal::Zero;
    std::vector<LogicVal> history;
};

struct AgentTask {
    int id = 0;
    std::string title;
    std::string desc;
    std::string status;   // work / queue / done
    std::string agent;
    std::string time;
    std::string tag;
    std::string context;
};

struct ScenarioRule {
    std::string id;
    std::string name;
    std::string kind;
    std::string desc;
    bool enabled = true;
    int step = 0;
    int duration = 1;
    int period = 2;
    int value = 0;
};

struct ProjectInfo {
    ProjectMode mode = ProjectMode::None;
    std::filesystem::path sourcePath;
    std::string fileName;
    std::string cellName;
    int polygons = 0;
    int layerCount = 0;
    int ignoredLayerCount = 0;
    std::string ignoredLayers;
    std::array<int, 7> layerCounts{};
    double dbuMeters = 1e-9;
    double widthUm = 0.0;
    double heightUm = 0.0;
    double previewOriginXnm = 0.0;
    double previewTopYnm = 0.0;
    double previewNmPerPixel = 100.0;
    std::string error;
};

struct Settings {
    int layout = 0;
    bool showLogic = true;
    bool showGrid = true;
    bool autoScrollWaves = true;
    bool showHints = true;
    int runDelayMs = 320;
    int runMultiplier = 1;
    bool apiEnabled = false;
    int apiPort = 7431;
};

struct MarkerDef {
    float x = 0.5f;
    float y = 0.5f;
    const char* signal = "clk";
};

struct WizardSource {
    std::filesystem::path path;
    std::string fileName;
    std::string type;
    int level = 1;
    int datatype = 0;
    uint32_t color = 0xFFC857;
    bool isPattern = false;
    int polygonCount = 0;
    int width = 0;
    int height = 0;
    bool fromPreset = true;
    bool splitColors = true;
    bool auxiliary = false;
    std::string layerKey;
};

class App {
public:
    App();

    void init(const std::filesystem::path& dataDirectory);
    void tick(float dt);

    // simulation
    void resetSim(bool preRoll);
    void stepSim();
    void setRunning(bool value) { running = value; runAccum = 0.0f; }
    void setRunMultiplier(int value);
    int runMultiplier() const { return settings.runMultiplier; }

    SignalDef* findSignal(const std::string& id);
    const SignalDef* findSignal(const std::string& id) const;
    LogicVal value(const std::string& id) const;
    LogicVal previous(const std::string& id) const;
    bool addMonitor(const std::string& id);
    std::vector<SignalDef*> monitoredSignals();
    std::vector<const SignalDef*> monitoredSignals() const;
    const std::vector<const SignalDef*> allSignals() const;

    // layers / selection
    void toggleLayer(int index);
    void selectObject(bool selected) { objectSelected = selected; }
    void addSelectedToMonitor();
    static std::array<MarkerDef, 5> markersFor(LayoutMode mode);
    static const char* objectName(LayoutMode mode);
    static const char* objectRegion(LayoutMode mode);
    static const char* objectCoords(LayoutMode mode);
    static const char* objectGate(LayoutMode mode);

    // scenario
    ScenarioRule* rule(const std::string& id);
    const ScenarioRule* rule(const std::string& id) const;
    void resetScenario();
    void refreshScenarioDescriptions();

    // agents
    void addAgentNote();
    int activeTaskCount() const;
    int taskCount(const std::string& status) const;
    void saveQueue() const;
    void loadQueue();

    // files / settings
    void loadSettings();
    void saveSettings() const;
    bool exportVCD(const std::filesystem::path& path) const;
    void showToast(const std::string& text, float seconds = 3.2f);
    int layerCount(int index) const;
    void setGdsProject(const std::filesystem::path& sourcePath, const std::string& cellName,
                       int polygons, int layerCount, const std::array<int, 7>& layerCounts,
                       int ignoredLayerCount, const std::string& ignoredLayers,
                       double dbuMeters, double widthUm, double heightUm,
                       double previewOriginXnm, double previewTopYnm, double previewNmPerPixel);
    void activateDemoProject();
    void closeProject();
    std::string windowTitle() const;

    // layout and view state
    LayoutMode layout = LayoutMode::Cockpit;
    ModalKind modal = ModalKind::None;
    Settings settings;
    ProjectInfo project;
    std::array<bool, 7> layerVisible{};

    // simulation state
    int step = 0;
    bool running = false;
    bool settled = true;
    bool objectSelected = true;
    int conflicts = 0;
    int lastChanges = 0;
    float runAccum = 0.0f;
    uint8_t pc = 0;
    uint8_t acc = 0;
    bool nmiPending = false;
    LogicVal previousClk = LogicVal::Zero;

    // per-layout canvas view
    float zoom[3] = {1.0f, 1.0f, 1.0f};
    float panX[3] = {0.0f, 0.0f, 0.0f};
    float panY[3] = {0.0f, 0.0f, 0.0f};

    // content
    std::vector<SignalDef> signals;
    std::vector<ScenarioRule> rules;
    std::vector<AgentTask> tasks;
    std::vector<WizardSource> wizardSources;
    std::string agentNote;
    std::string agentType = "идентификация слоя";
    bool agentAttach = true;
    int nextTaskId = 1043;

    std::filesystem::path dataDir;
    std::filesystem::path exportDir;
    std::filesystem::path assetDir;

    // transient UI
    std::string toast;
    float toastTimer = 0.0f;
    float settingsSavedFlash = 0.0f;
    bool settingsDirty = false;
    bool showAllTasks = false;
    std::string wizardOutput;
    int wizardPolygons = 0;
    int wizardAngleCount = 0;
    bool wizardDone = false;
    float wizardProgress = 0.0f;
    int wizardSkipped = 0;
    int wizardColorGroups = 0;
    std::string wizardWarning;

    // GDS -> extracted transistor netlist.
    bool gdsExtractionDone = false;
    std::string gdsExtractionError;
    std::string gdsExtractionSource;
    std::string gdsExtractionName;
    std::filesystem::path gdsExtractionPath;
    netlist::Extraction gdsExtraction;
    netlist::OutputPaths gdsOutputs;
    int gdsIssueFilter = 0; // 0 errors, 1 warnings, 2 infos, 3 all
    int gdsIssuePage = 0;
    int gdsTopologyFilter = 0; // filter for issue markers in the topology viewer
    int gdsSelectedIssue = -1; // index in gdsExtraction.issues, -1 = none
    bool gdsShowIssueOverlay = true;
    bool gdsIssueFocusPending = false;
    bool gdsIssuesMatchProject = false;

    bool addWizardSourceFromDialog();
    bool runWizardConversion();
    bool extractGds(const std::filesystem::path& path);
    bool openGdsAndExtractFromDialog();
    void resetWizardPresets();
    std::string lastVcdPath;

    // GDS netlist simulation.  The demo engine above is left intact; the GDS
    // browser gets its own switch-level runtime and signal set.
    bool startNetlistSimulation(std::string& error);
    bool applyNetlistMapping(const netsim::Mapping& mapping, std::string& error);
    void stopNetlistSimulation();
    void refreshNetlistMappingCandidates();
    bool netlistSimulationReady() const;
    netsim::Mapping netMapping;
    netsim::Mapping netMappingDraft;
    int netMappingRole = 0;
    int netMappingEntry = 0;
    std::vector<netsim::Candidate> netVddCandidates;
    std::vector<netsim::Candidate> netVssCandidates;
    std::vector<netsim::Candidate> netInputCandidates;
    netsim::Simulator netSim;
    bool netSimActive = false;
    bool netSimConfigured = false;
    bool gdsSimScreen = false;
    std::vector<int> netSignalNets;

private:
    void seedContent();
    void evaluateStep(bool initial);
    void appendHistory();
    void applyScenarioInputs(int atStep, bool& clk, bool& reset, bool& nmi, int& pa) const;
    uint8_t dataByte(int pa) const;
    void resetCpu();
    void resetNetlistSimulation(bool preRoll);
    void evaluateNetlistStep(bool initial);
    void buildNetlistSignals();
    void saveDemoSimulationState();
    void restoreDemoSimulationState();
    void configureNetlistProbes();
    std::vector<SignalDef> demoSavedSignals;
    std::vector<ScenarioRule> demoSavedRules;
    bool demoSimulationSaved = false;
    bool netlistProbesChosen = false;
};

const char* layoutName(int layout);
const char* layoutKey(int layout);
const char* layoutLatin(int layout);
uint32_t layerColorFor(int layout, int layerIndex);

std::string toLowerCopy(std::string value);
std::string trimCopy(const std::string& value);
