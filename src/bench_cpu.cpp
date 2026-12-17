#include "bench.hpp"

#include "cancel.hpp"
#include "console.hpp"
#include "simd.hpp"
#include "winutil.hpp"

#include <atomic>
#include <string>
#include <thread>
#include <vector>

namespace fb {
namespace {

std::atomic<uint64_t> gConsume{0};

#if defined(__GNUC__)
__attribute__((noinline))
#endif
uint64_t integerMix(uint64_t iters, uint64_t seed) {
    uint64_t x = seed | 1ull;
    uint64_t acc = 0;
    for (uint64_t i = 0; i < iters; ++i) {
        x += 0x9E3779B97F4A7C15ull;
        x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
        x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
        acc += x;
    }
    return acc;
}

#if defined(__GNUC__)
__attribute__((noinline))
#endif
double fp64Kernel(uint64_t iters) {
    double a0 = 1.0000001;
    double a1 = 1.0000002;
    double a2 = 0.9999998;
    double a3 = 1.0000003;
    double a4 = 1.0000004;
    double a5 = 0.9999996;
    double a6 = 1.0000005;
    double a7 = 0.9999995;
    const double b = 1.000000000000123;
    const double c = 0.999999999999321;
    for (uint64_t i = 0; i < iters; ++i) {
        a0 = a0 * b + c;
        a1 = a1 * b + c;
        a2 = a2 * b + c;
        a3 = a3 * b + c;
        a4 = a4 * b + c;
        a5 = a5 * b + c;
        a6 = a6 * b + c;
        a7 = a7 * b + c;
    }
    return a0 + a1 + a2 + a3 + a4 + a5 + a6 + a7;
}

void consume(uint64_t value) { gConsume.fetch_xor(value, std::memory_order_relaxed); }
void consume(double value) { consume(static_cast<uint64_t>(value * 1e6)); }

uint64_t calibrateInt(double targetSeconds) {
    uint64_t iters = 20000;
    const long long freq = qpcFreq();
    for (int attempt = 0; attempt < 8 && !gCancel.load(std::memory_order_relaxed); ++attempt) {
        const long long start = qpcNow();
        consume(integerMix(iters, 0xA5A5A5A5ull));
        const double seconds = qpcElapsed(start, freq);
        if (seconds >= 0.03) return std::max<uint64_t>(1000, static_cast<uint64_t>(iters * (targetSeconds / seconds)));
        const double grown = seconds > 0 ? iters * (0.05 / seconds) : iters * 4.0;
        iters = std::max<uint64_t>(iters * 2, static_cast<uint64_t>(grown));
    }
    return iters;
}

uint64_t calibrateFp(double targetSeconds) {
    uint64_t iters = 20000;
    const long long freq = qpcFreq();
    for (int attempt = 0; attempt < 8 && !gCancel.load(std::memory_order_relaxed); ++attempt) {
        const long long start = qpcNow();
        consume(fp64Kernel(iters));
        const double seconds = qpcElapsed(start, freq);
        if (seconds >= 0.03) return std::max<uint64_t>(1000, static_cast<uint64_t>(iters * (targetSeconds / seconds)));
        const double grown = seconds > 0 ? iters * (0.05 / seconds) : iters * 4.0;
        iters = std::max<uint64_t>(iters * 2, static_cast<uint64_t>(grown));
    }
    return iters;
}

uint64_t calibrateSimd(bool avx2, double targetSeconds) {
    uint64_t iters = 20000;
    const long long freq = qpcFreq();
    for (int attempt = 0; attempt < 8 && !gCancel.load(std::memory_order_relaxed); ++attempt) {
        const long long start = qpcNow();
        consume(avx2 ? simdAvx2Fp32(iters) : simdSse2Fp32(iters));
        const double seconds = qpcElapsed(start, freq);
        if (seconds >= 0.03) return std::max<uint64_t>(1000, static_cast<uint64_t>(iters * (targetSeconds / seconds)));
        const double grown = seconds > 0 ? iters * (0.05 / seconds) : iters * 4.0;
        iters = std::max<uint64_t>(iters * 2, static_cast<uint64_t>(grown));
    }
    return iters;
}

const CorePin* fastestCore(const CpuInfo& cpu) {
    const CorePin* best = nullptr;
    for (const CorePin& pin : cpu.cores) {
        if (!best || pin.efficiency > best->efficiency) best = &pin;
    }
    return best;
}

struct JoinThreads {
    std::vector<std::thread>& threads;
    ~JoinThreads() {
        for (std::thread& thread : threads) {
            if (thread.joinable()) thread.join();
        }
    }
};

}  // namespace

void runCpuBench(const SystemSnapshot& system, const RunOptions& opt, CpuBenchResult& out) {
    if (gCancel.load(std::memory_order_relaxed)) return;
    const CpuInfo& cpu = system.cpu;
    GROUP_AFFINITY previous{};
    bool pinned = false;
    if (const CorePin* pin = fastestCore(cpu)) {
        GROUP_AFFINITY affinity{};
        affinity.Mask = static_cast<KAFFINITY>(pin->mask);
        affinity.Group = pin->group;
        pinned = SetThreadGroupAffinity(GetCurrentThread(), &affinity, &previous) == TRUE;
    }
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);

    consoleStatus("Testing one core, whole-number math");
    const uint64_t intIters = calibrateInt(opt.cpuSeconds);
    if (!gCancel.load(std::memory_order_relaxed)) {
        const long long freq = qpcFreq();
        const long long start = qpcNow();
        consume(integerMix(intIters, 0xC0FFEEULL));
        const double seconds = qpcElapsed(start, freq);
        if (seconds > 0) out.intSingle = static_cast<double>(intIters) / seconds;
    }

    consoleStatus("Testing one core, decimal math");
    const uint64_t fpIters = calibrateFp(opt.cpuSeconds);
    if (!gCancel.load(std::memory_order_relaxed)) {
        const long long freq = qpcFreq();
        const long long start = qpcNow();
        consume(fp64Kernel(fpIters));
        const double seconds = qpcElapsed(start, freq);
        if (seconds > 0) out.fp64 = static_cast<double>(fpIters) * kFp64FlopsPerIter / seconds;
    }

    const bool avx2 = cpu.avx2 && cpu.fma;
    out.simdIsa = avx2 ? "AVX2 FMA" : "SSE2";
    const int flopsPerIter = avx2 ? kAvx2FlopsPerIter : kSse2FlopsPerIter;
    const int workers = cpu.cores.empty() ? static_cast<int>(std::thread::hardware_concurrency())
                                           : static_cast<int>(cpu.cores.size());
    out.multiCores = std::max(workers, 1);

    consoleStatus("Testing all " + std::to_string(out.multiCores) + (out.multiCores == 1 ? " core" : " cores") +
                  ", whole-number math");
    if (!gCancel.load(std::memory_order_relaxed) && out.multiCores > 0) {
        const uint64_t iters = std::max<uint64_t>(intIters, 1000);
        std::atomic<int> go{0};
        std::vector<uint64_t> sinks(static_cast<size_t>(out.multiCores));
        std::vector<std::thread> threads;
        threads.reserve(static_cast<size_t>(out.multiCores));
        for (int i = 0; i < out.multiCores; ++i) {
            threads.emplace_back([&, i] {
                if (i < static_cast<int>(cpu.cores.size())) pinCurrentThread(cpu.cores[static_cast<size_t>(i)]);
                SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
                while (go.load(std::memory_order_acquire) == 0) YieldProcessor();
                sinks[static_cast<size_t>(i)] = integerMix(iters, 0x1000ull + static_cast<uint64_t>(i));
            });
        }
        JoinThreads guard{threads};
        const long long freq = qpcFreq();
        const long long start = qpcNow();
        go.store(1, std::memory_order_release);
        for (std::thread& thread : threads) thread.join();
        const double seconds = qpcElapsed(start, freq);
        uint64_t mix = 0;
        for (uint64_t sink : sinks) mix ^= sink;
        consume(mix);
        if (seconds > 0) out.intMulti = static_cast<double>(iters) * out.multiCores / seconds;
    }

    consoleStatus("Testing all " + std::to_string(out.multiCores) + (out.multiCores == 1 ? " core" : " cores") +
                  ", vector math");
    if (!gCancel.load(std::memory_order_relaxed) && out.multiCores > 0) {
        const uint64_t iters = calibrateSimd(avx2, opt.cpuSeconds);
        std::atomic<int> go{0};
        std::vector<double> sinks(static_cast<size_t>(out.multiCores));
        std::vector<std::thread> threads;
        for (int i = 0; i < out.multiCores; ++i) {
            threads.emplace_back([&, i] {
                if (i < static_cast<int>(cpu.cores.size())) pinCurrentThread(cpu.cores[static_cast<size_t>(i)]);
                SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
                while (go.load(std::memory_order_acquire) == 0) YieldProcessor();
                sinks[static_cast<size_t>(i)] = avx2 ? simdAvx2Fp32(iters) : simdSse2Fp32(iters);
            });
        }
        JoinThreads guard{threads};
        const long long freq = qpcFreq();
        const long long start = qpcNow();
        go.store(1, std::memory_order_release);
        for (std::thread& thread : threads) thread.join();
        const double seconds = qpcElapsed(start, freq);
        double mix = 0;
        for (double sink : sinks) mix += sink;
        consume(mix);
        if (seconds > 0) out.simd = static_cast<double>(iters) * out.multiCores * flopsPerIter / seconds;
    }

    if (out.intSingle > 0 && out.multiCores > 0) {
        out.scaling = (out.intMulti / out.multiCores) / out.intSingle;
    }
    out.ran = out.intSingle > 0 && !gCancel.load(std::memory_order_relaxed);
    out.note = "All-core tests use one worker on each physical core.";
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
    if (pinned) SetThreadGroupAffinity(GetCurrentThread(), &previous, nullptr);
}

}  // namespace fb
