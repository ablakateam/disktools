#pragma once

#include <ftxui/component/component.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <string>
#include <vector>

namespace disktool::ui {

class App {
public:
    App();
    void Run();

private:
    ftxui::Component BuildUI();

    ftxui::ScreenInteractive screen_ = ftxui::ScreenInteractive::Fullscreen();
    int selected_tab_ = 0;

    // 0 = normal, 1 = exit dialog, 2 = help dialog
    int dialog_mode_ = 0;

    ftxui::Component disk_info_tab_;
    ftxui::Component sector_viewer_tab_;
    ftxui::Component file_manager_tab_;
    ftxui::Component defrag_tab_;
    ftxui::Component drive_health_tab_;
};

} // namespace disktool::ui
