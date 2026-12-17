#include "score.hpp"

#include <algorithm>
#include <cmath>

namespace fb {
namespace {

double ratio(double measured, double reference) {
    if (measured <= 0 || reference <= 0) return 0;
    return 1000.0 * measured / reference;
}

double clampScore(double value, double low, double high) {
    return std::max(low, std::min(value, high));
}

double channelPoints(const MemoryInfo& memory) {
    if (memory.channels <= 0 || memory.modules.empty()) return 1000;
    if (memory.channels == 1) return 550;
    if (memory.channels == 2) return 1000;
    if (memory.channels == 3) return 1150;
    if (memory.channels >= 8) return 1500;
    if (memory.channels >= 4) return 1300;
    return 1000;
}

double typePoints(const MemoryInfo& memory) {
    const std::string& type = memory.typeName;
    if (type.empty() || type == "Unknown") return 1000;
    if (type == "DDR5") return 1150;
    if (type == "DDR4") return 1000;
    if (type == "LPDDR5") return 1100;
    if (type == "LPDDR4") return 900;
    if (type == "DDR3" || type == "LPDDR3") return 650;
    if (type == "DDR2" || type == "DDR") return 400;
    return 800;
}

double speedPoints(const MemoryInfo& memory) {
    if (memory.configuredMts == 0 || memory.typeName.empty() || memory.typeName == "Unknown") return 1000;
    const bool high = memory.typeName == "DDR5" || memory.typeName == "LPDDR5";
    const double baseline = high ? 5600.0 : 3200.0;
    return clampScore(1000.0 * (static_cast<double>(memory.configuredMts) / baseline), 200, 1800);
}

const DiskInfo* systemDisk(const StorageInfo& storage) {
    for (const DiskInfo& disk : storage.disks) {
        if (static_cast<int>(disk.index) == storage.systemDiskNumber) return &disk;
    }
    return nullptr;
}

double bootPoints(const StorageInfo& storage) {
    const DiskInfo* disk = systemDisk(storage);
    if (!disk) return 1000;
    if (disk->ssd && disk->bus == "NVMe") return 1000;
    if (disk->ssd) return 850;
    if (disk->seekPenalty || disk->kind.find("HDD") != std::string::npos) return 400;
    return 700;
}

double firmwarePoints(const OsInfo& os) {
    if (os.firmware == "UEFI") return 1000;
    if (os.firmware == "Legacy BIOS") return 800;
    return 1000;
}

std::string tierFor(double total) {
    if (total < 600) return "Entry";
    if (total < 1100) return "Mainstream";
    if (total < 1600) return "Performance";
    if (total < 2300) return "High performance";
    if (total < 3200) return "Enthusiast";
    return "Extreme";
}

}  // namespace

ScoreBreakdown scoreSystem(const SystemSnapshot& system, const BenchResult& bench, const ScorePolicy& policy) {
    ScoreBreakdown score;
    score.cpuWeight = kWeightCpu;
    score.gpuWeight = kWeightGpu;
    score.memoryWeight = kWeightMemory;
    score.storageWeight = kWeightStorage;
    score.platformWeight = kWeightPlatform;
    score.gpuDropped = policy.dropGpu;
    score.storageDropped = policy.dropStorage;

    if (bench.cpu.ran) {
        score.cpuSingle = ratio(bench.cpu.intSingle, kRefIntSingle);
        score.cpuFp = ratio(bench.cpu.fp64, kRefFp64);
        score.cpuMulti = ratio(bench.cpu.intMulti, kRefIntMulti);
        score.cpuSimd = ratio(bench.cpu.simd, kRefSimd);
        score.cpu = 0.30 * score.cpuSingle + 0.10 * score.cpuFp + 0.35 * score.cpuMulti + 0.25 * score.cpuSimd;
    }
    if (bench.gpu.ran && !policy.dropGpu) {
        score.gpuCompute = ratio(bench.gpu.flops, kRefGpuFlops);
        score.gpuBandwidth = ratio(bench.gpu.copyBytes, kRefGpuCopy);
        score.gpu = 0.60 * score.gpuCompute + 0.40 * score.gpuBandwidth;
    }
    if (bench.memory.ran) {
        const double copy = ratio(bench.memory.copyBytes, kRefMemCopy);
        const double read = ratio(bench.memory.readBytes, kRefMemRead);
        score.memBandwidth = 0.70 * copy + 0.30 * read;
        score.memLatency = ratio(kRefMemLatencyNs, bench.memory.latencyNs);
        score.memory = 0.65 * score.memBandwidth + 0.35 * score.memLatency;
    }
    if (bench.storage.scored && !policy.dropStorage) {
        score.stoSeqRead = ratio(bench.storage.seqRead, kRefSeqRead);
        score.stoSeqWrite = ratio(bench.storage.seqWrite, kRefSeqWrite);
        score.stoRandRead = ratio(bench.storage.randReadIops, kRefRandRead);
        score.stoRandWrite = ratio(bench.storage.randWriteIops, kRefRandWrite);
        score.storage = 0.30 * score.stoSeqRead + 0.20 * score.stoSeqWrite + 0.30 * score.stoRandRead + 0.20 * score.stoRandWrite;
    }

    score.platChannel = channelPoints(system.memory);
    score.platType = typePoints(system.memory);
    score.platSpeed = speedPoints(system.memory);
    score.platBoot = bootPoints(system.storage);
    score.platFirmware = firmwarePoints(system.os);
    score.platform = 0.30 * score.platChannel + 0.20 * score.platType + 0.20 * score.platSpeed +
                     0.20 * score.platBoot + 0.10 * score.platFirmware;

    if (policy.dropGpu) score.gpuWeight = 0;
    if (policy.dropStorage) score.storageWeight = 0;
    const double weightSum = score.cpuWeight + score.gpuWeight + score.memoryWeight + score.storageWeight + score.platformWeight;
    if (weightSum > 0) {
        score.cpuWeight /= weightSum;
        score.gpuWeight /= weightSum;
        score.memoryWeight /= weightSum;
        score.storageWeight /= weightSum;
        score.platformWeight /= weightSum;
    }
    score.total = score.cpu * score.cpuWeight + score.gpu * score.gpuWeight + score.memory * score.memoryWeight +
                  score.storage * score.storageWeight + score.platform * score.platformWeight;
    score.tier = tierFor(score.total);
    return score;
}

}  // namespace fb
