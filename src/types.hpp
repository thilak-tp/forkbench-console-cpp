#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace fb {

struct CorePin {
    uint64_t mask = 0;
    uint16_t group = 0;
    uint8_t efficiency = 0;
    uint8_t logicalOnCore = 1;
};

struct CacheGroup {
    int level = 0;
    std::string type;
    uint64_t sizeBytes = 0;
    uint32_t lineBytes = 0;
    uint32_t ways = 0;
    int instances = 0;
};

struct CpuInfo {
    std::string vendor;
    std::string brand;
    int family = 0;
    int model = 0;
    int stepping = 0;
    int packages = 0;
    int physicalCores = 0;
    int logicalProcessors = 0;
    int numaNodes = 0;
    int processorGroups = 1;
    int performanceCores = 0;
    int efficiencyCores = 0;
    bool hybrid = false;
    bool smt = false;
    uint32_t baseMhz = 0;
    uint32_t boostMhz = 0;
    uint32_t tscMhz = 0;
    uint32_t liveMinMhz = 0;
    uint32_t liveMaxMhz = 0;
    int physicalAddressBits = 0;
    int virtualAddressBits = 0;
    bool invariantTsc = false;
    bool nx = false;
    bool vmx = false;
    bool svm = false;
    bool hypervisor = false;
    bool sse = false;
    bool sse2 = false;
    bool sse3 = false;
    bool ssse3 = false;
    bool sse41 = false;
    bool sse42 = false;
    bool avx = false;
    bool avx2 = false;
    bool fma = false;
    bool aes = false;
    bool sha = false;
    bool bmi1 = false;
    bool bmi2 = false;
    bool popcnt = false;
    bool rdrand = false;
    bool rdseed = false;
    bool f16c = false;
    bool avx512f = false;
    bool avx512dq = false;
    bool avx512cd = false;
    bool avx512bw = false;
    bool avx512vl = false;
    bool avx512vnni = false;
    std::string socket;
    std::string smbiosSerial;
    std::string smbiosPart;
    double smbiosVoltage = 0;
    uint32_t smbiosMaxMhz = 0;
    uint32_t smbiosCurrentMhz = 0;
    std::vector<CacheGroup> caches;
    std::vector<CorePin> cores;
    uint64_t l3Bytes = 0;
};

struct GpuOutput {
    std::string name;
    int width = 0;
    int height = 0;
    int refresh = 0;
    bool attached = false;
};

struct GpuInfo {
    std::string name;
    uint32_t vendorId = 0;
    uint32_t deviceId = 0;
    uint32_t subsysId = 0;
    uint32_t revision = 0;
    uint64_t dedicatedVram = 0;
    uint64_t dedicatedSystem = 0;
    uint64_t sharedSystem = 0;
    uint64_t localBudget = 0;
    uint64_t localUsage = 0;
    std::string vendorName;
    std::string featureLevel;
    std::string driverVersion;
    std::string driverDate;
    std::string hardwareScheduling;
    bool software = false;
    bool computeCapable = false;
    std::vector<GpuOutput> outputs;
};

struct MemoryModule {
    std::string locator;
    std::string bank;
    std::string manufacturer;
    std::string partNumber;
    std::string serial;
    std::string type;
    std::string formFactor;
    uint64_t sizeBytes = 0;
    uint32_t speedMts = 0;
    uint32_t configuredMts = 0;
    int rank = 0;
    double volts = 0;
    uint16_t dataWidth = 0;
};

struct MemoryInfo {
    uint64_t installedBytes = 0;
    uint64_t usableBytes = 0;
    uint64_t availableBytes = 0;
    uint32_t loadPercent = 0;
    uint64_t commitLimit = 0;
    uint64_t commitAvailable = 0;
    uint64_t commitPeak = 0;
    uint64_t pagefileApprox = 0;
    uint64_t systemCache = 0;
    uint64_t pageSize = 0;
    uint64_t largePageMin = 0;
    int slots = 0;
    uint64_t maxCapacityBytes = 0;
    std::string ecc;
    int channels = 0;
    bool channelsEstimated = true;
    std::string typeName;
    uint32_t configuredMts = 0;
    std::vector<MemoryModule> modules;
};

struct VolumeInfo {
    std::string root;
    std::string label;
    std::string filesystem;
    std::string kind;
    uint64_t total = 0;
    uint64_t free = 0;
    uint32_t diskNumber = 0xFFFFFFFFu;
    bool osVolume = false;
};

struct DiskInfo {
    uint32_t index = 0;
    std::string model;
    std::string serial;
    std::string firmware;
    std::string bus;
    std::string kind;
    uint64_t sizeBytes = 0;
    bool removable = false;
    bool ssd = false;
    bool seekPenalty = false;
    bool trim = false;
    bool commandQueueing = false;
    uint32_t logicalSector = 512;
    uint32_t physicalSector = 512;
    std::vector<VolumeInfo> volumes;
};

struct StorageInfo {
    std::vector<DiskInfo> disks;
    std::vector<VolumeInfo> otherVolumes;
    int systemDiskNumber = -1;
};

struct OsInfo {
    std::string productName;
    std::string displayVersion;
    std::string editionId;
    std::string buildLab;
    std::string architecture;
    uint32_t major = 0;
    uint32_t minor = 0;
    uint32_t build = 0;
    uint32_t ubr = 0;
    std::string computerName;
    std::string userName;
    std::string systemRoot;
    uint64_t uptimeSeconds = 0;
    std::string installDate;
    std::string firmware;
    std::string secureBoot;
    std::string vbs;
    std::string memoryIntegrity;
    bool hypervisor = false;
    std::string powerPlan;
    std::string dep;
    bool largePagePrivilege = false;
    uint32_t processes = 0;
    uint32_t threads = 0;
    uint32_t handles = 0;
    uint64_t pagedPool = 0;
    uint64_t nonpagedPool = 0;
    std::string biosVendor;
    std::string biosVersion;
    std::string biosDate;
    std::string systemManufacturer;
    std::string systemProduct;
    std::string systemFamily;
    std::string systemUuid;
    std::string boardManufacturer;
    std::string boardProduct;
    std::string boardVersion;
};

struct SystemSnapshot {
    CpuInfo cpu;
    std::vector<GpuInfo> gpus;
    MemoryInfo memory;
    StorageInfo storage;
    OsInfo os;
    std::vector<std::string> warnings;
};

struct CpuBenchResult {
    bool ran = false;
    double intSingle = 0;
    double fp64 = 0;
    double intMulti = 0;
    double simd = 0;
    std::string simdIsa;
    int multiCores = 0;
    double scaling = 0;
    std::string note;
};

struct MemoryBenchResult {
    bool ran = false;
    double readBytes = 0;
    double writeBytes = 0;
    double copyBytes = 0;
    double latencyNs = 0;
    uint64_t bufferBytes = 0;
    uint64_t latencyWorkingSet = 0;
    int threads = 0;
    bool largePages = false;
    bool singleNode = false;
    std::string note;
};

struct GpuBenchResult {
    bool ran = false;
    std::string adapter;
    double flops = 0;
    double copyBytes = 0;
    std::string note;
};

struct StorageBenchResult {
    bool ran = false;
    bool scored = false;
    std::string target;
    std::string path;
    bool unbuffered = false;
    double seqRead = 0;
    double seqWrite = 0;
    double randReadIops = 0;
    double randWriteIops = 0;
    double randReadUs = 0;
    double randWriteUs = 0;
    int queueDepth = 0;
    std::string note;
};

struct ScoreBreakdown {
    double cpu = 0;
    double gpu = 0;
    double memory = 0;
    double storage = 0;
    double platform = 0;
    double cpuWeight = 0.30;
    double gpuWeight = 0.25;
    double memoryWeight = 0.15;
    double storageWeight = 0.20;
    double platformWeight = 0.10;
    double total = 0;
    std::string tier;
    bool gpuDropped = false;
    bool storageDropped = false;
    std::string note;

    double cpuSingle = 0;
    double cpuFp = 0;
    double cpuMulti = 0;
    double cpuSimd = 0;
    double gpuCompute = 0;
    double gpuBandwidth = 0;
    double memBandwidth = 0;
    double memLatency = 0;
    double stoSeqRead = 0;
    double stoSeqWrite = 0;
    double stoRandRead = 0;
    double stoRandWrite = 0;
    double platChannel = 0;
    double platType = 0;
    double platSpeed = 0;
    double platBoot = 0;
    double platFirmware = 0;
};

struct BenchResult {
    CpuBenchResult cpu;
    MemoryBenchResult memory;
    GpuBenchResult gpu;
    StorageBenchResult storage;
    ScoreBreakdown score;
};

}  // namespace fb
