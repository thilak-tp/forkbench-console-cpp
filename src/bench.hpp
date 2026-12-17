#pragma once

#include "options.hpp"
#include "types.hpp"

namespace fb {

void runCpuBench(const SystemSnapshot& system, const RunOptions& opt, CpuBenchResult& out);
void runMemoryBench(const SystemSnapshot& system, const RunOptions& opt, MemoryBenchResult& out);
void runGpuBench(const SystemSnapshot& system, const RunOptions& opt, GpuBenchResult& out);
void runStorageBench(const SystemSnapshot& system, const RunOptions& opt, StorageBenchResult& out);

}  // namespace fb
