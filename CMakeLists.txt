cmake_minimum_required(VERSION 3.20)
project(DiskTool VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# --- Fetch FTXUI ---
include(FetchContent)
FetchContent_Declare(
  ftxui
  GIT_REPOSITORY https://github.com/ArthurSonzogni/FTXUI
  GIT_TAG        v6.1.9
)
set(FTXUI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(FTXUI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(FTXUI_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(ftxui)

# --- Core library (no FTXUI dependency) ---
add_library(disktool_core STATIC
  src/core/disk_io.cpp
  src/core/drive_enum.cpp
  src/core/file_ops.cpp
  src/core/defrag_engine.cpp
  src/core/smart.cpp
  src/core/surface_scan.cpp
  src/util/admin_check.cpp
  src/util/string_utils.cpp
)
target_include_directories(disktool_core PUBLIC include)
target_link_libraries(disktool_core PRIVATE setupapi)

# --- UI library (depends on FTXUI + core) ---
add_library(disktool_ui STATIC
  src/ui/theme.cpp
  src/ui/app.cpp
  src/ui/hex_viewer.cpp
  src/ui/file_manager.cpp
  src/ui/disk_info.cpp
  src/ui/defrag_view.cpp
  src/ui/drive_health.cpp
)
target_include_directories(disktool_ui PUBLIC include)
target_link_libraries(disktool_ui
  PUBLIC disktool_core
  PUBLIC ftxui::screen ftxui::dom ftxui::component
)

# --- Executable ---
add_executable(disktool src/main.cpp)
target_link_libraries(disktool PRIVATE disktool_ui)

if(MINGW)
  target_link_options(disktool PRIVATE -static)
endif()
