#include <disktool/core/file_ops.h>
#include <disktool/util/string_utils.h>
#include <algorithm>

namespace disktool::core {

std::vector<FileEntry> ListDirectory(const std::string& path) {
    std::vector<FileEntry> entries;

    std::string search_path = path;
    if (!search_path.empty() && search_path.back() != '\\') {
        search_path += '\\';
    }
    search_path += '*';

    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(search_path.c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return entries;

    do {
        std::string name = fd.cFileName;
        if (name == ".") continue;

        FileEntry entry;
        entry.name = name;
        entry.is_directory = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        entry.is_hidden = (fd.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) != 0;
        entry.is_system = (fd.dwFileAttributes & FILE_ATTRIBUTE_SYSTEM) != 0;
        entry.is_readonly = (fd.dwFileAttributes & FILE_ATTRIBUTE_READONLY) != 0;
        entry.last_modified = fd.ftLastWriteTime;

        std::string base = path;
        if (!base.empty() && base.back() != '\\') base += '\\';
        entry.full_path = base + name;

        if (entry.is_directory) {
            entry.size = 0;
            entry.formatted_size = "<DIR>";
        } else {
            entry.size = (static_cast<uint64_t>(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;
            entry.formatted_size = util::FormatSize(entry.size);
        }

        // Format date
        SYSTEMTIME st;
        FILETIME local_ft;
        FileTimeToLocalFileTime(&fd.ftLastWriteTime, &local_ft);
        FileTimeToSystemTime(&local_ft, &st);
        char date_buf[32];
        std::snprintf(date_buf, sizeof(date_buf), "%04d-%02d-%02d %02d:%02d",
            st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
        entry.formatted_date = date_buf;

        entries.push_back(std::move(entry));
    } while (FindNextFileA(hFind, &fd));

    FindClose(hFind);

    // Sort: ".." first, then directories alphabetically, then files alphabetically
    std::sort(entries.begin(), entries.end(), [](const FileEntry& a, const FileEntry& b) {
        if (a.name == ".." && b.name == "..") return false;
        if (a.name == "..") return true;
        if (b.name == "..") return false;
        if (a.is_directory != b.is_directory) return a.is_directory;
        return _stricmp(a.name.c_str(), b.name.c_str()) < 0;
    });

    return entries;
}

bool CopyFileWithProgress(const std::string& src, const std::string& dst, ProgressCallback cb) {
    if (!cb) {
        return CopyFileA(src.c_str(), dst.c_str(), FALSE) != 0;
    }

    struct CallbackData {
        ProgressCallback* cb;
    };
    CallbackData data{&cb};

    auto progress_routine = [](
        LARGE_INTEGER TotalFileSize,
        LARGE_INTEGER TotalBytesTransferred,
        LARGE_INTEGER /*StreamSize*/,
        LARGE_INTEGER /*StreamBytesTransferred*/,
        DWORD /*dwStreamNumber*/,
        DWORD /*dwCallbackReason*/,
        HANDLE /*hSourceFile*/,
        HANDLE /*hDestinationFile*/,
        LPVOID lpData
    ) -> DWORD {
        auto* d = static_cast<CallbackData*>(lpData);
        (*d->cb)(TotalBytesTransferred.QuadPart, TotalFileSize.QuadPart);
        return PROGRESS_CONTINUE;
    };

    return CopyFileExA(src.c_str(), dst.c_str(), progress_routine, &data, nullptr, 0) != 0;
}

bool MoveFileOp(const std::string& src, const std::string& dst) {
    return MoveFileExA(src.c_str(), dst.c_str(), MOVEFILE_COPY_ALLOWED | MOVEFILE_REPLACE_EXISTING) != 0;
}

bool DeleteFileOp(const std::string& path) {
    DWORD attrs = GetFileAttributesA(path.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) return false;

    if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
        return RemoveDirectoryA(path.c_str()) != 0;
    }
    return DeleteFileA(path.c_str()) != 0;
}

bool CreateDirectoryOp(const std::string& path) {
    return CreateDirectoryA(path.c_str(), nullptr) != 0;
}

bool RenameOp(const std::string& old_path, const std::string& new_path) {
    return MoveFileA(old_path.c_str(), new_path.c_str()) != 0;
}

std::string ParentPath(const std::string& path) {
    if (path.empty()) return path;

    std::string p = path;
    // Remove trailing backslash
    while (p.size() > 1 && p.back() == '\\') {
        p.pop_back();
    }

    // Check if we're at a drive root like "C:"
    if (p.size() == 2 && p[1] == ':') return "";

    auto pos = p.find_last_of('\\');
    if (pos == std::string::npos) return "";
    if (pos == 2 && p[1] == ':') return p.substr(0, 3); // "C:\"
    return p.substr(0, pos);
}

std::vector<std::string> GetDriveRoots() {
    std::vector<std::string> roots;
    DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if (mask & (1u << i)) {
            roots.push_back(std::string(1, 'A' + i) + ":\\");
        }
    }
    return roots;
}

} // namespace disktool::core
