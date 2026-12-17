#pragma once

#include "smbios.hpp"
#include "types.hpp"

namespace fb {

SystemSnapshot collectSystem();

CpuInfo collectCpu(const SmbiosInfo& smbios, std::vector<std::string>& warnings);
std::vector<GpuInfo> collectGpus(std::vector<std::string>& warnings);
MemoryInfo collectMemory(const SmbiosInfo& smbios, std::vector<std::string>& warnings);
StorageInfo collectStorage(std::vector<std::string>& warnings);
OsInfo collectOs(const SmbiosInfo& smbios, std::vector<std::string>& warnings);

int primaryGpuIndex(const std::vector<GpuInfo>& gpus);

}  // namespace fb
