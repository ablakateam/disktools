# DiskTool v1.0

**Denver Data Recovery - Low-Level Disk Utility Suite**

Phone: 720.222.0110 | Web: [denverdatarecovery.net](https://denverdatarecovery.net)

A retro DOS-style terminal UI disk utility for Windows that provides raw sector reading, dual-panel file management, disk defragmentation, and comprehensive drive health diagnostics — all in a green-on-black TUI reminiscent of Norton Commander.

![C++20](https://img.shields.io/badge/C%2B%2B-20-blue)
![Windows](https://img.shields.io/badge/Platform-Windows%2010%2B-0078d4)
![License](https://img.shields.io/badge/License-Proprietary-red)

---

## Features

| Tab | Description |
|-----|-------------|
| **F2 Disk Info** | Physical drive geometry and logical volume details with usage bars |
| **F3 Hex Viewer** | Raw sector reading with hex + ASCII dump, PageUp/Down navigation |
| **F4 File Manager** | Dual-panel Norton Commander-style file browser with copy/move/delete |
| **F5 Defrag** | NTFS volume analysis and defragmentation with animated cluster map |
| **F6 Drive Health** | S.M.A.R.T. monitoring, surface scanning, file density maps, sector repair |

See [FEATURES.md](FEATURES.md) for detailed documentation of every feature.
See [CHANGELOG.md](CHANGELOG.md) for version history and bug fixes.

---

## Requirements

- **OS**: Windows 10 or later (64-bit)
- **Privileges**: Administrator (right-click → Run as administrator)
- **Build tools**: CMake 3.20+, C++20 compiler (MinGW-w64 g++ 13+ or MSVC 2022)
- **Dependencies**: FTXUI v6.1.9 (fetched automatically via CMake)

## Building

### MinGW-w64

```bash
mkdir build && cd build
cmake -G "MinGW Makefiles" ..
cmake --build .
```

### MSVC (Visual Studio 2022)

```bash
mkdir build && cd build
cmake -G "Visual Studio 17 2022" ..
cmake --build . --config Release
```

### Output

The build produces a single statically-linked executable: `disktool.exe` (~4.7 MB)

No external DLLs required — runs standalone on any Windows 10+ machine.

---

## Usage

```
# Must run as Administrator
disktool.exe
```

If not running with admin privileges, the tool will display an error message and exit.

### Keyboard Shortcuts

#### Global Navigation

| Key | Action |
|-----|--------|
| `F2` | Switch to Disk Info tab |
| `F3` | Switch to Hex Viewer tab |
| `F4` | Switch to File Manager tab |
| `F5` | Switch to Defrag tab |
| `F6` | Switch to Drive Health tab |
| `F1` | Open Help dialog |
| `F10` / `Esc` | Exit (with confirmation) |

#### Hex Viewer

| Key | Action |
|-----|--------|
| `Enter` | Read the specified sector |
| `PageUp` | Previous sector |
| `PageDown` | Next sector |

#### File Manager

| Key | Action |
|-----|--------|
| `Enter` | Open directory / select drive |
| `Backspace` | Go up one directory |
| `Tab` | Switch between left/right panels |
| `c` | Copy selected file to other panel |
| `m` | Move selected file to other panel |
| `F7` | Create new directory |
| `F8` | Delete selected file/directory |
| `r` | Rename (use move) |

---

## Architecture

```
DiskTool/
├── CMakeLists.txt              # Build config, FetchContent for FTXUI
├── README.md                   # This file
├── FEATURES.md                 # Detailed feature documentation
├── include/disktool/
│   ├── core/                   # Low-level disk operations (no UI dependency)
│   │   ├── disk_io.h           # DiskHandle: open drives, read sectors, geometry
│   │   ├── drive_enum.h        # Enumerate physical + logical drives
│   │   ├── file_ops.h          # File operations (copy, move, delete, list)
│   │   ├── defrag_engine.h     # Defrag: bitmap, scan, FSCTL_MOVE_FILE
│   │   ├── smart.h             # S.M.A.R.T. attribute reading
│   │   └── surface_scan.h      # Surface scanner, sector repair, density map
│   ├── ui/                     # FTXUI-based terminal UI
│   │   ├── theme.h             # DOS color palette (green/amber/blue)
│   │   ├── app.h               # Main app shell with F-key navigation
│   │   ├── disk_info.h         # Drive list + details panel
│   │   ├── hex_viewer.h        # Sector hex dump viewer
│   │   ├── file_manager.h      # Dual-panel file browser
│   │   ├── defrag_view.h       # Cluster map + defrag controls
│   │   └── drive_health.h      # Health diagnostics tab
│   └── util/                   # Shared utilities
│       ├── admin_check.h       # Elevation verification
│       └── string_utils.h      # Hex/size/date formatting
└── src/                        # Implementation files (*.cpp)
    ├── main.cpp                # Entry point, console setup
    ├── core/                   # 6 files, ~1,600 lines
    ├── ui/                     # 7 files, ~2,400 lines
    └── util/                   # 2 files, ~90 lines
```

### Library Structure

| Library | Purpose | Dependencies |
|---------|---------|--------------|
| `disktool_core` | Disk I/O, drive enumeration, defrag, SMART, surface scan | Win32 APIs, setupapi |
| `disktool_ui` | Terminal UI components and rendering | disktool_core, FTXUI |
| `disktool` (exe) | Entry point | disktool_ui |

### Key Windows APIs Used

- `CreateFileA` with `FILE_FLAG_NO_BUFFERING` for raw disk access
- `DeviceIoControl` with `IOCTL_DISK_GET_DRIVE_GEOMETRY_EX` for drive geometry
- `FSCTL_GET_VOLUME_BITMAP` / `FSCTL_GET_RETRIEVAL_POINTERS` / `FSCTL_MOVE_FILE` for defragmentation
- `SMART_GET_VERSION` / `SMART_RCV_DRIVE_DATA` for S.M.A.R.T. health monitoring
- `VirtualAlloc` for sector-aligned I/O buffers
- `QueryPerformanceCounter` for high-precision sector timing
- `SetConsoleScreenBufferSize` for true fullscreen (no scrollbars)

---

## Statistics

- **31 source files** (15 headers + 16 implementations)
- **~4,700 lines** of C++20 code
- **Single static executable** — no DLL dependencies
- **Zero external dependencies** beyond FTXUI (auto-fetched)

---

## License

Proprietary — Denver Data Recovery. All rights reserved.

## Contact

- **Phone**: 720.222.0110
- **Email**: [info@denverdatarecovery.net](mailto:info@denverdatarecovery.net)
- **Web**: [www.denverdatarecovery.net](https://www.denverdatarecovery.net)
