# Background metadata, refresh, and exports

The OSD uses file information collected through the load worker's existing file
handle, plus the decoded frame's bit depth and DPI. Painting does not reopen a
decoder or probe the file. Optional Shell details run in a separate worker when
the OSD needs them. Loading a new image invalidates the cached metadata.

Auto Refresh performs both its attribute query and its read-access probe on a
worker. Results carry a path and load sequence; obsolete results cannot reload
another image. Each kind of job has at most one outstanding request, so a slow
remote probe cannot accumulate worker jobs.

Save As, Resize, and Wallpaper capture the selected source, compressed-byte
ownership, crop, rotation, and flip before starting work (and before modal export
dialogs). Workers use their own WIC factory. Full-resolution crops and uncached
WIC sources get a separate decoder/stream over the retained bytes. Ordinary
cached sources and animation frames retain their existing immutable bitmap;
there is no new pixel copy on the command path. Scaling, encoding, destination
checks, replacement, wallpaper-directory creation, and the wallpaper system
call run on the worker. Failed encodes leave existing destinations intact.
Completion/error messages and optional navigation run on the UI thread, with
navigation conditional on the original load sequence still being current.
The new jobs own a shared completion mailbox and do not retain the app object.
Destroying the window disconnects that mailbox.

No decoder thresholds, preview limits, native JPEG scaling, Deep Zoom behavior,
packages, or runtime dependencies changed. The load worker now collects file
attributes and DPI; load completion and the Resize caption reuse them.

## Reproduce

From an x64 Visual Studio developer command prompt in the repository root:

```bat
msbuild src\MinimalImageViewer.vcxproj /p:Configuration=Release /p:Platform=x64 /p:OutDir=..\out\io-after\ /p:IntDir=..\out\io-after-obj\ /v:minimal
cl /nologo /std:c++20 /EHsc /O2 /MT /utf-8 /I packages\Microsoft.Windows.ImplementationLibrary.1.0.260126.7\include /c tests\image_io_jobs_tests.cpp /Fo:out\io-jobs-tests.obj
link /nologo /LTCG /OPT:REF /OPT:ICF /SUBSYSTEM:CONSOLE /OUT:out\io-jobs-tests.exe out\io-jobs-tests.obj out\io-after-obj\*.obj comctl32.lib
out\io-jobs-tests.exe
```

Checks cover cached metadata with an unavailable source, clipboard metadata
isolation, rotation/flip pixels, crop pixels, resize dimensions, navigation
during export, retained compressed bytes after deleting the source file,
failed-encode preservation and temporary-file cleanup, changed/locked refresh
sources, bounded blocked probes, stale metadata/refresh results, and workers
finishing after their app object has been destroyed.

## Validation on 2026-12-30

Release x64 and Win32 builds passed. Win32 reported the existing signed/unsigned
comparison warning in `ui_handlers.cpp`. The standalone checks above and
`git diff --check` passed.

A live viewer check resized a 2560 x 1600 PPM to a 6000 x 3750 PNG, navigated to
another image during encoding, and verified that completion did not navigate
back. The PNG dimensions were correct; the largest UI probe during export was
7.9 ms.

Three alternating before/after Release x64 runs opened the maintainer's
`21_Gigapixel_Total_Renovation_of_Girl_with_a_Pearl_Earring-Digital_Profoundism-Demo.jpg`.
Each run probed the UI while loading, toggled the OSD, performed 24 zoom-and-paint
steps, and probed the UI for another second. Builds were idle during these runs.

| Check | Before | After |
| --- | ---: | ---: |
| Median time to first displayed image | 2.108 s | 2.032 s |
| Largest UI probe during loading | 114.9 ms | 96.8 ms |
| Largest zoom-and-paint call, with OSD enabled | 33.8 ms | 67.2 ms |
| Largest UI probe after zooming | 20.9 ms | 19.3 ms |
| Largest first OSD toggle-and-paint call | 30.5 ms | 97.5 ms |

The viewer stayed responsive when opening and zooming the reference JPEG.
Opening time varied with host load. The OSD now paints cached details and
repaints when optional metadata arrives; the measured maximum paint times
above include that behavior and should not be read as a speed improvement.

No network/cloud-provider fault injection or Store packaging was performed.
The wallpaper directory/encoding/system-call path was inspected and built for
both architectures; the actual desktop wallpaper was not changed during tests.
