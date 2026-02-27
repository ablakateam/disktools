#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace disktool::core {

struct DriveGeometry {
    uint64_t total_bytes = 0;
    uint32_t bytes_per_sector = 512;
    uint32_t sectors_per_track = 0;
    uint32_t tracks_per_cylinder = 0;
    uint64_t cylinders = 0;
    uint64_t total_sectors = 0;
};

class DiskHandle {
public:
    static std::optional<DiskHandle> Open(const std::string& path, bool write_access = false);
    ~DiskHandle();

    DiskHandle(DiskHandle&& other) noexcept;
    DiskHandle& operator=(DiskHandle&& other) noexcept;
    DiskHandle(const DiskHandle&) = delete;
    DiskHandle& operator=(const DiskHandle&) = delete;

    std::vector<uint8_t> ReadSectors(uint64_t sector_index, uint32_t sector_count = 1) const;
    std::optional<DriveGeometry> GetGeometry() const;

    HANDLE RawHandle() const { return handle_; }
    uint32_t SectorSize() const { return sector_size_; }

private:
    explicit DiskHandle(HANDLE h, uint32_t sector_size);
    HANDLE handle_ = INVALID_HANDLE_VALUE;
    uint32_t sector_size_ = 512;
};

} // namespace disktool::core
