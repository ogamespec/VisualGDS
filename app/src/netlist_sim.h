#pragma once

#include "netlist_extract.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace netsim {

enum class RoleKind {
    Vdd,
    Vss,
    Input,
    Probe,
};

struct Mapping {
    int vddNet = 0;
    int vssNet = 0;
    int clkNet = 0;
    int resetNet = 0;
    int nmiNet = 0;
    std::array<int, 8> busNets{};
    std::array<int, 5> probeNets{};
    bool tieUnmappedInputsLow = true;
    bool depletionLoads = true;
};

struct Candidate {
    int net = 0;
    int terminals = 0;
    int gates = 0;
    int nmos = 0;
    int pmos = 0;
    int taps = 0;
};

struct Stats {
    int nets = 0;
    int high = 0;
    int low = 0;
    int highZ = 0;
    int conflicts = 0;
    int changes = 0;
    int iterations = 0;
    int onDevices = 0;
    int ignoredDevices = 0;
    int depletionPulls = 0;
    bool settled = true;
};

std::vector<Candidate> candidates(const netlist::Extraction& extraction, RoleKind kind);
Mapping autoMapping(const netlist::Extraction& extraction);

class Simulator {
public:
    bool configure(const netlist::Extraction& extraction, const Mapping& mapping, std::string& error);
    void reset();
    void setInputs(bool clk, bool reset, bool nmi, int pa);
    void step();
    int netCount() const { return netCount_; }
    int netValue(int net) const;
    bool isGateOnly(int net) const;
    const Stats& stats() const { return stats_; }
    const Mapping& mapping() const { return mapping_; }

private:
    struct Device {
        int source = 0;
        int drain = 0;
        int gate = 0;
        bool pmos = false;
        bool depletion = false;
    };

    int netCount_ = 0;
    Mapping mapping_;
    std::vector<Device> devices_;
    std::vector<uint8_t> gateOnly_;
    std::vector<int> unmappedInputs_;
    std::vector<uint8_t> weakMask_;
    std::vector<uint8_t> values_;
    std::vector<uint8_t> scratch_;
    int inputClk_ = 0;
    int inputReset_ = 0;
    int inputNmi_ = 1;
    int inputPa_ = 0;
    Stats stats_;

    void settle();
};

} // namespace netsim
