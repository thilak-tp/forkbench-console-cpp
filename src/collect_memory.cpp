#include "collect.hpp"

#include "format.hpp"
#include "winutil.hpp"

#include <psapi.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <set>

namespace fb {
namespace {

int controllerIndex(const std::string& upper) {
    const size_t pos = upper.find("CONTROLLER");
    if (pos == std::string::npos) return -1;
    size_t i = pos + 10;
    while (i < upper.size() && (upper[i] == ' ' || upper[i] == '_' || upper[i] == '-' || upper[i] == '#')) ++i;
    if (i >= upper.size() || upper[i] < '0' || upper[i] > '9') return -1;
    int value = 0;
    while (i < upper.size() && upper[i] >= '0' && upper[i] <= '9') {
        value = value * 10 + (upper[i] - '0');
        if (value > 64) return -1;
        ++i;
    }
    return value;
}

char channelLetter(const std::string& upper) {
    auto take = [&](const char* token) -> char {
        const size_t pos = upper.find(token);
        if (pos == std::string::npos) return 0;
        for (size_t i = pos + std::strlen(token); i < upper.size(); ++i) {
            const char c = upper[i];
            if (c == ' ' || c == '_' || c == '-' || c == '#') continue;
            if (c >= 'A' && c <= 'H') return c;
            return 0;
        }
        return 0;
    };
    const char fromChannel = take("CHANNEL");
    if (fromChannel != 0) return fromChannel;
    return take("DIMM");
}

struct SlotChannel {
    int controller = -1;
    char letter = 0;
    bool known() const { return controller >= 0 || letter != 0; }
};

SlotChannel slotChannel(const MemoryModule& module) {
    SlotChannel slot;
    const std::string locator = upperCopy(module.locator);
    const std::string bank = upperCopy(module.bank);
    slot.controller = controllerIndex(locator);
    if (slot.controller < 0) slot.controller = controllerIndex(bank);
    slot.letter = channelLetter(locator);
    if (slot.letter == 0) slot.letter = channelLetter(bank);
    return slot;
}

}  // namespace

MemoryInfo collectMemory(const SmbiosInfo& smbios, std::vector<std::string>& warnings) {
    MemoryInfo memory;
    memory.modules = smbios.modules;
    memory.slots = smbios.arraySlots;
    memory.maxCapacityBytes = smbios.maxCapacityBytes;
    memory.ecc = smbios.ecc.empty() ? "Unknown" : smbios.ecc;

    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    if (GlobalMemoryStatusEx(&status)) {
        memory.usableBytes = status.ullTotalPhys;
        memory.availableBytes = status.ullAvailPhys;
        memory.loadPercent = status.dwMemoryLoad;
        memory.commitLimit = status.ullTotalPageFile;
        memory.commitAvailable = status.ullAvailPageFile;
        if (memory.commitLimit > memory.usableBytes) memory.pagefileApprox = memory.commitLimit - memory.usableBytes;
    } else {
        warnings.push_back("Physical memory status could not be read.");
    }

    ULONGLONG installedKb = 0;
    if (GetPhysicallyInstalledSystemMemory(&installedKb) && installedKb > 0) {
        memory.installedBytes = installedKb * 1024ull;
    } else {
        memory.installedBytes = memory.usableBytes;
    }

    PERFORMANCE_INFORMATION perf{};
    perf.cb = sizeof(perf);
    if (GetPerformanceInfo(&perf, sizeof(perf)) && perf.PageSize > 0) {
        memory.commitPeak = static_cast<uint64_t>(perf.CommitPeak) * perf.PageSize;
        memory.systemCache = static_cast<uint64_t>(perf.SystemCache) * perf.PageSize;
        memory.pageSize = perf.PageSize;
    }
    memory.largePageMin = GetLargePageMinimum();

    std::set<char> letters;
    std::set<int> controllers;
    std::set<std::string> identities;
    int named = 0;
    std::map<std::string, uint64_t> typeBytes;
    uint32_t slowestConfigured = 0;
    uint32_t slowestRated = 0;
    for (const MemoryModule& module : memory.modules) {
        const SlotChannel slot = slotChannel(module);
        if (slot.known()) {
            ++named;
            if (slot.letter != 0) letters.insert(slot.letter);
            if (slot.controller >= 0) controllers.insert(slot.controller);
            identities.insert(std::to_string(slot.controller) + ":" + (slot.letter != 0 ? std::string(1, slot.letter) : ""));
        }
        if (!module.type.empty()) typeBytes[module.type] += module.sizeBytes;
        if (module.configuredMts > 0 && (slowestConfigured == 0 || module.configuredMts < slowestConfigured)) {
            slowestConfigured = module.configuredMts;
        }
        if (module.speedMts > 0 && (slowestRated == 0 || module.speedMts < slowestRated)) slowestRated = module.speedMts;
    }
    memory.configuredMts = slowestConfigured > 0 ? slowestConfigured : slowestRated;

    uint64_t bestBytes = 0;
    for (const auto& item : typeBytes) {
        if (item.second > bestBytes) {
            bestBytes = item.second;
            memory.typeName = item.first;
        }
    }
    if (memory.typeName.empty()) memory.typeName = "Unknown";

    if (named > 0) {
        int count = static_cast<int>(letters.size());
        // Some laptops label every SODIMM "ChannelA" and distinguish the buses as Controller0, Controller1.
        if (controllers.size() > 1 && identities.size() > letters.size()) count = static_cast<int>(identities.size());
        else if (letters.empty()) count = static_cast<int>(controllers.size());
        memory.channels = count;
        memory.channelsEstimated = false;
    } else if (!memory.modules.empty()) {
        const int populated = static_cast<int>(memory.modules.size());
        memory.channelsEstimated = true;
        if (populated <= 1) memory.channels = 1;
        else if (memory.slots >= 8 && populated >= 4) memory.channels = 4;
        else memory.channels = 2;
    }

    if (memory.slots <= 0) memory.slots = static_cast<int>(memory.modules.size());
    if (memory.modules.empty()) {
        warnings.push_back("SMBIOS did not report populated memory modules. Channel count and module details are unavailable.");
    }
    return memory;
}

}  // namespace fb
