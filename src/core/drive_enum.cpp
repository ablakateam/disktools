#include <disktool/core/drive_enum.h>
#include <disktool/core/disk_io.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace disktool::core {

std::vector<PhysicalDrive> EnumeratePhysicalDrives() {
    std::vector<PhysicalDrive> drives;

    for (int i = 0; i < 16; ++i) {
        std::string path = "\\\\.\\PhysicalDrive" + std::to_string(i);
        auto handle = DiskHandle::Open(path, false);
        if (!handle) continue;

        PhysicalDrive drive;
        drive.index = i;
        drive.path = path;
        drive.model = "PhysicalDrive" + std::to_string(i);

        if (auto geo = handle->GetGeometry()) {
            drive.size_bytes = geo->total_bytes;
        }

        drives.push_back(std::move(drive));
    }

    return drives;
}

std::vector<LogicalVolume> EnumerateLogicalVolumes() {
    std::vector<LogicalVolume> volumes;
    DWORD mask = GetLogicalDrives();

    for (int i = 0; i < 26; ++i) {
        if (!(mask & (1u << i))) continue;

        char letter = 'A' + i;
        std::string root = std::string(1, letter) + ":\\";

        UINT drive_type = GetDriveTypeA(root.c_str());
        VolumeType vtype = VolumeType::Unknown;
        switch (drive_type) {
            case DRIVE_FIXED:     vtype = VolumeType::Fixed; break;
            case DRIVE_REMOVABLE: vtype = VolumeType::Removable; break;
            case DRIVE_REMOTE:    vtype = VolumeType::Remote; break;
            case DRIVE_CDROM:     vtype = VolumeType::CDROM; break;
            case DRIVE_RAMDISK:   vtype = VolumeType::RAMDisk; break;
            default:              vtype = VolumeType::Unknown; break;
        }

        LogicalVolume vol;
        vol.drive_letter = letter;
        vol.type = vtype;
        vol.path = std::string("\\\\.\\") + letter + ":";

        char vol_name[256] = {};
        char fs_name[64] = {};
        DWORD serial = 0, max_comp_len = 0, flags = 0;

        if (GetVolumeInformationA(root.c_str(), vol_name, sizeof(vol_name),
                &serial, &max_comp_len, &flags, fs_name, sizeof(fs_name))) {
            vol.label = vol_name;
            vol.filesystem = fs_name;
        }

        DWORD sectors_per_cluster = 0, bytes_per_sector = 0;
        DWORD free_clusters = 0, total_clusters = 0;

        if (GetDiskFreeSpaceA(root.c_str(), &sectors_per_cluster,
                &bytes_per_sector, &free_clusters, &total_clusters)) {
            vol.bytes_per_sector = bytes_per_sector;
            vol.sectors_per_cluster = sectors_per_cluster;
            vol.total_clusters = total_clusters;
            vol.free_clusters = free_clusters;
        }

        ULARGE_INTEGER free_bytes_available, total_bytes, total_free_bytes;
        if (GetDiskFreeSpaceExA(root.c_str(), &free_bytes_available,
                &total_bytes, &total_free_bytes)) {
            vol.total_bytes = total_bytes.QuadPart;
            vol.free_bytes = total_free_bytes.QuadPart;
        }

        volumes.push_back(std::move(vol));
    }

    return volumes;
}

} // namespace disktool::core
