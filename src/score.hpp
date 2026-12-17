#pragma once

#include "types.hpp"

namespace fb {

// A subscore of 1000 matches the mainstream reference in CONTEXT.md.
// Change these only together with that file.

constexpr double kWeightCpu = 0.30;
constexpr double kWeightGpu = 0.25;
constexpr double kWeightMemory = 0.15;
constexpr double kWeightStorage = 0.20;
constexpr double kWeightPlatform = 0.10;

constexpr double kRefIntSingle = 0.50e9;
constexpr double kRefFp64 = 12.0e9;
constexpr double kRefIntMulti = 4.0e9;
constexpr double kRefSimd = 500.0e9;

constexpr double kRefGpuFlops = 8.0e12;
constexpr double kRefGpuCopy = 350.0e9;

constexpr double kRefMemCopy = 40.0e9;
constexpr double kRefMemRead = 48.0e9;
constexpr double kRefMemLatencyNs = 80.0;

constexpr double kRefSeqRead = 3500.0e6;
constexpr double kRefSeqWrite = 3000.0e6;
constexpr double kRefRandRead = 400000.0;
constexpr double kRefRandWrite = 300000.0;

struct ScorePolicy {
    bool dropGpu = false;
    bool dropStorage = false;
};

ScoreBreakdown scoreSystem(const SystemSnapshot& system, const BenchResult& bench, const ScorePolicy& policy);

}  // namespace fb
