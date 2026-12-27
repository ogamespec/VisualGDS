#include "netlist_sim.h"
#include "i18n.h"

#include <algorithm>
#include <limits>
#include <numeric>

namespace netsim {
namespace {

constexpr uint8_t kHighZ = 2;
constexpr std::size_t kMaxCandidates = 160;

struct NetMetrics {
    int count = 0;
    std::vector<int> terminals;
    std::vector<int> gates;
    std::vector<int> nmos;
    std::vector<int> pmos;
    std::vector<int> taps;
    std::vector<int> power; // netlist::PowerRole per net id
};

NetMetrics collectMetrics(const netlist::Extraction& extraction) {
    NetMetrics m;
    for (const netlist::Net& net : extraction.nets) {
        m.count = std::max(m.count, net.id);
    }
    for (const netlist::Device& device : extraction.devices) {
        m.count = std::max(m.count, device.gate);
        m.count = std::max(m.count, device.source);
        m.count = std::max(m.count, device.drain);
    }
    if (m.count <= 0) return m;
    const std::size_t n = (std::size_t)m.count + 1;
    m.terminals.assign(n, 0);
    m.gates.assign(n, 0);
    m.nmos.assign(n, 0);
    m.pmos.assign(n, 0);
    m.taps.assign(n, 0);
    m.power.assign(n, 0);
    for (const netlist::Net& net : extraction.nets) {
        if (net.id <= 0 || net.id > m.count) continue;
        m.terminals[(std::size_t)net.id] += std::max(0, net.terminalCount);
        m.gates[(std::size_t)net.id] += std::max(0, net.gateCount);
        m.taps[(std::size_t)net.id] += std::max(0, net.tapCount);
        m.power[(std::size_t)net.id] = (int)net.power;
    }
    for (const netlist::Device& device : extraction.devices) {
        if (device.source > 0 && device.source <= m.count) {
            if (device.type == "pmos") {
                ++m.pmos[(std::size_t)device.source];
            } else {
                ++m.nmos[(std::size_t)device.source];
            }
        }
        if (device.drain > 0 && device.drain <= m.count) {
            if (device.type == "pmos") {
                ++m.pmos[(std::size_t)device.drain];
            } else {
                ++m.nmos[(std::size_t)device.drain];
            }
        }
    }
    return m;
}

bool hasPmos(const netlist::Extraction& extraction) {
    for (const netlist::Device& device : extraction.devices) {
        if (device.type == "pmos") return true;
    }
    return false;
}

std::vector<Candidate> sortedCandidates(const NetMetrics& metrics, RoleKind kind) {
    std::vector<int> ids;
    ids.reserve((std::size_t)std::max(0, metrics.count));
    for (int id = 1; id <= metrics.count; ++id) {
        const std::size_t i = (std::size_t)id;
        if (metrics.terminals[i] <= 0 && metrics.gates[i] <= 0) continue;
        if (kind == RoleKind::Input && metrics.gates[i] <= 0) continue;
        if ((kind == RoleKind::Vdd || kind == RoleKind::Vss) && metrics.terminals[i] <= 0) continue;
        ids.push_back(id);
    }
    auto gateOnly = [&](int id) {
        const std::size_t i = (std::size_t)id;
        return metrics.terminals[i] == 0 && metrics.gates[i] > 0;
    };
    std::sort(ids.begin(), ids.end(), [&](int a, int b) {
        const std::size_t ia = (std::size_t)a;
        const std::size_t ib = (std::size_t)b;
        if (kind == RoleKind::Vdd) {
            // Geometry-derived power nets go first: they are certain, the
            // pmos-terminal heuristic is only a guess.
            if ((metrics.power[ia] == (int)netlist::PowerRole::Vdd) !=
                (metrics.power[ib] == (int)netlist::PowerRole::Vdd)) {
                return metrics.power[ia] == (int)netlist::PowerRole::Vdd;
            }
            if (metrics.pmos[ia] != metrics.pmos[ib]) return metrics.pmos[ia] > metrics.pmos[ib];
            if (metrics.terminals[ia] != metrics.terminals[ib]) return metrics.terminals[ia] > metrics.terminals[ib];
            if (metrics.gates[ia] != metrics.gates[ib]) return metrics.gates[ia] > metrics.gates[ib];
        } else if (kind == RoleKind::Vss) {
            if ((metrics.power[ia] == (int)netlist::PowerRole::Gnd) !=
                (metrics.power[ib] == (int)netlist::PowerRole::Gnd)) {
                return metrics.power[ia] == (int)netlist::PowerRole::Gnd;
            }
            if (metrics.nmos[ia] != metrics.nmos[ib]) return metrics.nmos[ia] > metrics.nmos[ib];
            if (metrics.terminals[ia] != metrics.terminals[ib]) return metrics.terminals[ia] > metrics.terminals[ib];
            if (metrics.gates[ia] != metrics.gates[ib]) return metrics.gates[ia] > metrics.gates[ib];
        } else if (kind == RoleKind::Input) {
            const bool goa = gateOnly(a);
            const bool gob = gateOnly(b);
            if (goa != gob) return goa;
            if (metrics.gates[ia] != metrics.gates[ib]) return metrics.gates[ia] > metrics.gates[ib];
            if (metrics.terminals[ia] != metrics.terminals[ib]) return metrics.terminals[ia] > metrics.terminals[ib];
        } else {
            if (metrics.terminals[ia] != metrics.terminals[ib]) return metrics.terminals[ia] > metrics.terminals[ib];
            if (metrics.gates[ia] != metrics.gates[ib]) return metrics.gates[ia] > metrics.gates[ib];
        }
        if (metrics.taps[ia] != metrics.taps[ib]) return metrics.taps[ia] > metrics.taps[ib];
        return a < b;
    });
    std::vector<Candidate> result;
    const std::size_t limit = std::min(ids.size(), kMaxCandidates);
    result.reserve(limit);
    for (std::size_t i = 0; i < limit; ++i) {
        const int id = ids[i];
        const std::size_t j = (std::size_t)id;
        Candidate candidate;
        candidate.net = id;
        candidate.terminals = metrics.terminals[j];
        candidate.gates = metrics.gates[j];
        candidate.nmos = metrics.nmos[j];
        candidate.pmos = metrics.pmos[j];
        candidate.taps = metrics.taps[j];
        result.push_back(candidate);
    }
    return result;
}

int bestNetByTerminals(const NetMetrics& metrics, const std::vector<int>& excluded) {
    int best = 0;
    int bestTerminals = -1;
    int bestGates = -1;
    for (int id = 1; id <= metrics.count; ++id) {
        if (std::find(excluded.begin(), excluded.end(), id) != excluded.end()) continue;
        const std::size_t i = (std::size_t)id;
        if (metrics.terminals[i] <= 0) continue;
        const int gates = metrics.gates[i];
        if (metrics.terminals[i] > bestTerminals ||
            (metrics.terminals[i] == bestTerminals && gates > bestGates)) {
            best = id;
            bestTerminals = metrics.terminals[i];
            bestGates = gates;
        }
    }
    return best;
}

} // namespace

std::vector<Candidate> candidates(const netlist::Extraction& extraction, RoleKind kind) {
    return sortedCandidates(collectMetrics(extraction), kind);
}

Mapping autoMapping(const netlist::Extraction& extraction) {
    Mapping mapping;
    const NetMetrics metrics = collectMetrics(extraction);
    if (metrics.count <= 0) return mapping;

    // Geometry-derived power nets win over the terminal-count heuristics.
    auto bestPowerNet = [&](netlist::PowerRole role, int excluded) {
        int best = 0;
        int bestTerminals = -1;
        for (const netlist::Net& net : extraction.nets) {
            if (net.power != role || net.id == excluded) continue;
            if (net.terminalCount > bestTerminals) {
                bestTerminals = net.terminalCount;
                best = net.id;
            }
        }
        return best;
    };
    const int vddPower = bestPowerNet(netlist::PowerRole::Vdd, 0);
    const int vssPower = bestPowerNet(netlist::PowerRole::Gnd, vddPower);
    if (vddPower > 0 && vssPower > 0) {
        mapping.vddNet = vddPower;
        mapping.vssNet = vssPower;
    } else if (hasPmos(extraction)) {
        int vdd = 0;
        int vddScore = -1;
        for (int id = 1; id <= metrics.count; ++id) {
            const std::size_t i = (std::size_t)id;
            if (metrics.terminals[i] <= 0) continue;
            const int score = metrics.pmos[i] * 10000 + metrics.terminals[i] * 10 + metrics.gates[i];
            if (score > vddScore) {
                vddScore = score;
                vdd = id;
            }
        }
        mapping.vddNet = vdd;

        int vss = 0;
        int vssScore = -1;
        for (int id = 1; id <= metrics.count; ++id) {
            if (id == vdd) continue;
            const std::size_t i = (std::size_t)id;
            if (metrics.terminals[i] <= 0) continue;
            const int score = metrics.nmos[i] * 10000 + metrics.terminals[i] * 10 + metrics.gates[i];
            if (score > vssScore) {
                vssScore = score;
                vss = id;
            }
        }
        mapping.vssNet = vss;
    } else {
        mapping.vddNet = bestNetByTerminals(metrics, {});
        mapping.vssNet = bestNetByTerminals(metrics, {mapping.vddNet});
    }

    std::vector<int> gatesOnly;
    for (const netlist::Net& net : extraction.nets) {
        if (net.id <= 0 || net.id > metrics.count) continue;
        if (net.terminalCount == 0 && net.gateCount > 0 &&
            net.id != mapping.vddNet && net.id != mapping.vssNet) {
            gatesOnly.push_back(net.id);
        }
    }
    std::sort(gatesOnly.begin(), gatesOnly.end(), [&](int a, int b) {
        const int ga = metrics.gates[(std::size_t)a];
        const int gb = metrics.gates[(std::size_t)b];
        if (ga != gb) return ga > gb;
        return a < b;
    });

    auto takeGateOnly = [&](std::size_t index) -> int {
        return index < gatesOnly.size() ? gatesOnly[index] : 0;
    };
    mapping.clkNet = takeGateOnly(0);
    mapping.resetNet = takeGateOnly(1);
    mapping.nmiNet = takeGateOnly(2);
    for (std::size_t i = 0; i < mapping.busNets.size(); ++i) {
        mapping.busNets[i] = takeGateOnly(3 + i);
    }

    std::vector<int> excluded{mapping.vddNet, mapping.vssNet, mapping.clkNet, mapping.resetNet, mapping.nmiNet};
    for (int net : mapping.busNets) excluded.push_back(net);
    for (std::size_t i = 0; i < mapping.probeNets.size(); ++i) {
        const int probe = bestNetByTerminals(metrics, excluded);
        mapping.probeNets[i] = probe;
        if (probe > 0) excluded.push_back(probe);
    }
    mapping.tieUnmappedInputsLow = true;
    mapping.depletionLoads = true;
    return mapping;
}

bool Simulator::configure(const netlist::Extraction& extraction, const Mapping& mapping, std::string& error) {
    error.clear();
    const NetMetrics metrics = collectMetrics(extraction);
    if (metrics.count <= 0) {
        error = tr("В нетлисте нет узлов.");
        return false;
    }
    if (extraction.devices.empty()) {
        error = tr("В нетлисте нет транзисторов.");
        return false;
    }
    if (metrics.count > 5000000) {
        error = tr("Слишком много узлов для симулятора.");
        return false;
    }

    netCount_ = metrics.count;
    mapping_ = mapping;
    auto validNet = [&](int net) { return net > 0 && net <= netCount_; };
    if (!validNet(mapping_.vddNet)) mapping_.vddNet = 0;
    if (!validNet(mapping_.vssNet)) mapping_.vssNet = 0;
    if (!validNet(mapping_.clkNet)) mapping_.clkNet = 0;
    if (!validNet(mapping_.resetNet)) mapping_.resetNet = 0;
    if (!validNet(mapping_.nmiNet)) mapping_.nmiNet = 0;
    for (int& net : mapping_.busNets) {
        if (!validNet(net)) net = 0;
    }
    for (int& net : mapping_.probeNets) {
        if (!validNet(net)) net = 0;
    }

    gateOnly_.assign((std::size_t)netCount_ + 1, 0);
    for (const netlist::Net& net : extraction.nets) {
        if (net.id <= 0 || net.id > netCount_) continue;
        if (net.terminalCount == 0 && net.gateCount > 0) {
            gateOnly_[(std::size_t)net.id] = 1;
        }
    }

    devices_.clear();
    devices_.reserve(extraction.devices.size());
    weakMask_.assign((std::size_t)netCount_ + 1, 0);
    stats_ = Stats{};
    stats_.nets = netCount_;

    auto addWeak = [&](int net, int value) {
        if (net <= 0 || net > netCount_) return;
        weakMask_[(std::size_t)net] |= value ? 4 : 8;
        ++stats_.depletionPulls;
    };

    for (const netlist::Device& source : extraction.devices) {
        const int s = source.source;
        const int d = source.drain;
        const int g = source.gate;
        if (!validNet(s) || !validNet(d) || !validNet(g)) {
            ++stats_.ignoredDevices;
            continue;
        }
        const bool pmos = source.type == "pmos";
        if (source.depletionCandidate && mapping_.depletionLoads) {
            bool handled = false;
            if (mapping_.vddNet > 0) {
                if (s == mapping_.vddNet && d != mapping_.vddNet && d != mapping_.vssNet) {
                    addWeak(d, 1);
                    handled = true;
                } else if (d == mapping_.vddNet && s != mapping_.vddNet && s != mapping_.vssNet) {
                    addWeak(s, 1);
                    handled = true;
                }
            }
            if (!handled && mapping_.vssNet > 0) {
                if (s == mapping_.vssNet && d != mapping_.vssNet && d != mapping_.vddNet) {
                    addWeak(d, 0);
                    handled = true;
                } else if (d == mapping_.vssNet && s != mapping_.vssNet && s != mapping_.vddNet) {
                    addWeak(s, 0);
                    handled = true;
                }
            }
            if (handled) continue;
            ++stats_.ignoredDevices;
            continue;
        }
        Device device;
        device.source = s;
        device.drain = d;
        device.gate = g;
        device.pmos = pmos;
        device.depletion = source.depletionCandidate;
        devices_.push_back(device);
    }

    unmappedInputs_.clear();
    if (mapping_.tieUnmappedInputsLow) {
        std::vector<int> roleNets{mapping_.clkNet, mapping_.resetNet, mapping_.nmiNet};
        roleNets.push_back(mapping_.vddNet);
        roleNets.push_back(mapping_.vssNet);
        for (int net : mapping_.busNets) roleNets.push_back(net);
        for (int net = 1; net <= netCount_; ++net) {
            if (!gateOnly_[(std::size_t)net]) continue;
            if (std::find(roleNets.begin(), roleNets.end(), net) != roleNets.end()) continue;
            unmappedInputs_.push_back(net);
        }
    }

    values_.assign((std::size_t)netCount_ + 1, kHighZ);
    scratch_.assign((std::size_t)netCount_ + 1, kHighZ);
    inputClk_ = 0;
    inputReset_ = 1;
    inputNmi_ = 1;
    inputPa_ = 0;
    stats_.changes = 0;
    stats_.iterations = 0;
    stats_.settled = true;
    stats_.conflicts = 0;
    stats_.onDevices = 0;
    return true;
}

void Simulator::reset() {
    std::fill(values_.begin(), values_.end(), kHighZ);
    std::fill(scratch_.begin(), scratch_.end(), kHighZ);
    stats_.changes = 0;
    stats_.iterations = 0;
    stats_.settled = true;
    stats_.conflicts = 0;
    stats_.onDevices = 0;
}

void Simulator::setInputs(bool clk, bool reset, bool nmi, int pa) {
    inputClk_ = clk ? 1 : 0;
    inputReset_ = reset ? 1 : 0;
    inputNmi_ = nmi ? 1 : 0;
    inputPa_ = pa & 0xFF;
}

int Simulator::netValue(int net) const {
    if (net <= 0 || net > netCount_ || values_.empty()) return kHighZ;
    return values_[(std::size_t)net];
}

bool Simulator::isGateOnly(int net) const {
    if (net <= 0 || net > netCount_ || gateOnly_.empty()) return false;
    return gateOnly_[(std::size_t)net] != 0;
}

void Simulator::step() {
    if (netCount_ <= 0 || values_.empty()) return;
    const std::vector<uint8_t> before = values_;
    settle();

    int high = 0;
    int low = 0;
    int highZ = 0;
    int changes = 0;
    for (int net = 1; net <= netCount_; ++net) {
        const uint8_t value = values_[(std::size_t)net];
        if (value == 1) {
            ++high;
        } else if (value == 0) {
            ++low;
        } else {
            ++highZ;
        }
        if (net < (int)before.size() && before[(std::size_t)net] != value) ++changes;
    }
    stats_.high = high;
    stats_.low = low;
    stats_.highZ = highZ;
    stats_.changes = changes;
}

void Simulator::settle() {
    if (netCount_ <= 0 || values_.empty()) return;

    std::vector<uint8_t> strongMask((std::size_t)netCount_ + 1, 0);
    auto drive = [&](int net, bool high) {
        if (net > 0 && net <= netCount_) strongMask[(std::size_t)net] |= high ? 1 : 2;
    };
    drive(mapping_.vddNet, true);
    drive(mapping_.vssNet, false);
    drive(mapping_.clkNet, inputClk_ != 0);
    drive(mapping_.resetNet, inputReset_ != 0);
    drive(mapping_.nmiNet, inputNmi_ != 0);
    for (int i = 0; i < 8; ++i) {
        drive(mapping_.busNets[(std::size_t)i], ((inputPa_ >> i) & 1) != 0);
    }
    for (int net : unmappedInputs_) drive(net, false);

    std::vector<int> parent((std::size_t)netCount_ + 1);
    std::vector<int> rank((std::size_t)netCount_ + 1);
    std::vector<uint8_t> rootMask((std::size_t)netCount_ + 1);
    std::vector<uint8_t> rootValue((std::size_t)netCount_ + 1);
    auto findRoot = [&](int x) {
        int root = x;
        while (parent[(std::size_t)root] != root) root = parent[(std::size_t)root];
        while (parent[(std::size_t)x] != x) {
            const int next = parent[(std::size_t)x];
            parent[(std::size_t)x] = root;
            x = next;
        }
        return root;
    };

    int conflicts = 0;
    int onDevices = 0;
    bool settled = false;
    int iterations = 0;
    for (int iteration = 0; iteration < 96; ++iteration) {
        ++iterations;
        std::iota(parent.begin(), parent.end(), 0);
        std::fill(rank.begin(), rank.end(), 0);
        onDevices = 0;
        for (const Device& device : devices_) {
            const uint8_t gateValue = values_[(std::size_t)device.gate];
            bool on = false;
            if (gateValue != kHighZ) {
                on = device.pmos ? (gateValue == 0) : (gateValue == 1);
            }
            if (!on) continue;
            ++onDevices;
            int a = findRoot(device.source);
            int b = findRoot(device.drain);
            if (a == b) continue;
            if (rank[(std::size_t)a] < rank[(std::size_t)b]) std::swap(a, b);
            parent[(std::size_t)b] = a;
            if (rank[(std::size_t)a] == rank[(std::size_t)b]) ++rank[(std::size_t)a];
        }

        std::fill(rootMask.begin(), rootMask.end(), 0);
        std::fill(rootValue.begin(), rootValue.end(), kHighZ);
        for (int net = 1; net <= netCount_; ++net) {
            const int root = findRoot(net);
            uint8_t mask = strongMask[(std::size_t)net] | weakMask_[(std::size_t)net];
            const uint8_t value = values_[(std::size_t)net];
            if (value == 1) {
                mask |= 16;
            } else if (value == 0) {
                mask |= 32;
            }
            rootMask[(std::size_t)root] |= mask;
        }

        conflicts = 0;
        for (int root = 1; root <= netCount_; ++root) {
            if (findRoot(root) != root) continue;
            const uint8_t mask = rootMask[(std::size_t)root];
            const bool strongHigh = (mask & 1) != 0;
            const bool strongLow = (mask & 2) != 0;
            const bool weakHigh = (mask & 4) != 0;
            const bool weakLow = (mask & 8) != 0;
            const bool prevHigh = (mask & 16) != 0;
            const bool prevLow = (mask & 32) != 0;
            uint8_t value = kHighZ;
            bool conflict = false;
            if (strongHigh || strongLow) {
                if (strongHigh && strongLow) {
                    conflict = true;
                } else {
                    value = strongHigh ? 1 : 0;
                }
            } else if (weakHigh || weakLow) {
                if (weakHigh && weakLow) {
                    conflict = true;
                } else {
                    value = weakHigh ? 1 : 0;
                }
            } else if (prevHigh && !prevLow) {
                value = 1;
            } else if (prevLow && !prevHigh) {
                value = 0;
            }
            if (conflict) {
                ++conflicts;
                if (prevHigh && !prevLow) {
                    value = 1;
                } else if (prevLow && !prevHigh) {
                    value = 0;
                } else {
                    value = kHighZ;
                }
            }
            rootValue[(std::size_t)root] = value;
        }

        bool changed = false;
        for (int net = 1; net <= netCount_; ++net) {
            const int root = findRoot(net);
            const uint8_t next = rootValue[(std::size_t)root];
            if (scratch_[(std::size_t)net] != next) {
                scratch_[(std::size_t)net] = next;
                changed = true;
            }
        }
        if (!changed) {
            settled = true;
            break;
        }
        values_.swap(scratch_);
    }

    stats_.iterations = iterations;
    stats_.settled = settled;
    stats_.conflicts = conflicts;
    stats_.onDevices = onDevices;
}

} // namespace netsim
