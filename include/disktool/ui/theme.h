#pragma once

#include <ftxui/dom/elements.hpp>
#include <ftxui/screen/color.hpp>
#include <string>

namespace disktool::ui::theme {

// DOS color palette
inline const auto kTextGreen       = ftxui::Color::RGB(0, 170, 0);
inline const auto kTextBright      = ftxui::Color::RGB(85, 255, 85);
inline const auto kTextAmber       = ftxui::Color::RGB(255, 176, 0);
inline const auto kTextAmberBright = ftxui::Color::RGB(255, 214, 90);
inline const auto kBackground      = ftxui::Color::RGB(0, 0, 0);
inline const auto kBorderColor     = ftxui::Color::RGB(0, 170, 0);
inline const auto kHighlight       = ftxui::Color::RGB(0, 0, 170);
inline const auto kHighlightText   = ftxui::Color::RGB(255, 255, 255);
inline const auto kStatusBar       = ftxui::Color::RGB(0, 170, 170);
inline const auto kErrorRed        = ftxui::Color::RGB(170, 0, 0);
inline const auto kWarningYellow   = ftxui::Color::RGB(170, 170, 0);

// Defrag cluster map colors
inline const auto kClusterFree     = ftxui::Color::RGB(0, 0, 0);
inline const auto kClusterUsed     = ftxui::Color::RGB(0, 0, 170);
inline const auto kClusterFrag     = ftxui::Color::RGB(170, 0, 0);
inline const auto kClusterMoving   = ftxui::Color::RGB(170, 170, 0);
inline const auto kClusterSystem   = ftxui::Color::RGB(170, 0, 170);

// Styling helpers
ftxui::Element DosPanel(ftxui::Element content, const std::string& title = "");
ftxui::Element DosStatusBar(const std::string& text);
ftxui::Decorator DosStyle();

} // namespace disktool::ui::theme
