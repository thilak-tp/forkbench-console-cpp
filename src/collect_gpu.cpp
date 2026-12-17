#include "collect.hpp"

#include "format.hpp"
#include "winutil.hpp"

#include <d3d11.h>
#include <dxgi1_4.h>

#include <cstdio>
#include <string>
#include <vector>

namespace fb {
namespace {

template <class T>
struct ComPtr {
    T* p = nullptr;
    ~ComPtr() { if (p) p->Release(); }
    T** put() {
        if (p) {
            p->Release();
            p = nullptr;
        }
        return &p;
    }
    T* get() const { return p; }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
    ComPtr() = default;
    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;
};

std::string vendorFromId(uint32_t id) {
    switch (id) {
        case 0x10DE: return "NVIDIA";
        case 0x1002: return "AMD";
        case 0x8086: return "Intel";
        case 0x1414: return "Microsoft";
        case 0x15AD: return "VMware";
        case 0x80EE: return "VirtualBox";
        case 0x1AF4: return "Red Hat";
        default: break;
    }
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%04X", id);
    return std::string("Vendor ") + buf;
}

std::string featureName(D3D_FEATURE_LEVEL level) {
    switch (level) {
        case D3D_FEATURE_LEVEL_12_1: return "12_1";
        case D3D_FEATURE_LEVEL_12_0: return "12_0";
        case D3D_FEATURE_LEVEL_11_1: return "11_1";
        case D3D_FEATURE_LEVEL_11_0: return "11_0";
        case D3D_FEATURE_LEVEL_10_1: return "10_1";
        case D3D_FEATURE_LEVEL_10_0: return "10_0";
        case D3D_FEATURE_LEVEL_9_3: return "9_3";
        default: return "Unknown";
    }
}

std::wstring lowerWide(std::wstring text) {
    for (wchar_t& c : text) c = static_cast<wchar_t>(towlower(c));
    return text;
}

void readDriver(GpuInfo& gpu) {
    const wchar_t* base = L"SYSTEM\\CurrentControlSet\\Control\\Class\\{4d36e968-e325-11ce-bfc1-08002be10318}";
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, base, 0, KEY_READ, &key) != ERROR_SUCCESS) return;
    wchar_t ven[16];
    wchar_t dev[16];
    swprintf(ven, 16, L"ven_%04x", gpu.vendorId);
    swprintf(dev, 16, L"dev_%04x", gpu.deviceId);
    for (DWORD i = 0; i < 64; ++i) {
        wchar_t name[64];
        DWORD nameChars = 64;
        if (RegEnumKeyExW(key, i, name, &nameChars, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
        if (name[0] < L'0' || name[0] > L'9') continue;
        const std::wstring sub = std::wstring(base) + L"\\" + name;
        std::wstring match;
        if (!regReadString(HKEY_LOCAL_MACHINE, sub.c_str(), L"MatchingDeviceId", match)) continue;
        const std::wstring id = lowerWide(match);
        if (id.find(ven) == std::wstring::npos || id.find(dev) == std::wstring::npos) continue;
        std::wstring version;
        std::wstring date;
        if (regReadString(HKEY_LOCAL_MACHINE, sub.c_str(), L"DriverVersion", version)) gpu.driverVersion = wideToUtf8(version);
        if (regReadString(HKEY_LOCAL_MACHINE, sub.c_str(), L"DriverDate", date)) gpu.driverDate = wideToUtf8(date);
        break;
    }
    RegCloseKey(key);
}

void probeFeatureLevel(IDXGIAdapter* adapter, GpuInfo& gpu) {
    static const D3D_FEATURE_LEVEL levels[] = {
        D3D_FEATURE_LEVEL_12_1, D3D_FEATURE_LEVEL_12_0, D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0, D3D_FEATURE_LEVEL_9_3,
    };
    D3D_FEATURE_LEVEL got = D3D_FEATURE_LEVEL_9_1;
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    const HRESULT hr = D3D11CreateDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, levels,
                                         static_cast<UINT>(sizeof(levels) / sizeof(levels[0])), D3D11_SDK_VERSION,
                                         &device, &got, &context);
    if (SUCCEEDED(hr)) {
        gpu.featureLevel = featureName(got);
        gpu.computeCapable = got >= D3D_FEATURE_LEVEL_11_0;
        if (context) context->Release();
        if (device) device->Release();
    } else {
        gpu.featureLevel = "Unavailable";
    }
}

void readOutputs(IDXGIAdapter* adapter, GpuInfo& gpu) {
    for (UINT i = 0; i < 8; ++i) {
        IDXGIOutput* output = nullptr;
        const HRESULT hr = adapter->EnumOutputs(i, &output);
        if (hr == DXGI_ERROR_NOT_FOUND) break;
        if (FAILED(hr) || !output) break;
        DXGI_OUTPUT_DESC desc{};
        output->GetDesc(&desc);
        GpuOutput item;
        item.name = wideToUtf8(desc.DeviceName);
        item.attached = desc.AttachedToDesktop == TRUE;
        item.width = desc.DesktopCoordinates.right - desc.DesktopCoordinates.left;
        item.height = desc.DesktopCoordinates.bottom - desc.DesktopCoordinates.top;
        DEVMODEW mode{};
        mode.dmSize = sizeof(mode);
        if (EnumDisplaySettingsW(desc.DeviceName, ENUM_CURRENT_SETTINGS, &mode)) {
            if (mode.dmPelsWidth > 0) item.width = static_cast<int>(mode.dmPelsWidth);
            if (mode.dmPelsHeight > 0) item.height = static_cast<int>(mode.dmPelsHeight);
            item.refresh = static_cast<int>(mode.dmDisplayFrequency);
        }
        gpu.outputs.push_back(std::move(item));
        output->Release();
    }
}

}  // namespace

std::vector<GpuInfo> collectGpus(std::vector<std::string>& warnings) {
    std::vector<GpuInfo> gpus;
    ComPtr<IDXGIFactory1> factory;
    HRESULT hr = CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(factory.put()));
    if (FAILED(hr) || !factory) {
        warnings.push_back("DXGI could not enumerate display adapters.");
        return gpus;
    }

    uint32_t hags = 0;
    const bool haveHags = regReadDword(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\GraphicsDrivers", L"HwSchMode", hags);
    const std::string hagsText = !haveHags ? "OS default" : (hags == 2 ? "On" : (hags == 1 ? "Off" : "OS default"));

    for (UINT index = 0; index < 16; ++index) {
        ComPtr<IDXGIAdapter1> adapter;
        hr = factory->EnumAdapters1(index, adapter.put());
        if (hr == DXGI_ERROR_NOT_FOUND) break;
        if (FAILED(hr) || !adapter) break;
        DXGI_ADAPTER_DESC1 desc{};
        if (FAILED(adapter->GetDesc1(&desc))) continue;
        GpuInfo gpu;
        gpu.name = trimCopy(wideToUtf8(desc.Description));
        gpu.vendorId = desc.VendorId;
        gpu.deviceId = desc.DeviceId;
        gpu.subsysId = desc.SubSysId;
        gpu.revision = desc.Revision;
        gpu.dedicatedVram = desc.DedicatedVideoMemory;
        gpu.dedicatedSystem = desc.DedicatedSystemMemory;
        gpu.sharedSystem = desc.SharedSystemMemory;
        gpu.vendorName = vendorFromId(desc.VendorId);
        gpu.software = (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
        gpu.hardwareScheduling = hagsText;

        ComPtr<IDXGIAdapter3> adapter3;
        if (SUCCEEDED(adapter->QueryInterface(__uuidof(IDXGIAdapter3), reinterpret_cast<void**>(adapter3.put()))) && adapter3) {
            DXGI_QUERY_VIDEO_MEMORY_INFO info{};
            if (SUCCEEDED(adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info))) {
                gpu.localBudget = info.Budget;
                gpu.localUsage = info.CurrentUsage;
            }
        }
        if (!gpu.software) {
            probeFeatureLevel(adapter.get(), gpu);
            readDriver(gpu);
        } else {
            gpu.featureLevel = "Software";
        }
        readOutputs(adapter.get(), gpu);
        gpus.push_back(std::move(gpu));
    }
    if (gpus.empty()) warnings.push_back("No display adapters were reported.");
    return gpus;
}

int primaryGpuIndex(const std::vector<GpuInfo>& gpus) {
    int best = -1;
    uint64_t bestScore = 0;
    for (int i = 0; i < static_cast<int>(gpus.size()); ++i) {
        const GpuInfo& gpu = gpus[static_cast<size_t>(i)];
        if (gpu.software || gpu.vendorId == 0x1414) continue;
        uint64_t score = gpu.dedicatedVram;
        if (score == 0) score = gpu.sharedSystem / 32;
        if (best < 0 || score > bestScore) {
            best = i;
            bestScore = score;
        }
    }
    return best;
}

}  // namespace fb
