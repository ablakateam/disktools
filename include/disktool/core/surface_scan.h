#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace disktool::core {

enum class SectorHealth : uint8_t {
    Untested = 0,
    Good     = 1,   // < 10ms per chunk
    Normal   = 2,   // < 50ms
    Slow     = 3,   // < 200ms
    VerySlow = 4,   // < 1000ms
    Bad      = 5,   // failed or >= 1000ms
};

struct SurfaceScanProgress {
    uint64_t total_chunks = 0;
    uint64_t chunks_scanned = 0;
    uint64_t good_count = 0;
    uint64_t normal_count = 0;
    uint64_t slow_count = 0;
    uint64_t very_slow_count = 0;
    uint64_t bad_count = 0;
    double percent_complete = 0.0;
    std::string current_status;
    double current_speed_mbps = 0.0;
    double avg_latency_ms = 0.0;
};

using SurfaceScanCallback = std::function<void(const SurfaceScanProgress&)>;
using SectorMap = std::vector<SectorHealth>;

// File density entry: how many file extents overlap a given region
struct FileDensityEntry {
    uint64_t file_count = 0;
    uint64_t fragment_count = 0;
};
using FileDensityMap = std::vector<FileDensityEntry>;

class SurfaceScanner {
public:
    explicit SurfaceScanner(const std::string& drive_path);
    ~SurfaceScanner();

    // Surface scan
    void StartScan(SurfaceScanCallback callback);
    void RequestStop();
    void RequestPause();
    void Resume();
    bool IsRunning() const;
    bool IsPaused() const;

    const SectorMap& GetSectorMap() const;
    uint64_t TotalChunks() const { return total_chunks_; }
    uint64_t TotalSectors() const { return total_sectors_; }
    uint32_t SectorSize() const { return sector_size_; }
    uint32_t ChunkSectors() const { return chunk_sectors_; }

    // Sector repair: write zeros to remap bad sectors
    bool RepairSector(uint64_t sector_index);
    int RepairBadSectors(SurfaceScanCallback callback);

    // File density map (for logical volumes like "\\.\C:")
    FileDensityMap BuildFileDensityMap(char drive_letter, SurfaceScanCallback callback);

private:
    std::string drive_path_;
    HANDLE drive_handle_ = INVALID_HANDLE_VALUE;
    SectorMap sector_map_;
    uint64_t total_sectors_ = 0;
    uint64_t total_chunks_ = 0;
    uint32_t sector_size_ = 512;
    uint32_t chunk_sectors_ = 2048;  // 1MB per chunk at 512 bytes/sector
    std::atomic<bool> stop_requested_{false};
    std::atomic<bool> pause_requested_{false};
    std::atomic<bool> running_{false};
};

} // namespace disktool::core
