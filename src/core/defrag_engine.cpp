#include <disktool/core/defrag_engine.h>
#include <winioctl.h>
#include <string>
#include <algorithm>

namespace disktool::core {

DefragEngine::DefragEngine(char drive_letter)
    : drive_letter_(drive_letter) {}

DefragEngine::~DefragEngine() {
    RequestStop();
    // Wait for any running operation to finish before closing handles
    while (running_.load()) {
        Sleep(10);
    }
    if (volume_handle_ != INVALID_HANDLE_VALUE) {
        CloseHandle(volume_handle_);
        volume_handle_ = INVALID_HANDLE_VALUE;
    }
}

bool DefragEngine::Analyze(DefragProgressCallback progress_cb) {
    running_.store(true);
    stop_requested_.store(false);

    // Open volume
    std::string vol_path = std::string("\\\\.\\") + drive_letter_ + ":";
    volume_handle_ = CreateFileA(
        vol_path.c_str(),
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr,
        OPEN_EXISTING,
        0,
        nullptr
    );
    if (volume_handle_ == INVALID_HANDLE_VALUE) {
        running_.store(false);
        return false;
    }

    // Get cluster info
    DWORD sectors_per_cluster = 0, bytes_per_sector = 0;
    DWORD free_clusters_dw = 0, total_clusters_dw = 0;
    std::string root = std::string(1, drive_letter_) + ":\\";

    if (GetDiskFreeSpaceA(root.c_str(), &sectors_per_cluster,
            &bytes_per_sector, &free_clusters_dw, &total_clusters_dw)) {
        bytes_per_cluster_ = sectors_per_cluster * bytes_per_sector;
        total_clusters_ = total_clusters_dw;
        free_clusters_ = free_clusters_dw;
    }

    // Report: starting bitmap phase
    if (progress_cb) {
        DefragProgress p;
        p.phase = "bitmap";
        p.percent_complete = 0.0;
        p.current_file = "Reading volume bitmap...";
        progress_cb(p);
    }

    if (!LoadVolumeBitmap(progress_cb)) {
        running_.store(false);
        return false;
    }

    // Report: starting scan phase
    if (progress_cb) {
        DefragProgress p;
        p.phase = "scanning";
        p.percent_complete = 0.0;
        p.total_clusters = total_clusters_;
        p.free_clusters = free_clusters_;
        p.current_file = "Scanning files for fragmentation...";
        progress_cb(p);
    }

    if (!ScanFragmentation(progress_cb)) {
        running_.store(false);
        return false;
    }

    // Report: complete
    if (progress_cb) {
        DefragProgress p;
        p.phase = "analyzed";
        p.percent_complete = 1.0;
        p.total_clusters = total_clusters_;
        p.free_clusters = free_clusters_;
        p.fragmented_files = fragmented_files_.size();
        p.current_file = "Analysis complete";
        progress_cb(p);
    }

    running_.store(false);
    return true;
}

const ClusterMap& DefragEngine::GetClusterMap() const {
    return cluster_map_;
}

bool DefragEngine::LoadVolumeBitmap(DefragProgressCallback progress_cb) {
    if (volume_handle_ == INVALID_HANDLE_VALUE) return false;

    STARTING_LCN_INPUT_BUFFER start_lcn{};
    start_lcn.StartingLcn.QuadPart = 0;

    // Start with 1MB buffer, grow if needed
    DWORD buf_size = 1024 * 1024;
    std::vector<uint8_t> buf;

    while (true) {
        buf.resize(buf_size);
        DWORD bytes_returned = 0;

        BOOL result = DeviceIoControl(
            volume_handle_,
            FSCTL_GET_VOLUME_BITMAP,
            &start_lcn, sizeof(start_lcn),
            buf.data(), buf_size,
            &bytes_returned,
            nullptr
        );

        if (result) break;

        DWORD err = GetLastError();
        if (err == ERROR_MORE_DATA) {
            buf_size *= 2;
            if (buf_size > 256 * 1024 * 1024) return false;
            continue;
        }
        return false;
    }

    // Parse bitmap
    auto* bitmap = reinterpret_cast<VOLUME_BITMAP_BUFFER*>(buf.data());
    uint64_t bitmap_size = bitmap->BitmapSize.QuadPart;

    cluster_map_.resize(bitmap_size, ClusterState::Free);
    total_clusters_ = bitmap_size;
    free_clusters_ = 0;

    const uint8_t* bits = bitmap->Buffer;
    uint64_t report_interval = std::max<uint64_t>(bitmap_size / 100, 1);

    for (uint64_t i = 0; i < bitmap_size; ++i) {
        bool occupied = (bits[i / 8] >> (i % 8)) & 1;
        cluster_map_[i] = occupied ? ClusterState::Occupied : ClusterState::Free;
        if (!occupied) free_clusters_++;

        // Report progress during bitmap parsing
        if (progress_cb && (i % report_interval == 0)) {
            DefragProgress p;
            p.phase = "bitmap";
            p.percent_complete = static_cast<double>(i) / bitmap_size;
            p.total_clusters = bitmap_size;
            p.current_file = "Reading bitmap: " + std::to_string(i / 1000) + "k / " +
                std::to_string(bitmap_size / 1000) + "k clusters";
            progress_cb(p);
        }
    }

    return true;
}

bool DefragEngine::ScanFragmentation(DefragProgressCallback progress_cb) {
    fragmented_files_.clear();

    std::string root = std::string(1, drive_letter_) + ":\\";

    struct DirEntry { std::string path; };
    std::vector<DirEntry> dirs_to_scan;
    dirs_to_scan.push_back({root});

    uint64_t files_scanned = 0;
    uint64_t dirs_scanned = 0;

    while (!dirs_to_scan.empty() && !stop_requested_.load()) {
        auto dir = dirs_to_scan.back();
        dirs_to_scan.pop_back();
        dirs_scanned++;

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
                dirs_to_scan.push_back({full_path + "\\"});
                continue;
            }

            files_scanned++;

            // Report progress every 50 files
            if (progress_cb && (files_scanned % 50 == 0)) {
                DefragProgress p;
                p.phase = "scanning";
                p.files_scanned = files_scanned;
                p.dirs_scanned = dirs_scanned;
                p.fragmented_files = fragmented_files_.size();
                p.total_clusters = total_clusters_;
                p.free_clusters = free_clusters_;
                p.current_file = full_path;
                progress_cb(p);
            }

            // Check file fragmentation
            HANDLE hFile = CreateFileA(
                full_path.c_str(),
                0,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                nullptr,
                OPEN_EXISTING,
                0,
                nullptr
            );
            if (hFile == INVALID_HANDLE_VALUE) continue;

            STARTING_VCN_INPUT_BUFFER vcn_input{};
            vcn_input.StartingVcn.QuadPart = 0;

            uint8_t rp_buf[4096]{};
            DWORD bytes_returned = 0;

            BOOL ok = DeviceIoControl(
                hFile,
                FSCTL_GET_RETRIEVAL_POINTERS,
                &vcn_input, sizeof(vcn_input),
                rp_buf, sizeof(rp_buf),
                &bytes_returned,
                nullptr
            );

            if (ok || GetLastError() == ERROR_MORE_DATA) {
                auto* rp = reinterpret_cast<RETRIEVAL_POINTERS_BUFFER*>(rp_buf);
                if (rp->ExtentCount > 1) {
                    FragmentedFile ff;
                    ff.path = full_path;
                    ff.fragment_count = rp->ExtentCount;
                    ff.size_bytes =
                        (static_cast<uint64_t>(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;

                    fragmented_files_.push_back(std::move(ff));

                    for (DWORD e = 0; e < rp->ExtentCount; ++e) {
                        int64_t lcn = rp->Extents[e].Lcn.QuadPart;
                        if (lcn < 0) continue;

                        int64_t next_vcn;
                        if (e == 0) {
                            next_vcn = rp->Extents[0].NextVcn.QuadPart - rp->StartingVcn.QuadPart;
                        } else {
                            next_vcn = rp->Extents[e].NextVcn.QuadPart -
                                       rp->Extents[e - 1].NextVcn.QuadPart;
                        }

                        for (int64_t c = 0; c < next_vcn && (lcn + c) < static_cast<int64_t>(cluster_map_.size()); ++c) {
                            cluster_map_[lcn + c] = ClusterState::Fragmented;
                        }
                    }
                }
            }

            CloseHandle(hFile);
        } while (FindNextFileA(hFind, &fd));

        FindClose(hFind);
    }

    // Sort by fragment count (most fragmented first)
    std::sort(fragmented_files_.begin(), fragmented_files_.end(),
        [](const FragmentedFile& a, const FragmentedFile& b) {
            return a.fragment_count > b.fragment_count;
        });

    return true;
}

void DefragEngine::Defragment(DefragProgressCallback progress_cb) {
    running_.store(true);
    stop_requested_.store(false);

    // Reopen volume with write access for FSCTL_MOVE_FILE
    if (volume_handle_ != INVALID_HANDLE_VALUE) {
        CloseHandle(volume_handle_);
    }

    std::string vol_path = std::string("\\\\.\\") + drive_letter_ + ":";
    volume_handle_ = CreateFileA(
        vol_path.c_str(),
        GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr,
        OPEN_EXISTING,
        0,
        nullptr
    );

    if (volume_handle_ == INVALID_HANDLE_VALUE) {
        running_.store(false);
        return;
    }

    DefragProgress progress;
    progress.total_clusters = total_clusters_;
    progress.free_clusters = free_clusters_;
    progress.fragmented_files = fragmented_files_.size();
    progress.phase = "defragging";

    uint64_t total_files = fragmented_files_.size();
    uint64_t files_done = 0;

    for (auto& ff : fragmented_files_) {
        if (stop_requested_.load()) break;

        progress.current_file = ff.path;
        progress.percent_complete = total_files > 0
            ? static_cast<double>(files_done) / total_files : 0.0;
        progress.phase = "defragging";
        if (progress_cb) progress_cb(progress);

        HANDLE hFile = CreateFileA(
            ff.path.c_str(),
            GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr,
            OPEN_EXISTING,
            0,
            nullptr
        );
        if (hFile == INVALID_HANDLE_VALUE) {
            files_done++;
            continue;
        }

        STARTING_VCN_INPUT_BUFFER vcn_input{};
        uint8_t rp_buf[4096]{};
        DWORD bytes_returned = 0;

        if (!DeviceIoControl(hFile, FSCTL_GET_RETRIEVAL_POINTERS,
                &vcn_input, sizeof(vcn_input), rp_buf, sizeof(rp_buf),
                &bytes_returned, nullptr)) {
            CloseHandle(hFile);
            files_done++;
            continue;
        }

        auto* rp = reinterpret_cast<RETRIEVAL_POINTERS_BUFFER*>(rp_buf);
        if (rp->ExtentCount <= 1) {
            CloseHandle(hFile);
            files_done++;
            continue;
        }

        uint64_t total_clusters_needed = 0;
        if (rp->ExtentCount > 0) {
            total_clusters_needed = rp->Extents[rp->ExtentCount - 1].NextVcn.QuadPart;
        }

        uint64_t free_start = 0;
        uint64_t free_run = 0;
        bool found = false;

        for (uint64_t c = 0; c < cluster_map_.size(); ++c) {
            if (cluster_map_[c] == ClusterState::Free) {
                if (free_run == 0) free_start = c;
                free_run++;
                if (free_run >= total_clusters_needed) {
                    found = true;
                    break;
                }
            } else {
                free_run = 0;
            }
        }

        if (found) {
            MOVE_FILE_DATA move_data{};
            move_data.FileHandle = hFile;
            move_data.StartingVcn.QuadPart = 0;
            move_data.StartingLcn.QuadPart = free_start;
            move_data.ClusterCount = static_cast<DWORD>(total_clusters_needed);

            DWORD move_bytes = 0;
            if (DeviceIoControl(volume_handle_, FSCTL_MOVE_FILE,
                    &move_data, sizeof(move_data), nullptr, 0,
                    &move_bytes, nullptr)) {
                for (DWORD e = 0; e < rp->ExtentCount; ++e) {
                    int64_t lcn = rp->Extents[e].Lcn.QuadPart;
                    if (lcn < 0) continue;

                    int64_t count;
                    if (e == 0) {
                        count = rp->Extents[0].NextVcn.QuadPart;
                    } else {
                        count = rp->Extents[e].NextVcn.QuadPart -
                                rp->Extents[e - 1].NextVcn.QuadPart;
                    }

                    for (int64_t c = 0; c < count &&
                         (lcn + c) < static_cast<int64_t>(cluster_map_.size()); ++c) {
                        cluster_map_[lcn + c] = ClusterState::Free;
                    }
                }

                for (uint64_t c = 0; c < total_clusters_needed &&
                     (free_start + c) < cluster_map_.size(); ++c) {
                    cluster_map_[free_start + c] = ClusterState::Occupied;
                }

                progress.files_defragmented++;
                progress.clusters_moved += total_clusters_needed;
            }
        }

        CloseHandle(hFile);
        files_done++;
    }

    progress.percent_complete = 1.0;
    progress.current_file = "Complete";
    progress.phase = "complete";
    if (progress_cb) progress_cb(progress);

    running_.store(false);
}

void DefragEngine::RequestStop() {
    stop_requested_.store(true);
}

bool DefragEngine::IsRunning() const {
    return running_.load();
}

} // namespace disktool::core
