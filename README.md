<h1 align="center"> Minimal Image Viewer </h1>

<p align="center">
  <img src="https://github.com/deminimis/minimalimageviewer/blob/main/src/app.ico?raw=true" alt="Minimal Image Viewer Logo" width="120">
</p>

<h3 align="center">The most 🪶 lightweight image viewer available for Windows</h3>

<p align="center">
  <a href="https://apps.microsoft.com/detail/9PFRKSW3VHQ5?hl=en-us&gl=US&ocid=pdpshare">
    <img src="https://img.shields.io/badge/Get%20it%20on-Microsoft%20Store-0078D4?style=for-the-badge&logo=microsoft&logoColor=white" alt="Microsoft Store">
  </a>
  <a href="https://github.com/deminimis/minimalimageviewer/releases">
    <img src="https://img.shields.io/github/v/release/deminimis/minimalimageviewer?style=for-the-badge&label=Latest%20Release" alt="Latest Release">
  </a>
  <a href="https://github.com/deminimis/minimalimageviewer">
    <img src="https://img.shields.io/github/license/deminimis/minimalimageviewer?style=for-the-badge" alt="License">
  </a>
</p>

<p align="center">
  <b>Fast. Native. Private. Minimal.</b>
  <br>
  A lightweight and secure image viewer for Windows, built with native Win32 and modern C++.
  <br>
  Designed to open everything from small PNGs to large RAW and HDR images without unnecessary bloat.
</p>


&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;



# Download

### Recommended: Install the latest signed version from the Microsoft Store:

<a href="https://apps.microsoft.com/detail/9PFRKSW3VHQ5?hl=en-us&gl=US&ocid=pdpshare" target="_blank"><img src="https://get.microsoft.com/images/en-us%20dark.svg" alt="Get it from Microsoft" width="200" style="margin-top: 10px;"></a>

### Alternative: GitHub Releases

💾 [**Download Portable (.exe)**](https://github.com/deminimis/minimalimageviewer/releases)



For the ultra-minimal legacy build, try the [stripped 21 KB executable](https://github.com/deminimis/minimalimageviewer/releases/tag/v1.6).

---

## What's new since 2.0.0

These highlights cover [2.0.1 through 2.2.0](https://github.com/deminimis/minimalimageviewer/compare/v2.0.0...v2.2.0). Press `F1` to see your active shortcuts. The keys below assume the default bindings.

### Viewing and browsing

- **Compare photos at the same zoom.** Hold `Ctrl+Shift` and drag a rectangle to zoom into a detail. Enable **Preserve zoom between images** and **Preserve pan position between images** to keep the same relative point centered as you browse.
- **Read tall pages.** [Reading Mode](#reading-mode) fits the page to the window width. The arrow keys step through the page before moving to the next image. For small images, **Fit to Window (up to 100%)** avoids enlarging them.
- **Browse folders.** Sort by creation date or extension, jump ten images with `Page Up` or `Page Down`, and choose whether to wrap at the ends. Folder scanning and sorting run in the background.
- **Customize the view.** Show the toolbar or image counter, choose a transparency background, and keep your zoom when resizing or switching to fullscreen.
- **Inspect photo details.** Press `Alt+Enter` for file information and available EXIF data, including lens, GPS, and copyright fields. Copy selected text or the full list. Press `I` for the compact overlay.

### Editing and file management

- **Export crops as copies.** Press `C` and right-click to choose the original aspect ratio, a preset, or a fixed pixel size. A hand cursor marks draggable corners, and a magnifier helps you place them. The selection stays open after export.
- **Resize by percentage** with presets and recent values. You can keep browsing while Save As, Resize, or Set Wallpaper runs in the background.
- **Manage files from the viewer.** Rename with `F2`, copy the full path with `Ctrl+Shift+C`, or choose **Open With…**. Press `E` after [configuring an external editor](#external-editor).

### Slideshows and controls

- **Play a folder or playlist.** Press `P` to start or stop a slideshow. [Slideshow options](#slideshows-and-playlists) let you adjust the interval, shuffle images, or load a UTF-8 playlist.
- **Set up your controls.** Assign [alternate shortcuts](#custom-shortcuts), customize [mouse buttons](#mouse-bindings), or use the wheel to change images and `Ctrl`+wheel to zoom.
- **Launch from a script.** [Command-line options](#command-line-launch-options) control fullscreen, window placement, separate instances, and slideshow playback.

### Formats and reliability

- Added built-in support for TGA, composited RGB PSD, and PPM/PGM/PNM, plus more camera RAW extensions through Windows codecs.
- Deep Zoom cancels obsolete work when you move on to another image. Animation playback uses optimized frame blending.
- Fixed cases where saving could replace a large original with its preview, pasting could inherit the previous image's rotation, or deleting the last GIF or SVG could leave it on screen.

---

## Highlights

- ✅ Native Win32 application  
- ✅ No telemetry  
- ✅ No external runtime dependencies  
- ✅ No installer required for portable builds  
- ✅ Lightweight executable size  
- ✅ Fast startup and low memory usage  
- ✅ Supports common image formats through Windows Imaging Component  
- ✅ Designed for privacy-focused local image viewing  

---


## 📊 Comparison

| Feature | **Minimal Image Viewer** | **Windows Photos** | **IrfanView / XnView** |
|--------|-------------------------|-------------------|------------------------|
| Executable Size | **<1 MB in the [recorded x64 build](tests/stb_decoder_review.md)** | ~50 MB+ | ~3–5 MB+ |
| Telemetry / Network | **None** | Yes | Optional |
| Portable | **Yes (.ini)** | No | Partial |
| Deep Zoom | **Yes (GPU streaming)** | Limited | No |
| RAW Preview Optimization | **Yes** | Limited | Plugin-based |
| SVG Support | **Yes (native GPU)** | No | Limited |
| HDR / QOI Support | **Yes** | No | Partial |
| Startup Speed | **Instant** | Slow | Moderate |
| Open Source | **Yes** | No | No |


---

## ✨ Features

See the [changelog](CHANGELOG.md) for earlier release notes and
[validation notes](tests/README.md) for developer checks and measurements.

### 🖼️ Image Support 

Supports a wide range of formats using WIC + custom decoders:

- **Standard**: JPEG, PNG, BMP, GIF, TIFF, ICO
- **Windows codec support**: WebP, HEIF, HEIC, AVIF. See [optional Windows codecs](#optional-windows-codecs) if a file won't open.
- **RAW (Camera)**: CR2, CR3, CRW, NEF, NRW, DNG, ARW, SR2, SRF, ORF, RW2, RAF, PEF, SRW, RWL *(via Windows codecs)*
- **Advanced Formats**:
  - **SVG (Vector rendering, GPU-accelerated)**
  - **HDR (.hdr Radiance with tone mapping from [nothings](https://github.com/nothings/stb))**
  - **QOI ([Quite OK Image](https://github.com/phoboslab/qoi))**
  - **TGA, PSD (composited RGB), PPM/PGM/PNM (P2, P3, P5, P6)**

Standard formats use Windows codecs; bundled stb_image 2.34 is limited to TGA, PSD,
PNM, and Radiance HDR with matching extensions and content. Softimage PIC and PBM
(P1/P4) are not supported.

Files using the built-in decoders must have matching extensions and content.
If Windows cannot decode a standard format, MIV reports the failure rather than
trying the bundled decoder as a repair fallback. See [format and operation
limits](#format-and-operation-limits) for size and complexity restrictions.

#### Optional Windows codecs

Both the portable and Microsoft Store versions of MIV use codecs installed in Windows. If a file won't open, install the extensions for its format from the Microsoft Store, then reopen the image in MIV.

| File type | Extensions to check |
| --- | --- |
| `.webp` | [WebP Image Extension](https://apps.microsoft.com/detail/9PG2DK419DRG) |
| `.heic` or `.heif` | [HEIF Image Extensions](https://apps.microsoft.com/detail/9PMMSR1CGPWG). For HEVC-compressed images, also check [HEVC Video Extensions](https://apps.microsoft.com/detail/9NMZLZ57R3T7), which may be a paid download. |
| `.avif` | [HEIF Image Extensions](https://apps.microsoft.com/detail/9PMMSR1CGPWG) and [AV1 Video Extension](https://apps.microsoft.com/detail/9MVZQVXJBQ9V) if your Windows setup needs it. |
| Camera RAW | Install or update [Raw Image Extension](https://apps.microsoft.com/detail/9NCTDW2W1BH8). Support depends on the camera model and RAW settings, even for files that share an extension. |

To save a crop, rotation, or flip from one of these formats, press `Ctrl+Shift+S` (**Save As**), choose **PNG**, and give the copy a filename. `Ctrl+S` (**Save**) also opens a dialog to choose where to save the copy. PNG keeps transparency and leaves the source image intact. MIV asks before replacing an existing file.

---

### 🎞️ Animated Images (GIF & Multi-frame)

- Full animated image playback
- Correct frame timing + disposal behavior
- Interactive controls:
  - `Space` → Pause + step frames
  - `Shift + Space` → Resume playback
  - `Shift + ← / →` → Previous / Next frame
  - `Shift + ↑ / ↓` → Jump to first frame

---

### 🔍 Viewing & Navigation

- Smooth zoom (mouse wheel, `Ctrl++` / `Ctrl+-`, or the numpad operators with `Ctrl`)
- Cursor-centered zooming
- Click + drag to pan
- Outside crop mode, hold `Ctrl+Shift` and drag with the left mouse button to draw a rectangle. Release to center and zoom to the selected area.
- Right-click and choose **View → Borderless** to hide or restore the window frame. Hold Ctrl and drag to move a borderless window.
- Fit to Window (`Ctrl+0` on either keyboard section, or double-click)
- Actual Size (`Ctrl+NumpadMultiply`, `Ctrl+8`, or `Ctrl+Shift+8`)
- Toggle Fit to Window and Actual Size (`Z` or middle mouse button)
- Custom zoom dialog (`Ctrl+Alt+Z`)
- Use the right and left arrows for the next or previous image.
- Press `Home` for the first image or `End` for the last image in the current sort order.
- Press `Page Up` to move back 10 images or `Page Down` to move forward 10. These jumps stop at the first or last image, even when wraparound is enabled.
    - Use arrow keys, customizable keys, mouse cursor on sides of screen, mouse buttons, or right click + scroll 
    - Enable **Use mouse wheel to switch images** in Preferences to navigate with the plain wheel. Hold `Ctrl` to zoom; the wheel still zooms in crop mode.
- Choose **Fit to Window**, **Actual Size (100%)**, or **Fit to Window (up to 100%)** as the default zoom mode in Preferences. The last option fits large images while keeping small images at their actual size.
- To use a separate fullscreen default, close MIV and edit the existing `[Settings]` section of `MIV-settings.ini`. For example, to enlarge small images only in fullscreen:

  ```ini
  [Settings]
  DefaultZoomMode=FitNoUpscale
  FullscreenZoomMode=Fit
  ```

  Both keys accept `Fit` (0), `Actual` (1), or `FitNoUpscale` (2). MIV saves `DefaultZoomMode` as a number. Omit `FullscreenZoomMode` to use the same default in both modes. **Preserve zoom on resize/fullscreen** takes priority when switching modes.
- Enable **Preserve zoom on resize/fullscreen** to retain the current zoom when resizing or toggling fullscreen.
- Enable **Preserve zoom between images** to keep the chosen fit/actual-size mode or manual zoom level while browsing. Fit modes are recalculated for each image.
- With that option enabled, select **Preserve pan position between images** to keep the same relative point centered as you browse photos of different sizes. For example, center a subject's eyes and use the arrow keys to compare focus. Reading Mode keeps its own page positioning.
- Choose **View → Show Toolbar** for previous/next image, zoom in/out, rotate clockwise, and fit buttons. The toolbar is off by default and hides when the window is too small or launched with `--no-context-menu`.

#### Reading mode

Choose **View → Reading Mode** to fit a page to the window width and start at its
top. Next/previous commands (`→` / `←` by default) move through a tall page before
changing images. Moving backward to another page starts at its bottom.

While reading mode is enabled, **View → Reading Scroll Step** offers 25%, 50%,
75%, 80%, 90%, or 100% of the window height per step; the default is 90%. Manual
zooming suspends page stepping. Toggle Reading Mode off and on to fit the page
again, or choose **Fit to Window** to leave reading mode. Reading mode and its
scroll step apply to the current session.

---

### 🚀 Performance (Built for Speed)

- **Asynchronous image loading** with background full-resolution detail decoding
- **Background directory scanning** for folder navigation
- **Deep Zoom (GPU-assisted)**:
  - Downscaled preview for huge images
  - Full resolution streamed only when needed
- **RAW preview extraction**:
  - Loads embedded previews (fast)
  - Falls back to full decode only when necessary

---

### 📂 Smart File Handling

- Automatic directory scanning
- Navigate all images in current folder
- Sort by:
  - Name
  - Date Modified
  - Date Created (filesystem creation time)
  - File Size
  - File Extension (case-insensitive)
- Choose ascending or descending order. Ties use natural filename order.
- **Random Order** shuffles the folder once per scan. Select it again to reshuffle. Next and Previous follow the same order until the next scan.
- Sorting uses directory entries without opening images or reading EXIF metadata.
- Natural filename order (for example, `image2` before `image10`)
- Sorting runs in the background and retains the current image, rotation, flip, and view
- Optional **Show Image Counter** in Preferences displays the current position and folder total independently of the OSD; enabled by default
- Turn **Wrap around at first/last image** off in Preferences to stop at folder boundaries

---

### 🎨 Rendering & Visuals

- GPU rendering via **Direct2D + DXGI**
- Smooth scaling (toggle interpolation)
- Optional fade transitions
- Background modes:
  - Grey (default)
  - Black
  - White
  - Light or dark checkerboard transparency (**Transparent** / **Transparent (Dark)**)
- Automatic dark/light title bar

---

### 🛠️ Editing Tools (Non-Destructive)

- Note, OCR and Color Picker were moved to dedicated utilities.
    - Very light OCR tool: [MiniSnip](https://github.com/deminimis/MiniSnip)
    - Extremely light 20 kb colorpicker: [minimal color picker](https://github.com/deminimis/MinimalColorPicker)

- **Crop Tool**
  - Press `C` for freeform cropping, or choose **Edit → Crop Aspect Ratio → Original** to keep the image’s proportions. The menu shows the current ratio, such as **Original (3:2)**.
  - Right-click in crop mode to switch between **Freeform**, **Original**, **1:1**, **3:2**, **4:3**, **4:5**, **7:5**, **16:9**, **3:4**, **5:4**, and **9:16**.
  - To add up to 16 custom ratios to both menus, add `CustomRatios=3:2,2:3,7:5,21:9,32:9` under `[Crop]` in `MIV-settings.ini`. Reopen the menu to see changes. Invalid entries and equivalent ratios already on the menu are skipped.
  - Changing to a fixed ratio fits it to the center of the current selection.
  - Choose **Edit → Fixed Crop Size** or right-click in crop mode to select **1920 × 1080**, **512 × 512**, or **1280 × 720**. Drag inside the selection to move it without resizing, or click outside it to center it there. Choose **Freeform** to resize again.
  - Add up to 16 more pixel sizes with `FixedSizes=800x600,640x480,300x300` under `[Crop]` in `MIV-settings.ini`. Sizes that exceed the image or require preview-only export are disabled. Rotating keeps the requested dimensions when they fit, otherwise the selection rotates with the image.
  - Drag to select an area, or drag a corner handle to resize it at the selected ratio. A magnifier shows the active corner during the drag.
  - Scroll to zoom and Shift-drag to pan while the selection follows the image.
  - `Ctrl+Shift+S` → Export a copy beside the source image and keep the source and selection open.
  - `Ctrl+Z` → Clear the selection. `Ctrl+Shift+Z` → Restore it. `Esc` or `C` exits crop mode.
  - Full-resolution export uses the same Windows codecs as Deep Zoom. Large images loaded through built-in fallback decoders export at preview resolution. A fixed-ratio selection must contain enough preview pixels to fit that ratio.

- **Resize Tool**
  - Custom dimensions
  - Aspect ratio lock
  - High-quality scaling (Fant)
  - Enable **Show percentage in Resize Image** in Preferences for a percentage spinner, recent percentages, and source file details. The dialog starts at the last successfully saved percentage, or 100% on first use.
  - To supply your own presets, add `Presets=25,50,75,200` under `[Resize]` in `MIV-settings.ini`. Recent percentages appear first and presets fill the remaining buttons.

- **Transformations**
  - Rotate (90° increments)
  - Flip horizontal
  - EXIF auto-rotation on load

- **Crop selection undo/redo**
  - `Ctrl+Z` clears the crop selection; `Ctrl+Shift+Z` restores it
  - These commands apply to crop selection only; rotation and flipping have no multi-step undo history

---

### 📊 Metadata & OSD

- Built-in EXIF + file metadata parsing
- The window title includes dimensions, bit depth when available, aspect ratio, file size, zoom percentage, and the current animation frame
- Toggle the compact OSD (`I`) for dimensions, format, file size, bit depth, and basic capture settings when available.
- For an image opened from a file, choose **Image Details** from the context menu or press `Alt+Enter`. The dialog lists file and photo metadata, with missing fields grouped at the bottom. Use **Copy All** to copy the full list or select text and press `Ctrl+C`.
- File details are cached; optional camera and Shell metadata arrive in the background

---

### 📁 File Operations

- Open (`Ctrl+O`) or drag & drop
- **Save** (`Ctrl+S`) can replace the original after a rotation or flip. For formats that require a PNG copy, MIV prompts for a destination. A crop or pasted bitmap opens Save As.
- **Save As** (`Ctrl+Shift+S`) exports PNG, JPEG, or BMP. Choose PNG to retain transparency. For animations, use Save As to export the current frame to a separate file.
- Resize + save new file
- Save As, Resize, and Set Wallpaper run in the background using the image and edits selected when the operation started. You can browse during encoding; completion will not navigate back if you have moved to another image. One of these exports can run at a time.
- Rename with `F2` (keeps the extension and refuses to overwrite existing files)
- Delete (Recycle Bin safe delete)
- If Windows cannot recycle a file, deletion fails with an error instead of permanently deleting it
- Clipboard support:
  - `Ctrl+C` copies the file for pasting into Explorer.
  - `Ctrl+Shift+C` copies the full path as plain text without quotes.
  - **Copy Filename** includes the extension. **Copy Folder Path** copies the containing folder. Both are available in the context menu and have no default shortcut.
  - Paste images from clipboard
  - `Ctrl+V` accepts copied image files, bitmaps, and PNG clipboard data, with a short retry if the clipboard is busy
- Open file location instantly
- **Open With…** opens the Windows application picker for the current file
- Image paths must be shorter than 260 UTF-16 code units, excluding the terminating null; this also applies to file drops and pasted files

---

### 🔄 Automation

- **Auto-refresh mode**
  - Detects file changes on disk
  - Reloads safely when modified externally

---

### ⚙️ Customization

- Customizable keybindings, with multiple shortcuts per action through the INI file
- Portable `.ini` config
- Preferences include:
  - Always on Top
  - Start Fullscreen
  - Single Instance enforcement
  - Background color
  - Smooth scaling toggle
  - Fade animation toggle
  - OSD toggle
  - Default zoom mode
- Preferences are grouped into Appearance, Navigation, and Behavior, with scrollbars when needed on small screens or at high display scaling

#### External editor

Press **E** to open the current image file in your editor. Add this section to `MIV-settings.ini` and replace the example with the full drive-letter path to a trusted executable.

```ini
[ExternalApps]
Editor=C:\Program Files\paint.net\paintdotnet.exe
```

MIV passes the saved file as a single argument. Commands, scripts, and extra options are unsupported. Enable **Auto Refresh (Reload if file changes)** in Preferences to see changes when you save over the same file. To change the shortcut, use **Open in External Editor** in Keybindings or set `ExternalEditor` under `[Bindings]`.

#### Custom shortcuts

Press `F1` in the viewer or choose **Keybindings > Help** to see active shortcuts, including alternate keys. If you assign `F1` to another action, that action takes priority.

Use **Keybindings** in the context menu (`AppsKey` or `Shift+F10`) to set one shortcut per action. For multiple shortcuts, close the viewer, edit `MIV-settings.ini`, then reopen it. The portable build uses the file beside the executable. The Store build uses the app's local data under `deminimis\MinimalImageViewer`.

```ini
[Bindings]
Exit=Q|Esc
Actual=Ctrl+NumpadMultiply|Ctrl+8|Ctrl+Shift+8
Fit=Ctrl+0|Ctrl+Numpad0
ToggleZoom=Z
Resize=Ctrl+R
Preferences=Ctrl+Alt+P
SortNameAsc=Alt+1
```

Each `[Bindings]` entry replaces that action's default or dialog shortcut. Use `None` to disable an action's keyboard shortcuts. Delete an entry to edit the action in the dialog again. If any shortcut in an entry is invalid, the viewer uses the existing shortcut for that action. INI shortcuts take precedence when two actions use the same key combination. If both use `[Bindings]`, the action that appears first in the Keybindings dialog takes precedence.

Key names are case-insensitive. Use letters, digits, `F1`–`F24`, or names such as `Esc`, `Enter`, `Space`, `Tab`, `Backspace`, `Delete`, `Insert`, `Home`, `End`, `PageUp`, `PageDown`, `Left`, `Right`, `Up`, `Down`, and `AppsKey`. Numpad keys use `Numpad0`–`Numpad9`, `NumpadAdd`, `NumpadSubtract`, `NumpadMultiply`, `NumpadDivide`, and `NumpadDecimal`. Punctuation such as `+`, `-`, and `*` follows the active keyboard layout when the viewer reads the shortcut. Combine a key with `Ctrl`, `Shift`, or `Alt`, then use `|` between alternatives.

Other action names are `Next`, `Prev`, `First`, `Last`, `Prev10`, `Next10`, `ZoomIn`, `ZoomOut`, `Fullscreen`, `RotateCW`, `RotateCCW`, `Flip`, `Crop`, `CustomZoom`, `Open`, `Refresh`, `Copy`, `CopyPath`, `CopyFilename`, `CopyFolder`, `Paste`, `Save`, `SaveAs`, `Rename`, `Delete`, `Undo`, `Redo`, `CenterImage`, `ToggleOSD`, `ImageDetails`, `PlayPause`, `ResumeAnim`, `AnimNext`, `AnimPrev`, `AnimFirst`, `ContextMenu`, `Slideshow`, `SortNameDesc`, `SortDateAsc`, `SortDateDesc`, `SortSizeAsc`, `SortSizeDesc`, `SortCreatedAsc`, `SortCreatedDesc`, `SortExtensionAsc`, `SortExtensionDesc`, and `SortRandom`.

#### Mouse bindings

Close the viewer, add a `[Mouse]` section to `MIV-settings.ini`, then reopen it. Each gesture accepts one action name from the keyboard shortcuts above, regardless of its keyboard assignment. Use `None` to disable a gesture.

```ini
[Mouse]
MiddleClick=ToggleZoom
XButton1=Prev
XButton2=Next
DoubleClick=Fit
CtrlDoubleClick=Fullscreen
```

The first four lines show the defaults. Ctrl+double-click follows `DoubleClick` unless you assign it separately. Missing or unrecognized actions use these defaults. Names are case-insensitive. Left double-clicks still respect crop mode, Ctrl+Shift zoom selection, and navigation at the window edges.

---

## ⚙️ Technical Highlights

### 🧱 Core Architecture

- **Language**: C++20  
- **Platform**: Native Win32 (no frameworks)  
- **Rendering**:
  - Direct2D (GPU)
  - DirectWrite (text)
  - DXGI swap chain

---

### 🖼️ Image Pipeline (WIC)

- `IWICBitmapDecoder` → load images  
- `IWICFormatConverter` → normalize formats  

**Editing pipeline (non-destructive):**

- Flip/Rotate → `IWICBitmapFlipRotator`  
- Crop → `IWICBitmapClipper`  
- Resize → `IWICBitmapScaler`  
- Convert → `IWICFormatConverter`  

---

### 🎞️ Animation Engine

- Frame-based decoding using WIC metadata
- Custom compositor:
  - Handles disposal modes
  - Maintains frame buffers
- Timer-driven playback system

---

### 🔍 Deep Zoom System

- MIV displays a downscaled preview while you browse large images.
- For supported Windows codecs, MIV decodes higher-resolution detail on demand as you zoom.
- MIV limits concurrent detail decodes and cancels obsolete requests to reduce background work.

---

### 🧵 Multithreading

- Background threads for:
  - Image decoding
  - Directory scanning
- Adjacent images are decoded on demand; background image preloading is disabled to limit memory use
- UI thread synchronized via `WM_APP` messages

---

### 🧠 Smart Loading

- Full file read (avoids file locks)
- RAW/TIFF preview extraction
- Native codec downscaling when possible
- CPU fallback scaler when needed

---

### 📦 Extended Format Support

- **SVG**
  - Rendered via `DrawSvgDocument` (GPU)

- **HDR**
  - Decoded via `stb_image`
  - Tone-mapped to display space

- **QOI**
  - Decoded via embedded `qoi.h`

---

### Slideshows and playlists

Press **P** to start or stop. On still images, **Space** pauses or resumes the show. On animated images it keeps its frame playback controls. **Ctrl+Up** adds one second and **Ctrl+Down** subtracts one second, down to one second. The View menu shows the active interval. With wrap-around disabled the show stops on the last image.

Choose **Sort By → Random Order** to shuffle the folder once. For a shuffled show starting on a particular image, use `--shuffle` with `--slideshow`. The same order repeats when wrapping is enabled.

```powershell
.\MinimalImageViewer.exe --slideshow=5 --shuffle ".\photos\first.jpg"
.\MinimalImageViewer.exe --fullscreen --slideshow=5 --playlist ".\trip.txt"
```

Use `--playlist PATH` with or without autoplay. Save the list as UTF-8 with one existing image path per line. Paths can be absolute or relative to the list. Blank lines and lines starting with `#` are ignored. Order and repeated entries are preserved unless you add `--shuffle`. Opening another file returns to folder navigation.

Slideshow, shuffle and playlist launches open independent windows and skip automatic settings saves on exit. `--slideshow=N` takes a whole number of seconds from 1 to 2147483.

### Command-line launch options

Run the portable executable from PowerShell:

```powershell
.\MinimalImageViewer.exe --fullscreen --no-context-menu --file ".\wallpaper.jpg"
.\MinimalImageViewer.exe --window-rect=0,0,300,50 --file ".\header.jpg"
.\MinimalImageViewer.exe --window-rect=0,50,900,100 --file ".\strip.jpg"
.\MinimalImageViewer.exe --window-position=0,150 --file ".\badge.png"
```

- Pass an image path on its own or use `--file PATH`. Put options before a positional image path and quote paths that contain spaces.
- `--fullscreen` uses the viewer's existing borderless fullscreen mode. `--window-rect=X,Y,W,H` opens a borderless window at the specified position and size. `--window-position=X,Y` sizes the borderless window to the first image, fitting the window within the nearest monitor's work area. Choose one of these options per launch.
- Rectangle values are physical desktop pixels. The primary monitor starts at `0,0`. Monitors to its left or above it can have negative coordinates.
- `--no-context-menu` hides the viewer's context menu and toolbar for that launch.
- `--new-instance` opens a separate process even with Single Instance enabled. Fullscreen, window placement, and menu suppression also open independent processes. Independent windows skip the automatic settings save on exit.
- `--help` writes the launch options to standard output and exits with code 0. Invalid arguments write an error to standard error and exit with code 1. Launches without a console or redirected output show a dialog.
- With Single Instance enabled, a file launch opens a separate viewer if the existing window rejects the request or does not acknowledge it within two seconds.

The Microsoft Store version registers `MinimalImageViewer.exe` as an app execution alias. Run the same commands without the leading `.\` to use the installed app.

The viewer uses the Windows GUI subsystem. To make Command Prompt wait and report the exit code, use `start "" /wait MinimalImageViewer.exe --help`. In PowerShell, use `Start-Process MinimalImageViewer.exe -ArgumentList '--help' -Wait -PassThru` and read the returned process's `ExitCode`. Use the executable's full path for a portable copy outside your PATH.

### 💾 Portable Configuration

- Settings are stored in `MIV-settings.ini`.
- When there is no current image folder or that folder is unavailable, **Ctrl+O** starts in `C:\` by default. To use a different folder, set `OpenFallbackDirectory=D:\` under `[Settings]` in `MIV-settings.ini`. Use an existing absolute directory. An invalid setting falls back to `C:\`. The INI is beside the portable executable or in the Store app's local data under `deminimis\MinimalImageViewer`.
- Set `CropFilenamePattern={filename}_{area}.{ext}` under `[Settings]` to customize crop names. For example, cropping a 320×240 rectangle starting at pixel (10, 20) from `photo.jpg` suggests `photo_10-20-320x240.jpg`. The coordinates refer to the source image before rotation or flipping. PNG is the default for source formats other than PNG, JPEG, and BMP.

- Settings use INI files; optional portable default-app registration writes Windows file associations
- Fully portable between systems

---

### 🔒 Safety & Reliability

- Atomic saves (temp file replacement)
- Recycle Bin deletion (recoverable)
- Large image safeguards

#### Format and operation limits

Viewing a large image and exporting its pixels have separate limits. An image
that opens with a preview or Deep Zoom may still be too large to export.

| Operation or format | Limits and behavior |
| --- | --- |
| Image files | Up to 1 GiB of compressed file data for raster images; SVG has the smaller limit below. Individual decoders impose additional pixel limits. |
| Clipboard images | Up to 16,777,216 decoded pixels at 32 bits per pixel; PNG clipboard data also has a 16 MiB compressed limit. Higher bit depths reduce the pixel allowance. |
| Save/resize/export | At most 67,108,864 pixels (256 MiB at 32 bits per pixel) per pixel buffer. Background exports also enforce an aggregate processing budget; source dimensions, bit depth, and intermediate stages can make the effective limit lower. Even a small crop or resize can fail if its full-resolution source exceeds the budget. |
| SVG | Up to 10 MiB, with limits on document depth, elements, attributes, text, and embedded raster data. Embedded images must be single-frame PNG or JPEG data URLs. External resources, `use`, `clipPath`, and fragment `href` inheritance are rejected; local gradient paint URLs are supported. |
| GIF | Up to 64 MiB compressed and 4,096 frames, with additional canvas and aggregate decoded-pixel budgets. Long or large animations can be rejected below the frame limit. |
| Radiance HDR | Up to 40,000,000 source pixels, tone-mapped for display. Scanline decoding reduces temporary memory use. |

Over-budget exports leave an existing destination intact. These budgets do not
describe total process memory or codec scratch space. See the
[operation-budget notes](tests/operation_limits.md) for exact accounting.


---

## 🎯 Philosophy

> **Do one thing extremely well.**

Minimal Image Viewer is built to be:

- ⚡ Fast  
- 🧠 Smart  
- 🔒 Private  
- 📦 Tiny  
- 🧩 Complete  

No telemetry. No dependencies. No bloat.

Just a **powerful, minimal image viewer for Windows**.

## Guidelines for AI-assisted changes

Performance is the first priority. Keep startup, image loading, navigation, and zoom responsive, and keep memory use low. Among implementations that meet the same performance needs, choose the simplest readable code that keeps the release executable small. Reuse existing code and native Windows APIs, and keep changes focused on the requested task.

Disclaimer: This readme was redone by CoPilot to add flashy icons and dumb advertisement/SEO language. 


