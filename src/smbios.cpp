#include "smbios.hpp"

#include "format.hpp"
#include "winutil.hpp"

#include <cstdio>
#include <cstring>

namespace fb {
namespace {

uint16_t read16(const uint8_t* p) {
    uint16_t v = 0;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

uint32_t read32(const uint8_t* p) {
    uint32_t v = 0;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

uint64_t read64(const uint8_t* p) {
    uint64_t v = 0;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

std::string smbString(const uint8_t* strings, const uint8_t* end, uint8_t index) {
    if (index == 0 || strings >= end) return {};
    const uint8_t* s = strings;
    uint8_t current = 1;
    while (s < end && current < index) {
        while (s < end && *s) ++s;
        if (s >= end) return {};
        ++s;
        if (s < end && *s == 0) return {};
        ++current;
    }
    if (s >= end || current != index) return {};
    const uint8_t* e = s;
    while (e < end && *e) ++e;
    return cleanText(std::string(reinterpret_cast<const char*>(s), reinterpret_cast<const char*>(e)));
}

std::string memoryTypeName(uint8_t type) {
    switch (type) {
        case 0x12: return "DDR";
        case 0x13: return "DDR2";
        case 0x18: return "DDR3";
        case 0x1A: return "DDR4";
        case 0x1B: return "LPDDR";
        case 0x1C: return "LPDDR2";
        case 0x1D: return "LPDDR3";
        case 0x1E: return "LPDDR4";
        case 0x1F: return "Logical non-volatile";
        case 0x20: return "HBM";
        case 0x21: return "HBM2";
        case 0x22: return "DDR5";
        case 0x23: return "LPDDR5";
        case 0x24: return "HBM3";
        case 0x0F: return "SDRAM";
        default: return "Type " + std::to_string(type);
    }
}

std::string formFactorName(uint8_t form) {
    switch (form) {
        case 0x09: return "DIMM";
        case 0x0D: return "SODIMM";
        case 0x0F: return "FB-DIMM";
        case 0x08: return "Proprietary card";
        case 0x01: return "Other";
        default: return "Form " + std::to_string(form);
    }
}

std::string eccName(uint8_t code) {
    switch (code) {
        case 0x03: return "None";
        case 0x04: return "Parity";
        case 0x05: return "Single-bit ECC";
        case 0x06: return "Multi-bit ECC";
        case 0x07: return "CRC";
        default: return "Unknown";
    }
}

std::string formatUuid(const uint8_t* p) {
    bool all0 = true;
    bool allF = true;
    for (int i = 0; i < 16; ++i) {
        if (p[i] != 0) all0 = false;
        if (p[i] != 0xFF) allF = false;
    }
    if (all0 || allF) return {};
    char buf[40];
    // SMBIOS stores the first three fields little-endian.
    std::snprintf(buf, sizeof(buf),
                  "%02X%02X%02X%02X-%02X%02X-%02X%02X-%02X%02X-%02X%02X%02X%02X%02X%02X",
                  p[3], p[2], p[1], p[0], p[5], p[4], p[7], p[6],
                  p[8], p[9], p[10], p[11], p[12], p[13], p[14], p[15]);
    return buf;
}

uint64_t moduleBytes(const uint8_t* f, uint8_t len) {
    if (len < 0x0E) return 0;
    const uint16_t size = read16(f + 0x0C);
    if (size == 0 || size == 0xFFFF) return 0;
    if (size == 0x7FFF && len >= 0x20) {
        const uint32_t extMb = read32(f + 0x1C);
        if (extMb == 0 || extMb == 0xFFFFFFFF) return 0;
        return static_cast<uint64_t>(extMb) * 1024ull * 1024ull;
    }
    if (size & 0x8000) return static_cast<uint64_t>(size & 0x7FFF) * 1024ull;
    return static_cast<uint64_t>(size) * 1024ull * 1024ull;
}

void takeFirst(std::string& dest, const std::string& value) {
    if (dest.empty() && meaningful(value)) dest = value;
}

void parseStructure(SmbiosInfo& info, const uint8_t* f, uint8_t len, const uint8_t* strings, const uint8_t* end) {
    const uint8_t type = f[0];
    if (type == 0 && len > 0x08) {
        takeFirst(info.biosVendor, smbString(strings, end, f[0x04]));
        takeFirst(info.biosVersion, smbString(strings, end, f[0x05]));
        takeFirst(info.biosDate, smbString(strings, end, f[0x08]));
    } else if (type == 1 && len >= 0x08) {
        if (len > 0x04) takeFirst(info.systemManufacturer, smbString(strings, end, f[0x04]));
        if (len > 0x05) takeFirst(info.systemProduct, smbString(strings, end, f[0x05]));
        if (len > 0x06) takeFirst(info.systemVersion, smbString(strings, end, f[0x06]));
        if (len > 0x07) takeFirst(info.systemSerial, smbString(strings, end, f[0x07]));
        if (len >= 0x18 && info.systemUuid.empty()) info.systemUuid = formatUuid(f + 0x08);
        if (len > 0x19) takeFirst(info.systemSku, smbString(strings, end, f[0x19]));
        if (len > 0x1A) takeFirst(info.systemFamily, smbString(strings, end, f[0x1A]));
    } else if (type == 2 && len >= 0x08) {
        takeFirst(info.boardManufacturer, smbString(strings, end, f[0x04]));
        takeFirst(info.boardProduct, smbString(strings, end, f[0x05]));
        takeFirst(info.boardVersion, smbString(strings, end, f[0x06]));
        if (len >= 0x08) takeFirst(info.boardSerial, smbString(strings, end, f[0x07]));
    } else if (type == 4 && len >= 0x18) {
        if (len > 0x04) takeFirst(info.socket, smbString(strings, end, f[0x04]));
        if (len > 0x07) takeFirst(info.cpuManufacturer, smbString(strings, end, f[0x07]));
        if (len > 0x10) takeFirst(info.cpuVersion, smbString(strings, end, f[0x10]));
        if (len > 0x11 && info.cpuVoltage == 0 && (f[0x11] & 0x80)) {
            info.cpuVoltage = static_cast<double>(f[0x11] & 0x7F) / 10.0;
        }
        if (info.cpuMaxMhz == 0) info.cpuMaxMhz = read16(f + 0x14);
        if (info.cpuCurrentMhz == 0) info.cpuCurrentMhz = read16(f + 0x16);
        if (len > 0x22) {
            takeFirst(info.cpuSerial, smbString(strings, end, f[0x20]));
            takeFirst(info.cpuPart, smbString(strings, end, f[0x22]));
        }
    } else if (type == 16 && len >= 0x0F) {
        if (info.ecc.empty()) info.ecc = eccName(f[0x06]);
        const uint32_t capKb = read32(f + 0x07);
        if (info.maxCapacityBytes == 0) {
            if (capKb == 0x80000000 && len >= 0x17) info.maxCapacityBytes = read64(f + 0x0F);
            else if (capKb != 0 && capKb != 0xFFFFFFFF) info.maxCapacityBytes = static_cast<uint64_t>(capKb) * 1024ull;
        }
        info.arraySlots += read16(f + 0x0D);
    } else if (type == 17 && len >= 0x15) {
        MemoryModule module;
        module.sizeBytes = moduleBytes(f, len);
        if (module.sizeBytes == 0) return;
        if (len >= 0x0C) module.dataWidth = read16(f + 0x0A);
        if (len > 0x0E) module.formFactor = formFactorName(f[0x0E]);
        if (len > 0x10) module.locator = smbString(strings, end, f[0x10]);
        if (len > 0x11) module.bank = smbString(strings, end, f[0x11]);
        if (len > 0x12) module.type = memoryTypeName(f[0x12]);
        if (len >= 0x17) module.speedMts = read16(f + 0x15);
        if (len > 0x17) module.manufacturer = smbString(strings, end, f[0x17]);
        if (len > 0x18) module.serial = smbString(strings, end, f[0x18]);
        if (len > 0x1A) module.partNumber = smbString(strings, end, f[0x1A]);
        if (len > 0x1B) module.rank = f[0x1B] & 0x0F;
        if (module.speedMts == 0xFFFF && len >= 0x58) module.speedMts = read32(f + 0x54) & 0x7FFFFFFFu;
        if (len >= 0x22) module.configuredMts = read16(f + 0x20);
        if (module.configuredMts == 0xFFFF && len >= 0x5C) module.configuredMts = read32(f + 0x58) & 0x7FFFFFFFu;
        if (len >= 0x28) {
            const uint16_t mv = read16(f + 0x26);
            if (mv != 0 && mv != 0xFFFF) module.volts = static_cast<double>(mv) / 1000.0;
        }
        if (!meaningful(module.manufacturer)) module.manufacturer.clear();
        if (!meaningful(module.serial)) module.serial.clear();
        if (!meaningful(module.partNumber)) module.partNumber.clear();
        info.modules.push_back(std::move(module));
    }
}

}  // namespace

SmbiosInfo parseSmbiosTables(const uint8_t* data, uint32_t length) {
    SmbiosInfo info;
    if (!data || length < 8) return info;
    info.present = true;
    const uint8_t* p = data;
    const uint8_t* end = data + length;
    while (p + 4 <= end) {
        const uint8_t type = p[0];
        const uint8_t len = p[1];
        if (len < 4 || p + len > end) break;
        const uint8_t* strings = p + len;
        const uint8_t* cursor = strings;
        while (cursor + 1 < end && !(cursor[0] == 0 && cursor[1] == 0)) ++cursor;
        if (cursor + 1 >= end) break;
        parseStructure(info, p, len, strings, cursor);
        p = cursor + 2;
        if (type == 127) break;
    }
    return info;
}

SmbiosInfo readSmbios(std::vector<std::string>& warnings) {
    const DWORD provider = 0x52534D42;  // 'RSMB'
    const DWORD bytes = GetSystemFirmwareTable(provider, 0, nullptr, 0);
    if (bytes < 8) {
        warnings.push_back("SMBIOS firmware table was not available.");
        return {};
    }
    std::vector<uint8_t> buffer(bytes);
    if (GetSystemFirmwareTable(provider, 0, buffer.data(), bytes) != bytes || buffer.size() < 8) {
        warnings.push_back("SMBIOS firmware table could not be read.");
        return {};
    }
    const uint8_t major = buffer[1];
    const uint8_t minor = buffer[2];
    const uint32_t tableLength = read32(buffer.data() + 4);
    if (8ull + tableLength > buffer.size()) {
        warnings.push_back("SMBIOS firmware table was truncated.");
        return {};
    }
    SmbiosInfo info = parseSmbiosTables(buffer.data() + 8, tableLength);
    info.major = major;
    info.minor = minor;
    info.present = true;
    return info;
}

}  // namespace fb
