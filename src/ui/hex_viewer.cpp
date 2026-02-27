#include <disktool/ui/hex_viewer.h>
#include <disktool/ui/theme.h>
#include <disktool/core/drive_enum.h>
#include <disktool/core/disk_io.h>
#include <disktool/util/string_utils.h>

#include <ftxui/component/component.hpp>
#include <ftxui/dom/elements.hpp>
#include <ftxui/component/event.hpp>

#include <cstdint>
#include <vector>
#include <string>

namespace disktool::ui {

using namespace ftxui;

ftxui::Component CreateHexViewerTab() {
    struct State {
        // Drive list
        std::vector<std::string> drive_names;
        std::vector<std::string> drive_paths;
        std::vector<uint32_t> sector_sizes;
        int selected_drive = 0;

        // Sector navigation
        std::string sector_input = "0";
        uint64_t current_sector = 0;
        uint32_t bytes_per_sector = 512;

        // Data
        std::vector<uint8_t> sector_data;
        std::string error_msg;
        std::string status_msg = "Select a drive and press Enter to read sector";
    };

    auto state = std::make_shared<State>();

    // Populate drive list (physical + logical)
    {
        auto physical = core::EnumeratePhysicalDrives();
        for (auto& d : physical) {
            state->drive_names.push_back(
                "PhyDrive" + std::to_string(d.index) + " (" + util::FormatSize(d.size_bytes) + ")");
            state->drive_paths.push_back(d.path);
            state->sector_sizes.push_back(512);
        }
        auto logical = core::EnumerateLogicalVolumes();
        for (auto& v : logical) {
            state->drive_names.push_back(
                std::string(1, v.drive_letter) + ": [" + v.filesystem + "]");
            state->drive_paths.push_back(v.path);
            state->sector_sizes.push_back(v.bytes_per_sector > 0 ? v.bytes_per_sector : 512);
        }
    }

    auto read_sector = [state]() {
        state->error_msg.clear();
        try {
            state->current_sector = std::stoull(state->sector_input);
        } catch (...) {
            state->error_msg = "Invalid sector number";
            return;
        }

        if (state->selected_drive < 0 ||
            state->selected_drive >= static_cast<int>(state->drive_paths.size())) {
            state->error_msg = "No drive selected";
            return;
        }

        auto& path = state->drive_paths[state->selected_drive];
        state->bytes_per_sector = state->sector_sizes[state->selected_drive];

        auto handle = core::DiskHandle::Open(path);
        if (!handle) {
            state->error_msg = "Failed to open " + path + " (run as admin?)";
            return;
        }

        state->bytes_per_sector = handle->SectorSize();
        state->sector_data = handle->ReadSectors(state->current_sector, 1);

        if (state->sector_data.empty()) {
            state->error_msg = "Failed to read sector " + std::to_string(state->current_sector);
        } else {
            state->status_msg = "Read " + std::to_string(state->sector_data.size()) +
                " bytes from sector " + std::to_string(state->current_sector);
        }
    };

    auto drive_menu = Menu(&state->drive_names, &state->selected_drive);

    InputOption input_opt;
    input_opt.multiline = false;
    auto sector_input = Input(&state->sector_input, "sector number", input_opt);

    auto container = Container::Vertical({
        drive_menu,
        sector_input,
    });

    auto renderer = Renderer(container, [state, drive_menu, sector_input, read_sector] {
        // Build hex dump
        Elements hex_rows;

        if (!state->error_msg.empty()) {
            hex_rows.push_back(text("  ERROR: " + state->error_msg) | color(theme::kErrorRed) | bold);
        }

        if (!state->sector_data.empty()) {
            // Header
            hex_rows.push_back(
                text("  Offset   00 01 02 03 04 05 06 07  08 09 0A 0B 0C 0D 0E 0F  ASCII")
                    | color(theme::kTextAmber) | bold);
            hex_rows.push_back(separator() | color(theme::kBorderColor));

            uint64_t base = state->current_sector * state->bytes_per_sector;
            auto& data = state->sector_data;

            for (size_t i = 0; i < data.size(); i += 16) {
                std::string offset_str = util::FormatHex64(base + i, 8);
                std::string hex_part;
                std::string ascii_part;

                for (size_t j = 0; j < 16; ++j) {
                    if (i + j < data.size()) {
                        uint8_t b = data[i + j];
                        hex_part += util::FormatHex8(b) + " ";
                        ascii_part += (b >= 0x20 && b < 0x7F) ? static_cast<char>(b) : '.';
                    } else {
                        hex_part += "   ";
                        ascii_part += " ";
                    }
                    if (j == 7) hex_part += " ";
                }

                hex_rows.push_back(hbox({
                    text("  " + offset_str + "  ") | color(theme::kTextAmber),
                    text(hex_part) | color(theme::kTextGreen),
                    text(" " + ascii_part) | color(theme::kTextBright),
                }));
            }
        } else if (state->error_msg.empty()) {
            hex_rows.push_back(text("  " + state->status_msg) | color(theme::kTextGreen));
        }

        return hbox({
            // Left panel: drive selector
            vbox({
                text(" Drives ") | bold | color(theme::kTextBright),
                separator() | color(theme::kBorderColor),
                drive_menu->Render() | vscroll_indicator | frame | flex,
            }) | border | color(theme::kBorderColor) | size(WIDTH, EQUAL, 35),
            // Right panel: sector viewer
            vbox({
                // Sector input bar
                hbox({
                    text(" Sector: ") | color(theme::kTextAmber) | bold,
                    sector_input->Render() | color(theme::kTextBright) | bgcolor(theme::kBackground)
                        | size(WIDTH, EQUAL, 16) | border | color(theme::kBorderColor),
                    text("  [Enter]=Read  [PgUp/PgDn]=Navigate ") | color(theme::kTextGreen),
                }),
                separator() | color(theme::kBorderColor),
                // Hex dump area
                vbox(std::move(hex_rows)) | vscroll_indicator | frame | flex,
            }) | border | color(theme::kBorderColor) | flex,
        }) | bgcolor(theme::kBackground);
    });

    return CatchEvent(renderer, [state, read_sector](Event event) {
        if (event == Event::Return) {
            read_sector();
            return true;
        }
        if (event == Event::PageDown) {
            state->current_sector++;
            state->sector_input = std::to_string(state->current_sector);
            read_sector();
            return true;
        }
        if (event == Event::PageUp) {
            if (state->current_sector > 0) {
                state->current_sector--;
                state->sector_input = std::to_string(state->current_sector);
                read_sector();
            }
            return true;
        }
        return false;
    });
}

} // namespace disktool::ui
