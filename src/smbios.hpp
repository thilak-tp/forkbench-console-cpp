#pragma once

#include "types.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace fb {

struct SmbiosInfo {
    bool present = false;
    int major = 0;
    int minor = 0;
    std::vector<MemoryModule> modules;
    int arraySlots = 0;
    uint64_t maxCapacityBytes = 0;
    std::string ecc;
    std::string socket;
    uint32_t cpuMaxMhz = 0;
    uint32_t cpuCurrentMhz = 0;
    std::string cpuSerial;
    std::string cpuPart;
    std::string cpuManufacturer;
    std::string cpuVersion;
    double cpuVoltage = 0;
    std::string biosVendor;
    std::string biosVersion;
    std::string biosDate;
    std::string systemManufacturer;
    std::string systemProduct;
    std::string systemVersion;
    std::string systemSerial;
    std::string systemFamily;
    std::string systemSku;
    std::string systemUuid;
    std::string boardManufacturer;
    std::string boardProduct;
    std::string boardVersion;
    std::string boardSerial;
};

SmbiosInfo parseSmbiosTables(const uint8_t* data, uint32_t length);
SmbiosInfo readSmbios(std::vector<std::string>& warnings);

}  // namespace fb
