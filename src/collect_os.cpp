#include "collect.hpp"

#include "format.hpp"
#include "winutil.hpp"

#include <powrprof.h>
#include <psapi.h>

#include <ctime>

namespace fb {
namespace {

std::string archName() {
    SYSTEM_INFO info{};
    GetNativeSystemInfo(&info);
    switch (info.wProcessorArchitecture) {
        case PROCESSOR_ARCHITECTURE_AMD64: return "x64";
        case PROCESSOR_ARCHITECTURE_ARM64: return "ARM64";
        case PROCESSOR_ARCHITECTURE_INTEL: return "x86";
        default: return "Unknown";
    }
}

bool privilegeEnabled(const wchar_t* name) {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    LUID luid{};
    if (!LookupPrivilegeValueW(nullptr, name, &luid)) {
        CloseHandle(token);
        return false;
    }
    PRIVILEGE_SET set{};
    set.PrivilegeCount = 1;
    set.Control = PRIVILEGE_SET_ALL_NECESSARY;
    set.Privilege[0].Luid = luid;
    set.Privilege[0].Attributes = SE_PRIVILEGE_ENABLED;
    BOOL result = FALSE;
    PrivilegeCheck(token, &set, &result);
    CloseHandle(token);
    return result == TRUE;
}

std::string onOffUnknown(bool present, uint32_t value) {
    if (!present) return "Unknown";
    return value ? "On" : "Off";
}

std::string formatInstallDate(uint32_t unixTime) {
    if (unixTime < 100000) return {};
    const time_t stamp = static_cast<time_t>(unixTime);
    std::tm local{};
    if (localtime_s(&local, &stamp) != 0) return {};
    char buf[32];
    if (std::strftime(buf, sizeof(buf), "%Y-%m-%d", &local) == 0) return {};
    return buf;
}

void copyIfSet(std::string& dest, const std::string& value) {
    if (meaningful(value)) dest = value;
}

}  // namespace

OsInfo collectOs(const SmbiosInfo& smbios, std::vector<std::string>& warnings) {
    OsInfo os;
    os.architecture = archName();

    using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOEXW*);
    auto rtl = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"));
    if (rtl) {
        OSVERSIONINFOEXW version{};
        version.dwOSVersionInfoSize = sizeof(version);
        if (rtl(&version) == 0) {
            os.major = version.dwMajorVersion;
            os.minor = version.dwMinorVersion;
            os.build = version.dwBuildNumber;
        }
    }

    const wchar_t* cv = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    std::wstring product;
    std::wstring display;
    std::wstring edition;
    std::wstring lab;
    std::wstring root;
    std::wstring buildText;
    regReadString(HKEY_LOCAL_MACHINE, cv, L"ProductName", product);
    regReadString(HKEY_LOCAL_MACHINE, cv, L"DisplayVersion", display);
    if (display.empty()) regReadString(HKEY_LOCAL_MACHINE, cv, L"ReleaseId", display);
    regReadString(HKEY_LOCAL_MACHINE, cv, L"EditionID", edition);
    regReadString(HKEY_LOCAL_MACHINE, cv, L"BuildLabEx", lab);
    regReadString(HKEY_LOCAL_MACHINE, cv, L"SystemRoot", root);
    regReadString(HKEY_LOCAL_MACHINE, cv, L"CurrentBuild", buildText);
    uint32_t ubr = 0;
    regReadDword(HKEY_LOCAL_MACHINE, cv, L"UBR", ubr);
    os.ubr = ubr;
    if (os.build == 0 && !buildText.empty()) os.build = static_cast<uint32_t>(std::wcstoul(buildText.c_str(), nullptr, 10));

    os.productName = wideToUtf8(product);
    if (os.build >= 22000 && os.productName.find("Windows 10") != std::string::npos) {
        os.productName.replace(os.productName.find("Windows 10"), 10, "Windows 11");
    }
    if (os.productName.empty()) os.productName = "Windows";
    os.displayVersion = wideToUtf8(display);
    os.editionId = wideToUtf8(edition);
    os.buildLab = wideToUtf8(lab);
    os.systemRoot = wideToUtf8(root);

    uint32_t installed = 0;
    if (regReadDword(HKEY_LOCAL_MACHINE, cv, L"InstallDate", installed)) os.installDate = formatInstallDate(installed);

    wchar_t computer[256] = {};
    DWORD computerChars = 256;
    if (GetComputerNameW(computer, &computerChars)) os.computerName = wideToUtf8(computer);
    wchar_t user[256] = {};
    DWORD userChars = 256;
    if (GetUserNameW(user, &userChars)) os.userName = wideToUtf8(user);

    os.uptimeSeconds = GetTickCount64() / 1000ull;

    FIRMWARE_TYPE firmware = FirmwareTypeUnknown;
    if (GetFirmwareType(&firmware)) {
        if (firmware == FirmwareTypeUefi) os.firmware = "UEFI";
        else if (firmware == FirmwareTypeBios) os.firmware = "Legacy BIOS";
        else os.firmware = "Unknown";
    } else {
        os.firmware = "Unknown";
    }

    uint32_t secure = 0;
    const bool haveSecure = regReadDword(
        HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\SecureBoot\\State", L"UEFISecureBootEnabled", secure);
    os.secureBoot = onOffUnknown(haveSecure, secure);

    uint32_t vbs = 0;
    const bool haveVbs = regReadDword(
        HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\DeviceGuard", L"EnableVirtualizationBasedSecurity", vbs);
    os.vbs = onOffUnknown(haveVbs, vbs);

    uint32_t integrity = 0;
    const bool haveIntegrity = regReadDword(
        HKEY_LOCAL_MACHINE,
        L"SYSTEM\\CurrentControlSet\\Control\\DeviceGuard\\Scenarios\\HypervisorEnforcedCodeIntegrity",
        L"Enabled", integrity);
    os.memoryIntegrity = onOffUnknown(haveIntegrity, integrity);

    GUID* scheme = nullptr;
    if (PowerGetActiveScheme(nullptr, &scheme) == ERROR_SUCCESS && scheme) {
        DWORD bytes = 0;
        PowerReadFriendlyName(nullptr, scheme, nullptr, nullptr, nullptr, &bytes);
        if (bytes >= sizeof(wchar_t)) {
            std::wstring name(bytes / sizeof(wchar_t) + 1, L'\0');
            DWORD capacity = static_cast<DWORD>(name.size() * sizeof(wchar_t));
            if (PowerReadFriendlyName(nullptr, scheme, nullptr, nullptr, reinterpret_cast<PUCHAR>(name.data()), &capacity) == ERROR_SUCCESS) {
                os.powerPlan = wideToUtf8(name.c_str());
            }
        }
        LocalFree(scheme);
    }
    if (os.powerPlan.empty()) {
        os.powerPlan = "Unknown";
        warnings.push_back("The active power plan name could not be read.");
    }

    os.dep = "Always on (64-bit)";
    os.largePagePrivilege = privilegeEnabled(L"SeLockMemoryPrivilege");

    PERFORMANCE_INFORMATION perf{};
    perf.cb = sizeof(perf);
    if (GetPerformanceInfo(&perf, sizeof(perf))) {
        os.processes = perf.ProcessCount;
        os.threads = perf.ThreadCount;
        os.handles = perf.HandleCount;
        if (perf.PageSize > 0) {
            os.pagedPool = static_cast<uint64_t>(perf.KernelPaged) * perf.PageSize;
            os.nonpagedPool = static_cast<uint64_t>(perf.KernelNonpaged) * perf.PageSize;
        }
    }

    copyIfSet(os.biosVendor, smbios.biosVendor);
    copyIfSet(os.biosVersion, smbios.biosVersion);
    copyIfSet(os.biosDate, smbios.biosDate);
    copyIfSet(os.systemManufacturer, smbios.systemManufacturer);
    copyIfSet(os.systemProduct, smbios.systemProduct);
    copyIfSet(os.systemFamily, smbios.systemFamily);
    if (!smbios.systemUuid.empty()) os.systemUuid = smbios.systemUuid;
    copyIfSet(os.boardManufacturer, smbios.boardManufacturer);
    copyIfSet(os.boardProduct, smbios.boardProduct);
    copyIfSet(os.boardVersion, smbios.boardVersion);
    return os;
}

}  // namespace fb
