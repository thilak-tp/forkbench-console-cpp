#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef PSAPI_VERSION
#define PSAPI_VERSION 1
#endif

#include "types.hpp"

#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace fb {

inline std::string wideToUtf8(const wchar_t* w, int chars = -1) {
    if (!w || (chars == 0) || (chars < 0 && !*w)) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, chars, nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, chars, s.data(), n, nullptr, nullptr);
    while (!s.empty() && s.back() == '\0') s.pop_back();
    return s;
}

inline std::string wideToUtf8(const std::wstring& w) {
    return wideToUtf8(w.c_str(), static_cast<int>(w.size()));
}

inline std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

inline long long qpcFreq() {
    LARGE_INTEGER q{};
    QueryPerformanceFrequency(&q);
    return q.QuadPart;
}

inline long long qpcNow() {
    LARGE_INTEGER q{};
    QueryPerformanceCounter(&q);
    return q.QuadPart;
}

inline double qpcElapsed(long long start, long long freq) {
    return static_cast<double>(qpcNow() - start) / static_cast<double>(freq);
}

struct Handle {
    HANDLE h = INVALID_HANDLE_VALUE;
    Handle() = default;
    explicit Handle(HANDLE incoming) : h(incoming) {}
    ~Handle() { reset(); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    Handle(Handle&& other) noexcept : h(other.h) { other.h = INVALID_HANDLE_VALUE; }
    Handle& operator=(Handle&& other) noexcept {
        if (this != &other) {
            reset();
            h = other.h;
            other.h = INVALID_HANDLE_VALUE;
        }
        return *this;
    }
    void reset(HANDLE incoming = INVALID_HANDLE_VALUE) {
        if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h);
        h = incoming;
    }
    HANDLE get() const { return h; }
    bool ok() const { return h != nullptr && h != INVALID_HANDLE_VALUE; }
};

struct VirtualBuffer {
    void* p = nullptr;
    size_t bytes = 0;
    explicit VirtualBuffer(size_t n, bool largePages = false) : bytes(n) {
        if (n == 0) return;
        DWORD flags = MEM_COMMIT | MEM_RESERVE;
        if (largePages) flags |= MEM_LARGE_PAGES;
        p = VirtualAlloc(nullptr, n, flags, PAGE_READWRITE);
        if (!p && largePages) {
            p = VirtualAlloc(nullptr, n, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        }
    }
    ~VirtualBuffer() {
        if (p) VirtualFree(p, 0, MEM_RELEASE);
    }
    VirtualBuffer(const VirtualBuffer&) = delete;
    VirtualBuffer& operator=(const VirtualBuffer&) = delete;
    bool ok() const { return p != nullptr; }
};

inline bool regReadString(HKEY root, const wchar_t* sub, const wchar_t* name, std::wstring& out) {
    DWORD type = 0;
    DWORD size = 0;
    LSTATUS st = RegGetValueW(root, sub, name, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, &type, nullptr, &size);
    if (st != ERROR_SUCCESS || size < sizeof(wchar_t)) return false;
    std::wstring buf(size / sizeof(wchar_t) + 1, L'\0');
    size = static_cast<DWORD>(buf.size() * sizeof(wchar_t));
    st = RegGetValueW(root, sub, name, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, &type, buf.data(), &size);
    if (st != ERROR_SUCCESS) return false;
    out.assign(buf.c_str());
    return true;
}

inline bool regReadDword(HKEY root, const wchar_t* sub, const wchar_t* name, uint32_t& out) {
    DWORD value = 0;
    DWORD size = sizeof(value);
    DWORD type = 0;
    if (RegGetValueW(root, sub, name, RRF_RT_REG_DWORD, &type, &value, &size) != ERROR_SUCCESS) return false;
    out = value;
    return true;
}

inline std::string lastErrorText(DWORD err = GetLastError()) {
    wchar_t* msg = nullptr;
    const DWORD n = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, err, 0, reinterpret_cast<LPWSTR>(&msg), 0, nullptr);
    std::string out = "Win32 error " + std::to_string(err);
    if (n && msg) {
        out = wideToUtf8(msg);
        while (!out.empty() && (out.back() == '\n' || out.back() == '\r' || out.back() == ' ')) out.pop_back();
        LocalFree(msg);
    }
    return out;
}

inline void pinCurrentThread(const CorePin& pin) {
    if (pin.mask == 0) return;
    GROUP_AFFINITY affinity{};
    affinity.Mask = static_cast<KAFFINITY>(pin.mask);
    affinity.Group = pin.group;
    SetThreadGroupAffinity(GetCurrentThread(), &affinity, nullptr);
}

inline int countTrailingZero64(uint64_t value) {
#if defined(_MSC_VER)
    unsigned long index = 0;
    _BitScanForward64(&index, value);
    return static_cast<int>(index);
#else
    return static_cast<int>(__builtin_ctzll(value));
#endif
}

inline int popcount64(uint64_t value) {
#if defined(_MSC_VER)
    return static_cast<int>(__popcnt64(value));
#else
    return static_cast<int>(__builtin_popcountll(value));
#endif
}

struct PriorityGuard {
    DWORD previous;
    PriorityGuard() : previous(GetPriorityClass(GetCurrentProcess())) {
        SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
    }
    ~PriorityGuard() { SetPriorityClass(GetCurrentProcess(), previous); }
    PriorityGuard(const PriorityGuard&) = delete;
    PriorityGuard& operator=(const PriorityGuard&) = delete;
};

}  // namespace fb
