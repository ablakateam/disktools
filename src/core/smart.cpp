#include <disktool/core/smart.h>
#include <winioctl.h>

#include <cstring>
#include <algorithm>

// SMART IOCTL constants (in case MinGW headers don't define them)
#ifndef SMART_GET_VERSION
#define SMART_GET_VERSION        CTL_CODE(IOCTL_DISK_BASE, 0x0020, METHOD_BUFFERED, FILE_READ_ACCESS)
#endif
#ifndef SMART_RCV_DRIVE_DATA
#define SMART_RCV_DRIVE_DATA     CTL_CODE(IOCTL_DISK_BASE, 0x0022, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS)
#endif

// ATA command bytes
#define ATA_SMART_CMD           0xB0
#define ATA_IDENTIFY_CMD        0xEC
#define SMART_READ_ATTRIBUTES   0xD0
#define SMART_READ_THRESHOLDS   0xD1
#define SMART_CYL_LOW           0x4F
#define SMART_CYL_HIGH          0xC2

// Buffer size for SMART data (header + 512 bytes data)
#define SMART_BUFFER_SIZE       (sizeof(SENDCMDOUTPARAMS) + 512 - 1)

namespace disktool::core {

std::string GetSmartAttributeName(uint8_t id) {
    switch (id) {
        case 1:   return "Read Error Rate";
        case 2:   return "Throughput Performance";
        case 3:   return "Spin-Up Time";
        case 4:   return "Start/Stop Count";
        case 5:   return "Reallocated Sectors";
        case 7:   return "Seek Error Rate";
        case 8:   return "Seek Time Performance";
        case 9:   return "Power-On Hours";
        case 10:  return "Spin Retry Count";
        case 11:  return "Recalibration Retries";
        case 12:  return "Power Cycle Count";
        case 170: return "Available Reserved Space";
        case 171: return "SSD Program Fail Count";
        case 172: return "SSD Erase Fail Count";
        case 173: return "SSD Wear Leveling";
        case 174: return "Unexpected Power Loss";
        case 175: return "Power Loss Protection";
        case 176: return "Erase Fail Count";
        case 177: return "Wear Range Delta";
        case 179: return "Used Reserved Block Count";
        case 180: return "Unused Reserved Block Count";
        case 181: return "Program Fail Count Total";
        case 182: return "Erase Fail Count Total";
        case 183: return "SATA Downshift Error";
        case 184: return "End-to-End Error";
        case 187: return "Reported Uncorrectable";
        case 188: return "Command Timeout";
        case 189: return "High Fly Writes";
        case 190: return "Airflow Temperature";
        case 191: return "G-Sense Error Rate";
        case 192: return "Power-Off Retract";
        case 193: return "Load/Unload Cycles";
        case 194: return "Temperature";
        case 195: return "Hardware ECC Recovered";
        case 196: return "Reallocation Events";
        case 197: return "Current Pending Sectors";
        case 198: return "Offline Uncorrectable";
        case 199: return "UDMA CRC Error Count";
        case 200: return "Write Error Rate";
        case 201: return "Soft Read Error Rate";
        case 220: return "Disk Shift";
        case 222: return "Loaded Hours";
        case 223: return "Load/Unload Retry Count";
        case 224: return "Load Friction";
        case 226: return "Load-in Time";
        case 230: return "Drive Life Protection";
        case 231: return "SSD Life Left";
        case 232: return "Endurance Remaining";
        case 233: return "Media Wearout Indicator";
        case 234: return "Average Erase Count";
        case 235: return "Good Block Count";
        case 240: return "Head Flying Hours";
        case 241: return "Total LBAs Written";
        case 242: return "Total LBAs Read";
        case 243: return "Total NAND Writes";
        case 249: return "NAND Writes (1GiB)";
        case 254: return "Free Fall Sensor";
        default:  return "Attribute " + std::to_string(id);
    }
}

std::string HealthStatusString(DriveHealthStatus status) {
    switch (status) {
        case DriveHealthStatus::Good:     return "GOOD";
        case DriveHealthStatus::Warning:  return "WARNING";
        case DriveHealthStatus::Critical: return "CRITICAL";
        default:                          return "UNKNOWN";
    }
}

// Helper: swap bytes in ATA identification strings (they come byte-swapped)
static std::string ParseAtaString(const uint8_t* data, int word_count) {
    std::string result;
    result.reserve(word_count * 2);
    for (int i = 0; i < word_count; ++i) {
        char hi = static_cast<char>(data[i * 2 + 1]);
        char lo = static_cast<char>(data[i * 2]);
        if (hi) result += hi;
        if (lo) result += lo;
    }
    // Trim trailing spaces
    while (!result.empty() && result.back() == ' ')
        result.pop_back();
    // Trim leading spaces
    size_t start = result.find_first_not_of(' ');
    if (start != std::string::npos && start > 0)
        result = result.substr(start);
    return result;
}

SmartInfo ReadSmartData(int physical_drive_number) {
    SmartInfo info;

    std::string path = "\\\\.\\PhysicalDrive" + std::to_string(physical_drive_number);
    HANDLE hDrive = CreateFileA(
        path.c_str(),
        GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr,
        OPEN_EXISTING,
        0,
        nullptr
    );
    if (hDrive == INVALID_HANDLE_VALUE) {
        // Try read-only
        hDrive = CreateFileA(
            path.c_str(),
            GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr,
            OPEN_EXISTING,
            0,
            nullptr
        );
        if (hDrive == INVALID_HANDLE_VALUE) return info;
    }

    // Step 1: Check SMART version/support
    GETVERSIONINPARAMS ver{};
    DWORD bytes_returned = 0;
    if (DeviceIoControl(hDrive, SMART_GET_VERSION, nullptr, 0,
            &ver, sizeof(ver), &bytes_returned, nullptr)) {
        info.smart_supported = true;
        info.smart_enabled = (ver.fCapabilities & 1) != 0;
    } else {
        CloseHandle(hDrive);
        return info;
    }

    // Step 2: Read IDENTIFY DEVICE to get model/serial/firmware
    {
        uint8_t in_buf[sizeof(SENDCMDINPARAMS)] = {};
        uint8_t out_buf[sizeof(SENDCMDOUTPARAMS) + 512] = {};

        auto* cmd_in = reinterpret_cast<SENDCMDINPARAMS*>(in_buf);
        cmd_in->cBufferSize = 512;
        cmd_in->irDriveRegs.bCommandReg = ATA_IDENTIFY_CMD;
        cmd_in->irDriveRegs.bDriveHeadReg = 0xA0 | ((physical_drive_number & 1) << 4);
        cmd_in->bDriveNumber = static_cast<BYTE>(physical_drive_number);

        bytes_returned = 0;
        if (DeviceIoControl(hDrive, SMART_RCV_DRIVE_DATA,
                cmd_in, sizeof(SENDCMDINPARAMS),
                out_buf, sizeof(out_buf),
                &bytes_returned, nullptr)) {
            auto* cmd_out = reinterpret_cast<SENDCMDOUTPARAMS*>(out_buf);
            const uint8_t* id_data = cmd_out->bBuffer;

            // Words 10-19: Serial number (20 bytes)
            info.serial = ParseAtaString(id_data + 20, 10);
            // Words 23-26: Firmware revision (8 bytes)
            info.firmware = ParseAtaString(id_data + 46, 4);
            // Words 27-46: Model number (40 bytes)
            info.model = ParseAtaString(id_data + 54, 20);
        }
    }

    // Step 3: Read SMART attributes
    {
        uint8_t in_buf[sizeof(SENDCMDINPARAMS)] = {};
        uint8_t out_buf[sizeof(SENDCMDOUTPARAMS) + 512] = {};

        auto* cmd_in = reinterpret_cast<SENDCMDINPARAMS*>(in_buf);
        cmd_in->cBufferSize = 512;
        cmd_in->irDriveRegs.bFeaturesReg = SMART_READ_ATTRIBUTES;
        cmd_in->irDriveRegs.bCylLowReg = SMART_CYL_LOW;
        cmd_in->irDriveRegs.bCylHighReg = SMART_CYL_HIGH;
        cmd_in->irDriveRegs.bCommandReg = ATA_SMART_CMD;
        cmd_in->irDriveRegs.bDriveHeadReg = 0xA0 | ((physical_drive_number & 1) << 4);
        cmd_in->bDriveNumber = static_cast<BYTE>(physical_drive_number);

        bytes_returned = 0;
        if (!DeviceIoControl(hDrive, SMART_RCV_DRIVE_DATA,
                cmd_in, sizeof(SENDCMDINPARAMS),
                out_buf, sizeof(out_buf),
                &bytes_returned, nullptr)) {
            CloseHandle(hDrive);
            return info;
        }

        auto* cmd_out = reinterpret_cast<SENDCMDOUTPARAMS*>(out_buf);
        const uint8_t* attr_data = cmd_out->bBuffer;

        // Skip 2-byte revision, then parse 30 x 12-byte attribute entries
        const uint8_t* entries = attr_data + 2;
        for (int i = 0; i < 30; ++i) {
            const uint8_t* entry = entries + (i * 12);
            uint8_t attr_id = entry[0];
            if (attr_id == 0) continue;

            SmartAttribute attr;
            attr.id = attr_id;
            attr.name = GetSmartAttributeName(attr_id);
            uint16_t flags = entry[1] | (entry[2] << 8);
            attr.is_prefail = (flags & 0x01) != 0;
            attr.current_value = entry[3];
            attr.worst_value = entry[4];
            // Raw value: 6 bytes (little-endian)
            attr.raw_value = 0;
            for (int b = 5; b >= 0; --b) {
                attr.raw_value = (attr.raw_value << 8) | entry[5 + b];
            }

            // Extract useful info
            if (attr_id == 9)   info.power_on_hours = attr.raw_value;
            if (attr_id == 194) info.temperature_c = static_cast<int>(attr.raw_value & 0xFF);
            if (attr_id == 190 && info.temperature_c == 0)
                info.temperature_c = static_cast<int>(attr.raw_value & 0xFF);
            if (attr_id == 5)   info.reallocated_sectors = static_cast<int>(attr.raw_value);
            if (attr_id == 197) info.pending_sectors = static_cast<int>(attr.raw_value);

            info.attributes.push_back(std::move(attr));
        }
    }

    // Step 4: Read SMART thresholds
    {
        uint8_t in_buf[sizeof(SENDCMDINPARAMS)] = {};
        uint8_t out_buf[sizeof(SENDCMDOUTPARAMS) + 512] = {};

        auto* cmd_in = reinterpret_cast<SENDCMDINPARAMS*>(in_buf);
        cmd_in->cBufferSize = 512;
        cmd_in->irDriveRegs.bFeaturesReg = SMART_READ_THRESHOLDS;
        cmd_in->irDriveRegs.bCylLowReg = SMART_CYL_LOW;
        cmd_in->irDriveRegs.bCylHighReg = SMART_CYL_HIGH;
        cmd_in->irDriveRegs.bCommandReg = ATA_SMART_CMD;
        cmd_in->irDriveRegs.bDriveHeadReg = 0xA0 | ((physical_drive_number & 1) << 4);
        cmd_in->bDriveNumber = static_cast<BYTE>(physical_drive_number);

        bytes_returned = 0;
        if (DeviceIoControl(hDrive, SMART_RCV_DRIVE_DATA,
                cmd_in, sizeof(SENDCMDINPARAMS),
                out_buf, sizeof(out_buf),
                &bytes_returned, nullptr)) {
            auto* cmd_out = reinterpret_cast<SENDCMDOUTPARAMS*>(out_buf);
            const uint8_t* thresh_data = cmd_out->bBuffer;

            // Skip 2-byte revision, then parse 30 x 12-byte threshold entries
            const uint8_t* entries = thresh_data + 2;
            for (int i = 0; i < 30; ++i) {
                const uint8_t* entry = entries + (i * 12);
                uint8_t attr_id = entry[0];
                uint8_t threshold = entry[1];
                if (attr_id == 0) continue;

                for (auto& attr : info.attributes) {
                    if (attr.id == attr_id) {
                        attr.threshold = threshold;
                        if (threshold > 0 && attr.current_value <= threshold) {
                            attr.is_failing = true;
                        }
                        break;
                    }
                }
            }
        }
    }

    CloseHandle(hDrive);

    // Determine overall health
    bool any_failing = false;
    bool any_warning = false;
    for (const auto& attr : info.attributes) {
        if (attr.is_failing && attr.is_prefail) {
            any_failing = true;
        }
        // Warning: critical attributes with non-zero raw values
        if ((attr.id == 5 || attr.id == 197 || attr.id == 198) && attr.raw_value > 0) {
            any_warning = true;
        }
        // Spin retry count
        if (attr.id == 10 && attr.raw_value > 0) any_warning = true;
    }

    if (any_failing)
        info.overall_health = DriveHealthStatus::Critical;
    else if (any_warning)
        info.overall_health = DriveHealthStatus::Warning;
    else if (!info.attributes.empty())
        info.overall_health = DriveHealthStatus::Good;

    return info;
}

} // namespace disktool::core
