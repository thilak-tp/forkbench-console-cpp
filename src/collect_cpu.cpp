#include "collect.hpp"

#include "format.hpp"
#include "winutil.hpp"

#include <powrprof.h>
#include <cpuid.h>
#include <x86intrin.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace fb {
namespace {

struct Regs {
    unsigned eax = 0;
    unsigned ebx = 0;
    unsigned ecx = 0;
    unsigned edx = 0;
};

Regs cpuid(unsigned leaf, unsigned sub = 0) {
    Regs r;
    __cpuid_count(leaf, sub, r.eax, r.ebx, r.ecx, r.edx);
    return r;
}

std::string collapseSpaces(std::string text) {
    std::string out;
    bool pending = false;
    for (char c : text) {
        if (c == ' ' || c == '\t') {
            pending = !out.empty();
            continue;
        }
        if (pending) {
            out.push_back(' ');
            pending = false;
        }
        out.push_back(c);
    }
    return out;
}

std::string brandString() {
    char raw[48] = {};
    for (int i = 0; i < 3; ++i) {
        Regs r = cpuid(0x80000002u + static_cast<unsigned>(i));
        unsigned parts[4] = {r.eax, r.ebx, r.ecx, r.edx};
        std::memcpy(raw + i * 16, parts, 16);
    }
    return collapseSpaces(cleanText(raw));
}

std::string vendorString() {
    Regs r = cpuid(0);
    char raw[13] = {};
    std::memcpy(raw + 0, &r.ebx, 4);
    std::memcpy(raw + 4, &r.edx, 4);
    std::memcpy(raw + 8, &r.ecx, 4);
    return cleanText(raw);
}

const char* cacheTypeName(PROCESSOR_CACHE_TYPE type) {
    switch (type) {
        case CacheInstruction: return "Instruction";
        case CacheData: return "Data";
        case CacheUnified: return "Unified";
        case CacheTrace: return "Trace";
        default: return "Other";
    }
}

void readTopology(CpuInfo& cpu, std::vector<std::string>& warnings) {
#ifndef ALL_PROCESSOR_GROUPS
#define ALL_PROCESSOR_GROUPS 0xFFFFu
#endif
    cpu.logicalProcessors = static_cast<int>(GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
    if (cpu.logicalProcessors <= 0) {
        SYSTEM_INFO si{};
        GetSystemInfo(&si);
        cpu.logicalProcessors = static_cast<int>(si.dwNumberOfProcessors);
    }

    DWORD length = 0;
    GetLogicalProcessorInformationEx(RelationAll, nullptr, &length);
    if (length == 0) {
        warnings.push_back("Processor topology was not available.");
        return;
    }
    std::vector<uint8_t> buffer(length);
    auto* first = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data());
    if (!GetLogicalProcessorInformationEx(RelationAll, first, &length)) {
        warnings.push_back("Processor topology could not be read.");
        return;
    }

    int minEff = 255;
    int maxEff = 0;
    bool sawEff = false;
    int numa = 0;
    int numaEx = 0;
    uint64_t largestLlc = 0;
    int llcLevel = 0;

    uint8_t* cursor = buffer.data();
    uint8_t* end = cursor + length;
    while (cursor + 8 <= end) {
        auto* ex = reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(cursor);
        if (ex->Size < 8 || cursor + ex->Size > end) break;

        if (ex->Relationship == RelationProcessorCore || ex->Relationship == RelationProcessorPackage) {
            const PROCESSOR_RELATIONSHIP& pr = ex->Processor;
            if (ex->Size >= 8 + offsetof(PROCESSOR_RELATIONSHIP, GroupMask) + sizeof(GROUP_AFFINITY)) {
                if (ex->Relationship == RelationProcessorPackage) {
                    cpu.packages += 1;
                } else if (pr.GroupCount >= 1 && pr.GroupMask[0].Mask != 0) {
                    const uint64_t mask = static_cast<uint64_t>(pr.GroupMask[0].Mask);
                    const int logical = popcount64(mask);
                    CorePin pin;
                    pin.mask = 1ull << countTrailingZero64(mask);
                    pin.group = pr.GroupMask[0].Group;
                    pin.efficiency = pr.EfficiencyClass;
                    pin.logicalOnCore = static_cast<uint8_t>(std::min(logical, 255));
                    cpu.cores.push_back(pin);
                    cpu.physicalCores += 1;
                    if (logical > 1) cpu.smt = true;
                    sawEff = true;
                    minEff = std::min(minEff, static_cast<int>(pr.EfficiencyClass));
                    maxEff = std::max(maxEff, static_cast<int>(pr.EfficiencyClass));
                }
            }
        } else if (ex->Relationship == RelationCache) {
            const CACHE_RELATIONSHIP& cache = ex->Cache;
            if (cache.CacheSize > 0 && cache.Level > 0 && cache.Level <= 4) {
                CacheGroup* group = nullptr;
                for (CacheGroup& existing : cpu.caches) {
                    if (existing.level == cache.Level && existing.type == cacheTypeName(cache.Type) &&
                        existing.sizeBytes == cache.CacheSize && existing.lineBytes == cache.LineSize &&
                        existing.ways == cache.Associativity) {
                        group = &existing;
                        break;
                    }
                }
                if (!group) {
                    CacheGroup created;
                    created.level = cache.Level;
                    created.type = cacheTypeName(cache.Type);
                    created.sizeBytes = cache.CacheSize;
                    created.lineBytes = cache.LineSize;
                    created.ways = cache.Associativity;
                    cpu.caches.push_back(created);
                    group = &cpu.caches.back();
                }
                group->instances += 1;
                if (cache.Level > llcLevel || (cache.Level == llcLevel && cache.CacheSize > largestLlc)) {
                    llcLevel = cache.Level;
                    largestLlc = cache.CacheSize;
                }
            }
        } else if (ex->Relationship == RelationNumaNode) {
            numa += 1;
        } else if (ex->Relationship == RelationNumaNodeEx) {
            numaEx += 1;
        } else if (ex->Relationship == RelationGroup) {
            if (ex->Group.ActiveGroupCount > 0) cpu.processorGroups = ex->Group.ActiveGroupCount;
        }
        cursor += ex->Size;
    }

    cpu.numaNodes = numa > 0 ? numa : std::max(numaEx, 1);
    cpu.l3Bytes = largestLlc;
    if (cpu.packages <= 0) cpu.packages = 1;
    if (cpu.processorGroups <= 0) cpu.processorGroups = 1;
    if (sawEff && minEff != maxEff) {
        cpu.hybrid = true;
        for (const CorePin& pin : cpu.cores) {
            if (pin.efficiency == maxEff) cpu.performanceCores += 1;
            else cpu.efficiencyCores += 1;
        }
    }
    std::sort(cpu.caches.begin(), cpu.caches.end(), [](const CacheGroup& a, const CacheGroup& b) {
        if (a.level != b.level) return a.level < b.level;
        return a.type < b.type;
    });

    if (cpu.cores.empty() && cpu.logicalProcessors > 0) {
        warnings.push_back("Physical cores could not be separated. Each logical processor is treated as a core.");
        const int n = std::min(cpu.logicalProcessors, 64);
        for (int i = 0; i < n; ++i) {
            CorePin pin;
            pin.mask = 1ull << i;
            pin.group = 0;
            pin.logicalOnCore = 1;
            cpu.cores.push_back(pin);
        }
        cpu.physicalCores = static_cast<int>(cpu.cores.size());
    }
}

void readClocks(CpuInfo& cpu) {
    uint32_t registryMhz = 0;
    regReadDword(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"~MHz", registryMhz);

    const unsigned maxLeaf = cpuid(0).eax;
    if (maxLeaf >= 0x16) {
        Regs r = cpuid(0x16);
        cpu.baseMhz = r.eax;
        cpu.boostMhz = r.ebx;
    }
    if (cpu.baseMhz == 0) cpu.baseMhz = registryMhz;
    if (cpu.boostMhz == 0) cpu.boostMhz = std::max(cpu.baseMhz, cpu.smbiosMaxMhz);

    struct PowerInfo {
        uint32_t number;
        uint32_t maxMhz;
        uint32_t currentMhz;
        uint32_t mhzLimit;
        uint32_t maxIdle;
        uint32_t currentIdle;
    };
    if (cpu.logicalProcessors > 0 && cpu.logicalProcessors < 4096) {
        std::vector<PowerInfo> rows(static_cast<size_t>(cpu.logicalProcessors));
        const long status = CallNtPowerInformation(
            ProcessorInformation, nullptr, 0, rows.data(), static_cast<ULONG>(rows.size() * sizeof(PowerInfo)));
        if (status == 0) {
            uint32_t minLive = 0xFFFFFFFFu;
            uint32_t maxLive = 0;
            uint32_t maxLimit = 0;
            for (const PowerInfo& row : rows) {
                if (row.currentMhz > 0) {
                    minLive = std::min(minLive, row.currentMhz);
                    maxLive = std::max(maxLive, row.currentMhz);
                }
                maxLimit = std::max(maxLimit, row.maxMhz);
            }
            if (minLive != 0xFFFFFFFFu) cpu.liveMinMhz = minLive;
            cpu.liveMaxMhz = maxLive;
            if (cpu.boostMhz == 0) cpu.boostMhz = maxLimit;
        }
    }
    if (cpu.boostMhz < cpu.baseMhz) cpu.boostMhz = cpu.baseMhz;

    const long long freq = qpcFreq();
    const long long start = qpcNow();
    unsigned aux = 0;
    const uint64_t t0 = __rdtscp(&aux);
    while (qpcNow() - start < freq / 12) {
    }
    const uint64_t t1 = __rdtscp(&aux);
    const double seconds = static_cast<double>(qpcNow() - start) / static_cast<double>(freq);
    if (seconds > 0) cpu.tscMhz = static_cast<uint32_t>(std::llround(static_cast<double>(t1 - t0) / seconds / 1e6));
}

void readFeatures(CpuInfo& cpu) {
    const unsigned maxLeaf = cpuid(0).eax;
    const unsigned maxExt = cpuid(0x80000000).eax;
    if (maxLeaf >= 1) {
        Regs r = cpuid(1);
        cpu.stepping = static_cast<int>(r.eax & 0xF);
        const int family = static_cast<int>((r.eax >> 8) & 0xF);
        const int extFamily = static_cast<int>((r.eax >> 20) & 0xFF);
        const int model = static_cast<int>((r.eax >> 4) & 0xF);
        const int extModel = static_cast<int>((r.eax >> 16) & 0xF);
        cpu.family = family == 0xF ? family + extFamily : family;
        cpu.model = (family == 0x6 || family == 0xF) ? (extModel << 4) + model : model;
        cpu.sse3 = (r.ecx & (1u << 0)) != 0;
        cpu.ssse3 = (r.ecx & (1u << 9)) != 0;
        cpu.fma = (r.ecx & (1u << 12)) != 0;
        cpu.sse41 = (r.ecx & (1u << 19)) != 0;
        cpu.sse42 = (r.ecx & (1u << 20)) != 0;
        cpu.popcnt = (r.ecx & (1u << 23)) != 0;
        cpu.aes = (r.ecx & (1u << 25)) != 0;
        cpu.avx = (r.ecx & (1u << 28)) != 0;
        cpu.f16c = (r.ecx & (1u << 29)) != 0;
        cpu.rdrand = (r.ecx & (1u << 30)) != 0;
        cpu.hypervisor = (r.ecx & (1u << 31)) != 0;
        cpu.vmx = (r.ecx & (1u << 5)) != 0;
        cpu.sse = (r.edx & (1u << 25)) != 0;
        cpu.sse2 = (r.edx & (1u << 26)) != 0;
    }
    if (maxLeaf >= 7) {
        Regs r = cpuid(7, 0);
        cpu.bmi1 = (r.ebx & (1u << 3)) != 0;
        cpu.avx2 = (r.ebx & (1u << 5)) != 0;
        cpu.bmi2 = (r.ebx & (1u << 8)) != 0;
        cpu.avx512f = (r.ebx & (1u << 16)) != 0;
        cpu.avx512dq = (r.ebx & (1u << 17)) != 0;
        cpu.rdseed = (r.ebx & (1u << 18)) != 0;
        cpu.avx512cd = (r.ebx & (1u << 28)) != 0;
        cpu.sha = (r.ebx & (1u << 29)) != 0;
        cpu.avx512bw = (r.ebx & (1u << 30)) != 0;
        cpu.avx512vl = (r.ebx & (1u << 31)) != 0;
        cpu.avx512vnni = (r.ecx & (1u << 11)) != 0;
    }
    if (maxExt >= 0x80000001) {
        Regs r = cpuid(0x80000001);
        cpu.svm = (r.ecx & (1u << 2)) != 0;
    }
    if (maxExt >= 0x80000007) {
        Regs r = cpuid(0x80000007);
        cpu.invariantTsc = (r.edx & (1u << 8)) != 0;
    }
    if (maxExt >= 0x80000008) {
        Regs r = cpuid(0x80000008);
        cpu.physicalAddressBits = static_cast<int>(r.eax & 0xFF);
        cpu.virtualAddressBits = static_cast<int>((r.eax >> 8) & 0xFF);
    }
    cpu.nx = IsProcessorFeaturePresent(PF_NX_ENABLED) == TRUE;
}

}  // namespace

CpuInfo collectCpu(const SmbiosInfo& smbios, std::vector<std::string>& warnings) {
    CpuInfo cpu;
    cpu.vendor = vendorString();
    cpu.brand = brandString();
    if (cpu.brand.empty() && meaningful(smbios.cpuVersion)) cpu.brand = smbios.cpuVersion;
    if (meaningful(smbios.socket)) cpu.socket = smbios.socket;
    if (meaningful(smbios.cpuSerial)) cpu.smbiosSerial = smbios.cpuSerial;
    if (meaningful(smbios.cpuPart)) cpu.smbiosPart = smbios.cpuPart;
    cpu.smbiosVoltage = smbios.cpuVoltage;
    cpu.smbiosMaxMhz = smbios.cpuMaxMhz;
    cpu.smbiosCurrentMhz = smbios.cpuCurrentMhz;
    readFeatures(cpu);
    readTopology(cpu, warnings);
    readClocks(cpu);
    return cpu;
}

}  // namespace fb
