#include <disktool/ui/defrag_view.h>
#include <disktool/ui/theme.h>
#include <disktool/core/defrag_engine.h>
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

namespace disktool::ui {

using namespace ftxui;

// Spinner frames for animation
static const char* kSpinnerFrames[] = {
    "\xe2\xa0\x8b", "\xe2\xa0\x99", "\xe2\xa0\xb9", "\xe2\xa0\xb8",
    "\xe2\xa0\xbc", "\xe2\xa0\xb4", "\xe2\xa0\xa6", "\xe2\xa0\xa7",
    "\xe2\xa0\x87", "\xe2\xa0\x8f",
};
static const int kSpinnerCount = 10;

// Block animation for scanning effect
static const char* kBlockFrames[] = {
    "\xe2\x96\x88\xe2\x96\x88\xe2\x96\x88",  // full
    "\xe2\x96\x93\xe2\x96\x93\xe2\x96\x93",  // dark
    "\xe2\x96\x92\xe2\x96\x92\xe2\x96\x92",  // medium
    "\xe2\x96\x91\xe2\x96\x91\xe2\x96\x91",  // light
    "\xe2\x96\x92\xe2\x96\x92\xe2\x96\x92",  // medium
    "\xe2\x96\x93\xe2\x96\x93\xe2\x96\x93",  // dark
};
static const int kBlockCount = 6;

ftxui::Component CreateDefragTab(ftxui::ScreenInteractive& screen) {
    struct State {
        // Drive selection
        std::vector<std::string> drive_names;
        std::vector<char> drive_letters;
        int selected_drive = 0;

        // Engine
        std::unique_ptr<core::DefragEngine> engine;
        std::mutex mtx;

        // Display state
        core::DefragProgress progress;
        bool is_analyzing = false;
        bool is_defragging = false;
        std::string status_text = "Select a drive and click Analyze";

        // Animation
        int anim_frame = 0;
        std::chrono::steady_clock::time_point last_anim;

        // Worker thread
        std::thread worker;

        ~State() {
            if (engine) engine->RequestStop();
            if (worker.joinable()) worker.join();
        }

        void TickAnim() {
            auto now = std::chrono::steady_clock::now();
            if (now - last_anim > std::chrono::milliseconds(80)) {
                anim_frame++;
                last_anim = now;
            }
        }
    };

    auto state = std::make_shared<State>();
    state->last_anim = std::chrono::steady_clock::now();

    // Populate NTFS fixed drives only
    {
        auto volumes = core::EnumerateLogicalVolumes();
        for (auto& v : volumes) {
            if (v.type == core::VolumeType::Fixed && v.filesystem == "NTFS") {
                state->drive_names.push_back(
                    std::string(1, v.drive_letter) + ": [" + v.filesystem + "] " +
                    (v.label.empty() ? "" : v.label + " ") +
                    "(" + util::FormatSize(v.total_bytes) + ")");
                state->drive_letters.push_back(v.drive_letter);
            }
        }
    }

    if (state->drive_names.empty()) {
        state->drive_names.push_back("(no NTFS volumes found)");
        state->status_text = "No NTFS volumes available for defragmentation";
    }

    auto drive_menu = Menu(&state->drive_names, &state->selected_drive);

    auto analyze_btn = Button(" Analyze ", [state, &screen] {
        if (state->is_analyzing || state->is_defragging) return;
        if (state->drive_letters.empty()) return;

        char letter = state->drive_letters[state->selected_drive];
        state->engine = std::make_unique<core::DefragEngine>(letter);
        state->is_analyzing = true;
        state->status_text = "Starting analysis of " + std::string(1, letter) + ": ...";
        state->progress = {};

        if (state->worker.joinable()) state->worker.join();
        state->worker = std::thread([state, &screen] {
            bool ok = state->engine->Analyze([state, &screen](const core::DefragProgress& p) {
                {
                    std::lock_guard lock(state->mtx);
                    state->progress = p;
                    if (p.phase == "bitmap") {
                        state->status_text = "Phase 1/2: Reading volume bitmap...";
                    } else if (p.phase == "scanning") {
                        state->status_text = "Phase 2/2: Scanning files... (" +
                            std::to_string(p.files_scanned) + " files, " +
                            std::to_string(p.dirs_scanned) + " dirs)";
                    }
                }
                screen.PostEvent(Event::Custom);
            });
            {
                std::lock_guard lock(state->mtx);
                state->is_analyzing = false;
                if (ok) {
                    state->progress.total_clusters = state->engine->TotalClusters();
                    state->progress.free_clusters = state->engine->FreeClusters();
                    state->progress.fragmented_files = state->engine->GetFragmentedFiles().size();
                    state->progress.phase = "analyzed";
                    state->status_text = "Analysis complete! " +
                        std::to_string(state->progress.fragmented_files) +
                        " fragmented files found. Click Defrag to start.";
                } else {
                    state->status_text = "Analysis failed (need admin privileges?)";
                }
            }
            screen.PostEvent(Event::Custom);
        });
    });

    auto defrag_btn = Button(" Defrag ", [state, &screen] {
        if (state->is_analyzing || state->is_defragging || !state->engine) return;

        state->is_defragging = true;
        state->status_text = "Starting defragmentation...";

        if (state->worker.joinable()) state->worker.join();
        state->worker = std::thread([state, &screen] {
            state->engine->Defragment([state, &screen](const core::DefragProgress& p) {
                {
                    std::lock_guard lock(state->mtx);
                    state->progress = p;
                    int pct = static_cast<int>(p.percent_complete * 100);
                    state->status_text = "Defragging [" + std::to_string(pct) + "%]: " + p.current_file;
                }
                screen.PostEvent(Event::Custom);
            });
            {
                std::lock_guard lock(state->mtx);
                state->is_defragging = false;
                state->progress.phase = "complete";
                state->status_text = "Defrag complete! " +
                    std::to_string(state->progress.files_defragmented) +
                    " files defragmented, " +
                    util::FormatNumber(state->progress.clusters_moved) + " clusters moved.";
            }
            screen.PostEvent(Event::Custom);
        });
    });

    auto stop_btn = Button(" Stop ", [state] {
        if (state->engine) {
            state->engine->RequestStop();
            state->status_text = "Stopping...";
        }
    });

    auto buttons = Container::Horizontal({
        analyze_btn,
        defrag_btn,
        stop_btn,
    });

    auto container = Container::Vertical({
        drive_menu,
        buttons,
    });

    auto renderer = Renderer(container, [state, drive_menu, buttons] {
        std::lock_guard lock(state->mtx);
        state->TickAnim();

        int spin_idx = state->anim_frame % kSpinnerCount;
        int block_idx = state->anim_frame % kBlockCount;
        bool busy = state->is_analyzing || state->is_defragging;

        // ---- Cluster map visualization ----
        Element cluster_map_el;
        if (state->engine && !state->engine->GetClusterMap().empty()) {
            auto cmap = state->engine->GetClusterMap();
            uint64_t total = cmap.size();
            int aframe = state->anim_frame;
            bool defragging = state->is_defragging;

            cluster_map_el = canvas([cmap = std::move(cmap), total, aframe, defragging](Canvas& c) {
                int w = c.width();
                int h = c.height();
                int cols = w / 2;
                int rows = h / 4;
                int cells = cols * rows;
                if (cells <= 0) return;

                uint64_t clusters_per_cell = std::max<uint64_t>(1, total / cells);

                for (int row = 0; row < rows; ++row) {
                    for (int col = 0; col < cols; ++col) {
                        int cell_idx = row * cols + col;
                        uint64_t cluster_start = static_cast<uint64_t>(cell_idx) * clusters_per_cell;
                        if (cluster_start >= total) break;

                        auto sample = cmap[cluster_start];
                        uint64_t check_end = std::min(cluster_start + clusters_per_cell, total);
                        for (uint64_t ci = cluster_start; ci < check_end; ci += std::max<uint64_t>(1, clusters_per_cell / 4)) {
                            if (cmap[ci] == core::ClusterState::Fragmented) { sample = core::ClusterState::Fragmented; break; }
                            if (cmap[ci] == core::ClusterState::Moving) { sample = core::ClusterState::Moving; break; }
                        }

                        Color cell_color;
                        switch (sample) {
                            case core::ClusterState::Free:       cell_color = theme::kClusterFree; break;
                            case core::ClusterState::Occupied:   cell_color = theme::kClusterUsed; break;
                            case core::ClusterState::Fragmented: cell_color = theme::kClusterFrag; break;
                            case core::ClusterState::Moving:     cell_color = theme::kClusterMoving; break;
                            case core::ClusterState::System:     cell_color = theme::kClusterSystem; break;
                        }

                        // Pulse animation for fragmented clusters during defrag
                        if (defragging && sample == core::ClusterState::Fragmented) {
                            int pulse = (aframe + cell_idx) % 8;
                            if (pulse < 4) {
                                uint8_t r = static_cast<uint8_t>(170 + pulse * 20);
                                uint8_t g = static_cast<uint8_t>(pulse * 10);
                                uint8_t b = static_cast<uint8_t>(pulse * 10);
                                cell_color = ftxui::Color(r, g, b);
                            }
                        }

                        int x = col * 2;
                        int y = row * 4;
                        c.DrawBlock(x, y, true, cell_color);
                        c.DrawBlock(x + 1, y, true, cell_color);
                    }
                }
            }) | flex;
        } else if (state->is_analyzing && state->progress.phase == "bitmap") {
            // Animated placeholder during bitmap loading
            int pct = static_cast<int>(state->progress.percent_complete * 100);
            cluster_map_el = vbox({
                text("") | flex,
                hbox({
                    text("") | flex,
                    vbox({
                        text("  " + std::string(kSpinnerFrames[spin_idx]) +
                            "  Reading Volume Bitmap  " +
                            std::string(kSpinnerFrames[spin_idx]) + "  ")
                            | bold | color(theme::kTextAmber) | center,
                        text("") ,
                        hbox({
                            text("  ") ,
                            gauge(state->progress.percent_complete)
                                | color(theme::kTextAmber) | flex,
                            text(" " + std::to_string(pct) + "% ")
                                | color(theme::kTextBright),
                        }),
                        text("") ,
                        text("  " + std::string(kBlockFrames[block_idx]) +
                            " " + std::string(kBlockFrames[(block_idx + 2) % kBlockCount]) +
                            " " + std::string(kBlockFrames[(block_idx + 4) % kBlockCount]) +
                            " " + std::string(kBlockFrames[block_idx]) +
                            " " + std::string(kBlockFrames[(block_idx + 2) % kBlockCount]) + " ")
                            | color(theme::kTextGreen) | center,
                    }) | border | color(theme::kBorderColor) | size(WIDTH, EQUAL, 50),
                    text("") | flex,
                }),
                text("") | flex,
            }) | flex;
        } else {
            cluster_map_el = vbox({
                text("") | flex,
                text("  Cluster map will appear after analysis") | color(theme::kTextGreen) | center,
                text("") | flex,
            }) | flex;
        }

        // ---- Stats ----
        Elements stats;
        if (state->progress.total_clusters > 0) {
            double free_pct = static_cast<double>(state->progress.free_clusters) / state->progress.total_clusters;
            stats.push_back(text("  Total Clusters: " + util::FormatNumber(state->progress.total_clusters)) | color(theme::kTextGreen));
            stats.push_back(text("  Free Clusters:  " + util::FormatNumber(state->progress.free_clusters) +
                " (" + std::to_string(static_cast<int>(free_pct * 100)) + "%)") | color(theme::kTextGreen));
            stats.push_back(text("  Fragmented:     " + std::to_string(state->progress.fragmented_files) + " files") | color(theme::kTextGreen));

            if (state->is_analyzing && state->progress.phase == "scanning") {
                stats.push_back(separator() | color(theme::kBorderColor));
                stats.push_back(text("  Files Scanned:  " + util::FormatNumber(state->progress.files_scanned)) | color(theme::kTextAmber));
                stats.push_back(text("  Dirs Scanned:   " + util::FormatNumber(state->progress.dirs_scanned)) | color(theme::kTextAmber));
            }

            if (state->is_defragging || state->progress.files_defragmented > 0) {
                stats.push_back(separator() | color(theme::kBorderColor));
                stats.push_back(text("  Defragmented:   " + std::to_string(state->progress.files_defragmented) + " files") | color(theme::kTextBright));
                stats.push_back(text("  Clusters Moved: " + util::FormatNumber(state->progress.clusters_moved)) | color(theme::kTextBright));
            }
        }

        // ---- Progress area ----
        Element progress_area;
        if (state->is_defragging) {
            int pct = static_cast<int>(state->progress.percent_complete * 100);
            std::string spinner = kSpinnerFrames[spin_idx];

            // Animated progress bar with spinner and percentage
            progress_area = vbox({
                hbox({
                    text("  " + spinner + " ") | bold | color(theme::kTextAmber),
                    text("DEFRAGMENTING ") | bold | color(theme::kTextBright),
                    text(spinner + " ") | bold | color(theme::kTextAmber),
                    gauge(state->progress.percent_complete) | color(theme::kTextAmber) | flex,
                    text(" " + std::to_string(pct) + "% ") | bold | color(theme::kTextBright),
                }),
                hbox({
                    text("  File " + std::to_string(state->progress.files_defragmented + 1) +
                        "/" + std::to_string(state->progress.fragmented_files) + ": ") | color(theme::kTextGreen),
                    text(state->progress.current_file) | color(theme::kTextGreen) | dim,
                }),
            });
        } else if (state->is_analyzing) {
            std::string spinner = kSpinnerFrames[spin_idx];
            std::string blocks;
            for (int i = 0; i < 10; ++i) {
                blocks += kBlockFrames[(block_idx + i) % kBlockCount];
                blocks += " ";
            }

            if (state->progress.phase == "bitmap") {
                int pct = static_cast<int>(state->progress.percent_complete * 100);
                progress_area = vbox({
                    hbox({
                        text("  " + spinner + " ") | bold | color(theme::kTextAmber),
                        text("ANALYZING - Phase 1/2: Reading Bitmap ") | bold | color(theme::kTextBright),
                        text(spinner + " ") | bold | color(theme::kTextAmber),
                        gauge(state->progress.percent_complete) | color(theme::kWarningYellow) | flex,
                        text(" " + std::to_string(pct) + "% ") | bold | color(theme::kTextBright),
                    }),
                    text("  " + blocks) | color(theme::kTextGreen),
                });
            } else if (state->progress.phase == "scanning") {
                progress_area = vbox({
                    hbox({
                        text("  " + spinner + " ") | bold | color(theme::kTextAmber),
                        text("ANALYZING - Phase 2/2: Scanning Files ") | bold | color(theme::kTextBright),
                        text(spinner + "  ") | bold | color(theme::kTextAmber),
                        text(util::FormatNumber(state->progress.files_scanned) + " files ") | color(theme::kTextBright),
                        text(std::to_string(state->progress.fragmented_files) + " fragmented") | color(theme::kClusterFrag),
                    }),
                    text("  " + blocks) | color(theme::kTextGreen),
                });
            } else {
                progress_area = hbox({
                    text("  " + spinner + " ") | bold | color(theme::kTextAmber),
                    text("ANALYZING... ") | bold | color(theme::kTextBright),
                    text(spinner) | bold | color(theme::kTextAmber),
                });
            }
        } else if (state->progress.phase == "complete") {
            progress_area = hbox({
                text("  \xe2\x9c\x93 ") | bold | color(theme::kTextBright),
                text("COMPLETE - " + std::to_string(state->progress.files_defragmented) +
                    " files defragmented, " + util::FormatNumber(state->progress.clusters_moved) +
                    " clusters moved") | color(theme::kTextBright),
            });
        } else {
            progress_area = text("");
        }

        // ---- Legend ----
        auto legend_item = [](const std::string& label, Color col) {
            return hbox({
                text("\xe2\x96\x88\xe2\x96\x88") | color(col),
                text(" " + label + "  ") | color(theme::kTextGreen),
            });
        };

        return vbox({
            hbox({
                // Left: drive selector + controls
                vbox({
                    text(" Drive ") | bold | color(theme::kTextBright),
                    separator() | color(theme::kBorderColor),
                    drive_menu->Render() | frame | size(HEIGHT, LESS_THAN, 8),
                    separator() | color(theme::kBorderColor),
                    text(" Actions ") | bold | color(theme::kTextBright),
                    separator() | color(theme::kBorderColor),
                    buttons->Render() | color(theme::kTextGreen),
                    separator() | color(theme::kBorderColor),
                    text(" Statistics ") | bold | color(theme::kTextBright),
                    separator() | color(theme::kBorderColor),
                    vbox(std::move(stats)) | flex,
                }) | border | color(theme::kBorderColor) | size(WIDTH, EQUAL, 40),
                // Right: cluster map
                vbox({
                    text(" Cluster Map ") | bold | color(theme::kTextBright),
                    separator() | color(theme::kBorderColor),
                    cluster_map_el,
                    separator() | color(theme::kBorderColor),
                    hbox({
                        text("  ") ,
                        legend_item("Free", theme::kClusterFree),
                        legend_item("Used", theme::kClusterUsed),
                        legend_item("Fragmented", theme::kClusterFrag),
                        legend_item("Moving", theme::kClusterMoving),
                        legend_item("System", theme::kClusterSystem),
                    }),
                }) | border | color(theme::kBorderColor) | flex,
            }) | flex,
            separator() | color(theme::kBorderColor),
            // Progress area
            progress_area,
            // Status bar
            text(" " + state->status_text + " ") | color(theme::kTextAmber) | bgcolor(theme::kBackground),
        }) | bgcolor(theme::kBackground);
    });

    return renderer;
}

} // namespace disktool::ui
