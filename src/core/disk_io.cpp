#include <disktool/core/disk_io.h>
#include <winioctl.h>
#include <ntddscsi.h>

namespace disktool::core {

DiskHandle::DiskHandle(HANDLE h, uint32_t sector_size)
    : handle_(h), sector_size_(sector_size) {}

DiskHandle::~DiskHandle() {
    if (handle_ != INVALID_HANDLE_VALUE) {
        CloseHandle(handle_);
    }
}

DiskHandle::DiskHandle(DiskHandle&& other) noexcept
    : handle_(other.handle_), sector_size_(other.sector_size_) {
    other.handle_ = INVALID_HANDLE_VALUE;
}

DiskHandle& DiskHandle::operator=(DiskHandle&& other) noexcept {
    if (this != &other) {
        if (handle_ != INVALID_HANDLE_VALUE) {
            CloseHandle(handle_);
        }
        handle_ = other.handle_;
        sector_size_ = other.sector_size_;
        other.handle_ = INVALID_HANDLE_VALUE;
    }
    return *this;
}

std::optional<DiskHandle> DiskHandle::Open(const std::string& path, bool write_access) {
    DWORD access = GENERIC_READ;
    if (write_access) access |= GENERIC_WRITE;

    HANDLE h = CreateFileA(
        path.c_str(),
        access,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_NO_BUFFERING,
        nullptr
    );

    if (h == INVALID_HANDLE_VALUE) return std::nullopt;

    // Query sector size
    DISK_GEOMETRY dg{};
    DWORD bytes_returned = 0;
    uint32_t sector_size = 512;

    if (DeviceIoControl(h, IOCTL_DISK_GET_DRIVE_GEOMETRY,
            nullptr, 0, &dg, sizeof(dg), &bytes_returned, nullptr)) {
        sector_size = dg.BytesPerSector;
    }

    return DiskHandle(h, sector_size);
}

std::vector<uint8_t> DiskHandle::ReadSectors(uint64_t sector_index, uint32_t sector_count) const {
    if (handle_ == INVALID_HANDLE_VALUE) return {};

    DWORD read_size = sector_size_ * sector_count;

    // Allocate page-aligned buffer (required for FILE_FLAG_NO_BUFFERING)
    void* aligned_buf = VirtualAlloc(nullptr, read_size, MEM_COMMIT, PAGE_READWRITE);
    if (!aligned_buf) return {};

    // Seek to sector
    LARGE_INTEGER offset;
    offset.QuadPart = static_cast<int64_t>(sector_index) * sector_size_;
    if (!SetFilePointerEx(handle_, offset, nullptr, FILE_BEGIN)) {
        VirtualFree(aligned_buf, 0, MEM_RELEASE);
        return {};
    }

    // Read
    DWORD bytes_read = 0;
    if (!ReadFile(handle_, aligned_buf, read_size, &bytes_read, nullptr)) {
        VirtualFree(aligned_buf, 0, MEM_RELEASE);
        return {};
    }

    std::vector<uint8_t> result(static_cast<uint8_t*>(aligned_buf),
                                 static_cast<uint8_t*>(aligned_buf) + bytes_read);
    VirtualFree(aligned_buf, 0, MEM_RELEASE);
    return result;
}

std::optional<DriveGeometry> DiskHandle::GetGeometry() const {
    if (handle_ == INVALID_HANDLE_VALUE) return std::nullopt;

    // Use a buffer large enough for DISK_GEOMETRY_EX plus partition info
    uint8_t buf[256]{};
    DWORD bytes_returned = 0;

    if (!DeviceIoControl(handle_, IOCTL_DISK_GET_DRIVE_GEOMETRY_EX,
            nullptr, 0, buf, sizeof(buf), &bytes_returned, nullptr)) {
        return std::nullopt;
    }

    auto* dgx = reinterpret_cast<DISK_GEOMETRY_EX*>(buf);
    DriveGeometry geo;
    geo.total_bytes = dgx->DiskSize.QuadPart;
    geo.bytes_per_sector = dgx->Geometry.BytesPerSector;
    geo.sectors_per_track = dgx->Geometry.SectorsPerTrack;
    geo.tracks_per_cylinder = dgx->Geometry.TracksPerCylinder;
    geo.cylinders = dgx->Geometry.Cylinders.QuadPart;
    geo.total_sectors = (geo.total_bytes > 0 && geo.bytes_per_sector > 0)
        ? geo.total_bytes / geo.bytes_per_sector : 0;
    return geo;
}

} // namespace disktool::core
