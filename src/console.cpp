#include "console.hpp"

#include "winutil.hpp"

#include <iostream>

namespace fb {
namespace {

bool gColor = false;
bool gStatusOpen = false;

const char* paint(const char* code) {
    return gColor ? code : "";
}

}  // namespace

void initConsole() {
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    SetConsoleTitleW(L"ForkBench");
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (out != INVALID_HANDLE_VALUE && GetConsoleMode(out, &mode)) {
        if (SetConsoleMode(out, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING)) gColor = true;
    }
}

bool consoleIsTty() {
    DWORD mode = 0;
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    return out != INVALID_HANDLE_VALUE && GetConsoleMode(out, &mode);
}

const char* cReset() { return paint("\x1b[0m"); }
const char* cBold() { return paint("\x1b[1m"); }
const char* cTitle() { return paint("\x1b[1;97m"); }
const char* cLabel() { return paint("\x1b[36m"); }
const char* cDim() { return paint("\x1b[90m"); }
const char* cValue() { return paint("\x1b[97m"); }
const char* cGood() { return paint("\x1b[92m"); }
const char* cWarn() { return paint("\x1b[93m"); }
const char* cBad() { return paint("\x1b[91m"); }
const char* cCpu() { return paint("\x1b[96m"); }
const char* cGpu() { return paint("\x1b[95m"); }
const char* cMemory() { return paint("\x1b[94m"); }
const char* cStorage() { return paint("\x1b[93m"); }
const char* cWindows() { return paint("\x1b[92m"); }
const char* cScore() { return paint("\x1b[1;93m"); }

const char* cForScore(double score) {
    if (score < 600) return cBad();
    if (score < 1100) return cCpu();
    if (score < 1600) return cGood();
    if (score < 2300) return cGpu();
    return cScore();
}

void consoleStatus(const std::string& text) {
    if (!consoleIsTty()) {
        std::cout << "  " << text << "\n" << std::flush;
        return;
    }
    std::cout << "\r\x1b[K  " << cWarn() << ">" << cReset() << " " << cDim() << text << "..." << cReset() << std::flush;
    gStatusOpen = true;
}

void consoleStatusDone() {
    if (!gStatusOpen) return;
    std::cout << "\r\x1b[K" << std::flush;
    gStatusOpen = false;
}

}  // namespace fb
