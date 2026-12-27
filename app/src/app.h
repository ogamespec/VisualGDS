#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "netlist_extract.h"
#include "netlist_sim.h"
#include "spice_netlist.h"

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

// Slot order defines the sidebar rows; drawing order is kDrawOrder (bottom →
// top). Power layers share the metal level and differ by datatype.
struct LayerMeta {
    const char* key;
    const char* name;
    const char* gds;
    const char* type;
    int count;
    int level;
    int datatype;
    uint32_t colorV1;
    uint32_t colorV2;
    uint32_t colorV3;
    bool visibleByDefault;
};

extern const std::array<LayerMeta, 13> kLayers;
extern const std::array<int, 13> kDrawOrder;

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
    std::array<int, 13> layerCounts{};
    double dbuMeters = 1e-9;
    double widthUm = 0.0;
    double heightUm = 0.0;
    double previewOriginXnm = 0.0;
    double previewTopYnm = 0.0;
    double previewNmPerPixel = 100.0;
    std::string error;
};

struct Settings {
    int language = 0; // i18n Lang index; 0 = English (the default)
    int layout = 0;
    bool showLogic = true;
    bool showGrid = true;
    bool autoScrollWaves = true;
    bool showHints = true;
    int runDelayMs = 320;
    int runMultiplier = 1;
    bool pixelSnap = true; // lock deep GDS zoom to whole layout grid cells
    bool apiEnabled = false;
    int apiPort = 7431;
};

struct MarkerDef {
    float x = 0.5f;
    float y = 0.5f;
    const char* signal = "clk";
};

// One match of the netlist search box: a device (isNet=false) or a net
// (isNet=true) referenced by extraction id.
struct NetlistSearchResult {
    bool isNet = false;
    int id = 0;
};

struct WizardSource {
    std::filesystem::path path;
    std::string fileName;
    std::string type;
    int level = 1;
    int datatype = 0;
    uint32_t color = 0xFFC857;
    bool isPattern = false;
    bool buriedContacts = false; // via mask holding poly-diffusion contacts: colors are not power marks
    int polygonCount = 0;
    int width = 0;
    int height = 0;
    bool fromPreset = true;
    bool splitColors = true;
    bool auxiliary = false;
    std::string layerKey;
};

// Result of a background wizard conversion, marshalled from the worker
// thread through wizardJobMutex (keeps gds.h out of this header).
struct WizardJobResult {
    bool ok = false;
    std::filesystem::path output;
    int polygons = 0;
    int angleCount = 0;
    int skipped = 0;
    int colorGroups = 0;
    int vddVias = 0;
    int gndVias = 0;
    std::string warning;
    std::string error;
};

class App {
public:
    App();
    ~App();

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
    ScenarioRule defaultScenarioRule(const std::string& id) const;
    bool addScenarioRule(); // re-adds a missing default kind; false when all four exist
    void removeScenarioRule(const std::string& id);
    int scenarioActiveCount() const; // enabled rules
    bool saveScenario(const std::filesystem::path& path);
    bool loadScenario(const std::filesystem::path& path, std::string& skippedNote);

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
                       int polygons, int layerCount, const std::array<int, 13>& layerCounts,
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
    std::array<bool, 13> layerVisible{};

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

    // GDS canvas view, kept in doubles so pixel-level zoom stays exact.
    // `zoom` scales the fitted die; the centre is in die fractions counted
    // from the top-left corner. Settings::pixelSnap locks a deep zoom to
    // whole cells of the layout grid (one mask pixel for PNG-derived GDS).
    struct GdsView {
        double zoom = 1.0;
        double centerX = 0.5;
        double centerY = 0.5;
    };
    GdsView gdsView[3];
    // Scripted zoom request: the next canvas draw makes one layout grid cell
    // exactly this many screen pixels (negative = none).
    double gdsPxPerUnitRequest = -1.0;
    // Diagnostics: the effective canvas view is written here on every draw.
    std::filesystem::path gdsViewDumpPath;

    // content
    std::vector<SignalDef> signals;
    std::vector<ScenarioRule> rules;
    std::filesystem::path scenarioFile; // last saved/loaded .stim; empty = never written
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
    int wizardVddVias = 0;
    int wizardGndVias = 0;
    std::string wizardWarning;

    // Wizard conversion runs on a worker thread so the UI keeps drawing;
    // results are drained in tick(). The output path may be pinned by the
    // user ("Сохранить как…"); empty override = auto name in exportDir.
    std::filesystem::path wizardOutputOverride;
    uint64_t wizardPreviewStamp = 1; // bumped whenever wizardSources change
    bool wizardConversionRunning() const { return wizardJobState.load(std::memory_order_relaxed) == 1; }
    bool startWizardConversion(const std::filesystem::path& output);
    std::filesystem::path wizardTargetPath() const; // override or auto name in exportDir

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

    // Netlist elements drawn on the GDS canvas: device boxes with names, a
    // selected element and a tinted route of the selected net.
    bool gdsShowDeviceOverlay = true;
    bool gdsShowDeviceLabels = true;
    bool gdsShowNetHighlight = true;
    int gdsSelectedDevice = -1; // extraction device id, -1 = none
    int gdsSelectedNet = -1;    // extraction net id, -1 = none
    bool gdsNetlistFocusPending = false;
    double gdsFocusRectUm[4] = {0.0, 0.0, 0.0, 0.0}; // x0, y0, x1, y1 in GDS um
    std::string gdsNetlistSearch;

    // Imported SPICE netlist bound to the extraction (see spice_netlist.h).
    spice::Netlist spiceNetlist;
    spice::Binding spiceBinding;
    bool spiceLoaded = false;
    std::string spiceSourceName;
    std::string spiceError;
    std::string spiceBindInput; // manual bind input in the device card
    int gdsNetlistModalTab = 0; // netlist modal: 0 issues, 1 spice comparison

    // CPU mask of the selected net; ResourceCache uploads it as a texture and
    // the canvas tints it over the layout. Bumped stamp invalidates the copy.
    std::vector<uint8_t> netHighlightMask;
    int netHighlightMaskWidth = 0;
    int netHighlightMaskHeight = 0;
    uint64_t netHighlightStamp = 0;
    // Raster pixel -> net id: click picking and hover of nets on the canvas.
    std::vector<uint16_t> netPickMap;
    int netPickMapWidth = 0;
    int netPickMapHeight = 0;
    // Sidebar scroll offset in pixels; the content is drawn shifted and
    // clipped, the scrollbar maps drags back into this offset.
    float gdsSidebarScroll = 0.0f;

    bool addWizardSourceFromDialog();
    bool runWizardConversion();
    bool extractGds(const std::filesystem::path& path);
    bool openGdsAndExtractFromDialog();
    std::string lastVcdPath;

    // Netlist overlay: SPICE import, binding, selection and the agent task.
    bool loadSpiceForExtraction(const std::filesystem::path& path);
    void autoBindSpice();
    bool bindSpiceDevice(int deviceId, const std::string& externalName);
    bool unbindSpiceDevice(int deviceId);
    void selectNetlistDevice(int deviceId, bool focus);
    void selectNetlistNet(int netId, bool focus);
    // Canvas clicks select exactly one element: the other one is dropped.
    void selectNetlistDeviceExclusive(int deviceId, bool focus);
    void selectNetlistNetExclusive(int netId, bool focus);
    void clearNetlistSelection();
    bool netPickReady() const { return !netPickMap.empty(); }
    int netPickAt(int pixelX, int pixelY) const;
    void requestNetlistFocus(double x0Um, double y0Um, double x1Um, double y1Um);
    std::vector<NetlistSearchResult> netlistSearch(const std::string& query) const;
    void refreshNetHighlightMask();
    void buildNetPickMap();
    std::string netlistDeviceLabel(int deviceId) const; // bound name or M<id>
    std::string netlistNetLabel(int netId) const;       // adopted or extraction name
    std::string netlistElementContextJson() const;      // machine context for agents
    void addNetlistAgentTask();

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
    void drainWizardJob();
    void applyWizardJobResult(const WizardJobResult& result);
    std::vector<SignalDef> demoSavedSignals;
    std::vector<ScenarioRule> demoSavedRules;
    bool demoSimulationSaved = false;
    bool netlistProbesChosen = false;

    // Wizard conversion job plumbing (see startWizardConversion).
    std::thread wizardJobThread;
    std::atomic<int> wizardJobState{0}; // 0 idle · 1 running · 2 finished
    std::atomic<float> wizardJobProgress{0.0f};
    std::mutex wizardJobMutex;
    WizardJobResult wizardJobResult;
};

const char* layoutName(int layout);
const char* layoutKey(int layout);
const char* layoutLatin(int layout);
uint32_t layerColorFor(int layout, int layerIndex);

std::string toLowerCopy(std::string value);
std::string trimCopy(const std::string& value);
