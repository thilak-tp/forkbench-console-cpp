#include "collect.hpp"

#include "format.hpp"
#include "winutil.hpp"

#include <winioctl.h>

#include <algorithm>
#include <cstring>
#include <vector>

namespace fb {
namespace {

std::string busName(STORAGE_BUS_TYPE bus) {
    switch (bus) {
        case BusTypeNvme: return "NVMe";
        case BusTypeSata: return "SATA";
        case BusTypeAta: return "ATA";
        case BusTypeAtapi: return "ATAPI";
        case BusTypeUsb: return "USB";
        case BusTypeScsi: return "SCSI";
        case BusTypeSas: return "SAS";
        case BusTypeRAID: return "RAID";
        case BusTypeVirtual: return "Virtual";
        case BusTypeFileBackedVirtual: return "Virtual file";
        case BusTypeSd: return "SD";
        case BusTypeMmc: return "MMC";
        case BusType1394: return "1394";
        case BusTypeSpaces: return "Storage Spaces";
        case BusTypeUfs: return "UFS";
        default: return "Unknown";
    }
}

std::string descriptorText(const std::vector<uint8_t>& buffer, DWORD offset) {
    if (offset == 0 || offset >= buffer.size()) return {};
    return cleanText(reinterpret_cast<const char*>(buffer.data() + offset));
}

Handle openDrive(uint32_t index) {
    wchar_t path[64];
    swprintf(path, 64, L"\\\\.\\PhysicalDrive%u", index);
    HANDLE raw = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             nullptr, OPEN_EXISTING, 0, nullptr);
    if (raw == INVALID_HANDLE_VALUE) {
        raw = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                          nullptr, OPEN_EXISTING, 0, nullptr);
    }
    return Handle(raw);
}

template <class T>
bool queryProperty(HANDLE handle, STORAGE_PROPERTY_ID id, T& out) {
    STORAGE_PROPERTY_QUERY query{};
    query.PropertyId = id;
    query.QueryType = PropertyStandardQuery;
    DWORD returned = 0;
    return DeviceIoControl(handle, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query), &out, sizeof(out), &returned, nullptr) != 0;
}

std::string classify(const DiskInfo& disk) {
    if (disk.removable && !disk.ssd) return disk.bus + " removable";
    if (disk.ssd && disk.bus == "NVMe") return "NVMe SSD";
    if (disk.ssd) return disk.bus + " SSD";
    if (disk.seekPenalty) return disk.bus + " HDD";
    return disk.bus;
}

bool readDisk(uint32_t index, DiskInfo& disk) {
    Handle handle = openDrive(index);
    if (!handle.ok()) return false;
    disk.index = index;

    STORAGE_PROPERTY_QUERY query{};
    query.PropertyId = StorageDeviceProperty;
    query.QueryType = PropertyStandardQuery;
    STORAGE_DESCRIPTOR_HEADER header{};
    DWORD returned = 0;
    if (!DeviceIoControl(handle.get(), IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query), &header, sizeof(header), &returned, nullptr) ||
        header.Size < sizeof(STORAGE_DEVICE_DESCRIPTOR)) {
        return false;
    }
    std::vector<uint8_t> buffer(std::max<DWORD>(header.Size, sizeof(STORAGE_DEVICE_DESCRIPTOR)));
    if (!DeviceIoControl(handle.get(), IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query), buffer.data(),
                         static_cast<DWORD>(buffer.size()), &returned, nullptr)) {
        return false;
    }
    auto* desc = reinterpret_cast<STORAGE_DEVICE_DESCRIPTOR*>(buffer.data());
    const std::string vendor = descriptorText(buffer, desc->VendorIdOffset);
    const std::string product = descriptorText(buffer, desc->ProductIdOffset);
    disk.firmware = descriptorText(buffer, desc->ProductRevisionOffset);
    disk.serial = descriptorText(buffer, desc->SerialNumberOffset);
    if (!vendor.empty() && vendor != "NVMe" && vendor != "ATA" && product.find(vendor) == std::string::npos) {
        disk.model = trimCopy(vendor + " " + product);
    } else {
        disk.model = product.empty() ? vendor : product;
    }
    if (disk.model.empty()) disk.model = "Disk " + std::to_string(index);
    disk.bus = busName(desc->BusType);
    disk.removable = desc->RemovableMedia ? true : false;
    disk.commandQueueing = desc->CommandQueueing ? true : false;

    uint8_t geometry[4096] = {};
    if (DeviceIoControl(handle.get(), IOCTL_DISK_GET_DRIVE_GEOMETRY_EX, nullptr, 0, geometry, sizeof(geometry), &returned, nullptr) &&
        returned >= sizeof(DISK_GEOMETRY_EX)) {
        auto* geo = reinterpret_cast<DISK_GEOMETRY_EX*>(geometry);
        disk.sizeBytes = static_cast<uint64_t>(geo->DiskSize.QuadPart);
        if (geo->Geometry.BytesPerSector > 0) disk.logicalSector = geo->Geometry.BytesPerSector;
    }

    DEVICE_SEEK_PENALTY_DESCRIPTOR seek{};
    if (queryProperty(handle.get(), StorageDeviceSeekPenaltyProperty, seek)) disk.seekPenalty = seek.IncursSeekPenalty ? true : false;
    DEVICE_TRIM_DESCRIPTOR trim{};
    if (queryProperty(handle.get(), StorageDeviceTrimProperty, trim)) disk.trim = trim.TrimEnabled ? true : false;
    STORAGE_ACCESS_ALIGNMENT_DESCRIPTOR align{};
    if (queryProperty(handle.get(), StorageAccessAlignmentProperty, align)) {
        if (align.BytesPerLogicalSector >= 512) disk.logicalSector = align.BytesPerLogicalSector;
        if (align.BytesPerPhysicalSector >= 512) disk.physicalSector = align.BytesPerPhysicalSector;
    }
    if (disk.physicalSector < disk.logicalSector) disk.physicalSector = disk.logicalSector;

    const bool nvme = desc->BusType == BusTypeNvme || desc->BusType == BusTypeUfs;
    disk.ssd = nvme || (!disk.seekPenalty && !disk.removable && desc->BusType != BusTypeUsb && desc->BusType != BusTypeSd);
    if (disk.seekPenalty && !nvme) disk.ssd = false;
    disk.kind = classify(disk);
    return true;
}

uint32_t volumeDiskNumber(const std::wstring& device) {
    Handle handle(CreateFileW(device.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, 0, nullptr));
    if (!handle.ok()) return 0xFFFFFFFFu;
    uint8_t buffer[512] = {};
    DWORD returned = 0;
    if (!DeviceIoControl(handle.get(), IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, nullptr, 0, buffer, sizeof(buffer), &returned, nullptr)) {
        return 0xFFFFFFFFu;
    }
    auto* extents = reinterpret_cast<VOLUME_DISK_EXTENTS*>(buffer);
    if (extents->NumberOfDiskExtents == 0) return 0xFFFFFFFFu;
    return extents->Extents[0].DiskNumber;
}

}  // namespace

StorageInfo collectStorage(std::vector<std::string>& warnings) {
    StorageInfo storage;
    for (uint32_t i = 0; i < 16; ++i) {
        DiskInfo disk;
        if (readDisk(i, disk)) storage.disks.push_back(std::move(disk));
    }
    if (storage.disks.empty()) warnings.push_back("No physical disks could be queried.");

    wchar_t windowsDir[MAX_PATH] = {};
    GetWindowsDirectoryW(windowsDir, MAX_PATH);
    const wchar_t osLetter = windowsDir[0];

    wchar_t names[512] = {};
    const DWORD n = GetLogicalDriveStringsW(511, names);
    for (wchar_t* cursor = names; cursor < names + n && *cursor; cursor += wcslen(cursor) + 1) {
        const UINT kind = GetDriveTypeW(cursor);
        VolumeInfo volume;
        volume.root = wideToUtf8(cursor);
        if (!volume.root.empty()) volume.root.pop_back();  // drop the trailing slash for display of "C:"
        if (!volume.root.empty() && volume.root.back() == '\\') volume.root.pop_back();
        wchar_t label[128] = {};
        wchar_t fs[64] = {};
        GetVolumeInformationW(cursor, label, 128, nullptr, nullptr, nullptr, fs, 64);
        volume.label = wideToUtf8(label);
        volume.filesystem = wideToUtf8(fs);
        ULARGE_INTEGER freeBytes{}, totalBytes{};
        if (GetDiskFreeSpaceExW(cursor, &freeBytes, &totalBytes, nullptr)) {
            volume.free = freeBytes.QuadPart;
            volume.total = totalBytes.QuadPart;
        }
        volume.osVolume = (towupper(cursor[0]) == towupper(osLetter));
        switch (kind) {
            case DRIVE_FIXED: volume.kind = "Fixed"; break;
            case DRIVE_REMOVABLE: volume.kind = "Removable"; break;
            case DRIVE_REMOTE: volume.kind = "Network"; break;
            case DRIVE_CDROM: volume.kind = "Optical"; break;
            case DRIVE_RAMDISK: volume.kind = "RAM disk"; break;
            default: volume.kind = "Unknown"; break;
        }
        if (kind == DRIVE_FIXED || kind == DRIVE_REMOVABLE) {
            const std::wstring device = std::wstring(L"\\\\.\\") + cursor[0] + L":";
            volume.diskNumber = volumeDiskNumber(device);
        }
        if (volume.osVolume && volume.diskNumber != 0xFFFFFFFFu) {
            storage.systemDiskNumber = static_cast<int>(volume.diskNumber);
        }

        bool attached = false;
        if (volume.diskNumber != 0xFFFFFFFFu && (kind == DRIVE_FIXED || kind == DRIVE_REMOVABLE)) {
            for (DiskInfo& disk : storage.disks) {
                if (disk.index == volume.diskNumber) {
                    disk.volumes.push_back(volume);
                    attached = true;
                    break;
                }
            }
        }
        if (!attached) storage.otherVolumes.push_back(std::move(volume));
    }
    return storage;
}

}  // namespace fb
