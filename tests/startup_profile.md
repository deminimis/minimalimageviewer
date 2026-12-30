# Startup residency and timer measurements

Startup no longer calls `SetProcessWorkingSetSize(..., -1, -1)`. It leaves useful
pages resident and lets Windows reclaim them under memory pressure. This is
expected to increase the working-set reading without increasing private commit.
The session-wide `timeBeginPeriod(1)` / `timeEndPeriod(1)` pair and the unused
WinMM import were also removed. Playback measurements below showed no benefit
from retaining a timer-resolution request, including during playback. Animation
deadlines, `SetTimer` intervals, slideshow timing, decoding, preview thresholds,
Deep Zoom, and rendering/threading logic are unchanged.

## Method

Measured on 2026-12-30 with Release x64 builds of the current working tree,
including the maintainer's existing edits. Three variants isolated the changes:

- **Before:** startup trim and session-wide 1 ms timer request.
- **No trim:** only the startup trim removed; timer request retained.
- **Final:** both removed.

`startup_profile.py` launches independent viewers with identical portable test
settings and fading disabled. It measures elapsed time from process launch,
working set, private commit (`PROCESS_MEMORY_COUNTERS_EX::PrivateUsage`), and
cumulative page faults. First-image latency ends after the loaded-image title
appears and a synchronous `WM_PAINT` completes. This includes a completed viewer
paint/Present, but is not an ETW measurement of display scanout. Empty startup
ends at the first successful UI response. Memory snapshots during loading can
vary with worker progress; compare first-image and empty-idle snapshots instead.

Each image run probes the UI during loading, then sends 24 zoom-and-paint steps.
The idle snapshot follows those steps by one second; empty-window idle has no
zoom steps. GIF tests instead observe title frame changes for five seconds at
approximately 1 ms polling intervals. Frame timing reflects frame progression,
not direct display scanout, and can include observer jitter.

Runs alternated variants, with no concurrent builds. Five runs per variant were
used for empty startup and a 1920 x 1080 BMP, three for the reference JPEG and each
GIF. File caches were not cleared; these are repeated-launch measurements, not
controlled cold-boot tests. Tables report medians except explicitly marked maxima
or ranges. Differences within run-to-run variation are not speedup claims.

## Results

Empty-window memory one second after startup:

| Check | Before | No trim |
| --- | ---: | ---: |
| Time to first UI response | 197 ms | 202 ms |
| Working set at first UI response | 7.7 MiB | 73.9 MiB |
| Private commit at first UI response | 49.4 MiB | 49.5 MiB |
| Idle working set | 25.5 MiB | 75.1 MiB |
| Idle private commit | 50.8 MiB | 50.3 MiB |
| Cumulative page faults at idle | 29,735 | 23,411 |

The trim reduced residency, but did not release private commit. Pages were
faulted back in immediately afterward.

1920 x 1080 BMP, at the first completed image paint:

| Check | Before | No trim | Final |
| --- | ---: | ---: | ---: |
| First-image latency | 298 ms | 252 ms | 210 ms |
| Working set | 70.8 MiB | 113.3 MiB | 113.5 MiB |
| Private commit | 82.6 MiB | 82.8 MiB | 83.0 MiB |
| Cumulative page faults | 41,353 | 33,511 | 33,587 |

Maintainer's `21_Gigapixel_Total_Renovation_of_Girl_with_a_Pearl_Earring-Digital_Profoundism-Demo.jpg`:

| Check | Before | No trim | Final |
| --- | ---: | ---: | ---: |
| First-image latency | 3.858 s | 4.293 s | 3.919 s |
| First-image latency range | 2.432-3.913 s | 3.680-4.442 s | 3.648-4.062 s |
| Working set at first image | 481.7 MiB | 523.2 MiB | 523.9 MiB |
| Private commit at first image | 491.2 MiB | 490.9 MiB | 491.5 MiB |
| Cumulative page faults at first image | 146,215 | 138,483 | 138,593 |
| Largest loading UI probe | 8.8 ms | 9.9 ms | 4.3 ms |
| Largest zoom-and-paint call | 59.5 ms | 37.4 ms | 40.4 ms |

The viewer stayed responsive when opening and zooming the reference JPEG. Final
median opening time was 1.6% above Before, within the overlapping observed ranges;
these runs establish neither a loading speedup nor a clear loading regression.

Timer comparison with no startup trim in either build, using 24-frame GIFs:

| Check | Session-wide 1 ms request | No request |
| --- | ---: | ---: |
| 30 ms GIF: frame changes in five seconds | 165 | 166 |
| 30 ms GIF: median observed frame interval | 31.2 ms | 32.4 ms |
| 30 ms GIF: per-run 95th-percentile interval | 44.7 ms | 36.8 ms |
| 20 ms GIF: frame changes in five seconds | 219 | 245 |
| 20 ms GIF: median observed frame interval | 21.1 ms | 16.4 ms |
| 20 ms GIF: per-run 95th-percentile interval | 36.5 ms | 32.9 ms |

No playback slowdown or worse tail timing was observed without the request, so
there is no measured reason to acquire it during playback. Other hardware,
Windows versions, and power profiles have not been profiled.

## Reproduce

Build each variant into a separate disposable output directory before running
comparisons. From an x64 Visual Studio developer command prompt:

```bat
msbuild src\MinimalImageViewer.vcxproj /p:Configuration=Release /p:Platform=x64 /p:OutDir=..\out\startup-final\ /p:IntDir=..\out\startup-final-obj\ /v:minimal
python tests\startup_profile.py --output out\empty.json out\startup-trim\MinimalImageViewer.exe out\startup-no-trim\MinimalImageViewer.exe
python tests\startup_profile.py --image "PATH\image.bmp" --output out\image.json out\startup-trim\MinimalImageViewer.exe out\startup-no-trim\MinimalImageViewer.exe out\startup-final\MinimalImageViewer.exe
python tests\startup_profile.py --image "PATH\animation.gif" --playback --runs 3 --output out\timing.json out\startup-no-trim\MinimalImageViewer.exe out\startup-final\MinimalImageViewer.exe
```

The script uses only Python's standard library and native Windows APIs. It
**overwrites `MIV-settings.ini` beside each supplied executable**, so use disposable
build directories. Raw measurements for this session are under
`out/startup-measure/{empty,small,large,timing,timing20}.json` (ignored build output).

## Build and behavior validation

Release x64 and Win32 builds passed. Win32 emitted the existing C4018 warning in
`ui_handlers.cpp`. Both final executables passed live playback checks for pause,
backward seek, resume, minimize/restore, repaint, and clean shutdown. Import checks
confirmed that the final executables no longer import `SetProcessWorkingSetSize`,
`timeBeginPeriod`, `timeEndPeriod`, or WinMM. `git diff --check` and Python syntax
compilation passed. No Store package or alternate power-profile testing was done.
