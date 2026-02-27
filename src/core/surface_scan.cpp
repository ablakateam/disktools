#include <disktool/core/surface_scan.h>
#include <disktool/core/disk_io.h>
#include <winioctl.h>

#include <algorithm>
#include <cstring>
#include <string>

namespace disktool::core {

SurfaceScanner::SurfaceScanner(const std::string& drive_path)
    : drive_path_(drive_path) {}

SurfaceScanner::~SurfaceScanner() {
    RequestStop();
    // Wait for any running operation to finish before closing handles
    while (running_.load()) {
        Sleep(10);
    }
    if (drive_handle_ != INVALID_HANDLE_VALUE) {
        CloseHandle(drive_handle_);
        drive_handle_ = INVALID_HANDLE_VALUE;
    }
}

void SurfaceScanner::StartScan(SurfaceScanCallback callback) {
    running_.store(true);
    stop_requested_.store(false);
    pause_requested_.store(false);

    // Open drive for reading
    drive_handle_ = CreateFileA(
        drive_path_.c_str(),
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_NO_BUFFERING,
        nullptr
    );
    if (drive_handle_ == INVALID_HANDLE_VALUE) {
        running_.store(false);
        if (callback) {
            SurfaceScanProgress p;
            p.current_status = "Failed to open drive: " + drive_path_;
            callback(p);
        }
        return;
    }

    // Get drive geometry to determine total sectors
    DISK_GEOMETRY_EX geo{};
    DWORD bytes_returned = 0;
    if (DeviceIoControl(drive_handle_, IOCTL_DISK_GET_DRIVE_GEOMETRY_EX,
            nullptr, 0, &geo, sizeof(geo), &bytes_returned, nullptr)) {
        sector_size_ = geo.Geometry.BytesPerSector;
        if (sector_size_ == 0) sector_size_ = 512;
        total_sectors_ = geo.DiskSize.QuadPart / sector_size_;
    } else {
        // Try basic geometry
        DISK_GEOMETRY basic_geo{};
        if (DeviceIoControl(drive_handle_, IOCTL_DISK_GET_DRIVE_GEOMETRY,
                nullptr, 0, &basic_geo, sizeof(basic_geo), &bytes_returned, nullptr)) {
            sector_size_ = basic_geo.BytesPerSector;
            if (sector_size_ == 0) sector_size_ = 512;
            total_sectors_ = basic_geo.Cylinders.QuadPart *
                basic_geo.TracksPerCylinder *
                basic_geo.SectorsPerTrack;
        } else {
            // Fallback: seek to end
            LARGE_INTEGER size;
            if (GetFileSizeEx(drive_handle_, &size)) {
                total_sectors_ = size.QuadPart / sector_size_;
            }
        }
    }

    if (total_sectors_ == 0) {
        CloseHandle(drive_handle_);
        drive_handle_ = INVALID_HANDLE_VALUE;
        running_.store(false);
        if (callback) {
            SurfaceScanProgress p;
            p.current_status = "Failed to determine drive size";
            callback(p);
        }
        return;
    }

    // Calculate chunk size based on drive size
    // Keep total chunks under 500K for reasonable memory usage
    uint64_t drive_size = total_sectors_ * sector_size_;
    if (drive_size < 10ULL * 1024 * 1024 * 1024) {
        chunk_sectors_ = 128;    // 64KB chunks for < 10GB
    } else if (drive_size < 100ULL * 1024 * 1024 * 1024) {
        chunk_sectors_ = 512;    // 256KB chunks for < 100GB
    } else if (drive_size < 1024ULL * 1024 * 1024 * 1024) {
        chunk_sectors_ = 2048;   // 1MB chunks for < 1TB
    } else {
        chunk_sectors_ = 8192;   // 4MB chunks for >= 1TB
    }

    total_chunks_ = (total_sectors_ + chunk_sectors_ - 1) / chunk_sectors_;
    sector_map_.assign(total_chunks_, SectorHealth::Untested);

    // Allocate aligned read buffer
    uint32_t buf_size = chunk_sectors_ * sector_size_;
    uint8_t* read_buf = static_cast<uint8_t*>(
        VirtualAlloc(nullptr, buf_size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!read_buf) {
        CloseHandle(drive_handle_);
        drive_handle_ = INVALID_HANDLE_VALUE;
        running_.store(false);
        return;
    }

    LARGE_INTEGER freq;
    QueryPerformanceFrequency(&freq);
    double freq_ms = static_cast<double>(freq.QuadPart) / 1000.0;

    SurfaceScanProgress progress;
    progress.total_chunks = total_chunks_;
    double total_latency_ms = 0.0;

    for (uint64_t chunk = 0; chunk < total_chunks_; ++chunk) {
        if (stop_requested_.load()) break;

        while (pause_requested_.load() && !stop_requested_.load()) {
            Sleep(100);
        }
        if (stop_requested_.load()) break;

        uint64_t sector_offset = chunk * chunk_sectors_;
        uint32_t sectors_to_read = static_cast<uint32_t>(
            std::min<uint64_t>(chunk_sectors_, total_sectors_ - sector_offset));
        uint32_t bytes_to_read = sectors_to_read * sector_size_;

        // Seek to position
        LARGE_INTEGER pos;
        pos.QuadPart = static_cast<LONGLONG>(sector_offset) * sector_size_;
        SetFilePointerEx(drive_handle_, pos, nullptr, FILE_BEGIN);

        // Time the read
        LARGE_INTEGER t_start, t_end;
        QueryPerformanceCounter(&t_start);

        DWORD bytes_read = 0;
        BOOL ok = ReadFile(drive_handle_, read_buf, bytes_to_read, &bytes_read, nullptr);

        QueryPerformanceCounter(&t_end);

        double latency_ms = static_cast<double>(t_end.QuadPart - t_start.QuadPart) / freq_ms;
        total_latency_ms += latency_ms;

        SectorHealth health;
        if (!ok || bytes_read == 0) {
            health = SectorHealth::Bad;
            progress.bad_count++;
        } else if (latency_ms < 10.0) {
            health = SectorHealth::Good;
            progress.good_count++;
        } else if (latency_ms < 50.0) {
            health = SectorHealth::Normal;
            progress.normal_count++;
        } else if (latency_ms < 200.0) {
            health = SectorHealth::Slow;
            progress.slow_count++;
        } else if (latency_ms < 1000.0) {
            health = SectorHealth::VerySlow;
            progress.very_slow_count++;
        } else {
            health = SectorHealth::Bad;
            progress.bad_count++;
        }

        sector_map_[chunk] = health;
        progress.chunks_scanned = chunk + 1;
        progress.percent_complete = static_cast<double>(chunk + 1) / total_chunks_;

        // Calculate speed
        double elapsed_s = latency_ms / 1000.0;
        if (elapsed_s > 0) {
            progress.current_speed_mbps = (bytes_to_read / (1024.0 * 1024.0)) / elapsed_s;
        }
        progress.avg_latency_ms = total_latency_ms / (chunk + 1);

        // Report progress every 10 chunks or on bad sectors
        if (callback && (chunk % 10 == 0 || health >= SectorHealth::Slow)) {
            uint64_t sector_pos = sector_offset;
            progress.current_status = "Scanning sector " +
                std::to_string(sector_pos) + " / " +
                std::to_string(total_sectors_);
            callback(progress);
        }
    }

    VirtualFree(read_buf, 0, MEM_RELEASE);

    // Final report
    if (callback) {
        progress.percent_complete = stop_requested_.load() ?
            progress.percent_complete : 1.0;
        progress.current_status = stop_requested_.load() ?
            "Scan stopped" : "Scan complete";
        callback(progress);
    }

    CloseHandle(drive_handle_);
    drive_handle_ = INVALID_HANDLE_VALUE;
    running_.store(false);
}

void SurfaceScanner::RequestStop() {
    stop_requested_.store(true);
    pause_requested_.store(false);
}

void SurfaceScanner::RequestPause() {
    pause_requested_.store(true);
}

void SurfaceScanner::Resume() {
    pause_requested_.store(false);
}

bool SurfaceScanner::IsRunning() const {
    return running_.load();
}

bool SurfaceScanner::IsPaused() const {
    return pause_requested_.load();
}

const SectorMap& SurfaceScanner::GetSectorMap() const {
    return sector_map_;
}

bool SurfaceScanner::RepairSector(uint64_t sector_index) {
    HANDLE hDrive = CreateFileA(
        drive_path_.c_str(),
        GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH,
        nullptr
    );
    if (hDrive == INVALID_HANDLE_VALUE) return false;

    // Allocate aligned buffer of zeros
    uint8_t* buf = static_cast<uint8_t*>(
        VirtualAlloc(nullptr, sector_size_, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!buf) {
        CloseHandle(hDrive);
        return false;
    }
    std::memset(buf, 0, sector_size_);

    LARGE_INTEGER pos;
    pos.QuadPart = static_cast<LONGLONG>(sector_index) * sector_size_;
    SetFilePointerEx(hDrive, pos, nullptr, FILE_BEGIN);

    DWORD bytes_written = 0;
    BOOL ok = WriteFile(hDrive, buf, sector_size_, &bytes_written, nullptr);

    VirtualFree(buf, 0, MEM_RELEASE);
    CloseHandle(hDrive);

    return ok && bytes_written == sector_size_;
}

int SurfaceScanner::RepairBadSectors(SurfaceScanCallback callback) {
    if (sector_map_.empty()) return 0;

    HANDLE hDrive = CreateFileA(
        drive_path_.c_str(),
        GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH,
        nullptr
    );
    if (hDrive == INVALID_HANDLE_VALUE) return -1;

    uint8_t* buf = static_cast<uint8_t*>(
        VirtualAlloc(nullptr, sector_size_, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!buf) {
        CloseHandle(hDrive);
        return -1;
    }
    std::memset(buf, 0, sector_size_);

    running_.store(true);
    stop_requested_.store(false);

    int repaired = 0;
    int total_bad = 0;

    // Count bad sectors
    for (auto h : sector_map_) {
        if (h == SectorHealth::Bad) total_bad++;
    }

    int processed = 0;
    for (uint64_t chunk = 0; chunk < sector_map_.size(); ++chunk) {
        if (stop_requested_.load()) break;
        if (sector_map_[chunk] != SectorHealth::Bad) continue;

        // Write zeros to each sector in this chunk
        uint64_t start_sector = chunk * chunk_sectors_;
        uint32_t count = static_cast<uint32_t>(
            std::min<uint64_t>(chunk_sectors_, total_sectors_ - start_sector));

        bool chunk_ok = true;
        for (uint32_t s = 0; s < count && !stop_requested_.load(); ++s) {
            LARGE_INTEGER pos;
            pos.QuadPart = static_cast<LONGLONG>(start_sector + s) * sector_size_;
            SetFilePointerEx(hDrive, pos, nullptr, FILE_BEGIN);

            DWORD bw = 0;
            if (!WriteFile(hDrive, buf, sector_size_, &bw, nullptr) || bw != sector_size_) {
                chunk_ok = false;
            }
        }

        if (chunk_ok) {
            sector_map_[chunk] = SectorHealth::Normal;
            repaired++;
        }
        processed++;

        if (callback) {
            SurfaceScanProgress p;
            p.total_chunks = total_bad;
            p.chunks_scanned = processed;
            p.percent_complete = total_bad > 0 ?
                static_cast<double>(processed) / total_bad : 1.0;
            p.good_count = repaired;
            p.bad_count = total_bad - repaired;
            p.current_status = "Repairing chunk " + std::to_string(processed) +
                "/" + std::to_string(total_bad);
            callback(p);
        }
    }

    VirtualFree(buf, 0, MEM_RELEASE);
    CloseHandle(hDrive);
    running_.store(false);

    return repaired;
}

FileDensityMap SurfaceScanner::BuildFileDensityMap(char drive_letter, SurfaceScanCallback callback) {
    running_.store(true);
    stop_requested_.store(false);

    // Get volume info
    std::string root = std::string(1, drive_letter) + ":\\";
    DWORD sectors_per_cluster = 0, bytes_per_sector = 0;
    DWORD free_clusters = 0, total_clusters = 0;

    if (!GetDiskFreeSpaceA(root.c_str(), &sectors_per_cluster,
            &bytes_per_sector, &free_clusters, &total_clusters)) {
        running_.store(false);
        return {};
    }

    uint64_t cluster_count = total_clusters;
    // Map to chunks: group clusters into display-friendly chunks
    uint64_t clusters_per_chunk = std::max<uint64_t>(1, cluster_count / 100000);
    uint64_t num_chunks = (cluster_count + clusters_per_chunk - 1) / clusters_per_chunk;

    FileDensityMap density(num_chunks);

    // Scan files recursively
    struct DirEntry { std::string path; };
    std::vector<DirEntry> dirs;
    dirs.push_back({root});

    uint64_t files_scanned = 0;

    while (!dirs.empty() && !stop_requested_.load()) {
        auto dir = dirs.back();
        dirs.pop_back();

        std::string search = dir.path + "*";
        WIN32_FIND_DATAA fd;
        HANDLE hFind = FindFirstFileA(search.c_str(), &fd);
        if (hFind == INVALID_HANDLE_VALUE) continue;

        do {
            std::string name = fd.cFileName;
            if (name == "." || name == "..") continue;

            std::string full_path = dir.path + name;

            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
                dirs.push_back({full_path + "\\"});
                continue;
            }

            files_scanned++;

            // Get file extents
            HANDLE hFile = CreateFileA(
                full_path.c_str(), 0,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                nullptr, OPEN_EXISTING, 0, nullptr);
            if (hFile == INVALID_HANDLE_VALUE) continue;

            STARTING_VCN_INPUT_BUFFER vcn_input{};
            uint8_t rp_buf[4096]{};
            DWORD bret = 0;

            BOOL ok = DeviceIoControl(hFile, FSCTL_GET_RETRIEVAL_POINTERS,
                &vcn_input, sizeof(vcn_input), rp_buf, sizeof(rp_buf), &bret, nullptr);

            if (ok || GetLastError() == ERROR_MORE_DATA) {
                auto* rp = reinterpret_cast<RETRIEVAL_POINTERS_BUFFER*>(rp_buf);
                for (DWORD e = 0; e < rp->ExtentCount; ++e) {
                    int64_t lcn = rp->Extents[e].Lcn.QuadPart;
                    if (lcn < 0) continue;

                    int64_t extent_clusters;
                    if (e == 0) {
                        extent_clusters = rp->Extents[0].NextVcn.QuadPart -
                            rp->StartingVcn.QuadPart;
                    } else {
                        extent_clusters = rp->Extents[e].NextVcn.QuadPart -
                            rp->Extents[e - 1].NextVcn.QuadPart;
                    }

                    // Map cluster range to density chunks
                    for (int64_t c = 0; c < extent_clusters; ++c) {
                        uint64_t cluster = static_cast<uint64_t>(lcn + c);
                        if (cluster >= cluster_count) break;
                        uint64_t chunk_idx = cluster / clusters_per_chunk;
                        if (chunk_idx < density.size()) {
                            density[chunk_idx].fragment_count++;
                        }
                    }

                    // Count file in first chunk only
                    uint64_t first_chunk = static_cast<uint64_t>(lcn) / clusters_per_chunk;
                    if (first_chunk < density.size()) {
                        density[first_chunk].file_count++;
                    }
                }
            }

            CloseHandle(hFile);

            if (callback && files_scanned % 100 == 0) {
                SurfaceScanProgress p;
                p.chunks_scanned = files_scanned;
                p.current_status = "Mapping: " + full_path;
                p.percent_complete = 0.0; // Unknown total
                callback(p);
            }
        } while (FindNextFileA(hFind, &fd));

        FindClose(hFind);
    }

    if (callback) {
        SurfaceScanProgress p;
        p.chunks_scanned = files_scanned;
        p.current_status = "File density map complete (" +
            std::to_string(files_scanned) + " files)";
        p.percent_complete = 1.0;
        callback(p);
    }

    running_.store(false);
    return density;
}

} // namespace disktool::core
