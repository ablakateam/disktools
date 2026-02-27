#pragma once

#include <string>
#include <cstdint>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace disktool::util {

std::string FormatHex8(uint8_t value);
std::string FormatHex16(uint16_t value);
std::string FormatHex64(uint64_t value, int width = 8);
std::string FormatSize(uint64_t bytes);
std::string FormatNumber(uint64_t value);
std::string FormatFileTime(const FILETIME& ft);

} // namespace disktool::util
