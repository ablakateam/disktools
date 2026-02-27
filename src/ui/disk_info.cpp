#include <disktool/ui/disk_info.h>
#include <disktool/ui/theme.h>
#include <disktool/core/drive_enum.h>
#include <disktool/core/disk_io.h>
#include <disktool/util/string_utils.h>

#include <ftxui/component/component.hpp>
#include <ftxui/dom/elements.hpp>

namespace disktool::ui {

using namespace ftxui;

static std::string VolumeTypeStr(core::VolumeType t) {
    switch (t) {
        case core::VolumeType::Fixed:     return "Fixed";
        case core::VolumeType::Removable: return "Removable";
        case core::VolumeType::Remote:    return "Network";
        case core::VolumeType::CDROM:     return "CD-ROM";
        case core::VolumeType::RAMDisk:   return "RAMDisk";
        default:                          return "Unknown";
    }
}

ftxui::Component CreateDiskInfoTab() {
    struct State {
        std::vector<core::PhysicalDrive> physical;
        std::vector<core::LogicalVolume> logical;
        std::vector<std::string> entries;
        int selected = 0;
        bool is_physical = false; // whether current selection is physical drive
        int physical_count = 0;
    };

    auto state = std::make_shared<State>();

    // Populate drives
    auto refresh = [state]() {
        state->physical = core::EnumeratePhysicalDrives();
        state->logical = core::EnumerateLogicalVolumes();
        state->entries.clear();

        for (auto& d : state->physical) {
            state->entries.push_back(
                " [PHY] Drive " + std::to_string(d.index) + " - " +
                d.model + " (" + util::FormatSize(d.size_bytes) + ")");
        }
        for (auto& v : state->logical) {
            std::string label = v.label.empty() ? "" : " " + v.label;
            state->entries.push_back(
                " [" + std::string(1, v.drive_letter) + ":]  " +
                v.filesystem + label + " (" + util::FormatSize(v.total_bytes) + ")");
        }
        state->physical_count = static_cast<int>(state->physical.size());
    };

    refresh();

    auto menu = Menu(&state->entries, &state->selected);

    auto renderer = Renderer(menu, [state, menu] {
        // Build details panel based on selection
        Elements details;

        int sel = state->selected;
        if (sel < state->physical_count && sel >= 0) {
            // Physical drive selected
            auto& d = state->physical[sel];
            details.push_back(text(" Physical Drive Details ") | bold | color(theme::kTextAmber));
            details.push_back(separator() | color(theme::kBorderColor));
            details.push_back(text("  Device:       " + d.path) | color(theme::kTextGreen));
            details.push_back(text("  Model:        " + d.model) | color(theme::kTextGreen));
            details.push_back(text("  Total Size:   " + util::FormatSize(d.size_bytes)) | color(theme::kTextGreen));

            // Try to get geometry
            if (auto handle = core::DiskHandle::Open(d.path)) {
                if (auto geo = handle->GetGeometry()) {
                    details.push_back(text("") );
                    details.push_back(text("  Geometry ") | bold | color(theme::kTextAmber));
                    details.push_back(separator() | color(theme::kBorderColor));
                    details.push_back(text("  Sector Size:    " + std::to_string(geo->bytes_per_sector) + " bytes") | color(theme::kTextGreen));
                    details.push_back(text("  Total Sectors:  " + util::FormatNumber(geo->total_sectors)) | color(theme::kTextGreen));
                    details.push_back(text("  Cylinders:      " + util::FormatNumber(geo->cylinders)) | color(theme::kTextGreen));
                    details.push_back(text("  Tracks/Cyl:     " + std::to_string(geo->tracks_per_cylinder)) | color(theme::kTextGreen));
                    details.push_back(text("  Sectors/Track:  " + std::to_string(geo->sectors_per_track)) | color(theme::kTextGreen));
                }
            }
        } else {
            int li = sel - state->physical_count;
            if (li >= 0 && li < static_cast<int>(state->logical.size())) {
                auto& v = state->logical[li];
                details.push_back(text(" Volume Details ") | bold | color(theme::kTextAmber));
                details.push_back(separator() | color(theme::kBorderColor));
                details.push_back(text("  Drive Letter:   " + std::string(1, v.drive_letter) + ":") | color(theme::kTextGreen));
                details.push_back(text("  Label:          " + (v.label.empty() ? "(none)" : v.label)) | color(theme::kTextGreen));
                details.push_back(text("  File System:    " + v.filesystem) | color(theme::kTextGreen));
                details.push_back(text("  Type:           " + VolumeTypeStr(v.type)) | color(theme::kTextGreen));
                details.push_back(text("") );
                details.push_back(text("  Size ") | bold | color(theme::kTextAmber));
                details.push_back(separator() | color(theme::kBorderColor));
                details.push_back(text("  Total:          " + util::FormatSize(v.total_bytes)) | color(theme::kTextGreen));
                details.push_back(text("  Free:           " + util::FormatSize(v.free_bytes)) | color(theme::kTextGreen));

                double used_pct = 0;
                if (v.total_bytes > 0) {
                    used_pct = static_cast<double>(v.total_bytes - v.free_bytes) / v.total_bytes;
                }
                details.push_back(text("") );
                details.push_back(hbox({
                    text("  Used: ") | color(theme::kTextGreen),
                    gauge(used_pct) | color(theme::kTextAmber) | flex,
                    text(" " + std::to_string(static_cast<int>(used_pct * 100)) + "%") | color(theme::kTextBright),
                }));

                details.push_back(text("") );
                details.push_back(text("  Disk Layout ") | bold | color(theme::kTextAmber));
                details.push_back(separator() | color(theme::kBorderColor));
                details.push_back(text("  Sector Size:    " + std::to_string(v.bytes_per_sector) + " bytes") | color(theme::kTextGreen));
                details.push_back(text("  Cluster Size:   " + std::to_string(v.bytes_per_sector * v.sectors_per_cluster) + " bytes") | color(theme::kTextGreen));
                details.push_back(text("  Sect/Cluster:   " + std::to_string(v.sectors_per_cluster)) | color(theme::kTextGreen));
                details.push_back(text("  Total Clusters: " + util::FormatNumber(v.total_clusters)) | color(theme::kTextGreen));
                details.push_back(text("  Free Clusters:  " + util::FormatNumber(v.free_clusters)) | color(theme::kTextGreen));
            }
        }

        if (details.empty()) {
            details.push_back(text("  Select a drive to view details") | color(theme::kTextGreen));
        }

        return hbox({
            // Left panel: drive list
            vbox({
                text(" Drives ") | bold | color(theme::kTextBright),
                separator() | color(theme::kBorderColor),
                menu->Render() | vscroll_indicator | frame | flex,
            }) | border | color(theme::kBorderColor) | size(WIDTH, EQUAL, 45),
            // Right panel: details
            vbox(std::move(details)) | border | color(theme::kBorderColor) | flex,
        }) | bgcolor(theme::kBackground);
    });

    return renderer;
}

} // namespace disktool::ui
