#pragma once

#include "options.hpp"
#include "types.hpp"

namespace fb {

void printBanner();
void printHelp();
void printBenchIntro();
void printSpecs(const SystemSnapshot& system);
void printCpuResult(const CpuBenchResult& cpu);
void printMemoryResult(const MemoryBenchResult& memory, const MemoryInfo& info);
void printGpuResult(const GpuBenchResult& gpu);
void printStorageResult(const StorageBenchResult& storage);
void printScore(const BenchResult& bench);

}  // namespace fb
