#include <disktool/util/admin_check.h>
#include <disktool/ui/app.h>
#include <cstdio>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

// Set up the console for true fullscreen TUI (no scrollbars)
static void SetupConsole() {
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);

    // Enable virtual terminal processing for ANSI escape codes
    DWORD mode = 0;
    GetConsoleMode(hOut, &mode);
    mode |= ENABLE_VIRTUAL_TERMINAL_PROCESSING | DISABLE_NEWLINE_AUTO_RETURN;
    SetConsoleMode(hOut, mode);

    // Enable mouse and window input
    GetConsoleMode(hIn, &mode);
    mode |= ENABLE_MOUSE_INPUT | ENABLE_WINDOW_INPUT;
    mode &= ~ENABLE_QUICK_EDIT_MODE;  // Disable quick edit (blocks mouse)
    SetConsoleMode(hIn, mode);

    // Set console screen buffer to match window size exactly (removes scrollbars)
    CONSOLE_SCREEN_BUFFER_INFO csbi;
    if (GetConsoleScreenBufferInfo(hOut, &csbi)) {
        COORD buf_size;
        buf_size.X = csbi.srWindow.Right - csbi.srWindow.Left + 1;
        buf_size.Y = csbi.srWindow.Bottom - csbi.srWindow.Top + 1;
        SetConsoleScreenBufferSize(hOut, buf_size);
    }

    // Set UTF-8 code pages
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);

    // Set console title
    SetConsoleTitleA("Denver Data Recovery - DiskTool v1.0");
}

int main() {
    if (!disktool::util::IsRunningAsAdmin()) {
        std::fprintf(stderr,
            "Denver Data Recovery - DiskTool v1.0\n"
            "Phone: 720.222.0110 | Web: denverdatarecovery.net\n\n"
            "This tool requires Administrator privileges.\n"
            "Please right-click and select 'Run as administrator'.\n");
        return 1;
    }

    SetupConsole();

    try {
        disktool::ui::App app;
        app.Run();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Fatal error: %s\n", e.what());
        return 1;
    }

    return 0;
}
