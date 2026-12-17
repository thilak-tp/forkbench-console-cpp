#include "collect.hpp"

namespace fb {

SystemSnapshot collectSystem() {
    SystemSnapshot system;
    const SmbiosInfo smbios = readSmbios(system.warnings);
    system.cpu = collectCpu(smbios, system.warnings);
    system.gpus = collectGpus(system.warnings);
    system.memory = collectMemory(smbios, system.warnings);
    system.storage = collectStorage(system.warnings);
    system.os = collectOs(smbios, system.warnings);
    system.os.hypervisor = system.cpu.hypervisor;
    return system;
}

}  // namespace fb
