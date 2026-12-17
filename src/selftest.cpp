#include "selftest.hpp"

#include "collect.hpp"
#include "score.hpp"
#include "smbios.hpp"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

namespace fb {
namespace {

int gFailed = 0;

void expect(bool condition, const std::string& message) {
    if (condition) return;
    std::cout << "FAIL  " << message << "\n";
    ++gFailed;
}

void addStruct(std::vector<uint8_t>& table, const std::vector<uint8_t>& formatted, const std::vector<std::string>& strings) {
    table.insert(table.end(), formatted.begin(), formatted.end());
    for (const std::string& text : strings) {
        table.insert(table.end(), text.begin(), text.end());
        table.push_back(0);
    }
    if (strings.empty()) table.push_back(0);
    table.push_back(0);
}

void put16(std::vector<uint8_t>& bytes, size_t offset, uint16_t value) {
    bytes[offset] = static_cast<uint8_t>(value & 0xFF);
    bytes[offset + 1] = static_cast<uint8_t>((value >> 8) & 0xFF);
}

std::vector<uint8_t> memoryStruct(const char* locator, uint8_t locatorIndex) {
    std::vector<uint8_t> bytes(0x28, 0);
    bytes[0] = 17;
    bytes[1] = 0x28;
    put16(bytes, 0x0A, 64);
    put16(bytes, 0x0C, 16384);
    bytes[0x0E] = 0x09;
    bytes[0x10] = locatorIndex;
    bytes[0x11] = 2;
    bytes[0x12] = 0x1A;
    put16(bytes, 0x15, 3200);
    bytes[0x17] = 3;
    bytes[0x1A] = 4;
    bytes[0x1B] = 1;
    put16(bytes, 0x20, 3200);
    put16(bytes, 0x26, 1350);
    (void)locator;
    return bytes;
}

void testSmbios() {
    std::vector<uint8_t> table;
    std::vector<uint8_t> array(0x17, 0);
    array[0] = 16;
    array[1] = 0x17;
    array[0x06] = 0x03;
    array[0x07] = 0x00;
    array[0x08] = 0x00;
    array[0x09] = 0x00;
    array[0x0A] = 0x08;
    put16(array, 0x0D, 4);
    addStruct(table, array, {});

    const std::vector<std::string> strings = {"BANK 0", "To Be Filled By O.E.M.", "M378A2K43DB1-CWE"};
    auto first = memoryStruct("DIMM_A1", 5);
    // String indexes inside the struct: locator 5 is not in `strings` below.
    // Rebuild with explicit indexes: 1 locator, 2 bank, 3 manufacturer, 4 part.
    first[0x10] = 1;
    first[0x11] = 2;
    first[0x17] = 3;
    first[0x1A] = 4;
    addStruct(table, first, {"DIMM_A1", "BANK 0", "To Be Filled By O.E.M.", "M378A2K43DB1-CWE"});

    auto second = memoryStruct("DIMM_B1", 1);
    second[0x10] = 1;
    second[0x11] = 2;
    second[0x17] = 3;
    second[0x1A] = 4;
    addStruct(table, second, {"DIMM_B1", "BANK 1", "Samsung", "M378A2K43DB1-CWE"});

    const SmbiosInfo info = parseSmbiosTables(table.data(), static_cast<uint32_t>(table.size()));
    expect(info.modules.size() == 2, "expected two memory modules");
    expect(info.arraySlots == 4, "expected four slots");
    expect(info.ecc == "None", "expected no ECC");
    expect(info.maxCapacityBytes == 128ull * 1024ull * 1024ull * 1024ull, "expected 128 GB maximum");
    if (info.modules.size() == 2) {
        expect(info.modules[0].sizeBytes == 16ull * 1024ull * 1024ull * 1024ull, "expected a 16 GB module");
        expect(info.modules[0].type == "DDR4", "expected DDR4");
        expect(info.modules[0].configuredMts == 3200, "expected 3200 MT/s");
        expect(std::abs(info.modules[0].volts - 1.35) < 0.001, "expected 1.35 V");
        expect(info.modules[0].manufacturer.empty(), "placeholder manufacturer should be hidden");
        expect(info.modules[0].locator == "DIMM_A1", "expected DIMM_A1");
        expect(info.modules[1].manufacturer == "Samsung", "expected Samsung");
    }

    std::vector<std::string> warnings;
    const MemoryInfo memory = collectMemory(info, warnings);
    expect(memory.channels == 2, "channel letters A and B should make two channels");
    expect(!memory.channelsEstimated, "channel count should be detected, not estimated");
    expect(memory.typeName == "DDR4", "aggregate type should be DDR4");
    expect(memory.configuredMts == 3200, "configured speed should be 3200");
}

void testControllerChannels() {
    auto module = [](const char* locator) {
        MemoryModule item;
        item.locator = locator;
        item.type = "DDR4";
        item.sizeBytes = 16ull << 30;
        item.configuredMts = 3200;
        return item;
    };
    {
        SmbiosInfo info;
        info.modules = {module("Controller0-ChannelA-DIMM0"), module("Controller1-ChannelA-DIMM0")};
        info.arraySlots = 2;
        std::vector<std::string> warnings;
        const MemoryInfo memory = collectMemory(info, warnings);
        expect(memory.channels == 2, "two controllers that both say Channel A are two channels");
        expect(!memory.channelsEstimated, "controller indexes should be detected, not estimated");
    }
    {
        SmbiosInfo info;
        info.modules = {module("Controller0-ChannelA-DIMM0"), module("Controller0-ChannelA-DIMM1")};
        info.arraySlots = 2;
        std::vector<std::string> warnings;
        const MemoryInfo memory = collectMemory(info, warnings);
        expect(memory.channels == 1, "two DIMMs on one controller channel are one channel");
        expect(!memory.channelsEstimated, "a repeated channel letter should be detected");
    }
}

void testScore() {
    SystemSnapshot system;
    system.memory.channels = 2;
    system.memory.channelsEstimated = false;
    system.memory.typeName = "DDR4";
    system.memory.configuredMts = 3200;
    system.memory.modules.resize(2);
    DiskInfo disk;
    disk.index = 0;
    disk.bus = "NVMe";
    disk.ssd = true;
    disk.kind = "NVMe SSD";
    system.storage.disks.push_back(disk);
    system.storage.systemDiskNumber = 0;
    system.os.firmware = "UEFI";

    BenchResult bench;
    bench.cpu.ran = true;
    bench.cpu.intSingle = kRefIntSingle;
    bench.cpu.fp64 = kRefFp64;
    bench.cpu.intMulti = kRefIntMulti;
    bench.cpu.simd = kRefSimd;
    bench.memory.ran = true;
    bench.memory.copyBytes = kRefMemCopy;
    bench.memory.readBytes = kRefMemRead;
    bench.memory.latencyNs = kRefMemLatencyNs;
    bench.gpu.ran = true;
    bench.gpu.flops = kRefGpuFlops;
    bench.gpu.copyBytes = kRefGpuCopy;
    bench.storage.ran = true;
    bench.storage.scored = true;
    bench.storage.seqRead = kRefSeqRead;
    bench.storage.seqWrite = kRefSeqWrite;
    bench.storage.randReadIops = kRefRandRead;
    bench.storage.randWriteIops = kRefRandWrite;

    const ScoreBreakdown score = scoreSystem(system, bench, {});
    auto near = [](double value) { return std::abs(value - 1000.0) < 0.6; };
    expect(near(score.cpu), "CPU reference should score 1000, got " + std::to_string(score.cpu));
    expect(near(score.gpu), "GPU reference should score 1000, got " + std::to_string(score.gpu));
    expect(near(score.memory), "memory reference should score 1000, got " + std::to_string(score.memory));
    expect(near(score.storage), "storage reference should score 1000, got " + std::to_string(score.storage));
    expect(near(score.platform), "platform reference should score 1000, got " + std::to_string(score.platform));
    expect(near(score.total), "total reference should score 1000, got " + std::to_string(score.total));
    expect(score.tier == "Mainstream", "1000 should be Mainstream, got " + score.tier);

    ScorePolicy policy;
    policy.dropGpu = true;
    const ScoreBreakdown dropped = scoreSystem(system, bench, policy);
    expect(dropped.gpuWeight == 0, "skipped GPU weight should be zero");
    const double sum = dropped.cpuWeight + dropped.gpuWeight + dropped.memoryWeight + dropped.storageWeight + dropped.platformWeight;
    expect(std::abs(sum - 1.0) < 0.0001, "weights should sum to 1 after a skipped GPU");
    expect(near(dropped.total), "skipping a reference-scoring GPU should leave the total at 1000");
}

}  // namespace

int runSelfTests() {
    testSmbios();
    testControllerChannels();
    testScore();
    if (gFailed == 0) {
        std::cout << "Self-test passed.\n";
        return 0;
    }
    std::cout << gFailed << " self-test check" << (gFailed == 1 ? "" : "s") << " failed.\n";
    return 1;
}

}  // namespace fb
