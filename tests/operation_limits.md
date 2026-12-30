# Decode and export operation budgets

Limits are independent of JPEG previews, native downscaling, full-resolution
streaming and Deep Zoom. No packages or separately installed runtimes were added.
Crypt32 is a built-in Windows API used to validate embedded base64 raster data.

| Operation | Budget |
| --- | --- |
| Clipboard PNG | 16 MiB compressed; validate signature, IHDR and dimensions before copying; recheck WIC dimensions and pixel format before conversion |
| Clipboard bitmap | Check GDI dimensions and pixel format before WIC copies the bitmap |
| Clipboard decoded pixels | 16,777,216 pixels maximum, with high-bit-depth formats charged in 32-bit pixel equivalents (64 MiB per pixel buffer) |
| SVG document | Existing 10 MiB file cap; depth 32; 4,096 elements; 32,768 attributes; 262,144 characters of attribute/text/geometry content |
| SVG embedded raster | PNG/JPEG only, single frame; at most 64 image elements; 4 MiB base64 / 3 MiB compressed per raster; 16,777,216 aggregate 32-bit pixel equivalents |
| GIF | 64 MiB compressed preflight; 4,096 frames; existing 256 MiB individual canvas/subframe buffer cap; 268,435,456 aggregate pixels counting both canvas composition and subframe decode per frame |
| Resize/export | Positive signed-WIC-compatible dimensions; at most 67,108,864 pixels or 256 MiB per pixel buffer; high-bit-depth source formats reduce the permitted pixel count; 268,435,456 aggregate 32-bit pixel equivalents across source/independent decode, crop, transform and scaling stages |

These are conservative app-level sizing/work budgets, not a promise about total
process memory or codec scratch space. Formats with unknown bit depth or more
than 128 bits per pixel are rejected for these operations. SVG validation checks
metadata without decompressing raster pixels. GIF preflight skips bounded LZW
subblocks before WIC can build a frame index; decoded metadata is checked again.
Malformed/truncated blocks and frames outside the GIF canvas are rejected.

SVG `use`, `clipPath`, and fragment `href` inheritance are rejected to prevent
recursive or multiplying reference expansion. Ordinary shapes and local paint
URLs such as `fill="url(#gradient)"` remain supported. External image URLs remain
rejected; the new resource checks address local exhaustion rather than network
access. Complex SVGs or animations beyond these limits now fail to load.

Resize aspect calculations use 64-bit integer arithmetic and clear the dependent
field when the result cannot fit a UINT. The dialog rejects an excessive result;
the export worker independently validates its inputs. Checks happen before pixel
processing and destination creation. Oversized full-resolution sources are also
rejected for export, including small crops/resizes whose decoder would otherwise
process the whole large source. Viewing such sources retains the existing preview
and Deep Zoom behavior. Failed exports preserve existing destination files.

## Regression checks

From a Visual Studio x64 developer PowerShell in the repository root:

```powershell
msbuild src/MinimalImageViewer.vcxproj /p:Configuration=Release /p:Platform=x64 /p:OutDir=..\out\budgets-after\ /p:IntDir=..\out\budgets-after-obj\ /v:minimal
cl /nologo /std:c++20 /EHsc /O2 /MT /utf-8 /I packages/Microsoft.Windows.ImplementationLibrary.1.0.260126.7/include /c tests/operation_limits_tests.cpp /Fo:out/operation-limits-tests.obj
$objects = Get-ChildItem out/budgets-after-obj/*.obj | Where-Object Name -ne image_io.obj | ForEach-Object FullName
link /nologo /LTCG /OPT:REF /OPT:ICF /SUBSYSTEM:CONSOLE /OUT:out/operation-limits-tests.exe out/operation-limits-tests.obj $objects comctl32.lib
out/operation-limits-tests.exe
```

The test translation unit includes image_io.cpp to exercise its private validation
helpers without exposing them in the viewer API; exclude image_io.obj when linking.
Use an x86 developer shell and Platform=Win32 for 32-bit validation.

Tests cover checked arithmetic and high-bit-depth limits; clipboard PNG signature,
truncation, byte cap and dimension bombs; normal SVG gradients and embedded PNG;
SVG depth, elements, geometry, text, image count, aggregate raster work and cyclic
reference rejection; valid GIF playback metadata, exact frame-count boundary,
frame floods and canvas work; normal export and rejected resize dimensions with
preservation of existing output. Tests do not modify the system clipboard.
The existing image_io_jobs_tests regression suite also passes, covering real
crop/rotation/resize output pixels and asynchronous export behavior.

Release x64 and Win32 builds and the new regression suite pass. Win32 reports the
existing signed/unsigned comparison warning in ui_handlers.cpp.

## Large-image responsiveness

The requested 21-gigapixel JPEG was tested in three alternating runs per build,
with the existing tests/startup_profile.py script and 24 zoom/paint steps per run.
Baseline binaries were built from the working tree before these changes.

| Measurement | Before | After |
| --- | ---: | ---: |
| Median launch to first-image title and synchronous paint | 2.750 s | 2.248 s |
| Worst UI probe while loading | 2.29 ms | 1.59 ms |
| Worst synchronous zoom + paint | 49.09 ms | 33.81 ms |
| Median first-image private commit | 491.63 MiB | 491.86 MiB |

The viewer remained responsive during opening and zooming. These warm-cache
measurements include machine scheduling noise and do not establish a speedup.
Raw results are in ignored out/budgets-comparison.json. JPEG preview and Deep Zoom
thresholds, decoder scaling and rendering/threading logic were preserved.
