# DiskTool Changelog

**Denver Data Recovery**
Phone: 720.222.0110 | Web: denverdatarecovery.net

---

## v1.0.1 — Bug Fix Release (2026-02-26)

Full code audit and verification pass. Fixed 10 bugs across 6 source files — 6 HIGH severity, 2 MEDIUM, 2 LOW. Clean rebuild, no regressions.

### HIGH — Data Races in Canvas Rendering

**Files**: `defrag_view.cpp`, `drive_health.cpp`

Canvas callbacks in FTXUI run during the paint phase, *after* the renderer callback returns and the mutex is released. Three canvas lambdas captured shared data by reference (`&cmap`, `&smap`, `&dmap`), creating data races with background worker threads that modify the same data.

**Fix**: Copy the map data by value while the mutex is held, then move the copy into the canvas lambda capture. The canvas callback now operates on its own snapshot.

```cpp
// Before (data race — smap read outside lock during paint)
auto& smap = state->scanner->GetSectorMap();
canvas([&smap, ...](Canvas& c) { /* reads smap */ });

// After (safe — snapshot copied under lock, moved into lambda)
auto smap = state->scanner->GetSectorMap();
canvas([smap = std::move(smap), ...](Canvas& c) { /* reads own copy */ });
```

**Affected canvases**: Defrag cluster map, Surface scan heat map, File density heat map.

---

### HIGH — Destructor Race Conditions

**Files**: `surface_scan.cpp`, `defrag_engine.cpp`

`SurfaceScanner` and `DefragEngine` destructors called `RequestStop()` then immediately closed the drive handle. If the background operation hadn't finished yet, the handle could be closed while still in use (or double-closed if the operation also closes it).

**Fix**: After requesting stop, spin-wait for the `running_` atomic flag to clear before closing the handle. Also set handle to `INVALID_HANDLE_VALUE` after close to prevent double-close.

```cpp
// Before
SurfaceScanner::~SurfaceScanner() {
    RequestStop();
    if (drive_handle_ != INVALID_HANDLE_VALUE)
        CloseHandle(drive_handle_);
}

// After
SurfaceScanner::~SurfaceScanner() {
    RequestStop();
    while (running_.load()) Sleep(10);  // wait for operation to finish
    if (drive_handle_ != INVALID_HANDLE_VALUE) {
        CloseHandle(drive_handle_);
        drive_handle_ = INVALID_HANDLE_VALUE;
    }
}
```

---

### HIGH — FormatFileTime Undefined Behavior

**File**: `string_utils.cpp`

`FormatFileTime` accepted a `const FILETIME&` but used `const_cast` to pass the same address as both input and output to `FileTimeToLocalFileTime`. This is undefined behavior (mutating a const reference) and silently corrupted the caller's `FILETIME` data.

**Fix**: Convert into a local `FILETIME` variable instead of mutating the input.

```cpp
// Before (UB — mutates const reference)
FileTimeToLocalFileTime(&ft, const_cast<FILETIME*>(&ft));
FileTimeToSystemTime(&ft, &st);

// After (safe — uses local copy)
FILETIME local_ft;
FileTimeToLocalFileTime(&ft, &local_ft);
FileTimeToSystemTime(&local_ft, &st);
```

---

### HIGH — Sort Comparator Strict Weak Ordering Violation

**File**: `file_ops.cpp`

The directory listing sort comparator returned `true` whenever `a.name == ".."`, without first checking if *both* entries are `".."`. If the listing contained two `".."` entries (shouldn't happen, but must be safe), `compare(a,b)` and `compare(b,a)` would both return `true`, violating strict weak ordering — undefined behavior in `std::sort`.

**Fix**: Added an early check for `a.name == ".." && b.name == ".."` returning `false` (equal elements must compare as not-less-than).

```cpp
// Before
if (a.name == "..") return true;   // UB if both are ".."

// After
if (a.name == ".." && b.name == "..") return false;
if (a.name == "..") return true;
```

---

### MEDIUM — Density Button Overwrites Surface Scanner

**File**: `drive_health.cpp`

The "Build Density Map" button created a new `SurfaceScanner` and assigned it to `state->scanner`, destroying the previous scanner that held surface scan results. The Repair tab depends on those results to find bad sectors.

**Fix**: Added a separate `density_scanner` member. The density button now creates its scanner there, leaving the main `scanner` (with surface scan results) intact.

---

### MEDIUM — Density Button Ignores Drive Type

**File**: `drive_health.cpp`

The density button picked `volumes[0].drive_letter` regardless of drive type. On systems where the first volume is a removable or network drive, this would fail or scan the wrong drive.

**Fix**: Iterate volumes and pick the first `Fixed` type volume.

---

### LOW — Unused Variable

**File**: `drive_health.cpp`

`std::string repair_anim` was declared but never used in the repair visualization block. Removed.

---

## v1.0.0 — Initial Release (2026-02-26)

- Application shell with Norton Commander-style F-key navigation
- F2 Disk Info: Physical drive geometry and logical volume details
- F3 Hex Viewer: Raw sector reading with hex + ASCII dump
- F4 File Manager: Dual-panel file browser with copy/move/delete
- F5 Defrag: NTFS volume analysis and defragmentation with animated cluster map
- F6 Drive Health: S.M.A.R.T. monitoring, surface scanning, file density maps, sector repair
- Exit confirmation dialog, scrollable help screen
- Rich animations: EKG heartbeat, scanning beam, rain cascade, cluster pulse
- Fullscreen console with no scrollbars, UTF-8 support
- Static-linked standalone executable (~4.6 MB)
