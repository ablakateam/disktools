#include <disktool/util/string_utils.h>
#include <cstdio>
#include <cstring>

namespace disktool::util {

std::string FormatHex8(uint8_t value) {
    char buf[4];
    std::snprintf(buf, sizeof(buf), "%02X", value);
    return buf;
}

std::string FormatHex16(uint16_t value) {
    char buf[8];
    std::snprintf(buf, sizeof(buf), "%04X", value);
    return buf;
}

std::string FormatHex64(uint64_t value, int width) {
    char buf[20];
    char fmt[16];
    std::snprintf(fmt, sizeof(fmt), "%%0%dllX", width);
    std::snprintf(buf, sizeof(buf), fmt, value);
    return buf;
}

std::string FormatSize(uint64_t bytes) {
    char buf[32];
    if (bytes >= 1099511627776ULL) {
        std::snprintf(buf, sizeof(buf), "%.2f TB", static_cast<double>(bytes) / 1099511627776.0);
    } else if (bytes >= 1073741824ULL) {
        std::snprintf(buf, sizeof(buf), "%.2f GB", static_cast<double>(bytes) / 1073741824.0);
    } else if (bytes >= 1048576ULL) {
        std::snprintf(buf, sizeof(buf), "%.2f MB", static_cast<double>(bytes) / 1048576.0);
    } else if (bytes >= 1024ULL) {
        std::snprintf(buf, sizeof(buf), "%.2f KB", static_cast<double>(bytes) / 1024.0);
    } else {
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    }
    return buf;
}

std::string FormatNumber(uint64_t value) {
    std::string raw = std::to_string(value);
    std::string result;
    int count = 0;
    for (int i = static_cast<int>(raw.size()) - 1; i >= 0; --i) {
        if (count > 0 && count % 3 == 0) {
            result = ',' + result;
        }
        result = raw[i] + result;
        ++count;
    }
    return result;
}

std::string FormatFileTime(const FILETIME& ft) {
    FILETIME local_ft;
    FileTimeToLocalFileTime(&ft, &local_ft);
    SYSTEMTIME st;
    FileTimeToSystemTime(&local_ft, &st);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
    return buf;
}

} // namespace disktool::util
