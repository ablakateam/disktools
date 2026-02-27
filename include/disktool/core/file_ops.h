#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace disktool::core {

struct FileEntry {
    std::string name;
    std::string full_path;
    uint64_t size = 0;
    bool is_directory = false;
    bool is_hidden = false;
    bool is_system = false;
    bool is_readonly = false;
    FILETIME last_modified = {};
    std::string formatted_date;
    std::string formatted_size;
};

std::vector<FileEntry> ListDirectory(const std::string& path);

using ProgressCallback = std::function<void(uint64_t bytes_done, uint64_t bytes_total)>;

bool CopyFileWithProgress(const std::string& src, const std::string& dst, ProgressCallback cb = nullptr);
bool MoveFileOp(const std::string& src, const std::string& dst);
bool DeleteFileOp(const std::string& path);
bool CreateDirectoryOp(const std::string& path);
bool RenameOp(const std::string& old_path, const std::string& new_path);
std::string ParentPath(const std::string& path);
std::vector<std::string> GetDriveRoots();

} // namespace disktool::core
