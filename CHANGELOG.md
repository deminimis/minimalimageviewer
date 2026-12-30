# Changelog

## Unreleased — since v2.1.0

This overview covers commits after the local `v2.1.0` tag and the current working
tree. It does not assign a new release number or imply that these changes are
already in the GitHub or Microsoft Store downloads. Usage details are in the
[README](README.md).

### Viewing and navigation

- Added Reading Mode: fit pages to window width and step through tall pages
  before moving to another image. Scroll steps range from 25% to 100%, with 90%
  as the default; backward navigation enters a page at its bottom.
- Added **Fit to Window (up to 100%)** to keep small images at actual size.
- Added **Preserve zoom between images**, alongside the updated **Preserve zoom
  on resize/fullscreen** behavior.
- Added optional plain-wheel image navigation, while retaining Ctrl+wheel zoom
  and wheel zoom in crop mode.
- Added an optional toolbar for browsing, zooming, clockwise rotation, and fit.
- Added an image-position/folder-total counter, enabled by default and separately
  configurable from the image information overlay.
- Improved transparency handling and updated overlay contrast and layout for
  the light/dark backgrounds.
- Expanded the window title with dimensions, bit depth, aspect ratio, file size,
  and zoom percentage, alongside animation frame information.
- Folder scans and sorting run in the background. Sorting retains the current
  image and view, and obsolete results cannot replace a newer folder scan.
  Adjacent-image preloading remains disabled.
- Preferences now group appearance, navigation, and behavior settings, with
  native scrollbars for smaller screens and high display scaling.

### Crop, resize, and file operations

- Reworked cropping around exporting a copy while keeping the source and
  selection open. Added corner resizing with a magnifier, zooming and panning
  during selection, and clear/restore selection shortcuts (`Ctrl+Z` /
  `Ctrl+Shift+Z`). These replace the former crop commit/undo workflow.
- Added fixed crop ratios: 1:1, 4:3, 3:4, 4:5, 5:4, 16:9, and 9:16. Switch ratios
  from **Edit → Crop Aspect Ratio** or the crop context menu.
- Crop filenames support `{filename}`, `{area}`, and `{ext}` through
  `CropFilenamePattern` in the INI. Crop exports cannot overwrite their source.
- Added optional percentage-based resizing with a spinner, recent percentages,
  configurable preset buttons, and source file details. The dialog remembers
  the last successfully saved percentage.
- Save As, Resize, and Set Wallpaper now process the selected image and edits
  in the background. Navigating during export does not change its input or
  cause completion to jump back to an older image.
- Added **Open With…** using the Windows application picker.
- Added `OpenFallbackDirectory` for the Open dialog when no image folder is
  available; the default is `C:\`.
- Improved pasting copied files, bitmaps, and PNG clipboard data, including a
  short retry when the clipboard is busy and clearing obsolete file metadata.
- Invalid and overlong image paths are rejected consistently, including drops
  and pasted files. Paths must be shorter than 260 UTF-16 code units.
- Deletion requires successful recycling; unavailable recycling or Shell
  failures leave the image in the viewer and report an error.
- Failed saves/exports preserve existing destinations and clean up temporary
  output; failed background jobs release pending state and report errors.

### Shortcuts and launching

- Added readable INI shortcut overrides in `[Bindings]`, with multiple shortcuts
  per action, `None` to disable an action, and defined conflict precedence.
- Expanded configurable actions to include Resize, Preferences, all sort orders,
  and toggling Fit/Actual Size. Added keyboard aliases for zoom, fit, actual size,
  and opening the context menu. Custom Zoom now defaults to `Ctrl+Alt+Z`.
- Added `--file`, `--fullscreen`, `--no-context-menu`, `--new-instance`,
  `--window-rect`, `--window-position`, and `--help`, including explicit error
  exit codes and console output. The Store manifest registers the executable
  alias for command-line launches.
- Independent launches avoid saving settings automatically on exit. File
  forwarding to an existing instance has a two-second acknowledgment timeout
  and falls back to a separate viewer if the request is not accepted.

### Formats, rendering, and responsiveness

- Expanded camera RAW extension recognition and Store file associations;
  decoding still depends on installed Windows codecs and camera support.
- Updated bundled stb_image from 2.30 to 2.34 and restricted it to matching TGA,
  composited RGB PSD, PNM, and Radiance HDR files. Added ASCII PGM/PPM and updated
  16-bit PNM handling. PBM and Softimage PIC are no longer listed as supported.
- Standard formats use Windows codecs without a bundled-decoder fallback after
  a WIC error. Damaged files that previously opened through that fallback can
  now fail to load.
- HDR decoding uses scanline scratch storage instead of a second full float
  raster. The upstream HDR reconstruction correction can slightly change
  displayed values; viewer tone mapping and the source-pixel limit remain.
- Added explicit clipboard, SVG, GIF, and export resource budgets. Complex SVG
  references and oversized animations/exports can now be rejected. A small
  crop or resize can also be rejected if decoding its source exceeds the export
  budget. See [format and operation limits](README.md#format-and-operation-limits).
- Moved full-resolution detail decoding, optional OSD metadata, and Auto Refresh
  file probes off the UI thread; stale results are discarded.
- Improved animation scheduling/composition and minimized-window handling.
- Improved GPU setup failure handling and resource recreation after drawing,
  presentation, resize, or device-loss errors, retaining CPU image sources.
- Reduced startup white flashing. Removed forced startup working-set trimming
  and the session-wide 1 ms timer-resolution request. Task Manager may show a
  higher resident working set because useful pages are left for Windows to
  reclaim; that reading alone does not indicate higher private allocation.
- Added focused regression suites and performance measurement notes. See the
  [validation index](tests/README.md), including its measurement caveats and
  remaining verification limits. The repository also has bug-report and
  feature-request issue templates.
