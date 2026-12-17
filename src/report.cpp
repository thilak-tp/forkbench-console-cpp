#include "report.hpp"

#include "collect.hpp"
#include "console.hpp"
#include "format.hpp"
#include "version.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

namespace fb {
namespace {

const char* kDot = " \xC2\xB7 ";
const char* kBar = "\xE2\x96\x88";
const char* kBarEmpty = "\xE2\x96\x91";
const char* kRule = "\xE2\x94\x80";
const char* kBullet = "\xE2\x97\x8F";

std::string repeatGlyph(const char* glyph, int count) {
    std::string out;
    if (count < 0) count = 0;
    out.reserve(static_cast<size_t>(count) * 3);
    for (int i = 0; i < count; ++i) out += glyph;
    return out;
}

std::string rule(int width = 52) { return repeatGlyph(kRule, width); }

std::string coloredBar(double score) {
    const double capped = std::min(std::max(score, 0.0), 2000.0);
    int filled = static_cast<int>(std::lround(capped / 2000.0 * 20.0));
    if (filled < 0) filled = 0;
    if (filled > 20) filled = 20;
    return std::string(cForScore(score)) + repeatGlyph(kBar, filled) + cDim() + repeatGlyph(kBarEmpty, 20 - filled) + cReset();
}

std::string padRight(std::string text, size_t width) {
    if (text.size() < width) text.append(width - text.size(), ' ');
    return text;
}

std::string padLeft(std::string text, size_t width) {
    if (text.size() < width) text.insert(0, width - text.size(), ' ');
    return text;
}

std::string hex4(uint32_t value) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%04X", value);
    return buf;
}

void section(const char* color, const std::string& title, const std::string& blurb = {}) {
    std::cout << "\n " << color << cBold() << title << cReset() << "\n";
    std::cout << " " << color << rule(std::max(32, static_cast<int>(title.size()) + 10)) << cReset() << "\n";
    if (!blurb.empty()) std::cout << " " << cDim() << blurb << cReset() << "\n";
}

void field(const std::string& key, const std::string& value) {
    if (value.empty()) return;
    constexpr size_t kKey = 18;
    if (key.empty()) {
        std::cout << "  " << std::string(kKey, ' ') << cDim() << value << cReset() << "\n";
        return;
    }
    if (key.size() > kKey - 1) {
        std::cout << "  " << cLabel() << key << cReset() << "\n";
        std::cout << "  " << std::string(kKey, ' ') << cValue() << value << cReset() << "\n";
        return;
    }
    std::cout << "  " << cLabel() << padRight(key, kKey) << cReset() << cValue() << value << cReset() << "\n";
}

void bullet(const char* color, const std::string& title, const std::string& tag = {}, const char* tagColor = nullptr) {
    std::cout << "\n  " << color << kBullet << " " << title << cReset();
    if (!tag.empty()) std::cout << "  " << (tagColor ? tagColor : cGood()) << tag << cReset();
    std::cout << "\n";
}

void detail(const std::string& text) {
    if (!text.empty()) std::cout << "    " << cDim() << text << cReset() << "\n";
}

std::string isaList(const CpuInfo& cpu) {
    std::vector<std::string> flags;
    auto add = [&](bool on, const char* name) { if (on) flags.push_back(name); };
    add(cpu.sse, "SSE");
    add(cpu.sse2, "SSE2");
    add(cpu.sse3, "SSE3");
    add(cpu.ssse3, "SSSE3");
    add(cpu.sse41, "SSE4.1");
    add(cpu.sse42, "SSE4.2");
    add(cpu.avx, "AVX");
    add(cpu.avx2, "AVX2");
    add(cpu.fma, "FMA");
    add(cpu.aes, "AES");
    add(cpu.sha, "SHA");
    add(cpu.bmi1, "BMI1");
    add(cpu.bmi2, "BMI2");
    add(cpu.popcnt, "POPCNT");
    add(cpu.rdrand, "RDRAND");
    add(cpu.rdseed, "RDSEED");
    add(cpu.f16c, "F16C");
    if (cpu.avx512f) {
        std::string avx = "AVX-512 F";
        if (cpu.avx512dq) avx += " DQ";
        if (cpu.avx512cd) avx += " CD";
        if (cpu.avx512bw) avx += " BW";
        if (cpu.avx512vl) avx += " VL";
        if (cpu.avx512vnni) avx += " VNNI";
        flags.push_back(avx);
    }
    return joinParts(flags, " ");
}

std::string cacheText(const CacheGroup& cache) {
    const std::string ways = cache.ways == 0xFF ? "fully associative" : (std::to_string(cache.ways) + "-way");
    std::string kind = cache.type;
    if (kind == "Data") kind = "data";
    else if (kind == "Instruction") kind = "instruction";
    else if (kind == "Unified") kind = "unified";
    return "L" + std::to_string(cache.level) + " " + kind + "  " + formatBytes(cache.sizeBytes) + " x" +
           std::to_string(cache.instances) + ", " + ways + ", " + std::to_string(cache.lineBytes) + "-byte lines";
}

std::string uptimeText(uint64_t seconds) {
    const uint64_t days = seconds / 86400;
    const uint64_t hours = (seconds % 86400) / 3600;
    const uint64_t mins = (seconds % 3600) / 60;
    std::string out;
    if (days) out += std::to_string(days) + (days == 1 ? " day " : " days ");
    out += std::to_string(hours) + (hours == 1 ? " hour " : " hours ");
    out += std::to_string(mins) + (mins == 1 ? " minute" : " minutes");
    return out;
}

double theoreticalBandwidth(const MemoryInfo& memory) {
    if (memory.channels <= 0 || memory.configuredMts == 0) return 0;
    return static_cast<double>(memory.channels) * 8.0 * static_cast<double>(memory.configuredMts) * 1e6;
}

std::string tierHint(const std::string& tier) {
    if (tier == "Entry") return "modest everyday hardware";
    if (tier == "Mainstream") return "a capable everyday PC";
    if (tier == "Performance") return "quicker than a typical home PC";
    if (tier == "High performance") return "well above a typical home PC";
    if (tier == "Enthusiast") return "a very fast machine";
    if (tier == "Extreme") return "among the fastest this scale measures";
    return {};
}

void printCpu(const CpuInfo& cpu) {
    section(cCpu(), "Processor", "The chip that runs programs.");
    field("Name", cpu.brand.empty() ? "Unknown" : cpu.brand);
    field("Maker", cpu.vendor);
    if (cpu.family || cpu.model) {
        field("ID", "Family " + std::to_string(cpu.family) + kDot + "model " + std::to_string(cpu.model) + kDot +
                        "stepping " + std::to_string(cpu.stepping));
    }
    std::string cores = std::to_string(cpu.packages) + (cpu.packages == 1 ? " socket" : " sockets");
    cores += std::string(kDot) + std::to_string(cpu.physicalCores) + " cores";
    cores += std::string(kDot) + std::to_string(cpu.logicalProcessors) + " threads";
    cores += std::string(kDot) + (cpu.smt ? "hyper-threading on" : "one thread per core");
    field("Cores", cores);
    if (cpu.hybrid) {
        field("Mix", std::to_string(cpu.performanceCores) + " performance + " + std::to_string(cpu.efficiencyCores) +
                         " efficiency");
    } else {
        field("Mix", "All cores are the same kind");
    }
    field("Speeds", "Base " + formatMhz(cpu.baseMhz) + kDot + "boost " + formatMhz(cpu.boostMhz) + kDot + "timer " +
                        formatMhz(cpu.tscMhz));
    if (cpu.liveMaxMhz > 0) {
        field("Before the test", formatMhz(cpu.liveMinMhz) + " to " + formatMhz(cpu.liveMaxMhz));
    }
    if (cpu.smbiosMaxMhz || !cpu.socket.empty() || cpu.smbiosVoltage > 0) {
        std::string socket = cpu.socket;
        if (cpu.smbiosMaxMhz) {
            if (!socket.empty()) socket += kDot;
            socket += "up to " + formatMhz(cpu.smbiosMaxMhz);
        }
        if (cpu.smbiosCurrentMhz) socket += std::string(kDot) + "firmware says " + formatMhz(cpu.smbiosCurrentMhz);
        if (cpu.smbiosVoltage > 0) socket += std::string(kDot) + fixedNum(cpu.smbiosVoltage, 1) + " V";
        field("Socket", socket);
    }
    if (!cpu.smbiosPart.empty() || !cpu.smbiosSerial.empty()) {
        field("Part", joinParts({cpu.smbiosPart, cpu.smbiosSerial.empty() ? "" : "serial " + cpu.smbiosSerial}, kDot));
    }
    for (const CacheGroup& cache : cpu.caches) field("Cache", cacheText(cache));
    field("Memory nodes", std::to_string(cpu.numaNodes) + (cpu.numaNodes == 1 ? " node" : " nodes") + std::string(kDot) +
                              std::to_string(cpu.processorGroups) + (cpu.processorGroups == 1 ? " processor group" : " processor groups"));
    if (cpu.physicalAddressBits) {
        field("Addresses", std::to_string(cpu.physicalAddressBits) + "-bit physical" + std::string(kDot) +
                               std::to_string(cpu.virtualAddressBits) + "-bit virtual");
    }
    std::vector<std::string> virt;
    if (cpu.vmx) virt.push_back("Intel virtualization");
    if (cpu.svm) virt.push_back("AMD virtualization");
    virt.push_back(cpu.hypervisor ? "a hypervisor is running" : "no hypervisor");
    if (cpu.invariantTsc) virt.push_back("steady timer");
    if (cpu.nx) virt.push_back("no-execute protection");
    field("Virtualization", joinParts(virt, kDot));
    field("Instructions", isaList(cpu));
}

std::string schedulingText(const std::string& mode) {
    if (mode == "On") return "On, Windows hands scheduling to the GPU";
    if (mode == "Off") return "Off, Windows schedules GPU work itself";
    return "Windows default";
}

void printGpus(const std::vector<GpuInfo>& gpus) {
    section(cGpu(), "Graphics", "Cards and the video memory Windows can see.");
    if (gpus.empty()) {
        field("Cards", "None reported");
        return;
    }
    const int primary = primaryGpuIndex(gpus);
    int shown = 0;
    for (const GpuInfo& gpu : gpus) {
        const int index = shown++;
        std::string tag;
        const char* tagColor = cGood();
        if (gpu.software) {
            tag = "not tested";
            tagColor = cDim();
        } else if (index == primary) {
            tag = "used for the score";
        }
        bullet(cGpu(), gpu.name, tag, tagColor);
        field("Hardware ID", gpu.vendorName + "  " + hex4(gpu.vendorId) + ":" + hex4(gpu.deviceId) + kDot + "board " +
                                 hex4(gpu.subsysId) + kDot + "revision " + hex4(gpu.revision));
        std::string vram = gpu.dedicatedVram > 0 ? formatBytes(gpu.dedicatedVram) + " on the card" : "none on the card";
        if (gpu.dedicatedSystem > 0) vram += std::string(kDot) + formatBytes(gpu.dedicatedSystem) + " reserved from system RAM";
        if (gpu.sharedSystem > 0) vram += std::string(kDot) + formatBytes(gpu.sharedSystem) + " shared with the system";
        field("Video memory", vram);
        if (gpu.localBudget > 0) {
            std::string budget = formatBytes(gpu.localBudget) + " available";
            budget += gpu.localUsage > 0 ? std::string(kDot) + formatBytes(gpu.localUsage) + " in use" : std::string(kDot) + "nothing in use";
            field("Free to use", budget);
        }
        std::string api = gpu.featureLevel.empty() ? "Unknown" : gpu.featureLevel;
        if (api == "Software") api = "Software renderer";
        else if (api != "Unknown") api = "DirectX " + api;
        field("Graphics API", api);
        if (!gpu.driverVersion.empty() || !gpu.driverDate.empty()) {
            field("Driver", joinParts({gpu.driverVersion, gpu.driverDate.empty() ? "" : "dated " + gpu.driverDate}, kDot));
        }
        field("Scheduling", schedulingText(gpu.hardwareScheduling));
        if (!gpu.software && !gpu.computeCapable) field("Kind", "Compute test unavailable");
        if (gpu.outputs.empty()) {
            field("Display", "No monitor reported");
        } else {
            std::vector<std::string> outputs;
            for (const GpuOutput& output : gpu.outputs) {
                std::string text = std::to_string(output.width) + "x" + std::to_string(output.height);
                if (output.refresh > 1) text += " at " + std::to_string(output.refresh) + " Hz";
                if (!output.attached) text += " (inactive)";
                outputs.push_back(text);
            }
            field("Display", joinParts(outputs, kDot));
        }
    }
}

void printMemory(const MemoryInfo& memory) {
    section(cMemory(), "Memory", "The RAM programs are using right now.");
    field("Installed", formatBytes(memory.installedBytes));
    field("Usable", formatBytes(memory.usableBytes) + kDot + formatBytes(memory.availableBytes) + " free" + kDot +
                        std::to_string(memory.loadPercent) + "% in use");
    field("Committed", formatBytes(memory.commitLimit) + " allowed" + std::string(kDot) + formatBytes(memory.commitAvailable) +
                           " still free" + kDot + "peak " + formatBytes(memory.commitPeak));
    if (memory.pagefileApprox > 0) field("Page file", "about " + formatBytes(memory.pagefileApprox));
    if (memory.systemCache > 0) field("File cache", formatBytes(memory.systemCache));
    field("Pages", formatBytes(memory.pageSize) + " pages" + std::string(kDot) + "large pages from " + formatBytes(memory.largePageMin));
    std::string slots = std::to_string(memory.slots) + (memory.slots == 1 ? " slot" : " slots");
    if (memory.maxCapacityBytes) slots += std::string(kDot) + "board holds up to " + formatBytes(memory.maxCapacityBytes);
    std::string ecc = memory.ecc.empty() ? "unknown" : memory.ecc;
    if (ecc == "None") ecc = "none";
    slots += std::string(kDot) + "error correction " + ecc;
    field("Slots", slots);
    if (memory.channels > 0) {
        std::string channels = std::to_string(memory.channels) + (memory.channels == 1 ? " channel" : " channels");
        channels += memory.channelsEstimated ? " (estimated)" : " (from the stick labels)";
        field("Channels", channels);
    }
    field("Speed", memory.typeName + (memory.configuredMts ? std::string(kDot) + std::to_string(memory.configuredMts) + " MT/s" : ""));
    const double peak = theoreticalBandwidth(memory);
    if (peak > 0) field("Ceiling", formatSiRate(peak) + " at this speed and channel count");
    if (memory.modules.empty()) {
        field("Sticks", "None reported by the firmware");
        return;
    }
    for (const MemoryModule& module : memory.modules) {
        bullet(cMemory(), module.locator.empty() ? "Memory stick" : module.locator);
        std::string text = module.type + "  " + formatBytes(module.sizeBytes);
        if (module.speedMts) text += std::string(kDot) + "rated " + std::to_string(module.speedMts) + " MT/s";
        if (module.configuredMts) text += std::string(kDot) + "running at " + std::to_string(module.configuredMts) + " MT/s";
        if (module.volts > 0) text += std::string(kDot) + fixedNum(module.volts, 2) + " V";
        if (module.rank > 0) text += std::string(kDot) + std::to_string(module.rank) + (module.rank == 1 ? " rank" : " ranks");
        if (module.dataWidth) text += std::string(kDot) + std::to_string(module.dataWidth) + "-bit";
        if (!module.formFactor.empty()) text += std::string(kDot) + module.formFactor;
        detail(text);
        detail(joinParts({module.bank, module.manufacturer, module.partNumber,
                          module.serial.empty() ? "" : "serial " + module.serial},
                         kDot));
    }
}

void printVolume(const VolumeInfo& volume) {
    std::string text = volume.kind;
    if (!volume.filesystem.empty()) text += std::string(kDot) + volume.filesystem;
    if (!volume.label.empty()) text += std::string(kDot) + volume.label;
    if (volume.total > 0) text += std::string(kDot) + formatBytes(volume.free) + " free of " + formatBytes(volume.total);
    if (volume.osVolume) text += std::string(kDot) + "Windows is here";
    field(volume.root.empty() ? "Drive" : volume.root, text);
}

void printStorage(const StorageInfo& storage) {
    section(cStorage(), "Storage", "Disks and the space left on them.");
    if (storage.disks.empty() && storage.otherVolumes.empty()) {
        field("Disks", "None reported");
        return;
    }
    for (const DiskInfo& disk : storage.disks) {
        const bool systemDisk = static_cast<int>(disk.index) == storage.systemDiskNumber;
        bullet(cStorage(), disk.model, systemDisk ? "Windows drive" : "");
        std::string detailText = disk.kind + std::string(kDot) + formatBytes(disk.sizeBytes);
        detailText += disk.trim ? std::string(kDot) + "trim supported" : std::string(kDot) + "trim not reported";
        detailText += disk.seekPenalty ? std::string(kDot) + "spinning drive" : std::string(kDot) + "solid-state access";
        if (disk.commandQueueing) detailText += std::string(kDot) + "queued commands";
        detailText += std::string(kDot) + std::to_string(disk.logicalSector) + "-byte sectors";
        if (disk.physicalSector > 0 && disk.physicalSector != disk.logicalSector) {
            detailText += " (physical " + std::to_string(disk.physicalSector) + ")";
        }
        detail(detailText);
        detail(joinParts({disk.firmware.empty() ? "" : "firmware " + disk.firmware,
                          disk.serial.empty() ? "" : "serial " + disk.serial},
                         kDot));
        for (const VolumeInfo& volume : disk.volumes) printVolume(volume);
    }
    for (const VolumeInfo& volume : storage.otherVolumes) printVolume(volume);
}

void printOs(const OsInfo& os) {
    section(cWindows(), "Windows", "The system this test is running on.");
    std::string name = os.productName;
    if (!os.displayVersion.empty()) name += std::string(kDot) + os.displayVersion;
    field("Edition", name);
    if (!os.editionId.empty()) field("Edition code", os.editionId);
    std::string build = std::to_string(os.major) + "." + std::to_string(os.minor) + "." + std::to_string(os.build);
    if (os.ubr) build += "." + std::to_string(os.ubr);
    field("Build", build);
    if (!os.buildLab.empty()) field("Build name", os.buildLab);
    field("Bitness", os.architecture);
    field("This PC", joinParts({os.computerName, os.userName.empty() ? "" : "signed in as " + os.userName}, kDot));
    field("Windows folder", os.systemRoot);
    field("Running for", uptimeText(os.uptimeSeconds));
    if (!os.installDate.empty()) field("Installed", os.installDate);
    field("Startup", os.firmware + std::string(kDot) + "Secure Boot " + os.secureBoot);
    field("Security", "Virtualization security " + os.vbs + std::string(kDot) + "memory integrity " + os.memoryIntegrity +
                          (os.hypervisor ? std::string(kDot) + "hypervisor running" : std::string(kDot) + "no hypervisor"));
    field("Power plan", os.powerPlan);
    field("Code protection", os.dep);
    field("Large pages", os.largePagePrivilege ? "Available" : "Not available in this session");
    if (os.processes || os.threads || os.handles) {
        field("Right now", withCommas(os.processes) + " processes" + std::string(kDot) + withCommas(os.threads) + " threads" +
                               kDot + withCommas(os.handles) + " handles");
    }
    if (os.pagedPool || os.nonpagedPool) {
        field("Kernel memory", formatBytes(os.pagedPool) + " paged" + std::string(kDot) + formatBytes(os.nonpagedPool) + " non-paged");
    }
    if (!os.biosVendor.empty() || !os.biosVersion.empty() || !os.biosDate.empty()) {
        field("Firmware", joinParts({os.biosVendor, os.biosVersion, os.biosDate}, kDot));
    }
    if (!os.systemManufacturer.empty() || !os.systemProduct.empty()) {
        field("Model", joinParts({os.systemManufacturer, os.systemProduct, os.systemFamily}, kDot));
    }
    if (!os.systemUuid.empty()) field("System id", os.systemUuid);
    if (!os.boardManufacturer.empty() || !os.boardProduct.empty()) {
        field("Motherboard", joinParts({os.boardManufacturer, os.boardProduct, os.boardVersion}, kDot));
    }
}

void result(const char* color, const std::string& key, const std::string& value) {
    std::cout << "  " << color << padRight(key, 34) << cReset() << cValue() << value << cReset() << "\n";
}

void group(const char* color, const std::string& title) {
    consoleStatusDone();
    std::cout << "\n  " << color << cBold() << title << cReset() << "\n";
}

void scoreRow(const char* color, const char* name, double value, double weight) {
    if (weight <= 0) {
        std::cout << "  " << color << padRight(name, 12) << cReset() << cDim() << "left out of this run" << cReset() << "\n";
        return;
    }
    const double share = value * weight;
    std::cout << "  " << color << padRight(name, 12) << cReset() << cForScore(value) << cBold() << padLeft(formatScore(value), 6)
              << cReset() << "  " << coloredBar(value) << "  " << cDim() << padLeft(std::to_string(static_cast<int>(std::lround(weight * 100))), 3)
              << "%   +" << formatScore(share) << cReset() << "\n";
}

}  // namespace

void printBanner() {
    std::cout << "\n " << cScore() << cBold() << kAppName << cReset() << cDim() << "  " << kVersion << cReset() << "\n";
    std::cout << " " << cValue() << "What is in this PC, and how fast it is." << cReset() << "\n";
    std::cout << " " << cCpu() << rule(14) << cGpu() << rule(14) << cMemory() << rule(12) << cStorage() << rule(12) << cReset() << "\n";
}

void printHelp() {
    printBanner();
    std::cout << "\n " << cLabel() << "Usage" << cReset() << "  " << cValue() << "forkbench [options]" << cReset() << "\n\n";
    auto opt = [](const char* flag, const char* text) {
        std::string name = flag;
        if (name.size() < 16) name.append(16 - name.size(), ' ');
        std::cout << "  " << cCpu() << name << cReset() << text << "\n";
    };
    opt("--specs-only", "Show this PC and skip the tests");
    opt("--quick", "Shorter tests and a smaller temporary file");
    opt("--yes", "Start immediately");
    opt("--no-gpu", "Skip graphics and leave it out of the score");
    opt("--no-disk", "Skip the disk and leave it out of the score");
    opt("--self-test", "Check the built-in score math");
    opt("--version", "Show the version");
    opt("--help", "Show this help");
    std::cout << "\n " << cDim()
              << "A normal run writes a temporary file where Windows keeps temporary files.\n"
              << " The file is deleted afterward. A score of 1000 is a typical home desktop.\n"
              << cReset();
}

void printBenchIntro() {
    section(cScore(), "Benchmark",
            "Each test works one part of the PC. Disk figures are a short sample and can include the drive's cache.");
}

void printSpecs(const SystemSnapshot& system) {
    if (!system.warnings.empty()) {
        section(cWarn(), "Notes");
        for (const std::string& warning : system.warnings) {
            std::cout << "  " << cWarn() << warning << cReset() << "\n";
        }
    }
    printCpu(system.cpu);
    printGpus(system.gpus);
    printMemory(system.memory);
    printStorage(system.storage);
    printOs(system.os);
}

void printCpuResult(const CpuBenchResult& cpu) {
    group(cCpu(), "Processor");
    if (!cpu.ran && cpu.intSingle <= 0) {
        result(cCpu(), "Processor", cpu.note.empty() ? "Did not finish" : cpu.note);
        return;
    }
    const std::string cores = std::to_string(cpu.multiCores) + (cpu.multiCores == 1 ? " core" : " cores");
    const std::string vectorName = cpu.simdIsa == "AVX2 FMA" ? "AVX2 vector math" : cpu.simdIsa + " vector math";
    result(cCpu(), "One core, whole numbers", formatGiter(cpu.intSingle));
    result(cCpu(), "One core, decimal math", formatFlops(cpu.fp64));
    result(cCpu(), "All " + cores + ", whole numbers",
           formatGiter(cpu.intMulti) + kDot + percent(cpu.scaling * 100.0) + " of a perfect scale-up");
    result(cCpu(), "All " + cores + ", " + vectorName, formatFlops(cpu.simd));
}

void printMemoryResult(const MemoryBenchResult& memory, const MemoryInfo& info) {
    group(cMemory(), "Memory");
    if (!memory.ran && memory.readBytes <= 0) {
        result(cMemory(), "Memory", memory.note.empty() ? "Did not finish" : memory.note);
        return;
    }
    result(cMemory(), "Read speed", formatSiRate(memory.readBytes));
    result(cMemory(), "Write speed", formatSiRate(memory.writeBytes));
    result(cMemory(), "Copy speed", formatSiRate(memory.copyBytes) + "  (counts both directions)");
    result(cMemory(), "Response time", fixedNum(memory.latencyNs, 1) + " ns across " + formatBytes(memory.latencyWorkingSet));
    const double peak = theoreticalBandwidth(info);
    if (peak > 0 && memory.readBytes > 0) {
        result(cMemory(), "Versus its ceiling", percent(100.0 * memory.readBytes / peak) + " of " + formatSiRate(peak));
    }
    if (!memory.note.empty()) result(cMemory(), "Measured with", memory.note);
}

void printGpuResult(const GpuBenchResult& gpu) {
    group(cGpu(), "Graphics");
    if (!gpu.ran) {
        result(cGpu(), "Graphics", gpu.note.empty() ? "Did not finish" : gpu.note);
        return;
    }
    result(cGpu(), "Compute", formatFlops(gpu.flops));
    if (gpu.copyBytes > 0) result(cGpu(), "Video memory", formatSiRate(gpu.copyBytes));
    if (!gpu.adapter.empty()) result(cGpu(), "Card", gpu.adapter);
    if (!gpu.note.empty()) result(cGpu(), "Measured with", gpu.note);
}

void printStorageResult(const StorageBenchResult& storage) {
    group(cStorage(), "Storage");
    if (!storage.scored) {
        result(cStorage(), "Storage", storage.note.empty() ? "Not included in the score" : storage.note);
        return;
    }
    const std::string depth = std::to_string(storage.queueDepth);
    result(cStorage(), "Large writes", formatSiRate(storage.seqWrite));
    result(cStorage(), "Large reads", formatSiRate(storage.seqRead));
    result(cStorage(), "Small reads, " + depth + " at a time",
           formatIops(storage.randReadIops) + kDot + "one at a time " + fixedNum(storage.randReadUs, 0) + " \xC2\xB5s");
    result(cStorage(), "Small writes, " + depth + " at a time",
           formatIops(storage.randWriteIops) + kDot + "one at a time " + fixedNum(storage.randWriteUs, 0) + " \xC2\xB5s");
    result(cStorage(), "Drive", storage.target);
    if (!storage.note.empty()) result(cStorage(), "Measured with", storage.note);
}

void printScore(const BenchResult& bench) {
    const ScoreBreakdown& score = bench.score;
    consoleStatusDone();
    section(cScore(), "Your score", "1000 is a typical home desktop. Higher is faster. The bar is full at 2000.");
    scoreRow(cCpu(), "Processor", score.cpu, score.cpuWeight);
    scoreRow(cGpu(), "Graphics", score.gpu, score.gpuWeight);
    scoreRow(cMemory(), "Memory", score.memory, score.memoryWeight);
    scoreRow(cStorage(), "Storage", score.storage, score.storageWeight);
    scoreRow(cWindows(), "Platform", score.platform, score.platformWeight);
    std::cout << "  " << cDim() << rule(56) << cReset() << "\n";
    const std::string hint = tierHint(score.tier);
    std::cout << "  " << cForScore(score.total) << cBold() << "ForkBench  " << formatScore(score.total) << cReset() << "   "
              << cForScore(score.total) << score.tier << cReset();
    if (!hint.empty()) std::cout << cDim() << kDot << hint << cReset();
    std::cout << "\n";
    if (score.gpuDropped) field("", "Graphics was left out because that test was skipped.");
    if (score.storageDropped) field("", "Storage was left out because that test was skipped.");

    section(cScore(), "How the points add up");
    result(cCpu(), "Processor", "one core " + formatScore(score.cpuSingle) + kDot + "decimal " + formatScore(score.cpuFp) + kDot +
                                     "all cores " + formatScore(score.cpuMulti) + kDot + "vector " + formatScore(score.cpuSimd));
    result(cGpu(), "Graphics", "compute " + formatScore(score.gpuCompute) + kDot + "video memory " + formatScore(score.gpuBandwidth));
    result(cMemory(), "Memory", "speed " + formatScore(score.memBandwidth) + kDot + "response time " + formatScore(score.memLatency));
    result(cStorage(), "Storage", "large reads " + formatScore(score.stoSeqRead) + kDot + "large writes " + formatScore(score.stoSeqWrite) +
                                       kDot + "small reads " + formatScore(score.stoRandRead) + kDot + "small writes " +
                                       formatScore(score.stoRandWrite));
    result(cWindows(), "Platform", "channels " + formatScore(score.platChannel) + kDot + "type " + formatScore(score.platType) + kDot +
                                        "speed " + formatScore(score.platSpeed) + kDot + "Windows drive " + formatScore(score.platBoot) +
                                        kDot + "firmware " + formatScore(score.platFirmware));
    std::cout << "\n " << cDim()
              << "Processor is 30% of the score, graphics 25%, storage 20%, memory 15%, and the platform 10%.\n"
              << " A skipped graphics or disk test is left out, and the other parts share the full score.\n"
              << " Processor points: one core 30%, decimal math 10%, all cores 35%, vector math 25%.\n"
              << " Graphics points: compute 60%, video-memory copy 40%. Memory: speed 65%, response time 35%.\n"
              << " Storage points: large reads 30%, large writes 20%, small reads 30%, small writes 20%.\n"
              << cReset();
}

}  // namespace fb
