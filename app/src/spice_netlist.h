#pragma once

#include "netlist_extract.h"

#include <string>
#include <vector>

namespace spice {

// A parsed SPICE netlist: only MOSFET cards are kept (D G S B + model), other
// cards are counted so the comparison can mention them.
struct Device {
    std::string name;      // "M3390"
    std::string model;     // "NMOS", "PMOS", "NMOS_DEP", ...
    std::string drain;     // SPICE pin order: drain gate source bulk
    std::string gate;
    std::string source;
    std::string bulk;
    int line = 0;          // 1-based source line, for reports
};

struct Netlist {
    std::vector<Device> devices;
    std::vector<std::string> warnings; // skipped cards, subcircuits, etc.
    int otherCards = 0;                // non-MOSFET element cards seen
    int subcktCount = 0;

    // Reads a file and parses it. `error` is set for I/O failures and for a
    // file without a single MOSFET card.
    bool load(const std::filesystem::path& path, std::string& error);
    // Parses netlist text (shared by load and the headless tests).
    bool parse(const std::string& text, std::string& error);
    int findDevice(const std::string& name) const; // -1 when absent
};

// A net id that received contradicting external names (or the same external
// name claimed by two different nets).
struct NameConflict {
    int netId = 0;              // 0 when the clash is name->many nets
    std::string extractionName;
    std::vector<std::string> names;
};

// Result of comparing a bound SPICE netlist with the extracted one. Recomputed
// from scratch on every binding change.
struct Comparison {
    int matched = 0;            // external devices bound to an extraction device
    int unboundExternal = 0;
    int unboundExtract = 0;     // extraction devices no external device is bound to
    int adoptedNets = 0;        // nets renamed to their consistent external name
    int typeMismatches = 0;     // bound device model disagrees with the extracted type
    int wiringMismatches = 0;   // gate wiring or the D/S pair disagrees
    std::vector<NameConflict> conflicts;
    std::vector<std::string> notes;
    bool empty() const { return matched == 0 && unboundExternal == 0 && unboundExtract == 0; }
};

// Links external SPICE devices to extraction devices by id (M123 -> device
// 123) or manually, adopts external node names for nets, and compares the two
// netlists. Holds pointers to both netlists, set by reset().
class Binding {
public:
    Binding() = default;

    // Rebinds to a new pair. Both objects must outlive the binding.
    void reset(const netlist::Extraction& extraction, const Netlist& spice);
    bool valid() const { return extraction != nullptr && spice != nullptr; }

    // M<id> names are matched to extraction device ids. Returns the number of
    // devices bound; ambiguous duplicates stay unbound and are noted.
    int autoBindById();

    // Manual binding: the extraction device takes the external device by name.
    // Rebinding a name that another device held moves it here.
    bool bind(int extractionDeviceId, const std::string& externalName);
    bool unbind(int extractionDeviceId);

    int externalForDevice(int extractionDeviceId) const; // external index or -1
    int deviceForExternal(int externalIndex) const;      // device id or 0
    bool bound() const;

    // Display name of a net: the adopted external node name, or net.name.
    const std::string& netName(int netId) const;
    // The external device name bound to an extraction device ("M123").
    std::string deviceName(int extractionDeviceId) const;

    const Comparison& comparison() const { return comparison_; }

private:
    void refresh();

    const netlist::Extraction* extraction = nullptr;
    const Netlist* spice = nullptr;
    std::vector<int> deviceToExternal_; // by extraction device id, -1 = unbound
    std::vector<int> externalToDevice_; // by external index, 0 = unbound
    std::vector<std::string> netNames_; // by net id, empty = extraction name
    Comparison comparison_;
};

} // namespace spice
