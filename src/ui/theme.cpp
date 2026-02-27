#include <disktool/ui/theme.h>

namespace disktool::ui::theme {

using namespace ftxui;

Element DosPanel(Element content, const std::string& title) {
    if (title.empty()) {
        return content | border | color(kBorderColor) | bgcolor(kBackground);
    }
    return window(text(title) | bold | color(kTextBright), content)
        | color(kBorderColor) | bgcolor(kBackground);
}

Element DosStatusBar(const std::string& text_str) {
    return text(text_str) | color(kBackground) | bgcolor(kStatusBar);
}

Decorator DosStyle() {
    return color(kTextGreen) | bgcolor(kBackground);
}

} // namespace disktool::ui::theme
