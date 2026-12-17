#pragma once

#include <cstdint>

namespace fb {

struct RunOptions {
    bool specsOnly = false;
    bool quick = false;
    bool yes = false;
    bool noGpu = false;
    bool noDisk = false;
    bool selfTest = false;
    bool help = false;
    bool version = false;
    bool invalid = false;

    double cpuSeconds = 1.0;
    double memSeconds = 0.80;
    double gpuSeconds = 1.10;
    double diskSeconds = 1.50;
    uint64_t diskFileBytes = 512ull << 20;
    uint64_t diskByteCap = 8ull << 30;

    void applyQuick() {
        quick = true;
        cpuSeconds = 0.45;
        memSeconds = 0.35;
        gpuSeconds = 0.55;
        diskSeconds = 0.70;
        diskFileBytes = 128ull << 20;
        diskByteCap = 1ull << 30;
    }
};

}  // namespace fb
