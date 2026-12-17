#pragma once

#include <string>

namespace fb {

void initConsole();
bool consoleIsTty();

const char* cReset();
const char* cBold();
const char* cTitle();
const char* cLabel();
const char* cDim();
const char* cValue();
const char* cGood();
const char* cWarn();
const char* cBad();
const char* cCpu();
const char* cGpu();
const char* cMemory();
const char* cStorage();
const char* cWindows();
const char* cScore();
const char* cForScore(double score);

void consoleStatus(const std::string& text);
void consoleStatusDone();

}  // namespace fb
