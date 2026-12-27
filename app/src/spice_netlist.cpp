#include "spice_netlist.h"
#include "i18n.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace spice {

namespace {

std::string toLowerCopy(std::string value) {
    for (char& c : value) c = (char)std::tolower((unsigned char)c);
    return value;
}

bool equalsCI(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower((unsigned char)a[i]) != std::tolower((unsigned char)b[i])) return false;
    }
    return true;
}

bool isSpaceChar(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\v' || c == '\f';
}

std::vector<std::string> tokenize(const std::string& line) {
    std::vector<std::string> tokens;
    size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && isSpaceChar(line[i])) ++i;
        const size_t start = i;
        while (i < line.size() && !isSpaceChar(line[i])) ++i;
        if (i > start) tokens.emplace_back(line, start, i - start);
    }
    return tokens;
}

// True when the card name looks like a MOSFET: first letter M, the rest is the
// instance name (SPICE element letters are case-insensitive).
bool isMosfetCard(const std::string& token) {
    return !token.empty() && (token[0] == 'M' || token[0] == 'm');
}

} // namespace

bool Netlist::parse(const std::string& text, std::string& error) {
    devices.clear();
    warnings.clear();
    otherCards = 0;
    subcktCount = 0;
    std::vector<std::string> lines;
    {
        std::string current;
        for (char c : text) {
            if (c == '\n') {
                lines.push_back(std::move(current));
                current.clear();
            } else if (c != '\r') {
                current.push_back(c);
            }
        }
        if (!current.empty()) lines.push_back(std::move(current));
    }
    // Classic SPICE: literally the first line of the file is a title, not a
    // card. Leading comment lines keep the title rule from eating a device.
    size_t first = 0;
    if (!lines.empty() && !lines[0].empty() && lines[0][0] != '*' && lines[0][0] != '.') {
        ++first; // title consumed
    }
    while (first < lines.size() && (lines[first].empty() || lines[first][0] == '*')) {
        ++first;
    }
    for (size_t i = first; i < lines.size(); ++i) {
        std::string line = lines[i];
        if (!line.empty() && line[0] == '*') continue; // comment
        if (line.empty()) continue;
        while (i + 1 < lines.size() && !lines[i + 1].empty() && lines[i + 1][0] == '+') {
            line += ' ';
            line += lines[++i].substr(1);
        }
        const std::vector<std::string> tokens = tokenize(line);
        if (tokens.empty()) continue;
        const std::string firstToken = tokens.front();
        if (firstToken[0] == '.') {
            std::string lower = toLowerCopy(firstToken);
            if (lower.rfind(".subckt", 0) == 0 || lower.rfind(".ends", 0) == 0) ++subcktCount;
            continue;
        }
        if (!isMosfetCard(firstToken)) {
            ++otherCards;
            continue;
        }
        if (tokens.size() < 6) {
            warnings.push_back(trf("строка %d: карта «%s» пропущена — меньше шести полей",
                                   (int)i + 1, firstToken.c_str()));
            continue;
        }
        Device device;
        device.name = firstToken;
        device.drain = tokens[1];
        device.gate = tokens[2];
        device.source = tokens[3];
        device.bulk = tokens[4];
        device.model = tokens[5];
        device.line = (int)i + 1;
        devices.push_back(std::move(device));
    }
    if (devices.empty()) {
        error = tr("в файле не найдено MOSFET-карт (строки M…)");
        return false;
    }
    return true;
}

bool Netlist::load(const std::filesystem::path& path, std::string& error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = trf("не удалось открыть файл %s", path.string().c_str());
        return false;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return parse(buffer.str(), error);
}

int Netlist::findDevice(const std::string& name) const {
    for (size_t i = 0; i < devices.size(); ++i) {
        if (equalsCI(devices[i].name, name)) return (int)i;
    }
    return -1;
}

void Binding::reset(const netlist::Extraction& extractionRef, const Netlist& spiceRef) {
    extraction = &extractionRef;
    spice = &spiceRef;
    deviceToExternal_.assign(extraction->devices.size() + 1u, -1);
    externalToDevice_.assign(spice->devices.size(), 0);
    netNames_.assign(extraction->nets.size() + 1u, {});
    comparison_ = Comparison{};
}

int Binding::autoBindById() {
    if (!valid()) return 0;
    int bound = 0;
    for (size_t e = 0; e < spice->devices.size(); ++e) {
        const std::string& name = spice->devices[e].name;
        if (name.empty() || (name[0] != 'M' && name[0] != 'm')) continue;
        const std::string digits = name.substr(1);
        if (digits.empty() ||
            !std::all_of(digits.begin(), digits.end(),
                         [](char c) { return std::isdigit((unsigned char)c); })) {
            continue;
        }
        const long id = std::strtol(digits.c_str(), nullptr, 10);
        if (id < 1 || (size_t)id >= deviceToExternal_.size()) continue;
        if (deviceToExternal_[(size_t)id] != -1) {
            comparison_.notes.push_back(trf("M%s уже привязано, внешнее «%s» осталось без привязки",
                                            digits.c_str(), name.c_str()));
            continue;
        }
        deviceToExternal_[(size_t)id] = (int)e;
        externalToDevice_[e] = (int)id;
        ++bound;
    }
    refresh();
    return bound;
}

bool Binding::bind(int extractionDeviceId, const std::string& externalName) {
    if (!valid() || extractionDeviceId < 1 || (size_t)extractionDeviceId >= deviceToExternal_.size()) {
        return false;
    }
    const int externalIndex = spice->findDevice(externalName);
    if (externalIndex < 0) return false;
    const int previous = externalToDevice_[(size_t)externalIndex];
    if (previous >= 1 && previous != extractionDeviceId) {
        deviceToExternal_[(size_t)previous] = -1; // the name moves to the new device
    }
    const int old = deviceToExternal_[(size_t)extractionDeviceId];
    if (old >= 0) externalToDevice_[(size_t)old] = 0;
    deviceToExternal_[(size_t)extractionDeviceId] = externalIndex;
    externalToDevice_[(size_t)externalIndex] = extractionDeviceId;
    refresh();
    return true;
}

bool Binding::unbind(int extractionDeviceId) {
    if (!valid() || extractionDeviceId < 1 || (size_t)extractionDeviceId >= deviceToExternal_.size()) {
        return false;
    }
    const int externalIndex = deviceToExternal_[(size_t)extractionDeviceId];
    if (externalIndex < 0) return false;
    deviceToExternal_[(size_t)extractionDeviceId] = -1;
    externalToDevice_[(size_t)externalIndex] = 0;
    refresh();
    return true;
}

int Binding::externalForDevice(int extractionDeviceId) const {
    if (!valid() || extractionDeviceId < 1 || (size_t)extractionDeviceId >= deviceToExternal_.size()) {
        return -1;
    }
    return deviceToExternal_[(size_t)extractionDeviceId];
}

int Binding::deviceForExternal(int externalIndex) const {
    if (!valid() || externalIndex < 0 || (size_t)externalIndex >= externalToDevice_.size()) return 0;
    return externalToDevice_[(size_t)externalIndex];
}

bool Binding::bound() const {
    if (!valid()) return false;
    for (int value : deviceToExternal_) {
        if (value >= 0) return true;
    }
    return false;
}

const std::string& Binding::netName(int netId) const {
    static const std::string kEmpty;
    if (!valid() || netId < 1 || (size_t)netId >= netNames_.size() ||
        (size_t)netId > extraction->nets.size()) {
        return kEmpty;
    }
    if (!netNames_[(size_t)netId].empty()) return netNames_[(size_t)netId];
    return extraction->nets[(size_t)netId - 1u].name;
}

std::string Binding::deviceName(int extractionDeviceId) const {
    const int externalIndex = externalForDevice(extractionDeviceId);
    if (externalIndex < 0) return {};
    return spice->devices[(size_t)externalIndex].name;
}

void Binding::refresh() {
    comparison_ = Comparison{};
    if (!valid()) return;

    // Collect external node-name proposals per net id and adopt the consistent
    // ones; contradictions and cross-net clashes become conflicts.
    const size_t netCount = extraction->nets.size() + 1u;
    std::vector<std::vector<std::string>> proposals(netCount);
    auto propose = [&](int netId, const std::string& name) {
        if (netId < 1 || netId >= (int)netCount || name.empty()) return;
        std::vector<std::string>& list = proposals[(size_t)netId];
        if (std::none_of(list.begin(), list.end(),
                         [&](const std::string& seen) { return equalsCI(seen, name); })) {
            list.push_back(name);
        }
    };
    for (int deviceId = 1; deviceId < (int)deviceToExternal_.size(); ++deviceId) {
        const int externalIndex = deviceToExternal_[(size_t)deviceId];
        if (externalIndex < 0) continue;
        const netlist::Device& device = extraction->devices[(size_t)deviceId - 1u];
        const Device& external = spice->devices[(size_t)externalIndex];
        propose(device.gate, external.gate);
        propose(device.source, external.source);
        propose(device.drain, external.drain);
    }
    std::vector<int> nameOwner; // external name (lowercased) -> net id, for clash checks
    for (int netId = 1; netId < (int)netCount; ++netId) {
        const std::vector<std::string>& list = proposals[(size_t)netId];
        if (list.size() == 1) {
            netNames_[(size_t)netId] = list.front();
            ++comparison_.adoptedNets;
        } else if (list.size() > 1) {
            NameConflict conflict;
            conflict.netId = netId;
            conflict.extractionName = extraction->nets[(size_t)netId - 1u].name;
            conflict.names = list;
            comparison_.conflicts.push_back(std::move(conflict));
        }
    }
    // A name claimed by two different nets is a conflict even when each net
    // saw it consistently.
    for (int netId = 1; netId < (int)netCount; ++netId) {
        if (netNames_[(size_t)netId].empty()) continue;
        const std::string lower = toLowerCopy(netNames_[(size_t)netId]);
        if ((size_t)netId >= nameOwner.size()) nameOwner.resize((size_t)netId + 1u, 0);
        const int owner = nameOwner[(size_t)netId];
        if (owner == 0) {
            nameOwner[(size_t)netId] = netId;
        } else {
            NameConflict conflict;
            conflict.netId = 0;
            conflict.names = {netNames_[(size_t)netId], netName(owner)};
            comparison_.conflicts.push_back(std::move(conflict));
            // Drop both adoptions: neither net keeps a disputed name.
            netNames_[(size_t)netId].clear();
            const std::string ownerLower = toLowerCopy(netName(owner));
            for (int other = 1; other < (int)netCount; ++other) {
                if (equalsCI(netNames_[(size_t)other], ownerLower)) netNames_[(size_t)other].clear();
            }
        }
    }

    // Per-device wiring and type checks. Drain/source are treated as an
    // unordered pair: the extractor orients the source to the power rail, an
    // external netlist may list the pins in either order; the gate must match.
    auto nameIs = [&](int netId, const std::string& external) {
        return equalsCI(netName(netId), external);
    };
    int unboundExtract = 0;
    for (int deviceId = 1; deviceId < (int)deviceToExternal_.size(); ++deviceId) {
        const int externalIndex = deviceToExternal_[(size_t)deviceId];
        const netlist::Device& device = extraction->devices[(size_t)deviceId - 1u];
        if (externalIndex < 0) {
            ++unboundExtract;
            continue;
        }
        const Device& external = spice->devices[(size_t)externalIndex];
        ++comparison_.matched;
        const std::string modelLower = toLowerCopy(external.model);
        const bool externalPmos = modelLower.find("pmos") != std::string::npos;
        const bool externalNmos = modelLower.find("nmos") != std::string::npos;
        if ((device.type == "pmos" && externalNmos && !externalPmos) ||
            (device.type == "nmos" && externalPmos && !externalNmos)) {
            ++comparison_.typeMismatches;
            if (comparison_.typeMismatches <= 5) {
                comparison_.notes.push_back(trf("тип: %s («%s») не совпадает с извлечённым %s",
                                                deviceName(deviceId).c_str(), external.model.c_str(),
                                                device.type.c_str()));
            }
        }
        const bool pairMatches = (nameIs(device.drain, external.drain) && nameIs(device.source, external.source)) ||
                                 (nameIs(device.drain, external.source) && nameIs(device.source, external.drain));
        if (!nameIs(device.gate, external.gate) || !pairMatches) {
            ++comparison_.wiringMismatches;
            if (comparison_.wiringMismatches <= 5) {
                comparison_.notes.push_back(trf("расхождение выводов: %s — внешние D/G/S «%s %s %s», "
                                                "извлечённые D/G/S «%s %s %s»",
                                                deviceName(deviceId).c_str(), external.drain.c_str(),
                                                external.gate.c_str(), external.source.c_str(),
                                                netName(device.drain).c_str(), netName(device.gate).c_str(),
                                                netName(device.source).c_str()));
            }
        }
    }
    comparison_.unboundExtract = unboundExtract;
    for (int value : externalToDevice_) {
        if (value == 0) ++comparison_.unboundExternal;
    }
    if (!spice->warnings.empty()) {
        comparison_.notes.push_back(trf("пропущено карт MOSFET: %d (подробно в предупреждениях загрузки)",
                                        (int)spice->warnings.size()));
    }
    if (spice->subcktCount > 0) {
        comparison_.notes.push_back(trf("в файле есть .SUBCKT/.ENDS (%d) — имена могут повторяться между блоками",
                                        spice->subcktCount));
    }
    if (spice->otherCards > 0) {
        comparison_.notes.push_back(trf("карт не-MOSFET элементов: %d (учитываются только транзисторы)",
                                        spice->otherCards));
    }
}

} // namespace spice
