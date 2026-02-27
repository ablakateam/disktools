#include <disktool/ui/file_manager.h>
#include <disktool/ui/theme.h>
#include <disktool/core/file_ops.h>
#include <disktool/util/string_utils.h>

#include <ftxui/component/component.hpp>
#include <ftxui/dom/elements.hpp>
#include <ftxui/component/event.hpp>

#include <algorithm>

namespace disktool::ui {

using namespace ftxui;

ftxui::Component CreateFileManagerTab() {
    struct PanelState {
        std::string current_path = "C:\\";
        std::vector<core::FileEntry> entries;
        std::vector<std::string> display_names;
        int selected = 0;

        void Refresh() {
            entries = core::ListDirectory(current_path);
            display_names.clear();

            for (auto& e : entries) {
                char line[80];
                if (e.is_directory) {
                    std::snprintf(line, sizeof(line), " [%-20.20s] %8s  %s",
                        e.name.c_str(), "<DIR>", e.formatted_date.c_str());
                } else {
                    std::snprintf(line, sizeof(line), "  %-21.21s  %8s  %s",
                        e.name.c_str(), e.formatted_size.c_str(), e.formatted_date.c_str());
                }
                display_names.push_back(line);
            }

            if (selected >= static_cast<int>(display_names.size())) {
                selected = display_names.empty() ? 0 : static_cast<int>(display_names.size()) - 1;
            }
        }

        void NavigateInto() {
            if (selected < 0 || selected >= static_cast<int>(entries.size())) return;
            auto& entry = entries[selected];

            if (entry.name == "..") {
                std::string parent = core::ParentPath(current_path);
                if (parent.empty()) {
                    // At drive root, show drive list
                    entries.clear();
                    display_names.clear();
                    auto roots = core::GetDriveRoots();
                    for (auto& r : roots) {
                        core::FileEntry fe;
                        fe.name = r;
                        fe.full_path = r;
                        fe.is_directory = true;
                        fe.formatted_size = "<DRV>";
                        fe.formatted_date = "";
                        entries.push_back(fe);
                        char line[80];
                        std::snprintf(line, sizeof(line), " [%-20.20s] %8s", r.c_str(), "<DRV>");
                        display_names.push_back(line);
                    }
                    current_path.clear();
                    selected = 0;
                } else {
                    current_path = parent;
                    selected = 0;
                    Refresh();
                }
            } else if (entry.is_directory) {
                if (current_path.empty()) {
                    // Selecting a drive root from the drive list
                    current_path = entry.full_path;
                } else {
                    current_path = entry.full_path;
                }
                selected = 0;
                Refresh();
            }
        }
    };

    struct State {
        PanelState left;
        PanelState right;
        int active_panel = 0; // 0=left, 1=right
        std::string status_msg;

        PanelState& ActivePanel() { return active_panel == 0 ? left : right; }
        PanelState& OtherPanel() { return active_panel == 0 ? right : left; }
    };

    auto state = std::make_shared<State>();

    // Initialize panels
    state->left.current_path = "C:\\";
    state->left.Refresh();
    state->right.current_path = "C:\\";
    state->right.Refresh();

    auto left_menu = Menu(&state->left.display_names, &state->left.selected);
    auto right_menu = Menu(&state->right.display_names, &state->right.selected);

    auto panels = Container::Horizontal({
        left_menu,
        right_menu,
    }, &state->active_panel);

    auto renderer = Renderer(panels, [state, left_menu, right_menu] {
        auto make_panel = [](PanelState& ps, const Component& menu, bool active) {
            auto title_color = active ? theme::kTextAmberBright : theme::kTextAmber;
            auto border_color = active ? theme::kTextBright : theme::kBorderColor;

            std::string path_display = ps.current_path.empty() ? "Drive List" : ps.current_path;

            return vbox({
                text(" " + path_display + " ") | bold | color(title_color),
                separator() | color(border_color),
                text(" Name                     Size      Date") | color(theme::kTextAmber) | dim,
                separator() | color(border_color),
                menu->Render() | vscroll_indicator | frame | flex | color(theme::kTextGreen),
            }) | border | color(border_color) | flex;
        };

        return vbox({
            hbox({
                make_panel(state->left, left_menu, state->active_panel == 0),
                make_panel(state->right, right_menu, state->active_panel == 1),
            }) | flex,
            // Status / hotkey bar
            hbox({
                text(" c") | bold | color(theme::kHighlightText) | bgcolor(theme::kHighlight),
                text("Copy ") | color(theme::kBackground) | bgcolor(theme::kStatusBar),
                text(" m") | bold | color(theme::kHighlightText) | bgcolor(theme::kHighlight),
                text("Move ") | color(theme::kBackground) | bgcolor(theme::kStatusBar),
                text(" F7") | bold | color(theme::kHighlightText) | bgcolor(theme::kHighlight),
                text("MkDir ") | color(theme::kBackground) | bgcolor(theme::kStatusBar),
                text(" F8") | bold | color(theme::kHighlightText) | bgcolor(theme::kHighlight),
                text("Del ") | color(theme::kBackground) | bgcolor(theme::kStatusBar),
                text(" r") | bold | color(theme::kHighlightText) | bgcolor(theme::kHighlight),
                text("Ren ") | color(theme::kBackground) | bgcolor(theme::kStatusBar),
                text(" Tab") | bold | color(theme::kHighlightText) | bgcolor(theme::kHighlight),
                text("Switch ") | color(theme::kBackground) | bgcolor(theme::kStatusBar),
                text(" " + state->status_msg) | color(theme::kTextAmber),
            }) | bgcolor(theme::kBackground),
        }) | bgcolor(theme::kBackground);
    });

    return CatchEvent(renderer, [state](Event event) {
        // Enter = navigate into directory
        if (event == Event::Return) {
            auto& panel = state->ActivePanel();
            if (panel.selected >= 0 && panel.selected < static_cast<int>(panel.entries.size())) {
                auto& entry = panel.entries[panel.selected];
                if (entry.is_directory) {
                    panel.NavigateInto();
                    return true;
                }
            }
            return true;
        }

        // Tab = switch panels
        if (event == Event::Tab) {
            state->active_panel = 1 - state->active_panel;
            return true;
        }

        // c = Copy
        if (event == Event::Character('c') || event == Event::Character('C')) {
            auto& src_panel = state->ActivePanel();
            auto& dst_panel = state->OtherPanel();
            if (src_panel.selected >= 0 && src_panel.selected < static_cast<int>(src_panel.entries.size())) {
                auto& entry = src_panel.entries[src_panel.selected];
                if (!entry.is_directory && entry.name != "..") {
                    std::string dst = dst_panel.current_path;
                    if (!dst.empty() && dst.back() != '\\') dst += '\\';
                    dst += entry.name;

                    if (core::CopyFileWithProgress(entry.full_path, dst)) {
                        state->status_msg = "Copied: " + entry.name;
                        dst_panel.Refresh();
                    } else {
                        state->status_msg = "Copy failed: " + entry.name;
                    }
                }
            }
            return true;
        }

        // m = Move
        if (event == Event::Character('m') || event == Event::Character('M')) {
            auto& src_panel = state->ActivePanel();
            auto& dst_panel = state->OtherPanel();
            if (src_panel.selected >= 0 && src_panel.selected < static_cast<int>(src_panel.entries.size())) {
                auto& entry = src_panel.entries[src_panel.selected];
                if (entry.name != "..") {
                    std::string dst = dst_panel.current_path;
                    if (!dst.empty() && dst.back() != '\\') dst += '\\';
                    dst += entry.name;

                    if (core::MoveFileOp(entry.full_path, dst)) {
                        state->status_msg = "Moved: " + entry.name;
                        src_panel.Refresh();
                        dst_panel.Refresh();
                    } else {
                        state->status_msg = "Move failed: " + entry.name;
                    }
                }
            }
            return true;
        }

        // F7 = MkDir
        if (event == Event::F7) {
            auto& panel = state->ActivePanel();
            std::string new_dir = panel.current_path;
            if (!new_dir.empty() && new_dir.back() != '\\') new_dir += '\\';
            new_dir += "NewFolder";

            if (core::CreateDirectoryOp(new_dir)) {
                state->status_msg = "Created: NewFolder";
                panel.Refresh();
            } else {
                state->status_msg = "MkDir failed";
            }
            return true;
        }

        // F8 = Delete
        if (event == Event::F8) {
            auto& panel = state->ActivePanel();
            if (panel.selected >= 0 && panel.selected < static_cast<int>(panel.entries.size())) {
                auto& entry = panel.entries[panel.selected];
                if (entry.name != "..") {
                    if (core::DeleteFileOp(entry.full_path)) {
                        state->status_msg = "Deleted: " + entry.name;
                        panel.Refresh();
                    } else {
                        state->status_msg = "Delete failed: " + entry.name;
                    }
                }
            }
            return true;
        }

        // r = Rename
        if (event == Event::Character('r') || event == Event::Character('R')) {
            state->status_msg = "Rename: use m (move) to rename files";
            return true;
        }

        // Backspace = go up
        if (event == Event::Backspace) {
            auto& panel = state->ActivePanel();
            std::string parent = core::ParentPath(panel.current_path);
            if (!parent.empty()) {
                panel.current_path = parent;
                panel.selected = 0;
                panel.Refresh();
            }
            return true;
        }

        return false;
    });
}

} // namespace disktool::ui
