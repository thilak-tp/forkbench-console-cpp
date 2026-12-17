#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace fb {

inline std::string trimCopy(std::string s) {
    auto space = [](unsigned char c) {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\0';
    };
    while (!s.empty() && space(static_cast<unsigned char>(s.back()))) s.pop_back();
    size_t i = 0;
    while (i < s.size() && space(static_cast<unsigned char>(s[i]))) ++i;
    return s.substr(i);
}

inline std::string stripControls(std::string s) {
    s.erase(std::remove_if(s.begin(), s.end(), [](unsigned char c) {
        return c < 32 || c == 127;
    }), s.end());
    return trimCopy(std::move(s));
}

inline std::string upperCopy(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

inline bool meaningful(const std::string& raw) {
    const std::string u = upperCopy(trimCopy(raw));
    if (u.empty()) return false;
    static const char* kBad[] = {
        "TO BE FILLED BY O.E.M.",
        "TO BE FILLED BY O.E.M",
        "DEFAULT STRING",
        "SYSTEM SERIAL NUMBER",
        "SYSTEM PRODUCT NAME",
        "SYSTEM MANUFACTURER",
        "BASE BOARD",
        "NONE",
        "UNKNOWN",
        "NOT SPECIFIED",
        "NOT AVAILABLE",
        "OEM",
        "O.E.M.",
        "DEFAULT",
        "INVALID",
        "CHASSIS SERIAL NUMBER",
        "NO DIMM",
        "EMPTY",
    };
    for (const char* b : kBad) {
        if (u == b) return false;
    }
    if (u.find("TO BE FILLED") != std::string::npos) return false;
    if (u.find("DEFAULT STRING") != std::string::npos) return false;
    return true;
}

inline std::string cleanText(const std::string& raw) {
    return stripControls(raw);
}

inline std::string withCommas(uint64_t v) {
    std::string s = std::to_string(v);
    for (int i = static_cast<int>(s.size()) - 3; i > 0; i -= 3) s.insert(static_cast<size_t>(i), ",");
    return s;
}

inline std::string fixedNum(double v, int prec) {
    std::ostringstream o;
    o << std::fixed << std::setprecision(prec) << v;
    return o.str();
}

inline std::string formatBytes(uint64_t bytes) {
    static const char* units[] = {"B", "KB", "MB", "GB", "TB", "PB"};
    double v = static_cast<double>(bytes);
    int i = 0;
    while (v >= 1024.0 && i < 5) {
        v /= 1024.0;
        ++i;
    }
    if (i == 0) return std::to_string(bytes) + " B";
    const int prec = v >= 100.0 ? 0 : (v >= 10.0 ? 1 : 2);
    return fixedNum(v, prec) + " " + units[i];
}

inline std::string formatSiRate(double bytesPerSec) {
    if (bytesPerSec < 0) bytesPerSec = 0;
    double v = bytesPerSec;
    const char* unit = "B/s";
    if (v >= 1e12) {
        v /= 1e12;
        unit = "TB/s";
    } else if (v >= 1e9) {
        v /= 1e9;
        unit = "GB/s";
    } else if (v >= 1e6) {
        v /= 1e6;
        unit = "MB/s";
    } else if (v >= 1e3) {
        v /= 1e3;
        unit = "KB/s";
    }
    const int prec = v >= 100.0 ? 0 : (v >= 10.0 ? 1 : 2);
    return fixedNum(v, prec) + " " + unit;
}

inline std::string formatFlops(double flops) {
    if (flops < 0) flops = 0;
    double v = flops;
    const char* unit = "FLOP/s";
    if (v >= 1e12) {
        v /= 1e12;
        unit = "TFLOP/s";
    } else if (v >= 1e9) {
        v /= 1e9;
        unit = "GFLOP/s";
    } else if (v >= 1e6) {
        v /= 1e6;
        unit = "MFLOP/s";
    }
    const int prec = v >= 100.0 ? 1 : 2;
    return fixedNum(v, prec) + " " + unit;
}

inline std::string formatGiter(double perSec) {
    return fixedNum(perSec / 1e9, 3) + " billion ops/s";
}

inline std::string formatIops(double iops) {
    if (iops >= 1e6) return fixedNum(iops / 1e6, 2) + " M IOPS";
    if (iops >= 1e3) return fixedNum(iops / 1e3, 1) + " K IOPS";
    return fixedNum(iops, 0) + " IOPS";
}

inline std::string formatMhz(uint32_t mhz) {
    if (mhz == 0) return "unknown";
    return withCommas(mhz) + " MHz";
}

inline std::string formatScore(double s) {
    if (s < 0) s = 0;
    return std::to_string(static_cast<long long>(std::llround(s)));
}

inline std::string scoreBar(double score) {
    const double capped = std::min(std::max(score, 0.0), 2000.0);
    int n = static_cast<int>(std::lround(capped / 2000.0 * 20.0));
    if (n < 0) n = 0;
    if (n > 20) n = 20;
    return std::string(static_cast<size_t>(n), '#') + std::string(static_cast<size_t>(20 - n), '.');
}

inline std::string joinParts(const std::vector<std::string>& parts, const char* sep = "   ") {
    std::string out;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (parts[i].empty()) continue;
        if (!out.empty()) out += sep;
        out += parts[i];
    }
    return out;
}

inline std::string percent(double value) {
    return fixedNum(value, 0) + "%";
}

}  // namespace fb
