#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace disktool::core {

struct PhysicalDrive {
    int index = -1;
    std::string model;
    uint64_t size_bytes = 0;
    std::string path;
};

enum class VolumeType { Unknown, Fixed, Removable, Remote, CDROM, RAMDisk };

struct LogicalVolume {
    char drive_letter = ' ';
    VolumeType type = VolumeType::Unknown;
    std::string filesystem;
    std::string label;
    uint64_t total_bytes = 0;
    uint64_t free_bytes = 0;
    uint32_t bytes_per_sector = 0;
    uint32_t sectors_per_cluster = 0;
    uint64_t total_clusters = 0;
    uint64_t free_clusters = 0;
    std::string path;
};

std::vector<PhysicalDrive> EnumeratePhysicalDrives();
std::vector<LogicalVolume> EnumerateLogicalVolumes();

} // namespace disktool::core
