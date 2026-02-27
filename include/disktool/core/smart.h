#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace disktool::core {

struct SmartAttribute {
    uint8_t id = 0;
    std::string name;
    uint8_t current_value = 0;
    uint8_t worst_value = 0;
    uint8_t threshold = 0;
    uint64_t raw_value = 0;
    bool is_prefail = false;   // Pre-fail attribute (critical)
    bool is_failing = false;   // Current value <= threshold
};

enum class DriveHealthStatus {
    Good,
    Warning,
    Critical,
    Unknown,
};

struct SmartInfo {
    bool smart_supported = false;
    bool smart_enabled = false;
    DriveHealthStatus overall_health = DriveHealthStatus::Unknown;
    std::string model;
    std::string serial;
    std::string firmware;
    uint64_t power_on_hours = 0;
    int temperature_c = 0;
    int reallocated_sectors = 0;
    int pending_sectors = 0;
    std::vector<SmartAttribute> attributes;
};

// Read SMART data from a physical drive (e.g., drive_number = 0 for PhysicalDrive0)
SmartInfo ReadSmartData(int physical_drive_number);

// Get human-readable name for a SMART attribute ID
std::string GetSmartAttributeName(uint8_t id);

// Get overall health string
std::string HealthStatusString(DriveHealthStatus status);

} // namespace disktool::core
