# Background metadata, refresh, and exports

The OSD uses file information collected through the load worker's existing file
handle, plus the decoded frame's bit depth and DPI. Painting does not reopen a
decoder or probe the file. Optional Shell details run in a separate worker when
the OSD needs them. Loading a new image invalidates the cached metadata.

Auto Refresh performs both its attribute query and its read-access probe on a
worker. Results carry a path and load sequence; obsolete results cannot reload
another image. Each kind of job has at most one outstanding request, so a slow
remote probe cannot accumulate worker jobs.

Metadata, refresh, and export share a 500 ms UI timer while jobs are pending.
If posting a completion fails, the worker records the failure under the
mailbox mutex. The next timer tick drains the results through the normal
completion handler. A successful notification can drain them sooner. The UI
stops the timer once all three slots are idle or the window is destroyed.
The background failure test rejects all three posts and waits for a real
timer message before checking the metadata and all three busy flags.

Save As, Resize, and Wallpaper capture the selected source, compressed-byte
ownership, crop, rotation, and flip before starting work (and before modal export
dialogs). Save and export workers create their own WIC factories. For still
images with a retained stream they create a decoder over the original bytes.
For cached pixels and frozen animation frames the UI copies pixels into a
page-file-backed section before submission. The worker opens a local WIC
bitmap over that section. This adds a synchronous copy up to the export
pixel budget. Animation still freezes the frame before a modal dialog.
Scaling, encoding, destination
checks, replacement, wallpaper-directory creation, and the wallpaper system
call run on the worker. Failed encodes leave existing destinations intact.
Completion/error messages and optional navigation run on the UI thread, with
navigation conditional on the original load sequence still being current.
Jobs own a shared completion mailbox and do not retain the app object.
Destroying the window stops notifications. Shutdown waits for any pending
export or wallpaper update and reports failures without reopening the viewer.
Metadata and refresh jobs can finish independently and discard their results.

Save and exports reserve destinations using case-insensitive absolute paths
with dot segments normalized. Repeated ordinary saves still share a worker.
When Save and Save As overlap on the same destination, the second request
reports that the file is busy. Unrelated paths can proceed concurrently.
Wallpaper reserves its output once the worker determines its local path.
Reservations end on failure or completion, independently of UI notifications.

## COM apartment audit

The UI initializes an STA. Its COM guard now outlives the viewer context,
including on early returns from startup. The I/O callback invokes and destroys
its job in the MTA before publishing completion. The save queue holds bytes or
a section handle, so replacing or cancelling a request releases no WIC object.
Save transforms, encoders, streams and factories die before worker COM cleanup.
The I/O regression harness uses an STA caller and checks MTA capture destruction
before completion, including a wait without a message pump.

Detail workers create their own stream, decoder, frame and converter and return
pixels. GIF metadata crosses as values. Playback recreates the stream and
decoder on the UI thread. Shell property workers return value data.

**Open issue in the load handoff.** The MTA still publishes an
`ImageLoadResult` containing an `IWICBitmapSource` and sometimes an
`IStream`. The STA consumes or discards the result. WIC raster frames are
normally cached before publication, but the bitmap itself crosses apartments.
HDR and custom decoders can retain a converter or scaler chain. The app's
`OwnedMemoryStream` wraps a WIC stream and does not declare agility. A worker
can leave COM before the STA releases these objects. Neither the mutex nor
`ComPtr` establishes apartment compatibility. The UI also reads those sources
when capturing an export. Changing the loading handoff requires separate
large-image performance review. HDR and native scaling also use
[`IWICBitmapLock::GetDataPointer`](https://learn.microsoft.com/en-us/windows/win32/api/wincodec/nf-wincodec-iwicbitmaplock-getdatapointer)
in an MTA, which Microsoft documents as unsupported.

On the local x64 system an MTA probe enumerated WIC decoders with
`CreateComponentEnumerator(WICDecoder, WICComponentEnumerateDefault)`,
created each decoder and queried `IAgileObject` and `IMarshal`.
Microsoft HEIF, WebP and Raw advertised agility. BMP, GIF, ICO, CUR, JPEG,
PNG, TIFF, DNG, WMPhoto and DDS exposed neither interface. JPEG XL creation
failed with 0x88982F8B. A JPEG frame, factory, bitmap, cached bitmap, converter,
scaler and WIC stream also exposed neither interface. This does not establish
that an object is unsafe or cover other installations or codec versions.
Decoder agility alone cannot establish the agility of its frames.
See Microsoft's [STA rules](https://learn.microsoft.com/en-us/windows/win32/com/single-threaded-apartments)
and [WIC MTA guidance](https://learn.microsoft.com/en-us/windows/win32/wic/-wic-howwicworks).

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
