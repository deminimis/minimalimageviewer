# GPU initialization and recovery

`image_drawing.cpp` checks the D3D device, DXGI interfaces/adapter/factory,
D2D device/context, swap chain, back buffer, target bitmap, brushes, and initial
text-format setup. Failed core setup discards the incomplete resource set before
returning. Hardware creation still falls back to WARP.

`WM_SIZE` checks `ResizeBuffers`, `GetBuffer`, and target-bitmap creation in order.
A failed step discards the resource set and requests a repaint. `Render` retains
separate bitmap-upload, `EndDraw`, and `Present` results; a failed draw/upload
skips presentation. Draw/present failures rebuild resources, and recognized
device-loss HRESULTs during bitmap, SVG, checkerboard, and detail uploads also
request recovery.

Discard unbinds the target and releases the swap chain, device context, all GPU
bitmaps, SVG document, brushes, and dependent text layout. It clears the GPU
detail-cache bounds/failure flag. CPU image sources, SVG bytes, animation state,
and pending CPU detail work remain available for recreation. Preview sizing,
decoding thresholds, and zoom/detail selection rules are unchanged.

## Validation

Both x64 and Win32 release builds passed. Win32 retains an unrelated existing
signed/unsigned comparison warning in `ui_handlers.cpp`.

Run `python tests/gpu_recovery_tests.py` or
`python tests/gpu_recovery_tests.py Win32` after building the matching release
application into `out/gpu-after` with intermediates in `out/gpu-after-obj`, or
`out/gpu-win32` with intermediates in `out/gpu-win32-obj`, respectively.

The runner creates test-only instrumented copies under `out/gpu-tests-*` and
links them to the remaining application objects. Production builds contain no
fault-injection branches. Both architectures passed 41 injected cases covering:

- Every core setup step, hardware-to-WARP fallback, and total device-creation failure.
- Image, animation, SVG, checkerboard, and detail upload device loss.
- Failed `EndDraw` skipping `Present`, plus independent presentation failures.
- Every resize step with ordinary failure, target recreation, device reset,
  and device removal HRESULTs.
- Complete resource cleanup, retained CPU sources, and successful rendering after recovery.

The tests simulate failure results while using real Windows graphics objects;
they do not force a physical GPU reset. Microsoft Store packaging was not tested.

## Supplied 21-gigapixel JPEG

The maintainer explicitly authorized rendering changes with before/after testing.
The supplied `21_Gigapixel_Total_Renovation_of_Girl_with_a_Pearl_Earring-Digital_Profoundism-Demo.jpg`
was tested with `startup_profile.py`: three independent processes per x64 release
build, alternating before/after, loading UI probes, and 24 zoom/paint steps each.
The final batch ran without concurrent compiler work. These are local warm-cache
measurements, not controlled cold-start benchmarks.

| Measurement | Before | After |
| --- | ---: | ---: |
| Median first display | 2,269 ms | 2,244 ms |
| Worst loading UI probe | 6.48 ms | 7.89 ms |
| Median run's maximum zoom/paint response | 1,018 ms | 1,038 ms |
| Worst zoom/paint response | 1,024 ms | 1,039 ms |

Opening stayed responsive. The final batch shows approximately one-second zoom/
paint stalls in **both** builds. There is no clear added slowdown in these local
measurements, but smooth interactive zoom cannot be confirmed from this batch.
Earlier tests before a long wall-clock interruption had much shorter zoom/paint
responses; the cause of the changed timing conditions was not established.

Final raw results: `out/gpu-comparison-uninterrupted.json`. The earlier
`out/gpu-comparison.json` contains a multi-hour timing gap and is excluded from
the table. Disposable application builds and objects are under
`out/gpu-{before,after,win32}*`.
