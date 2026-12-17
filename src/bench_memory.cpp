#include "bench.hpp"

#include "cancel.hpp"
#include "console.hpp"
#include "simd.hpp"
#include "winutil.hpp"

#include <atomic>
#include <numeric>
#include <thread>
#include <vector>

namespace fb {
namespace {

struct Alloc {
    void* p = nullptr;
    bool large = false;
    Alloc(size_t bytes, bool tryLarge) {
        if (bytes == 0) return;
        if (tryLarge) {
            p = VirtualAlloc(nullptr, bytes, MEM_COMMIT | MEM_RESERVE | MEM_LARGE_PAGES, PAGE_READWRITE);
            large = p != nullptr;
        }
        if (!p) p = VirtualAlloc(nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    }
    ~Alloc() {
        if (p) VirtualFree(p, 0, MEM_RELEASE);
    }
    Alloc(const Alloc&) = delete;
    Alloc& operator=(const Alloc&) = delete;
};

struct Node {
    Node* next;
    char pad[56];
};
static_assert(sizeof(Node) == 64, "Latency node must occupy one cache line.");

void touch(void* p, size_t bytes) {
    volatile char* bytesView = static_cast<volatile char*>(p);
    for (size_t i = 0; i < bytes; i += 4096) bytesView[i] = 1;
}

struct JoinThreads {
    std::vector<std::thread>& threads;
    ~JoinThreads() {
        for (std::thread& thread : threads) {
            if (thread.joinable()) thread.join();
        }
    }
};

double stream(const std::vector<CorePin>& cores, void* a, void* b, size_t bytes, int kind, double seconds, int& threadsUsed) {
    int threads = static_cast<int>(cores.size());
    if (threads < 1) threads = 1;
    size_t slice = bytes / static_cast<size_t>(threads);
    slice &= ~255ull;
    while (threads > 1 && slice < (1ull << 20)) {
        --threads;
        slice = (bytes / static_cast<size_t>(threads)) & ~255ull;
    }
    if (slice < 4096) return 0;
    threadsUsed = threads;
    std::atomic<int> go{0};
    std::atomic<int> stop{0};
    static std::atomic<uint64_t> sinkBox{0};
    std::vector<uint64_t> sweeps(static_cast<size_t>(threads));
    std::vector<std::thread> pool;
    const bool avx = false;  // replaced below by the caller's choice through function pointers
    (void)avx;
    pool.reserve(static_cast<size_t>(threads));
    for (int i = 0; i < threads; ++i) {
        pool.emplace_back([&, i] {
            if (i < static_cast<int>(cores.size())) pinCurrentThread(cores[static_cast<size_t>(i)]);
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
            auto* src = static_cast<char*>(a) + static_cast<size_t>(i) * slice;
            auto* dst = b ? static_cast<char*>(b) + static_cast<size_t>(i) * slice : src;
            while (go.load(std::memory_order_acquire) == 0) YieldProcessor();
            uint64_t n = 0;
            uint64_t sink = 0;
            while (stop.load(std::memory_order_relaxed) == 0 && !gCancel.load(std::memory_order_relaxed)) {
                if (kind == 0) sink ^= memReadAvx2(src, slice);
                else if (kind == 1) memWriteAvx2(dst, slice);
                else if (kind == 2) memCopyAvx2(dst, src, slice);
                else if (kind == 3) sink ^= memReadSse2(src, slice);
                else if (kind == 4) memWriteSse2(dst, slice);
                else memCopySse2(dst, src, slice);
                ++n;
            }
            sinkBox.fetch_xor(sink, std::memory_order_relaxed);
            sweeps[static_cast<size_t>(i)] = n;
        });
    }
    JoinThreads guard{pool};
    const long long freq = qpcFreq();
    const long long start = qpcNow();
    go.store(1, std::memory_order_release);
    while (qpcElapsed(start, freq) < seconds && !gCancel.load(std::memory_order_relaxed)) {
        Sleep(1);
    }
    stop.store(1, std::memory_order_relaxed);
    for (std::thread& thread : pool) thread.join();
    const double elapsed = qpcElapsed(start, freq);
    uint64_t totalSweeps = 0;
    for (uint64_t n : sweeps) totalSweeps += n;
    if (elapsed <= 0) return 0;
    const double moved = static_cast<double>(totalSweeps) * static_cast<double>(slice);
    return moved / elapsed;
}

#if defined(__GNUC__)
__attribute__((noinline))
#endif
Node* chase(Node* node, uint64_t steps) {
    for (uint64_t i = 0; i < steps; ++i) node = node->next;
    return node;
}

double measureLatency(void* memory, size_t bytes) {
    const size_t nodes = bytes / sizeof(Node);
    if (nodes < 1024) return 0;
    auto* node = static_cast<Node*>(memory);
    std::vector<uint32_t> order(nodes);
    std::iota(order.begin(), order.end(), 0);
    uint64_t rng = 0x123456789ABCDEF0ull;
    for (size_t i = nodes; i > 1; --i) {
        rng ^= rng << 7;
        rng ^= rng >> 9;
        rng ^= rng << 8;
        const size_t j = static_cast<size_t>(rng % i);
        std::swap(order[i - 1], order[j]);
    }
    for (size_t i = 0; i < nodes; ++i) {
        node[order[i]].next = &node[order[(i + 1) % nodes]];
    }
    Node* cursor = &node[order[0]];
    cursor = chase(cursor, 20000);
    uint64_t steps = 3000000;
    const long long freq = qpcFreq();
    long long start = qpcNow();
    cursor = chase(cursor, steps);
    double seconds = qpcElapsed(start, freq);
    if (seconds < 0.05 && seconds > 0) {
        steps = static_cast<uint64_t>(steps * (0.25 / seconds));
        start = qpcNow();
        cursor = chase(cursor, steps);
        seconds = qpcElapsed(start, freq);
    }
    if (cursor == nullptr) return 0;
    if (seconds <= 0) return 0;
    return seconds * 1e9 / static_cast<double>(steps);
}

}  // namespace

void runMemoryBench(const SystemSnapshot& system, const RunOptions& opt, MemoryBenchResult& out) {
    if (gCancel.load(std::memory_order_relaxed)) return;
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    GlobalMemoryStatusEx(&status);
    const uint64_t available = status.ullAvailPhys;
    uint64_t bytes = std::max<uint64_t>(64ull << 20, system.cpu.l3Bytes * 4ull);
    if (bytes < (256ull << 20) && available > (768ull << 20)) bytes = 256ull << 20;
    bytes = std::min(bytes, available / 5);
    bytes = std::min(bytes, static_cast<uint64_t>(512ull << 20));
    bytes &= ~4095ull;
    const bool tryLarge = system.os.largePagePrivilege && system.memory.largePageMin >= 4096;
    if (tryLarge) {
        const uint64_t page = system.memory.largePageMin;
        bytes = (bytes + page - 1) & ~(page - 1);
    }
    if (bytes < (32ull << 20) || available < bytes * 3) {
        out.note = "Not enough free RAM to run the memory benchmark.";
        return;
    }

    const bool avx = system.cpu.avx2;
    const int readKind = avx ? 0 : 3;
    const int writeKind = avx ? 1 : 4;
    const int copyKind = avx ? 2 : 5;
    Alloc source(static_cast<size_t>(bytes), tryLarge);
    Alloc dest(static_cast<size_t>(bytes), tryLarge);
    if (!source.p || !dest.p) {
        out.note = "The memory buffers could not be allocated.";
        return;
    }
    out.largePages = source.large && dest.large;
    out.bufferBytes = bytes;
    out.singleNode = system.cpu.numaNodes > 1;
    touch(source.p, static_cast<size_t>(bytes));
    touch(dest.p, static_cast<size_t>(bytes));

    int threads = 0;
    consoleStatus("Measuring memory read speed");
    out.readBytes = stream(system.cpu.cores, source.p, nullptr, static_cast<size_t>(bytes), readKind, opt.memSeconds, threads);
    consoleStatus("Measuring memory write speed");
    out.writeBytes = stream(system.cpu.cores, dest.p, nullptr, static_cast<size_t>(bytes), writeKind, opt.memSeconds, threads);
    consoleStatus("Measuring memory copy speed");
    const double copyPayload = stream(system.cpu.cores, source.p, dest.p, static_cast<size_t>(bytes), copyKind, opt.memSeconds, threads);
    out.copyBytes = copyPayload * 2.0;
    out.threads = threads;

    consoleStatus("Measuring memory response time");
    uint64_t latencyBytes = std::max<uint64_t>(64ull << 20, system.cpu.l3Bytes * 4ull);
    latencyBytes = std::min(latencyBytes, static_cast<uint64_t>(128ull << 20));
    latencyBytes &= ~4095ull;
    if (const CorePin* pin = system.cpu.cores.empty() ? nullptr : &system.cpu.cores[0]) {
        for (const CorePin& core : system.cpu.cores) {
            if (core.efficiency > pin->efficiency) pin = &core;
        }
        pinCurrentThread(*pin);
    }
    Alloc chaseBuf(static_cast<size_t>(latencyBytes), false);
    if (chaseBuf.p) {
        touch(chaseBuf.p, static_cast<size_t>(latencyBytes));
        out.latencyWorkingSet = latencyBytes;
        out.latencyNs = measureLatency(chaseBuf.p, static_cast<size_t>(latencyBytes));
    }
    out.ran = out.readBytes > 0 && out.copyBytes > 0 && out.latencyNs > 0 && !gCancel.load(std::memory_order_relaxed);
    out.note = avx ? "Fast AVX2 copies. Copy speed counts data read and data written."
                   : "SSE2 copies. Copy speed counts data read and data written.";
    if (out.singleNode) out.note += " The buffer sits on one memory node.";
    if (out.largePages) out.note += " Large pages were used.";
}

}  // namespace fb
