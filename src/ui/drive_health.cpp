#include <disktool/ui/drive_health.h>
#include <disktool/ui/theme.h>
#include <disktool/core/smart.h>
#include <disktool/core/surface_scan.h>
#include <disktool/core/drive_enum.h>
#include <disktool/util/string_utils.h>

#include <ftxui/component/component.hpp>
#include <ftxui/dom/elements.hpp>
#include <ftxui/dom/canvas.hpp>
#include <ftxui/component/event.hpp>

#include <memory>
#include <mutex>
#include <thread>
#include <string>
#include <chrono>
#include <algorithm>
#include <cmath>

namespace disktool::ui {

using namespace ftxui;

// Braille spinner frames
static const char* kSpin[] = {
    "\xe2\xa0\x8b", "\xe2\xa0\x99", "\xe2\xa0\xb9", "\xe2\xa0\xb8",
    "\xe2\xa0\xbc", "\xe2\xa0\xb4", "\xe2\xa0\xa6", "\xe2\xa0\xa7",
    "\xe2\xa0\x87", "\xe2\xa0\x8f",
};
static const int kSpinN = 10;

// Block animation frames (varying density)
static const char* kBlock[] = {
    "\xe2\x96\x88", // full
    "\xe2\x96\x93", // dark shade
    "\xe2\x96\x92", // medium shade
    "\xe2\x96\x91", // light shade
    "\xe2\x96\x92", // medium shade
    "\xe2\x96\x93", // dark shade
};
static const int kBlockN = 6;

// EKG/heartbeat pattern for SMART animation
static const char* kEkg[] = {
    "\xe2\x94\x80", // horizontal line
    "\xe2\x94\x80",
    "\xe2\x95\xb1", // rise
    "\xe2\x96\x88", // peak
    "\xe2\x95\xb2", // fall
    "\xe2\x94\x80",
    "\xe2\x94\x80",
    "\xe2\x95\xb1", // small rise
    "\xe2\x95\xb2", // small fall
    "\xe2\x94\x80",
};
static const int kEkgN = 10;

ftxui::Component CreateDriveHealthTab(ftxui::ScreenInteractive& screen) {
    struct State {
        // Physical drives
        std::vector<std::string> drive_names;
        std::vector<int> drive_numbers;
        int selected_drive = 0;

        // Sub-tabs
        int selected_subtab = 0;
        std::vector<std::string> subtab_labels = {
            "S.M.A.R.T.", "Surface Scan", "File Density", "Repair"
        };

        // S.M.A.R.T.
        core::SmartInfo smart_info;
        bool smart_loaded = false;
        bool smart_loading = false;

        // Surface scanner
        std::unique_ptr<core::SurfaceScanner> scanner;
        core::SurfaceScanProgress scan_progress;
        bool is_scanning = false;

        // File density (uses separate scanner to preserve surface scan results)
        std::unique_ptr<core::SurfaceScanner> density_scanner;
        core::FileDensityMap density_map;
        bool density_loaded = false;
        bool density_loading = false;
        uint64_t density_files_scanned = 0;

        // Repair
        int repair_total = 0;
        int repair_done = 0;
        int repair_success = 0;
        bool is_repairing = false;

        // Common
        std::mutex mtx;
        std::string status_text = "Select a drive to begin";
        int anim_frame = 0;
        std::chrono::steady_clock::time_point last_anim;
        std::thread worker;

        ~State() {
            if (scanner) scanner->RequestStop();
            if (density_scanner) density_scanner->RequestStop();
            if (worker.joinable()) worker.join();
        }

        void TickAnim() {
            auto now = std::chrono::steady_clock::now();
            if (now - last_anim > std::chrono::milliseconds(80)) {
                anim_frame++;
                last_anim = now;
            }
        }

        bool IsBusy() const {
            return smart_loading || is_scanning || density_loading || is_repairing;
        }
    };

    auto state = std::make_shared<State>();
    state->last_anim = std::chrono::steady_clock::now();

    // Populate physical drives
    {
        auto drives = core::EnumeratePhysicalDrives();
        for (auto& d : drives) {
            state->drive_names.push_back(
                "Drive " + std::to_string(d.index) + " (" +
                util::FormatSize(d.size_bytes) + ")");
            state->drive_numbers.push_back(d.index);
        }
    }

    if (state->drive_names.empty()) {
        state->drive_names.push_back("(no drives found)");
        state->status_text = "No physical drives accessible";
    }

    // --- Interactive components ---
    auto drive_menu = Menu(&state->drive_names, &state->selected_drive);
    auto subtab_toggle = Toggle(&state->subtab_labels, &state->selected_subtab);

    // S.M.A.R.T. refresh button
    auto smart_btn = Button(" Read S.M.A.R.T. ", [state, &screen] {
        if (state->IsBusy() || state->drive_numbers.empty()) return;
        state->smart_loading = true;
        state->smart_loaded = false;
        state->status_text = "Reading S.M.A.R.T. data...";

        int drive_num = state->drive_numbers[state->selected_drive];
        if (state->worker.joinable()) state->worker.join();
        state->worker = std::thread([state, &screen, drive_num] {
            auto info = core::ReadSmartData(drive_num);
            {
                std::lock_guard lock(state->mtx);
                state->smart_info = std::move(info);
                state->smart_loaded = true;
                state->smart_loading = false;
                if (state->smart_info.smart_supported) {
                    state->status_text = "S.M.A.R.T. data loaded - " +
                        core::HealthStatusString(state->smart_info.overall_health);
                } else {
                    state->status_text = "S.M.A.R.T. not supported on this drive";
                }
            }
            screen.PostEvent(Event::Custom);
        });
    });

    // Surface scan button
    auto scan_btn = Button(" Start Scan ", [state, &screen] {
        if (state->IsBusy() || state->drive_numbers.empty()) return;
        int drive_num = state->drive_numbers[state->selected_drive];
        std::string path = "\\\\.\\PhysicalDrive" + std::to_string(drive_num);

        state->scanner = std::make_unique<core::SurfaceScanner>(path);
        state->is_scanning = true;
        state->scan_progress = {};
        state->status_text = "Starting surface scan...";

        if (state->worker.joinable()) state->worker.join();
        state->worker = std::thread([state, &screen] {
            state->scanner->StartScan([state, &screen](const core::SurfaceScanProgress& p) {
                {
                    std::lock_guard lock(state->mtx);
                    state->scan_progress = p;
                    int pct = static_cast<int>(p.percent_complete * 100);
                    state->status_text = "Scanning [" + std::to_string(pct) + "%] " +
                        std::to_string(p.chunks_scanned) + "/" +
                        std::to_string(p.total_chunks) + " chunks - " +
                        std::to_string(static_cast<int>(p.current_speed_mbps)) + " MB/s";
                }
                screen.PostEvent(Event::Custom);
            });
            {
                std::lock_guard lock(state->mtx);
                state->is_scanning = false;
                state->status_text = "Scan complete: " +
                    std::to_string(state->scan_progress.good_count) + " good, " +
                    std::to_string(state->scan_progress.normal_count) + " normal, " +
                    std::to_string(state->scan_progress.slow_count) + " slow, " +
                    std::to_string(state->scan_progress.bad_count) + " bad";
            }
            screen.PostEvent(Event::Custom);
        });
    });

    auto scan_pause_btn = Button(" Pause ", [state] {
        if (state->scanner && state->is_scanning) {
            if (state->scanner->IsPaused()) {
                state->scanner->Resume();
                state->status_text = "Scan resumed";
            } else {
                state->scanner->RequestPause();
                state->status_text = "Scan paused";
            }
        }
    });

    auto scan_stop_btn = Button(" Stop ", [state] {
        if (state->scanner) {
            state->scanner->RequestStop();
            state->status_text = "Stopping scan...";
        }
    });

    // File density button — uses separate density_scanner to preserve surface scan results
    auto density_btn = Button(" Build Density Map ", [state, &screen] {
        if (state->IsBusy()) return;

        // Pick the first available fixed volume (prefer C:)
        auto volumes = core::EnumerateLogicalVolumes();
        char letter = 'C';
        for (auto& v : volumes) {
            if (v.type == core::VolumeType::Fixed) {
                letter = v.drive_letter;
                break;
            }
        }

        state->density_loading = true;
        state->density_loaded = false;
        state->density_files_scanned = 0;
        state->status_text = "Building file density map for " +
            std::string(1, letter) + ": ...";

        std::string path = std::string("\\\\.\\") + letter + ":";
        state->density_scanner = std::make_unique<core::SurfaceScanner>(path);

        if (state->worker.joinable()) state->worker.join();
        state->worker = std::thread([state, &screen, letter] {
            auto dm = state->density_scanner->BuildFileDensityMap(letter,
                [state, &screen](const core::SurfaceScanProgress& p) {
                    {
                        std::lock_guard lock(state->mtx);
                        state->density_files_scanned = p.chunks_scanned;
                        state->status_text = p.current_status;
                    }
                    screen.PostEvent(Event::Custom);
                });
            {
                std::lock_guard lock(state->mtx);
                state->density_map = std::move(dm);
                state->density_loaded = true;
                state->density_loading = false;
                state->status_text = "Density map complete (" +
                    std::to_string(state->density_files_scanned) + " files mapped)";
            }
            screen.PostEvent(Event::Custom);
        });
    });

    // Repair button
    auto repair_btn = Button(" Repair Bad Sectors ", [state, &screen] {
        if (state->IsBusy() || !state->scanner) return;
        bool has_bad = false;
        for (auto h : state->scanner->GetSectorMap()) {
            if (h == core::SectorHealth::Bad) { has_bad = true; break; }
        }
        if (!has_bad) {
            state->status_text = "No bad sectors to repair";
            return;
        }

        state->is_repairing = true;
        state->repair_done = 0;
        state->repair_success = 0;
        state->status_text = "Repairing bad sectors...";

        if (state->worker.joinable()) state->worker.join();
        state->worker = std::thread([state, &screen] {
            int result = state->scanner->RepairBadSectors(
                [state, &screen](const core::SurfaceScanProgress& p) {
                    {
                        std::lock_guard lock(state->mtx);
                        state->repair_done = static_cast<int>(p.chunks_scanned);
                        state->repair_success = static_cast<int>(p.good_count);
                        state->repair_total = static_cast<int>(p.total_chunks);
                        int pct = static_cast<int>(p.percent_complete * 100);
                        state->status_text = "Repairing [" + std::to_string(pct) + "%] " +
                            p.current_status;
                    }
                    screen.PostEvent(Event::Custom);
                });
            {
                std::lock_guard lock(state->mtx);
                state->is_repairing = false;
                if (result >= 0) {
                    state->status_text = "Repair complete: " +
                        std::to_string(result) + " sectors repaired";
                } else {
                    state->status_text = "Repair failed (need admin + write access)";
                }
            }
            screen.PostEvent(Event::Custom);
        });
    });

    auto buttons_smart = Container::Horizontal({smart_btn});
    auto buttons_scan = Container::Horizontal({scan_btn, scan_pause_btn, scan_stop_btn});
    auto buttons_density = Container::Horizontal({density_btn});
    auto buttons_repair = Container::Horizontal({repair_btn});

    auto button_router = Container::Tab({
        buttons_smart,
        buttons_scan,
        buttons_density,
        buttons_repair,
    }, &state->selected_subtab);

    auto container = Container::Vertical({
        subtab_toggle,
        drive_menu,
        button_router,
    });

    auto renderer = Renderer(container, [state, drive_menu, subtab_toggle,
        buttons_smart, buttons_scan, buttons_density, buttons_repair] {
        std::lock_guard lock(state->mtx);
        state->TickAnim();

        int af = state->anim_frame;
        int spin_idx = af % kSpinN;
        int block_idx = af % kBlockN;
        std::string spinner = kSpin[spin_idx];

        // --- Build sub-tab specific right panel ---
        Element right_panel;

        if (state->selected_subtab == 0) {
            // ========== S.M.A.R.T. ==========
            if (state->smart_loading) {
                // Animated SMART reading display with EKG heartbeat + scanning blocks
                std::string ekg_line;
                for (int i = 0; i < 20; ++i) {
                    ekg_line += kEkg[(af + i) % kEkgN];
                }

                // Scanning block wave
                std::string wave;
                for (int i = 0; i < 30; ++i) {
                    wave += kBlock[(af + i) % kBlockN];
                }

                right_panel = vbox({
                    text("") | flex,
                    hbox({
                        text("") | flex,
                        vbox({
                            text("") ,
                            text("  " + spinner + "  READING S.M.A.R.T. DATA  " + spinner + "  ")
                                | bold | color(theme::kTextAmber) | center,
                            text("") ,
                            text("  " + ekg_line + "  ")
                                | color(theme::kTextBright) | center,
                            text("") ,
                            text("  Querying drive attributes...  ")
                                | color(theme::kTextGreen) | center,
                            text("") ,
                            text("  " + wave + "  ")
                                | color(theme::kTextGreen) | center,
                            text("") ,
                        }) | border | color(theme::kTextAmber) | size(WIDTH, EQUAL, 48),
                        text("") | flex,
                    }),
                    text("") | flex,
                }) | flex;
            } else if (state->smart_loaded && state->smart_info.smart_supported) {
                // Health badge color
                Color health_color;
                switch (state->smart_info.overall_health) {
                    case core::DriveHealthStatus::Good:     health_color = theme::kTextGreen; break;
                    case core::DriveHealthStatus::Warning:  health_color = theme::kWarningYellow; break;
                    case core::DriveHealthStatus::Critical: health_color = theme::kErrorRed; break;
                    default:                                health_color = theme::kTextAmber; break;
                }

                Elements header_els;
                if (!state->smart_info.model.empty())
                    header_els.push_back(text("  Model:    " + state->smart_info.model) | color(theme::kTextGreen));
                if (!state->smart_info.serial.empty())
                    header_els.push_back(text("  Serial:   " + state->smart_info.serial) | color(theme::kTextGreen));
                if (!state->smart_info.firmware.empty())
                    header_els.push_back(text("  Firmware: " + state->smart_info.firmware) | color(theme::kTextGreen));
                header_els.push_back(hbox({
                    text("  Health:   ") | color(theme::kTextGreen),
                    text(core::HealthStatusString(state->smart_info.overall_health))
                        | bold | color(health_color),
                }));
                if (state->smart_info.temperature_c > 0) {
                    // Temperature bar visualization
                    int temp = state->smart_info.temperature_c;
                    Color temp_color = temp < 40 ? theme::kTextGreen :
                        (temp < 50 ? theme::kWarningYellow : theme::kErrorRed);
                    header_els.push_back(hbox({
                        text("  Temp:     " + std::to_string(temp) + " C ") | color(temp_color),
                        gauge(std::min(1.0, temp / 70.0)) | color(temp_color) | size(WIDTH, EQUAL, 15),
                    }));
                }
                if (state->smart_info.power_on_hours > 0)
                    header_els.push_back(text("  POH:      " +
                        util::FormatNumber(state->smart_info.power_on_hours) + " hours") | color(theme::kTextGreen));

                // Attribute table
                Elements attr_rows;
                attr_rows.push_back(hbox({
                    text(" ID ") | bold | color(theme::kTextBright) | size(WIDTH, EQUAL, 5),
                    text(" Attribute                  ") | bold | color(theme::kTextBright) | size(WIDTH, EQUAL, 28),
                    text(" Cur ") | bold | color(theme::kTextBright) | size(WIDTH, EQUAL, 6),
                    text(" Wst ") | bold | color(theme::kTextBright) | size(WIDTH, EQUAL, 6),
                    text(" Thr ") | bold | color(theme::kTextBright) | size(WIDTH, EQUAL, 6),
                    text(" Raw          ") | bold | color(theme::kTextBright),
                }));
                attr_rows.push_back(separator() | color(theme::kBorderColor));

                for (const auto& attr : state->smart_info.attributes) {
                    Color row_color = theme::kTextGreen;
                    if (attr.is_failing) {
                        row_color = theme::kErrorRed;
                    } else if (attr.is_prefail && attr.threshold > 0 &&
                               attr.current_value < attr.threshold + 20) {
                        row_color = theme::kWarningYellow;
                    } else if ((attr.id == 5 || attr.id == 197 || attr.id == 198) &&
                               attr.raw_value > 0) {
                        row_color = theme::kWarningYellow;
                    }

                    std::string id_str = std::to_string(attr.id);
                    while (id_str.size() < 3) id_str = " " + id_str;

                    std::string name_str = attr.name;
                    if (name_str.size() > 26) name_str = name_str.substr(0, 26);
                    while (name_str.size() < 26) name_str += " ";

                    auto fmt_val = [](uint8_t v) {
                        std::string s = std::to_string(v);
                        while (s.size() < 3) s = " " + s;
                        return s;
                    };

                    // Health bar for current value
                    double health_pct = attr.current_value / 100.0;
                    Color bar_color = health_pct > 0.7 ? theme::kTextGreen :
                        (health_pct > 0.3 ? theme::kWarningYellow : theme::kErrorRed);

                    attr_rows.push_back(hbox({
                        text(" " + id_str + " ") | color(row_color) | size(WIDTH, EQUAL, 5),
                        text(" " + name_str + " ") | color(row_color) | size(WIDTH, EQUAL, 28),
                        text(" " + fmt_val(attr.current_value) + " ") | color(row_color) | size(WIDTH, EQUAL, 6),
                        text(" " + fmt_val(attr.worst_value) + " ") | color(row_color) | size(WIDTH, EQUAL, 6),
                        text(" " + fmt_val(attr.threshold) + " ") | color(row_color) | size(WIDTH, EQUAL, 6),
                        text(" " + std::to_string(attr.raw_value)) | color(row_color),
                    }));
                }

                right_panel = vbox({
                    vbox(std::move(header_els)),
                    separator() | color(theme::kBorderColor),
                    text(" S.M.A.R.T. Attributes ") | bold | color(theme::kTextBright),
                    separator() | color(theme::kBorderColor),
                    vbox(std::move(attr_rows)) | vscroll_indicator | frame | flex,
                }) | flex;
            } else if (state->smart_loaded) {
                right_panel = vbox({
                    text("") | flex,
                    text("  S.M.A.R.T. not supported on this drive") | color(theme::kWarningYellow) | center,
                    text("  (NVMe drives use a different protocol)") | color(theme::kTextGreen) | center,
                    text("") | flex,
                }) | flex;
            } else {
                right_panel = vbox({
                    text("") | flex,
                    text("  Click 'Read S.M.A.R.T.' to load drive health data")
                        | color(theme::kTextGreen) | center,
                    text("") | flex,
                }) | flex;
            }
        }
        else if (state->selected_subtab == 1) {
            // ========== Surface Scan ==========
            if (state->scanner && !state->scanner->GetSectorMap().empty()) {
                auto smap = state->scanner->GetSectorMap();
                uint64_t total = smap.size();
                uint64_t scanned = state->scan_progress.chunks_scanned;
                bool scanning = state->is_scanning;

                Element heat_map = canvas([smap = std::move(smap), total, af, scanning, scanned](Canvas& c) {
                    int w = c.width();
                    int h = c.height();
                    int cols = w / 2;
                    int rows = h / 4;
                    int cells = cols * rows;
                    if (cells <= 0) return;

                    uint64_t chunks_per_cell = std::max<uint64_t>(1, total / cells);

                    // Calculate which cell the scan head is at
                    int scan_head_cell = scanning ?
                        static_cast<int>(scanned / chunks_per_cell) : -1;

                    for (int row = 0; row < rows; ++row) {
                        for (int col = 0; col < cols; ++col) {
                            int cell_idx = row * cols + col;
                            uint64_t chunk_start = static_cast<uint64_t>(cell_idx) * chunks_per_cell;
                            if (chunk_start >= total) break;

                            // Find worst health in range
                            auto worst = core::SectorHealth::Untested;
                            uint64_t end = std::min(chunk_start + chunks_per_cell, total);
                            for (uint64_t ci = chunk_start; ci < end;
                                 ci += std::max<uint64_t>(1, chunks_per_cell / 8)) {
                                if (smap[ci] > worst) worst = smap[ci];
                            }

                            Color cell_color;
                            switch (worst) {
                                case core::SectorHealth::Good:
                                    cell_color = ftxui::Color(0, 200, 0); break;
                                case core::SectorHealth::Normal:
                                    cell_color = ftxui::Color(0, 100, 200); break;
                                case core::SectorHealth::Slow:
                                    cell_color = ftxui::Color(200, 200, 0); break;
                                case core::SectorHealth::VerySlow:
                                    cell_color = ftxui::Color(200, 100, 0); break;
                                case core::SectorHealth::Bad: {
                                    // Pulsing red for bad sectors
                                    int pulse = (af + cell_idx) % 6;
                                    uint8_t r = static_cast<uint8_t>(180 + pulse * 12);
                                    cell_color = ftxui::Color(r, 0, 0);
                                    break;
                                }
                                default:
                                    cell_color = ftxui::Color(20, 20, 20); break;
                            }

                            // Scanning wave animation: glow near scan head
                            if (scanning && scan_head_cell >= 0) {
                                int dist = cell_idx - scan_head_cell;
                                if (dist >= 0 && dist < 8) {
                                    // Bright scan beam ahead
                                    int glow = 255 - dist * 28;
                                    cell_color = ftxui::Color(
                                        static_cast<uint8_t>(glow),
                                        static_cast<uint8_t>(glow),
                                        static_cast<uint8_t>(std::min(255, glow + 50)));
                                } else if (dist >= -3 && dist < 0) {
                                    // Fade-out trail behind
                                    int glow = 100 + (dist + 3) * 30;
                                    if (worst != core::SectorHealth::Untested) {
                                        // Briefly bright then settle
                                        switch (worst) {
                                            case core::SectorHealth::Good:
                                                cell_color = ftxui::Color(0, static_cast<uint8_t>(glow + 100), 0); break;
                                            case core::SectorHealth::Bad:
                                                cell_color = ftxui::Color(static_cast<uint8_t>(glow + 100), 0, 0); break;
                                            default: break;
                                        }
                                    }
                                }
                            }

                            int x = col * 2;
                            int y = row * 4;
                            c.DrawBlock(x, y, true, cell_color);
                            c.DrawBlock(x + 1, y, true, cell_color);
                        }
                    }
                }) | flex;

                // Stats below map
                auto& p = state->scan_progress;
                uint64_t total_scanned = p.good_count + p.normal_count +
                    p.slow_count + p.very_slow_count + p.bad_count;

                auto pct_str = [&](uint64_t cnt) {
                    if (total_scanned == 0) return std::string("0.0%");
                    double pct = static_cast<double>(cnt) / total_scanned * 100.0;
                    char buf[16];
                    std::snprintf(buf, sizeof(buf), "%.1f%%", pct);
                    return std::string(buf);
                };

                right_panel = vbox({
                    text(" Surface Map ") | bold | color(theme::kTextBright),
                    separator() | color(theme::kBorderColor),
                    heat_map,
                    separator() | color(theme::kBorderColor),
                    hbox({
                        text("  ") ,
                        text("\xe2\x96\x88\xe2\x96\x88") | color(ftxui::Color(0, 200, 0)),
                        text(" Good " + pct_str(p.good_count) + "  ") | color(theme::kTextGreen),
                        text("\xe2\x96\x88\xe2\x96\x88") | color(ftxui::Color(0, 100, 200)),
                        text(" Norm " + pct_str(p.normal_count) + "  ") | color(theme::kTextGreen),
                        text("\xe2\x96\x88\xe2\x96\x88") | color(ftxui::Color(200, 200, 0)),
                        text(" Slow " + pct_str(p.slow_count) + "  ") | color(theme::kTextGreen),
                        text("\xe2\x96\x88\xe2\x96\x88") | color(ftxui::Color(200, 100, 0)),
                        text(" VSlow " + pct_str(p.very_slow_count) + "  ") | color(theme::kTextGreen),
                        text("\xe2\x96\x88\xe2\x96\x88") | color(ftxui::Color(220, 0, 0)),
                        text(" Bad " + pct_str(p.bad_count)) | color(theme::kTextGreen),
                    }),
                }) | flex;
            } else if (state->is_scanning) {
                // Animated initialization with radar sweep effect
                std::string sweep;
                for (int i = 0; i < 40; ++i) {
                    int phase = (af + i) % 20;
                    if (phase < 5) {
                        sweep += kBlock[phase % kBlockN];
                    } else {
                        sweep += "\xe2\x96\x91";  // light shade
                    }
                }

                right_panel = vbox({
                    text("") | flex,
                    hbox({
                        text("") | flex,
                        vbox({
                            text("") ,
                            text("  " + spinner + "  INITIALIZING SURFACE SCAN  " + spinner + "  ")
                                | bold | color(theme::kTextAmber) | center,
                            text("") ,
                            text("  " + sweep + "  ") | color(theme::kTextGreen) | center,
                            text("") ,
                            text("  Opening drive and reading geometry...  ")
                                | color(theme::kTextGreen) | center,
                            text("") ,
                        }) | border | color(theme::kTextAmber) | size(WIDTH, EQUAL, 52),
                        text("") | flex,
                    }),
                    text("") | flex,
                }) | flex;
            } else {
                right_panel = vbox({
                    text("") | flex,
                    text("  Click 'Start Scan' to test drive surface")
                        | color(theme::kTextGreen) | center,
                    text("  Reads every sector and measures response time")
                        | color(theme::kTextGreen) | center,
                    text("") | flex,
                }) | flex;
            }
        }
        else if (state->selected_subtab == 2) {
            // ========== File Density ==========
            if (state->density_loaded && !state->density_map.empty()) {
                auto dmap = state->density_map;
                uint64_t total = dmap.size();

                uint64_t max_frags = 1;
                for (auto& e : dmap) {
                    if (e.fragment_count > max_frags) max_frags = e.fragment_count;
                }

                Element density_canvas = canvas([dmap = std::move(dmap), total, max_frags](Canvas& c) {
                    int w = c.width();
                    int h = c.height();
                    int cols = w / 2;
                    int rows = h / 4;
                    int cells = cols * rows;
                    if (cells <= 0) return;

                    uint64_t chunks_per_cell = std::max<uint64_t>(1, total / cells);

                    for (int row = 0; row < rows; ++row) {
                        for (int col = 0; col < cols; ++col) {
                            int cell_idx = row * cols + col;
                            uint64_t chunk_start = static_cast<uint64_t>(cell_idx) * chunks_per_cell;
                            if (chunk_start >= total) break;

                            uint64_t total_frags = 0;
                            uint64_t end = std::min(chunk_start + chunks_per_cell, total);
                            for (uint64_t ci = chunk_start; ci < end; ++ci) {
                                total_frags += dmap[ci].fragment_count;
                            }

                            double intensity = static_cast<double>(total_frags) /
                                (max_frags * std::max<uint64_t>(1, end - chunk_start));
                            intensity = std::min(1.0, intensity);

                            uint8_t r, g, b;
                            if (intensity < 0.01) {
                                r = 10; g = 10; b = 10;
                            } else if (intensity < 0.25) {
                                double t = intensity / 0.25;
                                r = 0;
                                g = static_cast<uint8_t>(t * 80);
                                b = static_cast<uint8_t>(60 + t * 140);
                            } else if (intensity < 0.5) {
                                double t = (intensity - 0.25) / 0.25;
                                r = 0;
                                g = static_cast<uint8_t>(80 + t * 170);
                                b = static_cast<uint8_t>(200 - t * 200);
                            } else if (intensity < 0.75) {
                                double t = (intensity - 0.5) / 0.25;
                                r = static_cast<uint8_t>(t * 220);
                                g = static_cast<uint8_t>(250 - t * 50);
                                b = 0;
                            } else {
                                double t = (intensity - 0.75) / 0.25;
                                r = static_cast<uint8_t>(220 + t * 35);
                                g = static_cast<uint8_t>(200 - t * 200);
                                b = 0;
                            }

                            Color cell_color = ftxui::Color(r, g, b);
                            int x = col * 2;
                            int y = row * 4;
                            c.DrawBlock(x, y, true, cell_color);
                            c.DrawBlock(x + 1, y, true, cell_color);
                        }
                    }
                }) | flex;

                right_panel = vbox({
                    text(" File Density Map ") | bold | color(theme::kTextBright),
                    separator() | color(theme::kBorderColor),
                    density_canvas,
                    separator() | color(theme::kBorderColor),
                    hbox({
                        text("  ") ,
                        text("\xe2\x96\x88\xe2\x96\x88") | color(ftxui::Color(10, 10, 10)),
                        text(" Empty  ") | color(theme::kTextGreen),
                        text("\xe2\x96\x88\xe2\x96\x88") | color(ftxui::Color(0, 80, 200)),
                        text(" Low  ") | color(theme::kTextGreen),
                        text("\xe2\x96\x88\xe2\x96\x88") | color(ftxui::Color(0, 250, 0)),
                        text(" Med  ") | color(theme::kTextGreen),
                        text("\xe2\x96\x88\xe2\x96\x88") | color(ftxui::Color(220, 200, 0)),
                        text(" High  ") | color(theme::kTextGreen),
                        text("\xe2\x96\x88\xe2\x96\x88") | color(ftxui::Color(255, 0, 0)),
                        text(" VHigh") | color(theme::kTextGreen),
                    }),
                    text("  " + std::to_string(state->density_files_scanned) + " files mapped")
                        | color(theme::kTextAmber),
                }) | flex;
            } else if (state->density_loading) {
                // Rain/cascade animation during file density scan
                Elements rain_rows;
                for (int row = 0; row < 8; ++row) {
                    std::string rain_line;
                    for (int col = 0; col < 40; ++col) {
                        int phase = (af + col * 3 + row * 7) % 16;
                        if (phase < 2) {
                            rain_line += kBlock[0];  // full block
                        } else if (phase < 4) {
                            rain_line += kBlock[1];  // dark shade
                        } else if (phase < 6) {
                            rain_line += kBlock[2];  // medium shade
                        } else if (phase < 8) {
                            rain_line += kBlock[3];  // light shade
                        } else {
                            rain_line += " ";
                        }
                    }
                    // Color gradient: top rows brighter
                    Color rain_color = ftxui::Color(
                        0,
                        static_cast<uint8_t>(80 + (7 - row) * 20),
                        static_cast<uint8_t>(40 + (7 - row) * 15));
                    rain_rows.push_back(text("  " + rain_line) | color(rain_color));
                }

                right_panel = vbox({
                    text("") | flex,
                    hbox({
                        text("") | flex,
                        vbox({
                            text("") ,
                            text("  " + spinner + "  BUILDING FILE DENSITY MAP  " + spinner + "  ")
                                | bold | color(theme::kTextAmber) | center,
                            text("") ,
                            vbox(std::move(rain_rows)),
                            text("") ,
                            text("  " + std::to_string(state->density_files_scanned) +
                                " files scanned  ")
                                | color(theme::kTextBright) | center,
                            text("") ,
                        }) | border | color(theme::kTextAmber) | size(WIDTH, EQUAL, 52),
                        text("") | flex,
                    }),
                    text("") | flex,
                }) | flex;
            } else {
                right_panel = vbox({
                    text("") | flex,
                    text("  Click 'Build Density Map' to analyze file distribution")
                        | color(theme::kTextGreen) | center,
                    text("  Shows which areas of the drive are most heavily used")
                        | color(theme::kTextGreen) | center,
                    text("") | flex,
                }) | flex;
            }
        }
        else if (state->selected_subtab == 3) {
            // ========== Repair ==========
            if (state->is_repairing) {
                int pct = state->repair_total > 0 ?
                    (state->repair_done * 100 / state->repair_total) : 0;

                // Animated repair visualization: red blocks turning green
                int total_blocks = 30;
                int done_blocks = state->repair_total > 0 ?
                    (state->repair_done * total_blocks / state->repair_total) : 0;

                Elements repair_vis;
                // Build a line of blocks: green = done, flashing = current, red = pending
                Elements block_els;
                for (int i = 0; i < total_blocks; ++i) {
                    if (i < done_blocks) {
                        block_els.push_back(
                            text("\xe2\x96\x88") | color(ftxui::Color(0, 200, 0)));
                    } else if (i == done_blocks) {
                        // Flashing current block
                        int flash = af % 4;
                        if (flash < 2) {
                            block_els.push_back(
                                text("\xe2\x96\x88") | color(theme::kWarningYellow) | bold);
                        } else {
                            block_els.push_back(
                                text("\xe2\x96\x88") | color(theme::kTextAmber));
                        }
                    } else {
                        block_els.push_back(
                            text("\xe2\x96\x88") | color(ftxui::Color(180, 0, 0)));
                    }
                }

                right_panel = vbox({
                    text("") | flex,
                    hbox({
                        text("") | flex,
                        vbox({
                            text("") ,
                            text("  " + spinner + "  REPAIRING BAD SECTORS  " + spinner + "  ")
                                | bold | color(theme::kErrorRed) | center,
                            text("") ,
                            hbox({
                                text("  ") ,
                                gauge(state->repair_total > 0 ?
                                    static_cast<double>(state->repair_done) / state->repair_total : 0)
                                    | color(theme::kTextAmber) | flex,
                                text(" " + std::to_string(pct) + "% ") | color(theme::kTextBright),
                            }),
                            text("") ,
                            // Sector block visualization
                            hbox(std::move(block_els)) | center,
                            text("") ,
                            text("  Processed: " + std::to_string(state->repair_done) +
                                " / " + std::to_string(state->repair_total))
                                | color(theme::kTextGreen) | center,
                            text("  Repaired:  " + std::to_string(state->repair_success))
                                | color(theme::kTextBright) | center,
                            text("  Writing zeros to force sector remapping...")
                                | color(theme::kTextAmber) | center | dim,
                            text("") ,
                        }) | border | color(theme::kBorderColor) | size(WIDTH, EQUAL, 52),
                        text("") | flex,
                    }),
                    text("") | flex,
                }) | flex;
            } else {
                // Show bad sector list from previous scan
                Elements bad_list;
                int bad_count = 0;
                if (state->scanner) {
                    auto& smap = state->scanner->GetSectorMap();
                    for (uint64_t i = 0; i < smap.size() && bad_count < 100; ++i) {
                        if (smap[i] == core::SectorHealth::Bad) {
                            uint64_t start_sector = i * state->scanner->ChunkSectors();
                            // Pulsing red for each bad sector entry
                            Color bad_color = (af % 4 < 2) ?
                                theme::kErrorRed : ftxui::Color(220, 50, 50);
                            bad_list.push_back(
                                text("  \xe2\x96\xa0 Sector " + util::FormatNumber(start_sector) +
                                    " - " + util::FormatNumber(start_sector + state->scanner->ChunkSectors() - 1))
                                    | color(bad_color));
                            bad_count++;
                        }
                    }
                }

                if (bad_count > 0) {
                    right_panel = vbox({
                        text(" Bad Sectors Found: " + std::to_string(bad_count))
                            | bold | color(theme::kErrorRed),
                        separator() | color(theme::kBorderColor),
                        vbox(std::move(bad_list)) | vscroll_indicator | frame | flex,
                        separator() | color(theme::kBorderColor),
                        text("  WARNING: Repair writes zeros to bad sectors.") | color(theme::kWarningYellow),
                        text("  Data in those sectors will be permanently lost.") | color(theme::kWarningYellow),
                        text("  This forces the drive firmware to remap them.") | color(theme::kTextGreen),
                    }) | flex;
                } else {
                    right_panel = vbox({
                        text("") | flex,
                        text("  Run a Surface Scan first to detect bad sectors")
                            | color(theme::kTextGreen) | center,
                        text("  Then return here to repair any bad sectors found")
                            | color(theme::kTextGreen) | center,
                        text("") ,
                        text("  How it works:") | color(theme::kTextBright) | center,
                        text("  1. Write zeros to force firmware sector remapping")
                            | color(theme::kTextGreen) | center,
                        text("  2. Drive relocates data to spare sectors")
                            | color(theme::kTextGreen) | center,
                        text("  3. Bad sectors are mapped out of use")
                            | color(theme::kTextGreen) | center,
                        text("") | flex,
                    }) | flex;
                }
            }
        }

        // --- Left panel: drive + controls ---
        Element controls;
        if (state->selected_subtab == 0) {
            controls = vbox({
                text(" Actions ") | bold | color(theme::kTextBright),
                separator() | color(theme::kBorderColor),
                buttons_smart->Render() | color(theme::kTextGreen),
            });
        } else if (state->selected_subtab == 1) {
            auto& p = state->scan_progress;
            Elements scan_stats;
            if (state->is_scanning || p.chunks_scanned > 0) {
                scan_stats.push_back(separator() | color(theme::kBorderColor));
                scan_stats.push_back(text(" Statistics ") | bold | color(theme::kTextBright));
                scan_stats.push_back(separator() | color(theme::kBorderColor));
                scan_stats.push_back(text("  Good:   " + std::to_string(p.good_count))
                    | color(ftxui::Color(0, 200, 0)));
                scan_stats.push_back(text("  Normal: " + std::to_string(p.normal_count))
                    | color(ftxui::Color(0, 100, 200)));
                scan_stats.push_back(text("  Slow:   " + std::to_string(p.slow_count))
                    | color(ftxui::Color(200, 200, 0)));
                scan_stats.push_back(text("  VSlow:  " + std::to_string(p.very_slow_count))
                    | color(ftxui::Color(200, 100, 0)));
                scan_stats.push_back(text("  Bad:    " + std::to_string(p.bad_count))
                    | color(ftxui::Color(220, 0, 0)));
                if (p.current_speed_mbps > 0) {
                    char speed_buf[32];
                    std::snprintf(speed_buf, sizeof(speed_buf), "%.1f MB/s", p.current_speed_mbps);
                    scan_stats.push_back(separator() | color(theme::kBorderColor));
                    scan_stats.push_back(text("  Speed: " + std::string(speed_buf))
                        | color(theme::kTextAmber));
                }
                if (p.avg_latency_ms > 0) {
                    char lat_buf[32];
                    std::snprintf(lat_buf, sizeof(lat_buf), "%.2f ms", p.avg_latency_ms);
                    scan_stats.push_back(text("  Avg:   " + std::string(lat_buf))
                        | color(theme::kTextAmber));
                }
            }

            controls = vbox({
                text(" Actions ") | bold | color(theme::kTextBright),
                separator() | color(theme::kBorderColor),
                buttons_scan->Render() | color(theme::kTextGreen),
                vbox(std::move(scan_stats)),
            });
        } else if (state->selected_subtab == 2) {
            controls = vbox({
                text(" Actions ") | bold | color(theme::kTextBright),
                separator() | color(theme::kBorderColor),
                buttons_density->Render() | color(theme::kTextGreen),
            });
        } else {
            controls = vbox({
                text(" Actions ") | bold | color(theme::kTextBright),
                separator() | color(theme::kBorderColor),
                buttons_repair->Render() | color(theme::kTextGreen),
            });
        }

        // --- Progress bar for active operations ---
        Element progress_area;
        if (state->is_scanning) {
            int pct = static_cast<int>(state->scan_progress.percent_complete * 100);
            // Animated block wave in the progress bar
            std::string wave_l, wave_r;
            for (int i = 0; i < 3; ++i) {
                wave_l += kBlock[(af + i) % kBlockN];
                wave_r += kBlock[(af + 3 + i) % kBlockN];
            }
            progress_area = hbox({
                text("  " + spinner + " ") | bold | color(theme::kTextAmber),
                text(wave_l) | color(theme::kTextGreen),
                text(" SCANNING ") | bold | color(theme::kTextBright),
                text(wave_r + " ") | color(theme::kTextGreen),
                gauge(state->scan_progress.percent_complete) | color(theme::kTextAmber) | flex,
                text(" " + std::to_string(pct) + "% ") | bold | color(theme::kTextBright),
            });
        } else if (state->is_repairing) {
            double rpct = state->repair_total > 0 ?
                static_cast<double>(state->repair_done) / state->repair_total : 0;
            int pct = static_cast<int>(rpct * 100);
            // Flash between red and yellow
            Color repair_color = (af % 4 < 2) ? theme::kErrorRed : theme::kWarningYellow;
            progress_area = hbox({
                text("  " + spinner + " ") | bold | color(repair_color),
                text("REPAIRING ") | bold | color(theme::kTextBright),
                text(spinner + " ") | bold | color(repair_color),
                gauge(rpct) | color(repair_color) | flex,
                text(" " + std::to_string(pct) + "% ") | bold | color(theme::kTextBright),
            });
        } else if (state->density_loading) {
            // Cascading blocks animation
            std::string cascade;
            for (int i = 0; i < 6; ++i) {
                cascade += kBlock[(af + i * 2) % kBlockN];
            }
            progress_area = hbox({
                text("  " + spinner + " ") | bold | color(theme::kTextAmber),
                text(cascade + " ") | color(theme::kTextGreen),
                text("MAPPING FILES ") | bold | color(theme::kTextBright),
                text(cascade + "  ") | color(theme::kTextGreen),
                text(std::to_string(state->density_files_scanned) + " files") | color(theme::kTextBright),
            });
        } else if (state->smart_loading) {
            // EKG line animation in progress bar
            std::string ekg;
            for (int i = 0; i < 8; ++i) {
                ekg += kEkg[(af + i) % kEkgN];
            }
            progress_area = hbox({
                text("  " + spinner + " ") | bold | color(theme::kTextAmber),
                text(ekg + " ") | color(theme::kTextBright),
                text("READING S.M.A.R.T. ") | bold | color(theme::kTextBright),
                text(ekg) | color(theme::kTextBright),
            });
        } else {
            progress_area = text("");
        }

        return vbox({
            subtab_toggle->Render()
                | color(theme::kTextAmber) | bgcolor(theme::kBackground),
            separator() | color(theme::kBorderColor),
            hbox({
                // Left panel
                vbox({
                    text(" Drive ") | bold | color(theme::kTextBright),
                    separator() | color(theme::kBorderColor),
                    drive_menu->Render() | frame | size(HEIGHT, LESS_THAN, 6),
                    separator() | color(theme::kBorderColor),
                    controls | flex,
                }) | border | color(theme::kBorderColor) | size(WIDTH, EQUAL, 38),
                // Right panel
                right_panel | border | color(theme::kBorderColor) | flex,
            }) | flex,
            separator() | color(theme::kBorderColor),
            progress_area,
            text(" " + state->status_text + " ") | color(theme::kTextAmber) | bgcolor(theme::kBackground),
        }) | bgcolor(theme::kBackground);
    });

    return renderer;
}

} // namespace disktool::ui
