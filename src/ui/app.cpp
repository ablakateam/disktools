#include <disktool/ui/app.h>
#include <disktool/ui/theme.h>
#include <disktool/ui/disk_info.h>
#include <disktool/ui/hex_viewer.h>
#include <disktool/ui/file_manager.h>
#include <disktool/ui/defrag_view.h>
#include <disktool/ui/drive_health.h>

#include <ftxui/component/component.hpp>
#include <ftxui/dom/elements.hpp>
#include <ftxui/component/event.hpp>

namespace disktool::ui {

using namespace ftxui;

App::App() {
    disk_info_tab_     = CreateDiskInfoTab();
    sector_viewer_tab_ = CreateHexViewerTab();
    file_manager_tab_  = CreateFileManagerTab();
    defrag_tab_        = CreateDefragTab(screen_);
    drive_health_tab_  = CreateDriveHealthTab(screen_);
}

void App::Run() {
    screen_.Loop(BuildUI());
}

Component App::BuildUI() {
    // No top tab toggle - tabs are switched via F-keys (NC style)
    auto tab_content = Container::Tab({
        disk_info_tab_,
        sector_viewer_tab_,
        file_manager_tab_,
        defrag_tab_,
        drive_health_tab_,
    }, &selected_tab_);

    auto main_container = Container::Vertical({
        tab_content,
    });

    // ---- Exit dialog buttons ----
    auto exit_yes_btn = Button(" Yes - Exit ", [&] {
        dialog_mode_ = 0;
        screen_.Exit();
    });
    auto exit_no_btn = Button(" No - Cancel ", [&] {
        dialog_mode_ = 0;
    });
    auto exit_buttons = Container::Horizontal({ exit_yes_btn, exit_no_btn });

    // ---- Help dialog button ----
    auto help_close_btn = Button(" Close (F1/Esc) ", [&] {
        dialog_mode_ = 0;
    });

    // Focus router: 0=main, 1=exit dialog, 2=help dialog
    auto focus_router = Container::Tab({
        main_container,   // 0
        exit_buttons,     // 1
        help_close_btn,   // 2
    }, &dialog_mode_);

    // Build the NC-style function key bar at the bottom
    auto build_fkey_bar = [&]() -> Element {
        // Each F-key item: bold key label on highlight bg + description on status bg
        // Active tab gets inverted/bright treatment
        struct FKeyItem {
            std::string key;
            std::string label;
            int tab_idx;  // -1 = not a tab, -2 = quit
        };

        FKeyItem items[] = {
            {"F2", "Info",    0},
            {"F3", "Hex",     1},
            {"F4", "Files",   2},
            {"F5", "Defrag",  3},
            {"F6", "Health",  4},
        };

        Elements bar;
        for (auto& item : items) {
            bool active = (selected_tab_ == item.tab_idx);
            if (active) {
                // Active tab: bright white text on highlight background
                bar.push_back(
                    hbox({
                        text(item.key) | bold,
                        text(item.label),
                    }) | color(theme::kHighlightText) | bgcolor(theme::kHighlight)
                );
            } else {
                // Inactive: key on dark bg, label on status bar
                bar.push_back(hbox({
                    text(item.key) | bold | color(theme::kHighlightText) | bgcolor(theme::kHighlight),
                    text(item.label) | color(theme::kBackground) | bgcolor(theme::kStatusBar),
                }));
            }
            bar.push_back(text(" ") | bgcolor(theme::kBackground));
        }

        // Spacer
        bar.push_back(text("") | flex);

        // F1 Help
        bar.push_back(hbox({
            text("F1") | bold | color(theme::kHighlightText) | bgcolor(theme::kHighlight),
            text("Help") | color(theme::kBackground) | bgcolor(theme::kStatusBar),
        }));
        bar.push_back(text(" ") | bgcolor(theme::kBackground));

        // F10 Quit
        bar.push_back(hbox({
            text("F10") | bold | color(theme::kHighlightText) | bgcolor(theme::kHighlight),
            text("Quit") | color(theme::kBackground) | bgcolor(theme::kStatusBar),
        }));

        return hbox(std::move(bar)) | bgcolor(theme::kBackground);
    };

    // Build the main screen element
    auto build_main = [&, tab_content]() -> Element {
        return vbox({
            text("  Denver Data Recovery - DiskTool v1.0  ") | bold
                | color(theme::kHighlightText) | bgcolor(theme::kHighlight)
                | center,
            hbox({
                text("  Phone: 720.222.0110") | color(theme::kTextAmber),
                text("  |  ") | color(theme::kBorderColor),
                text("Web: denverdatarecovery.net  ") | color(theme::kTextAmber),
            }) | center | bgcolor(theme::kBackground),
            separator() | color(theme::kBorderColor),
            tab_content->Render() | flex | bgcolor(theme::kBackground),
            separator() | color(theme::kBorderColor),
            build_fkey_bar(),
        }) | bgcolor(theme::kBackground);
    };

    // Build the exit dialog element
    auto build_exit_dialog = [&, exit_buttons]() -> Element {
        return vbox({
            text("") ,
            text("  Are you sure you want to exit?  ") | bold | color(theme::kTextBright),
            text("") ,
            text("  All running operations will be stopped.  ") | color(theme::kWarningYellow),
            text("  Press Y=Yes  N=No  ") | color(theme::kTextGreen),
            text("") ,
            separator() | color(theme::kBorderColor),
            text("") ,
            exit_buttons->Render() | center,
            text("") ,
        }) | border | color(theme::kTextAmber) | bgcolor(theme::kBackground)
           | size(WIDTH, EQUAL, 50) | center;
    };

    // Build the help dialog element
    auto build_help_dialog = [&, help_close_btn]() -> Element {
        auto help_content = vbox({
            text("  Denver Data Recovery - DiskTool v1.0  ") | bold
                | color(theme::kHighlightText) | bgcolor(theme::kHighlight) | center,
            text("  Phone: 720.222.0110  |  Web: denverdatarecovery.net  ")
                | color(theme::kTextAmber) | center,
            separator() | color(theme::kBorderColor),
            text("  NAVIGATION  ") | bold | color(theme::kTextBright),
            separator() | color(theme::kBorderColor),
            hbox({ text("  F2         ") | bold | color(theme::kTextAmber), text("Disk Info") | color(theme::kTextGreen) }),
            hbox({ text("  F3         ") | bold | color(theme::kTextAmber), text("Sector Viewer (Hex)") | color(theme::kTextGreen) }),
            hbox({ text("  F4         ") | bold | color(theme::kTextAmber), text("File Manager") | color(theme::kTextGreen) }),
            hbox({ text("  F5         ") | bold | color(theme::kTextAmber), text("Defragmentation") | color(theme::kTextGreen) }),
            hbox({ text("  F6         ") | bold | color(theme::kTextAmber), text("Drive Health") | color(theme::kTextGreen) }),
            hbox({ text("  F1         ") | bold | color(theme::kTextAmber), text("This help screen") | color(theme::kTextGreen) }),
            hbox({ text("  F10 / Esc  ") | bold | color(theme::kTextAmber), text("Quit") | color(theme::kTextGreen) }),
            separator() | color(theme::kBorderColor),
            text("  FEATURES  ") | bold | color(theme::kTextBright),
            separator() | color(theme::kBorderColor),
            text("  Disk Info     - Physical drives & volume details") | color(theme::kTextGreen),
            text("  Sector Viewer - Raw sector hex dump reader") | color(theme::kTextGreen),
            text("  File Manager  - Dual-panel Norton Commander") | color(theme::kTextGreen),
            text("  Defrag        - Analyze & defrag NTFS volumes") | color(theme::kTextGreen),
            text("  Drive Health  - S.M.A.R.T. / Surface scan / Repair") | color(theme::kTextGreen),
            separator() | color(theme::kBorderColor),
            text("  SECTOR VIEWER  ") | bold | color(theme::kTextBright),
            separator() | color(theme::kBorderColor),
            hbox({ text("  Enter      ") | bold | color(theme::kTextAmber), text("Read sector") | color(theme::kTextGreen) }),
            hbox({ text("  PgUp/PgDn  ") | bold | color(theme::kTextAmber), text("Navigate sectors") | color(theme::kTextGreen) }),
            separator() | color(theme::kBorderColor),
            text("  FILE MANAGER  ") | bold | color(theme::kTextBright),
            separator() | color(theme::kBorderColor),
            hbox({ text("  Enter      ") | bold | color(theme::kTextAmber), text("Open directory") | color(theme::kTextGreen) }),
            hbox({ text("  Backspace  ") | bold | color(theme::kTextAmber), text("Go up") | color(theme::kTextGreen) }),
            hbox({ text("  c=Copy  m=Move  F7=MkDir  F8=Delete") | color(theme::kTextAmber) }),
            hbox({ text("  Tab        ") | bold | color(theme::kTextAmber), text("Switch panel") | color(theme::kTextGreen) }),
            separator() | color(theme::kBorderColor),
            text("  DRIVE HEALTH  ") | bold | color(theme::kTextBright),
            separator() | color(theme::kBorderColor),
            text("  S.M.A.R.T.    - Read drive health attributes") | color(theme::kTextGreen),
            text("  Surface Scan  - Test every sector for speed") | color(theme::kTextGreen),
            text("  File Density  - Heat map of file distribution") | color(theme::kTextGreen),
            text("  Repair        - Write zeros to remap bad sectors") | color(theme::kTextGreen),
            separator() | color(theme::kBorderColor),
            text("  Requires Administrator privileges  ")
                | color(theme::kWarningYellow) | center,
        });

        return vbox({
            help_content | vscroll_indicator | frame | flex,
            help_close_btn->Render() | center,
        }) | border | color(theme::kTextAmber) | bgcolor(theme::kBackground)
           | size(WIDTH, EQUAL, 62) | size(HEIGHT, LESS_THAN, 30) | center;
    };

    // Final renderer composites main + overlay dialogs
    auto final_renderer = Renderer(focus_router, [&, build_main, build_exit_dialog, build_help_dialog] {
        auto main_el = build_main();

        if (dialog_mode_ == 1) {
            return dbox({
                main_el | dim,
                build_exit_dialog() | clear_under | center | vcenter,
            });
        }

        if (dialog_mode_ == 2) {
            return dbox({
                main_el | dim,
                build_help_dialog() | clear_under | center | vcenter,
            });
        }

        return main_el;
    });

    // Global event handler
    return CatchEvent(final_renderer, [&](Event event) {
        // ---- Help dialog active ----
        if (dialog_mode_ == 2) {
            if (event == Event::F1 || event == Event::Escape ||
                event == Event::Return) {
                dialog_mode_ = 0;
                return true;
            }
            return false;
        }

        // ---- Exit dialog active ----
        if (dialog_mode_ == 1) {
            if (event == Event::Escape ||
                event == Event::Character('n') ||
                event == Event::Character('N')) {
                dialog_mode_ = 0;
                return true;
            }
            if (event == Event::Character('y') ||
                event == Event::Character('Y')) {
                dialog_mode_ = 0;
                screen_.Exit();
                return true;
            }
            // Let Enter/arrows through to the exit_buttons
            return false;
        }

        // ---- Normal mode: F-key tab switching ----
        if (event == Event::F1) { dialog_mode_ = 2; return true; }
        if (event == Event::F2) { selected_tab_ = 0; return true; }
        if (event == Event::F3) { selected_tab_ = 1; return true; }
        if (event == Event::F4) { selected_tab_ = 2; return true; }
        if (event == Event::F5) { selected_tab_ = 3; return true; }
        if (event == Event::F6) { selected_tab_ = 4; return true; }

        if (event == Event::F10 || event == Event::Escape) {
            dialog_mode_ = 1;
            return true;
        }

        return false;
    });
}

} // namespace disktool::ui
