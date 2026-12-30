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
| Executable Size | **~500 KB** | ~50 MB+ | ~3–5 MB+ |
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

### 🖼️ Image Support 

Supports a wide range of formats using WIC + custom decoders:

- **Standard**: JPEG, PNG, BMP, GIF, TIFF, ICO
- **Windows codec support**: WebP, HEIF, HEIC, AVIF. See [optional Windows codecs](#optional-windows-codecs) if a file won't open.
- **RAW (Camera)**: CR2, CR3, CRW, NEF, NRW, DNG, ARW, SR2, SRF, ORF, RW2, RAF, PEF, SRW, RWL *(via Windows codecs)*
- **Advanced Formats**:
  - **SVG (Vector rendering, GPU-accelerated)**
  - **HDR (.hdr Radiance with tone mapping from [nothings](https://github.com/nothings/stb))**
  - **QOI ([Quite OK Image](https://github.com/phoboslab/qoi)**
  - **TGA, PSD, PPM, PGM, PBM, PNM**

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

- Smooth zoom (`Ctrl+Mouse Wheel`, `Ctrl++` / `Ctrl+-`, or the numpad operators with `Ctrl`)
- Cursor-centered zooming
- Click + drag to pan
- Right-click and choose **View → Borderless** to hide or restore the window frame. Hold Ctrl and drag to move a borderless window.
- Fit to Window (`Ctrl+0` on either keyboard section, or double-click)
- Actual Size (`Ctrl+NumpadMultiply`, `Ctrl+8`, or `Ctrl+Shift+8`)
- Toggle Fit to Window and Actual Size (`Z` or middle mouse button)
- Custom zoom dialog (`Ctrl+Alt+Z`)
- Instant next / previous image navigation
    - Use arrow keys, customizable keys, mouse cursor on sides of screen, mouse buttons, or right click + scroll 

---

### 🚀 Performance (Built for Speed)

- **Asynchronous image loading** → no UI blocking  
- **Directory preloading** → instant browsing  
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
  - File Size
- Ascending / descending sorting

---

### 🎨 Rendering & Visuals

- GPU rendering via **Direct2D + DXGI**
- Smooth scaling (toggle interpolation)
- Optional fade transitions
- Background modes:
  - Grey (default)
  - Black
  - White
  - Checkerboard transparency
- Automatic dark/light title bar

---

### 🛠️ Editing Tools (Non-Destructive)

- Note, OCR and Color Picker were moved to dedicated utilities.
    - Very light OCR tool: [MiniSnip](https://github.com/deminimis/MiniSnip)
    - Extremely light 20 kb colorpicker: [minimal color picker](https://github.com/deminimis/MinimalColorPicker)

- **Crop Tool**
  - Press `C` for freeform cropping, or choose a preset under **Edit → Crop Aspect Ratio**. Right-click in crop mode to switch between **Freeform**, **1:1**, **4:3**, **3:4**, **4:5**, **5:4**, **16:9**, and **9:16**.
  - Changing to a fixed ratio fits it to the center of the current selection.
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

- **Undo System**
  - `Ctrl+Z`
  - Memory-safe multi-step history

---

### 📊 Metadata & OSD

- Built-in EXIF + file metadata parsing
- Toggle OSD (`I`) showing:
  - Format, resolution, DPI
  - File size, attributes
  - Camera data (ISO, aperture, exposure)
  - Author / software

---

### 📁 File Operations

- Open (`Ctrl+O`) or drag & drop
- Save (`Ctrl+S`) with atomic overwrite
- Save As (`Ctrl+Shift+S`)
- Resize + save new file
- Delete (Recycle Bin safe delete)
- Clipboard support:
  - Copy image path
  - Paste images from clipboard
- Open file location instantly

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

#### Custom shortcuts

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

Other action names are `Next`, `Prev`, `ZoomIn`, `ZoomOut`, `Fullscreen`, `RotateCW`, `RotateCCW`, `Flip`, `Crop`, `CustomZoom`, `Open`, `Refresh`, `Copy`, `Paste`, `Save`, `SaveAs`, `Delete`, `Undo`, `Redo`, `CenterImage`, `ToggleOSD`, `PlayPause`, `ResumeAnim`, `AnimNext`, `AnimPrev`, `AnimFirst`, `ContextMenu`, `Slideshow`, `SortNameDesc`, `SortDateAsc`, `SortDateDesc`, `SortSizeAsc`, and `SortSizeDesc`.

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

- Large images downscaled (~4K working size)
- High resolution streamed dynamically using:
  - `ID2D1ImageSource`
- Prevents VRAM spikes and improves responsiveness

---

### 🧵 Multithreading

- Background threads for:
  - Image decoding
  - Directory scanning
  - Preloading images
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
- `--no-context-menu` hides the viewer's context menu for that launch.
- `--new-instance` opens a separate process even with Single Instance enabled. Fullscreen, window placement, and menu suppression also open independent processes. Independent windows skip the automatic settings save on exit.
- `--help` writes the launch options to standard output and exits with code 0. Invalid arguments write an error to standard error and exit with code 1. Launches without a console or redirected output show a dialog.

The Microsoft Store version registers `MinimalImageViewer.exe` as an app execution alias. Run the same commands without the leading `.\` to use the installed app.

The viewer uses the Windows GUI subsystem. To make Command Prompt wait and report the exit code, use `start "" /wait MinimalImageViewer.exe --help`. In PowerShell, use `Start-Process MinimalImageViewer.exe -ArgumentList '--help' -Wait -PassThru` and read the returned process's `ExitCode`. Use the executable's full path for a portable copy outside your PATH.

### 💾 Portable Configuration

- Settings are stored in `MIV-settings.ini`.
- When there is no current image folder or that folder is unavailable, **Ctrl+O** starts in `C:\` by default. To use a different folder, set `OpenFallbackDirectory=D:\` under `[Settings]` in `MIV-settings.ini`. Use an existing absolute directory. An invalid setting falls back to `C:\`. The INI is beside the portable executable or in the Store app's local data under `deminimis\MinimalImageViewer`.
- Set `CropFilenamePattern={filename}_{area}.{ext}` under `[Settings]` to customize crop names. For example, cropping a 320×240 rectangle starting at pixel (10, 20) from `photo.jpg` suggests `photo_10-20-320x240.jpg`. The coordinates refer to the source image before rotation or flipping. PNG is the default for source formats other than PNG, JPEG, and BMP.

- No registry usage
- Fully portable between systems

---

### 🔒 Safety & Reliability

- Atomic saves (temp file replacement)
- Recycle Bin deletion (recoverable)
- Large image safeguards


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


