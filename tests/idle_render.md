# Idle rendering measurements

The idle viewer normally sleeps. There is one reproducible exception. Reloading
a still image while minimized with fade enabled starts a repaint loop that
continues well past the 120 ms fade duration. Restoring the window stopped it.

## Observations

The x64 Release test build used a 1920 × 1080 JPEG and a 640 × 360 six-frame
GIF. Counts are deltas after 1.5 seconds of settling. Samples request five
seconds of sleep. Synchronous counter queries can take longer while rendering.
Each presentation counts a DXGI Present call, regardless of whether the desktop
compositor displayed the frame. No CPU or GPU utilization is inferred.

| State | WM_PAINT | Render | Present | Fade invalidations |
|---|---:|---:|---:|---:|
| Empty, still, or still with OSD, each | 0 | 0 | 0 | 0 |
| Minimized after still settled | 0 | 0 | 0 | 0 |
| Minimized reload, fade enabled | 24 | 24 | 24 | 24 |
| Minimized reload, fade disabled | 0 | 0 | 0 | 0 |
| Restored and settled | 0 | 0 | 0 | 0 |
| Auto Refresh, unchanged file, timer armed | 0 | 0 | 0 | 0 |
| GIF playing, positive control | 23 | 23 | 23 | 0 |
| GIF paused or minimized during playback, each | 0 | 0 | 0 | 0 |

The paired reload sample took 6.64 seconds with fade and 5.00 without.
An earlier minimized reload also showed 26 presentations and 26 fade
invalidations with no timer messages. All 23 playback paints coincided in
count with 23 timer messages. Counts depend on hardware and scheduling.

OnImageReady enables fading after a load. In src/image_drawing.cpp, Render
updates the fade deadline only inside the drawable, non-minimized branch.
The final fade invalidation runs outside that branch. A minimized window can
therefore keep requesting paints without clearing isFading. Consider skipping
the fade invalidation while iconic and letting the restore paint evaluate
elapsed time. Retest visible transitions and minimized reloads together.

A separate observation concerns Auto Refresh. The saved setting loaded as
enabled, but there were zero refresh ticks on startup. The settings dialog
arms the timer when the option changes. The harness explicitly armed the
same one-second timer for a second sample, which yielded five ticks and
five I/O completions without repainting.

## Reproduce

Use a Visual Studio x64 developer PowerShell at the repository root with
current Release objects and Resource.res in out/x64/obj from scripts/ci.ps1.
Supply a local still and an animated GIF that plays continuously.

```powershell
python tests/idle_render.py --build --still C:\fixtures\still.jpg --gif C:\fixtures\animated.gif
python tests/idle_render.py --still C:\fixtures\still.jpg --reload-only
```

The script generates instrumented copies of image_drawing.cpp and
ui_handlers.cpp under out/idle-render, links a separate viewer and writes
its own portable settings there. It opens independent windows sequentially.
Leave them undisturbed. Only test instances respond to the counter message.
The harness sends the normal Refresh command while minimized to simulate a
load completing in that state. It records snapshots in reload.json and
results.json under the test directory. The production sources are untouched.
