#include "bench.hpp"

#include "cancel.hpp"
#include "console.hpp"
#include "format.hpp"
#include "winutil.hpp"

#include <algorithm>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace fb {
namespace {

struct Slot {
    OVERLAPPED overlapped{};
    void* buffer = nullptr;
    uint32_t bytes = 0;
};

struct Scratch {
    Handle file;
    Handle port;
    std::wstring path;
    uint64_t size = 0;
    uint32_t align = 4096;
    ~Scratch() {
        file.reset();
        port.reset();
        if (!path.empty()) DeleteFileW(path.c_str());
    }
};

std::wstring tempDirectory() {
    wchar_t buffer[MAX_PATH] = {};
    const DWORD n = GetTempPathW(MAX_PATH, buffer);
    if (n == 0 || n >= MAX_PATH) return L"C:\\Windows\\Temp\\";
    return buffer;
}

bool isFixedRoot(const std::wstring& dir) {
    if (dir.size() < 3 || dir[1] != L':') return false;
    wchar_t root[4] = {dir[0], L':', L'\\', 0};
    return GetDriveTypeW(root) == DRIVE_FIXED;
}

void fillPattern(void* data, size_t bytes) {
    auto* words = static_cast<uint64_t*>(data);
    uint64_t x = 0x123456789ABCDEF0ull;
    const size_t n = bytes / sizeof(uint64_t);
    for (size_t i = 0; i < n; ++i) {
        x ^= x << 13;
        x ^= x >> 7;
        x ^= x << 17;
        words[i] = x;
    }
}

bool openScratch(const SystemSnapshot& system, uint64_t bytes, Scratch& scratch, std::string& error) {
    std::wstring dir = tempDirectory();
    if (!isFixedRoot(dir)) {
        wchar_t windows[MAX_PATH] = {};
        GetWindowsDirectoryW(windows, MAX_PATH);
        dir = std::wstring(windows) + L"\\Temp\\";
        CreateDirectoryW(dir.c_str(), nullptr);
    }
    if (!isFixedRoot(dir)) {
        error = "No fixed drive was available for the scratch file.";
        return false;
    }
    ULARGE_INTEGER free{};
    if (!GetDiskFreeSpaceExW(dir.c_str(), &free, nullptr, nullptr) || free.QuadPart < bytes + (256ull << 20)) {
        error = "The system drive does not have enough free space for the scratch file.";
        return false;
    }
    scratch.path = dir + L"ForkBench_scratch.bin";
    scratch.size = bytes;
    wchar_t root[4] = {dir[0], L':', L'\\', 0};
    DWORD sectorsPerCluster = 0;
    DWORD bytesPerSector = 0;
    DWORD freeClusters = 0;
    DWORD totalClusters = 0;
    if (GetDiskFreeSpaceW(root, &sectorsPerCluster, &bytesPerSector, &freeClusters, &totalClusters) && bytesPerSector >= 512) {
        scratch.align = bytesPerSector;
    }
    for (const DiskInfo& disk : system.storage.disks) {
        if (static_cast<int>(disk.index) == system.storage.systemDiskNumber && disk.physicalSector > scratch.align) {
            scratch.align = disk.physicalSector;
        }
    }
    if (scratch.align < 512) scratch.align = 4096;
    scratch.size &= ~(static_cast<uint64_t>(scratch.align) - 1ull);
    if (scratch.size < (32ull << 20)) {
        error = "The scratch file would be too small after sector alignment.";
        return false;
    }

    const DWORD flags = FILE_FLAG_OVERLAPPED | FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH;
    HANDLE raw = CreateFileW(scratch.path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, flags, nullptr);
    if (raw == INVALID_HANDLE_VALUE) {
        error = "Unbuffered I/O could not be opened (" + lastErrorText() + "). Disk performance was not scored.";
        return false;
    }
    scratch.file.reset(raw);
    FILE_END_OF_FILE_INFO eof{};
    eof.EndOfFile.QuadPart = static_cast<LONGLONG>(scratch.size);
    if (!SetFileInformationByHandle(scratch.file.get(), FileEndOfFileInfo, &eof, sizeof(eof))) {
        error = "The scratch file could not be sized (" + lastErrorText() + ").";
        return false;
    }
    HANDLE port = CreateIoCompletionPort(scratch.file.get(), nullptr, 1, 1);
    if (!port) {
        error = "The I/O completion port could not be created.";
        return false;
    }
    scratch.port.reset(port);
    return true;
}

int submit(HANDLE file, Slot& slot, uint64_t offset, uint32_t bytes, bool write, std::string& error) {
    std::memset(&slot.overlapped, 0, sizeof(slot.overlapped));
    slot.overlapped.Offset = static_cast<DWORD>(offset);
    slot.overlapped.OffsetHigh = static_cast<DWORD>(offset >> 32);
    slot.bytes = bytes;
    DWORD got = 0;
    const BOOL ok = write ? WriteFile(file, slot.buffer, bytes, &got, &slot.overlapped)
                          : ReadFile(file, slot.buffer, bytes, &got, &slot.overlapped);
    if (!ok && GetLastError() != ERROR_IO_PENDING) {
        error = lastErrorText();
        return -1;
    }
    return 1;
}

bool finishOne(HANDLE port, Slot*& slot, DWORD& completed, std::string& error) {
    DWORD bytes = 0;
    ULONG_PTR key = 0;
    LPOVERLAPPED ov = nullptr;
    if (!GetQueuedCompletionStatus(port, &bytes, &key, &ov, 15000)) {
        error = ov ? lastErrorText() : "A disk operation timed out.";
        return false;
    }
    slot = reinterpret_cast<Slot*>(ov);
    completed = bytes;
    return true;
}

bool sequential(Scratch& scratch, bool write, void* slab, int queueDepth, uint32_t chunk, double targetSeconds,
                uint64_t cap, double& bytesPerSec, std::string& error) {
    std::vector<Slot> slots(static_cast<size_t>(queueDepth));
    for (int i = 0; i < queueDepth; ++i) {
        slots[static_cast<size_t>(i)].buffer = static_cast<char*>(slab) + static_cast<size_t>(i) * chunk;
    }
    uint64_t completedBytes = 0;
    const long long freq = qpcFreq();
    const long long start = qpcNow();
    int passes = 0;
    while (!gCancel.load(std::memory_order_relaxed) && passes < 16 && completedBytes < cap &&
           (passes == 0 || qpcElapsed(start, freq) < targetSeconds)) {
        uint64_t next = 0;
        int inflight = 0;
        for (Slot& slot : slots) {
            if (next >= scratch.size) break;
            const uint32_t n = static_cast<uint32_t>(std::min<uint64_t>(chunk, scratch.size - next));
            if (submit(scratch.file.get(), slot, next, n, write, error) < 0) return false;
            next += n;
            ++inflight;
        }
        while (inflight > 0) {
            Slot* done = nullptr;
            DWORD got = 0;
            if (!finishOne(scratch.port.get(), done, got, error) || !done) {
                CancelIoEx(scratch.file.get(), nullptr);
                return false;
            }
            completedBytes += got;
            --inflight;
            if (!gCancel.load(std::memory_order_relaxed) && next < scratch.size) {
                const uint32_t n = static_cast<uint32_t>(std::min<uint64_t>(chunk, scratch.size - next));
                if (submit(scratch.file.get(), *done, next, n, write, error) < 0) return false;
                next += n;
                ++inflight;
            }
        }
        ++passes;
        if (gCancel.load(std::memory_order_relaxed)) break;
    }
    const double seconds = qpcElapsed(start, freq);
    if (seconds <= 0 || completedBytes == 0) {
        error = "Sequential I/O did not complete.";
        return false;
    }
    bytesPerSec = static_cast<double>(completedBytes) / seconds;
    return true;
}

bool randomIo(Scratch& scratch, bool write, void* slab, int queueDepth, uint32_t block, double seconds, double& iops,
              double& qd1Us, std::string& error) {
    const uint64_t blocks = scratch.size / block;
    if (blocks == 0) {
        error = "The scratch file has no 4K blocks.";
        return false;
    }
    queueDepth = std::min(queueDepth, static_cast<int>(blocks));
    std::vector<Slot> slots(static_cast<size_t>(queueDepth));
    for (int i = 0; i < queueDepth; ++i) {
        slots[static_cast<size_t>(i)].buffer = static_cast<char*>(slab) + static_cast<size_t>(i) * block;
    }
    uint64_t rng = write ? 0xA5A5F00Dull : 0xC0FFEE1234ull;
    auto nextOffset = [&]() {
        rng ^= rng << 7;
        rng ^= rng >> 9;
        rng ^= rng << 8;
        return (rng % blocks) * block;
    };
    int inflight = 0;
    for (Slot& slot : slots) {
        if (submit(scratch.file.get(), slot, nextOffset(), block, write, error) < 0) return false;
        ++inflight;
    }
    uint64_t ops = 0;
    const long long freq = qpcFreq();
    const long long start = qpcNow();
    while (inflight > 0) {
        Slot* done = nullptr;
        DWORD got = 0;
        if (!finishOne(scratch.port.get(), done, got, error) || !done) {
            CancelIoEx(scratch.file.get(), nullptr);
            return false;
        }
        ++ops;
        --inflight;
        if (!gCancel.load(std::memory_order_relaxed) && qpcElapsed(start, freq) < seconds) {
            if (submit(scratch.file.get(), *done, nextOffset(), block, write, error) < 0) return false;
            ++inflight;
        }
    }
    const double elapsed = qpcElapsed(start, freq);
    if (elapsed <= 0 || ops == 0) {
        error = "Random I/O did not complete.";
        return false;
    }
    iops = static_cast<double>(ops) / elapsed;

    int samples = 0;
    double micros = 0;
    const long long latencyStart = qpcNow();
    while (samples < 1500 && qpcElapsed(latencyStart, freq) < 0.40 && !gCancel.load(std::memory_order_relaxed)) {
        const long long one = qpcNow();
        if (submit(scratch.file.get(), slots[0], nextOffset(), block, write, error) < 0) return false;
        Slot* done = nullptr;
        DWORD got = 0;
        if (!finishOne(scratch.port.get(), done, got, error) || !done) {
            CancelIoEx(scratch.file.get(), nullptr);
            return false;
        }
        micros += qpcElapsed(one, freq) * 1e6;
        ++samples;
    }
    if (samples > 0) qd1Us = micros / samples;
    return true;
}

}  // namespace

void runStorageBench(const SystemSnapshot& system, const RunOptions& opt, StorageBenchResult& out) {
    if (gCancel.load(std::memory_order_relaxed)) return;
    for (const DiskInfo& disk : system.storage.disks) {
        if (static_cast<int>(disk.index) == system.storage.systemDiskNumber) {
            out.target = disk.model + " (" + disk.kind + ")";
            out.queueDepth = disk.bus == "NVMe" ? 64 : 32;
        }
    }
    if (out.target.empty()) out.target = "System temp drive";
    if (out.queueDepth == 0) out.queueDepth = 32;

    uint64_t bytes = opt.diskFileBytes;
    std::string error;
    Scratch scratch;
    if (!openScratch(system, bytes, scratch, error)) {
        out.note = error;
        return;
    }
    out.path = wideToUtf8(scratch.path);
    out.unbuffered = true;

    const uint32_t chunk = 1u << 20;
    VirtualBuffer slab(static_cast<size_t>(chunk) * 4u + static_cast<size_t>(out.queueDepth) * 4096u);
    if (!slab.p) {
        out.note = "The disk I/O buffers could not be allocated.";
        return;
    }
    fillPattern(slab.p, slab.bytes);
    void* seqSlab = slab.p;
    void* randSlab = static_cast<char*>(slab.p) + static_cast<size_t>(chunk) * 4u;

    consoleStatus("Measuring large writes on the Windows drive");
    if (!sequential(scratch, true, seqSlab, 4, chunk, opt.diskSeconds, opt.diskByteCap, out.seqWrite, error)) {
        out.note = error.empty() ? "Sequential write failed." : error;
        return;
    }
    consoleStatus("Measuring large reads");
    if (!sequential(scratch, false, seqSlab, 4, chunk, opt.diskSeconds, opt.diskByteCap, out.seqRead, error)) {
        out.note = error.empty() ? "Sequential read failed." : error;
        return;
    }
    consoleStatus("Measuring small random reads, " + std::to_string(out.queueDepth) + " at a time");
    if (!randomIo(scratch, false, randSlab, out.queueDepth, 4096, opt.diskSeconds, out.randReadIops, out.randReadUs, error)) {
        out.note = error.empty() ? "Random read failed." : error;
        return;
    }
    consoleStatus("Measuring small random writes, " + std::to_string(out.queueDepth) + " at a time");
    if (!randomIo(scratch, true, randSlab, out.queueDepth, 4096, opt.diskSeconds, out.randWriteIops, out.randWriteUs, error)) {
        out.note = error.empty() ? "Random write failed." : error;
        return;
    }
    out.ran = !gCancel.load(std::memory_order_relaxed);
    out.scored = out.ran && out.seqRead > 0 && out.seqWrite > 0;
    out.note = "Straight to the disk, past the Windows cache. A short run can still include the drive's own cache.";
}

}  // namespace fb
