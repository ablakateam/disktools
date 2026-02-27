# DiskTool v1.0 - Feature Documentation

**Denver Data Recovery**
Phone: 720.222.0110 | Web: denverdatarecovery.net

---

## Table of Contents

1. [Application Shell](#application-shell)
2. [F2 — Disk Info](#f2--disk-info)
3. [F3 — Sector Viewer (Hex)](#f3--sector-viewer-hex)
4. [F4 — File Manager](#f4--file-manager)
5. [F5 — Defragmentation](#f5--defragmentation)
6. [F6 — Drive Health](#f6--drive-health)
7. [Technical Details](#technical-details)

---

## Application Shell

### Layout
- **Title Bar**: Denver Data Recovery branding with contact info, centered at top
- **Content Area**: Full-height flex area for the active tab
- **Bottom Bar**: Norton Commander-style function key bar with highlighted active tab

### Navigation
- Function keys F2-F6 switch between the five main tabs instantly
- F1 opens a scrollable help dialog with all keyboard shortcuts
- F10 or Escape opens an exit confirmation dialog with Y/N/button support
- The active tab is highlighted in the bottom bar (bright white on blue)

### Console Setup
- Virtual terminal processing enabled for ANSI escape codes
- Screen buffer matches window size exactly (eliminates scrollbars)
- Quick Edit mode disabled to allow mouse input
- UTF-8 code pages set for Unicode character rendering
- Console title set to "Denver Data Recovery - DiskTool v1.0"

### Dialogs
- **Exit Dialog**: Modal overlay with dimmed background, Y/N keyboard shortcuts and clickable buttons
- **Help Dialog**: Scrollable help screen with all features and shortcuts listed, closeable with F1/Esc/Enter

---

## F2 — Disk Info

Displays detailed information about all detected storage devices.

### Physical Drives
- Enumerates PhysicalDrive0 through PhysicalDrive15
- Shows drive geometry: total size, bytes per sector, sectors per track, tracks per cylinder, cylinder count
- Model name displayed for each drive

### Logical Volumes
- Lists all mounted drive letters (A-Z)
- For each volume shows:
  - Drive letter and volume label
  - File system type (NTFS, FAT32, exFAT, etc.)
  - Drive type (Fixed, Removable, Remote, CDROM, RAMDisk)
  - Total capacity and free space
  - Visual usage gauge bar (percentage filled)
  - Bytes per sector and sectors per cluster

### Layout
- Left panel: Scrollable drive/volume list
- Right panel: Detailed information for the selected item

---

## F3 — Sector Viewer (Hex)

Raw sector reader with traditional hex dump display.

### Drive Selection
- Menu listing all available physical and logical drives
- Select any drive to read from

### Sector Reading
- Input field for sector number (decimal)
- Reads one sector at a time (typically 512 bytes)
- Uses VirtualAlloc-aligned buffers for FILE_FLAG_NO_BUFFERING compatibility

### Hex Dump Display
- Standard hex dump format: `Offset | Hex bytes | ASCII`
- 16 bytes per row
- Non-printable characters shown as dots in ASCII column
- Color-coded: offsets in amber, hex data in green, ASCII in bright green

### Navigation
- `Enter`: Read the entered sector number
- `PageDown`: Advance to next sector
- `PageUp`: Go to previous sector
- Sector number updates automatically during navigation

---

## F4 — File Manager

Dual-panel Norton Commander-style file browser.

### Panel Layout
- Two side-by-side panels, each showing a directory listing
- Active panel highlighted with brighter border and title
- Each entry shows: name, size (or `<DIR>`), date
- Directories shown in brackets: `[dirname]`

### Navigation
- `Enter`: Open selected directory or drive
- `Backspace`: Navigate to parent directory
- `Tab`: Switch active panel
- Arrow keys: Move selection within the active panel
- When at filesystem root, going up shows a drive selection list

### File Operations
- `c`: Copy selected file from active panel to other panel's directory
- `m`: Move selected file from active panel to other panel's directory
- `F7`: Create new directory ("NewFolder") in active panel
- `F8`: Delete selected file or empty directory
- Status messages shown in the bottom bar after each operation

### Drive List
- When navigating above the root directory, shows all available drives
- Each drive shown as `[C:\]`, `[D:\]` etc. with `<DRV>` type indicator
- Select a drive to navigate into its root directory

---

## F5 — Defragmentation

NTFS volume analysis and defragmentation with real-time animated cluster map.

### Drive Selection
- Lists only NTFS fixed volumes (defrag is NTFS-specific)
- Shows drive letter, file system, label, and total size

### Analysis (Two-Phase)

**Phase 1 — Volume Bitmap**
- Reads the NTFS volume bitmap via `FSCTL_GET_VOLUME_BITMAP`
- Auto-growing buffer (starts 1MB, doubles up to 256MB)
- Progress bar with percentage, braille spinner, and block wave animation
- Maps every cluster as Free or Occupied

**Phase 2 — File Scanning**
- Recursively scans all files on the volume
- Uses `FSCTL_GET_RETRIEVAL_POINTERS` to get file extent (fragment) data
- Files with more than 1 extent are marked as fragmented
- Reports: files scanned, directories scanned, fragmented files found
- Fragmented clusters marked in the cluster map

### Cluster Map Visualization
- Canvas-based display using DrawBlock (2x2 resolution per cell)
- Color-coded by cluster state:
  - **Black**: Free space
  - **Blue**: Occupied (contiguous)
  - **Red**: Fragmented
  - **Yellow**: Being moved
  - **Magenta**: System
- Automatically downsamples large volumes to fit the display
- Pulsing red animation on fragmented clusters during defrag

### Defragmentation
- Opens volume with read/write access
- For each fragmented file:
  1. Reads current extent layout
  2. Searches cluster map for contiguous free space
  3. Issues `FSCTL_MOVE_FILE` to relocate the file
  4. Updates the cluster map in real-time
- Files sorted by fragment count (most fragmented first)
- Animated spinner + progress gauge with percentage
- File counter shows current progress

### Statistics Panel
- Total clusters and free clusters with percentage
- Fragmented file count
- Files defragmented and clusters moved
- Real-time file/directory scan counters during analysis

### Controls
- **Analyze**: Start two-phase analysis
- **Defrag**: Begin defragmentation (requires completed analysis)
- **Stop**: Cancel running operation (safe — waits for current file)

---

## F6 — Drive Health

Comprehensive drive health diagnostics with four sub-tabs.

### Sub-tab: S.M.A.R.T.

**Reading SMART Data**
- Opens physical drive via `SMART_GET_VERSION` and `SMART_RCV_DRIVE_DATA`
- Reads IDENTIFY DEVICE for model, serial number, firmware revision
- Reads SMART attributes (30 entries with current/worst/threshold/raw values)
- Reads SMART thresholds for failure detection
- Animated EKG heartbeat + scanning block wave during loading

**Drive Information**
- Model name, serial number, firmware revision
- Temperature with visual gauge bar (green < 40C, yellow < 50C, red > 50C)
- Power-on hours with comma-formatted display
- Overall health verdict: GOOD / WARNING / CRITICAL

**Attribute Table**
- Scrollable table with columns: ID, Name, Current, Worst, Threshold, Raw
- Color-coded rows:
  - **Green**: Healthy (well above threshold)
  - **Yellow**: Warning (approaching threshold, or critical raw values > 0)
  - **Red**: Failing (current value at or below threshold)
- 50+ attribute names recognized (standard ATA/SATA and SSD-specific)

**Health Assessment Logic**
- CRITICAL: Any pre-fail attribute has current value <= threshold
- WARNING: Reallocated sectors (ID 5), pending sectors (ID 197), or offline uncorrectable (ID 198) have non-zero raw values, or spin retry count (ID 10) > 0
- GOOD: All attributes healthy

### Sub-tab: Surface Scan

**Scanning**
- Opens drive with `FILE_FLAG_NO_BUFFERING` for direct sector access
- Reads in chunks (size auto-scaled by drive capacity):
  - < 10GB: 64KB chunks
  - < 100GB: 256KB chunks
  - < 1TB: 1MB chunks
  - >= 1TB: 4MB chunks
- Each chunk timed with `QueryPerformanceCounter`
- Sector health categorized by read latency:
  - **Good** (green): < 10ms
  - **Normal** (blue): < 50ms
  - **Slow** (yellow): < 200ms
  - **Very Slow** (orange): < 1000ms
  - **Bad** (red): >= 1000ms or read failure

**Heat Map Visualization**
- Canvas-based with 2x2 block resolution
- Color-coded by worst health in each display cell
- Animated scanning beam: bright white glow sweeps across the map
- Trailing fade-out effect behind the scan head
- Bad sectors pulse red continuously
- Legend bar with percentage breakdown

**Controls**
- **Start Scan**: Begin surface test
- **Pause**: Pause/resume scanning
- **Stop**: Cancel scan (results preserved)

**Statistics**
- Count by category (good/normal/slow/very slow/bad)
- Current read speed in MB/s
- Average latency in milliseconds
- Progress bar with percentage and spinner

### Sub-tab: File Density

**Building the Map**
- Scans all files on a logical volume recursively
- Uses `FSCTL_GET_RETRIEVAL_POINTERS` to map file cluster locations
- Counts file extents per region of the drive
- Progress reports every 100 files scanned

**Density Visualization**
- Canvas heat map with smooth color gradient:
  - **Black**: Empty (no files)
  - **Blue**: Low density
  - **Green**: Medium density
  - **Yellow**: High density
  - **Red**: Very high density (heavily used area)
- Shows total files mapped
- Animated rain/cascade effect during building with gradient-colored falling blocks

### Sub-tab: Repair

**Bad Sector Detection**
- Lists bad sectors found during the most recent Surface Scan
- Each entry shows the sector range (chunk start - chunk end)
- Bad sectors pulse red in the list for visual emphasis
- Up to 100 bad sectors displayed with scrolling

**Sector Repair**
- Writes zeros to each sector in bad chunks
- Forces the drive firmware to remap bad sectors to spare area
- Per-sector write with `FILE_FLAG_WRITE_THROUGH` for immediate flush
- Animated progress: red blocks turn green as sectors are repaired
- Flashing yellow block shows current repair position
- Progress gauge with percentage

**Safety Warnings**
- Clear warning that repair destroys data in bad sectors
- Explains the three-step process:
  1. Write zeros to force firmware sector remapping
  2. Drive relocates to spare sectors
  3. Bad sectors mapped out of use

---

## Technical Details

### Threading Model
- All long-running operations (analysis, defrag, scan, SMART read, density map, repair) run in background `std::thread`
- UI updates via `screen.PostEvent(Event::Custom)` from worker threads
- State protected by `std::mutex` with lock_guard
- Canvas rendering data isolated via value-copy snapshots (avoids races during FTXUI paint phase)
- Clean shutdown: destructors call `RequestStop()`, wait for `running_` flag, then `worker.join()`
- Separate scanner instances for surface scan and file density to preserve results across operations

### I/O Buffer Management
- Raw sector reads use `VirtualAlloc` for page-aligned buffers
- Required for `FILE_FLAG_NO_BUFFERING` (direct disk access)
- Buffers freed with `VirtualFree` after use

### Animation System
- 80ms tick timer for frame advancement
- Braille spinner: 10-frame cycle (Unicode braille characters)
- Block animation: 6-frame density cycle (full/dark/medium/light)
- EKG heartbeat: 10-frame pattern (line/rise/peak/fall)
- Cluster pulse: 8-frame color cycling for fragmented/bad sectors
- Scan beam: Distance-based glow with trailing fade

### Color Theme
- Text: Green (#00AA00) primary, bright green (#55FF55) emphasis
- Accents: Amber (#FFB000) for highlights and status
- Background: Black (#000000)
- Borders: Green (#00AA00)
- Highlight bar: Blue (#0000AA) with white text
- Status bar: Cyan (#00AAAA) with black text
- Errors: Red (#AA0000)
- Warnings: Yellow (#AAAA00)

### System Libraries
- `kernel32.lib`: Core Windows APIs
- `setupapi.lib`: Device enumeration
- `shell32.lib`: Shell operations
- `advapi32.lib`: Security token checking (admin verification)
