#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace disktool::core {

enum class ClusterState : uint8_t {
    Free       = 0,
    Occupied   = 1,
    Fragmented = 2,
    Moving     = 3,
    System     = 4,
};

struct FragmentedFile {
    std::string path;
    uint32_t fragment_count = 0;
    uint64_t size_bytes = 0;
};

struct DefragProgress {
    uint64_t total_clusters = 0;
    uint64_t free_clusters = 0;
    uint64_t fragmented_files = 0;
    uint64_t files_defragmented = 0;
    uint64_t clusters_moved = 0;
    uint64_t files_scanned = 0;
    uint64_t dirs_scanned = 0;
    double percent_complete = 0.0;
    std::string current_file;
    std::string phase;  // "bitmap", "scanning", "defragging", "complete"
};

using ClusterMap = std::vector<ClusterState>;
using DefragProgressCallback = std::function<void(const DefragProgress&)>;

class DefragEngine {
public:
    explicit DefragEngine(char drive_letter);
    ~DefragEngine();

    bool Analyze(DefragProgressCallback progress_cb = nullptr);
    const ClusterMap& GetClusterMap() const;
    uint64_t TotalClusters() const { return total_clusters_; }
    uint64_t FreeClusters() const { return free_clusters_; }
    uint32_t BytesPerCluster() const { return bytes_per_cluster_; }
    const std::vector<FragmentedFile>& GetFragmentedFiles() const { return fragmented_files_; }

    void Defragment(DefragProgressCallback progress_cb);
    void RequestStop();
    bool IsRunning() const;

private:
    bool LoadVolumeBitmap(DefragProgressCallback progress_cb);
    bool ScanFragmentation(DefragProgressCallback progress_cb);

    char drive_letter_;
    HANDLE volume_handle_ = INVALID_HANDLE_VALUE;
    ClusterMap cluster_map_;
    std::vector<FragmentedFile> fragmented_files_;
    uint64_t total_clusters_ = 0;
    uint64_t free_clusters_ = 0;
    uint32_t bytes_per_cluster_ = 0;
    std::atomic<bool> stop_requested_{false};
    std::atomic<bool> running_{false};
};

} // namespace disktool::core
