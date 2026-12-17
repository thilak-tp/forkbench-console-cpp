#include "bench.hpp"
#include "cancel.hpp"
#include "collect.hpp"
#include "console.hpp"
#include "options.hpp"
#include "report.hpp"
#include "score.hpp"
#include "selftest.hpp"
#include "version.hpp"
#include "winutil.hpp"

#include <objbase.h>

#include <iostream>
#include <string>

namespace fb {
namespace {

RunOptions parseArgs(int argc, char** argv) {
    RunOptions options;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--help" || arg == "-h" || arg == "/?") options.help = true;
        else if (arg == "--version" || arg == "-v") options.version = true;
        else if (arg == "--specs-only") options.specsOnly = true;
        else if (arg == "--quick") options.applyQuick();
        else if (arg == "--yes" || arg == "-y") options.yes = true;
        else if (arg == "--no-gpu") options.noGpu = true;
        else if (arg == "--no-disk") options.noDisk = true;
        else if (arg == "--self-test") options.selfTest = true;
        else {
            std::cerr << "Unknown option: " << arg << "\n";
            options.invalid = true;
            options.help = true;
        }
    }
    return options;
}

BOOL WINAPI onCtrl(DWORD kind) {
    if (kind == CTRL_C_EVENT || kind == CTRL_BREAK_EVENT) {
        if (gCancel.exchange(true)) ExitProcess(3);
        fputs("\nStopping. Press Ctrl+C again to quit immediately.\n", stdout);
        fflush(stdout);
        return TRUE;
    }
    return FALSE;
}

int countdown() {
    std::cout << "\n " << cWarn() << "Starting in 2 seconds. Press Ctrl+C to cancel." << cReset() << "\n";
    std::cout << " " << cDim()
              << "This works the processor, memory, and graphics card, and writes a temporary file\n"
              << " on the Windows drive. The file is removed when the test ends." << cReset() << "\n";
    for (int i = 0; i < 2; ++i) {
        if (gCancel.load()) return 3;
        Sleep(1000);
    }
    return gCancel.load() ? 3 : 0;
}

}  // namespace
}  // namespace fb

int main(int argc, char** argv) {
    using namespace fb;
    initConsole();
    const RunOptions options = parseArgs(argc, argv);
    if (options.version && !options.help) {
        std::cout << kAppName << " " << kVersion << "\n";
        return 0;
    }
    if (options.help) {
        printHelp();
        return options.invalid ? 1 : 0;
    }
    if (options.selfTest) return runSelfTests();

    SetConsoleCtrlHandler(onCtrl, TRUE);
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool ownCom = com == S_OK;

    printBanner();
    const SystemSnapshot system = collectSystem();
    printSpecs(system);
    if (options.specsOnly) {
        if (ownCom) CoUninitialize();
        return 0;
    }
    if (!options.yes && consoleIsTty()) {
        if (countdown() != 0) {
            std::cout << " Stopped before the test started.\n";
            if (ownCom) CoUninitialize();
            return 3;
        }
    }

    printBenchIntro();

    BenchResult bench;
    {
        PriorityGuard priority;
        runCpuBench(system, options, bench.cpu);
        printCpuResult(bench.cpu);
        runMemoryBench(system, options, bench.memory);
        printMemoryResult(bench.memory, system.memory);
        if (options.noGpu) {
            bench.gpu.note = "Skipped with --no-gpu.";
            printGpuResult(bench.gpu);
        } else {
            runGpuBench(system, options, bench.gpu);
            printGpuResult(bench.gpu);
        }
        if (options.noDisk) {
            bench.storage.note = "Skipped with --no-disk.";
            printStorageResult(bench.storage);
        } else {
            runStorageBench(system, options, bench.storage);
            printStorageResult(bench.storage);
        }
    }

    if (gCancel.load()) {
        consoleStatusDone();
        std::cout << "\n Stopped. A partial run does not get a score.\n";
        if (ownCom) CoUninitialize();
        return 3;
    }

    ScorePolicy policy;
    policy.dropGpu = options.noGpu;
    policy.dropStorage = options.noDisk;
    bench.score = scoreSystem(system, bench, policy);
    printScore(bench);
    if (ownCom) CoUninitialize();
    return 0;
}
