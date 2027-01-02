# GIF playback latency

Release x64, Windows WIC, single run. Each row covers 60 sequential calls to
`ViewerApp::GetCompositedAnimationFrame` after one six-frame warm-up loop.
Times are wall-clock milliseconds on the calling thread.

| Canvas | Median | p95 | Max | Over 8 ms | Over 40 ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| 640 × 360 | 1.0 | 2.6 | 5.8 | 0 | 0 |
| 1920 × 1080 | 12.9 | 23.7 | 41.2 | 59 | 1 |
| 3840 × 2160 | 57.1 | 87.3 | 109.5 | 60 | 50 |

## Repeat the measurement

1. Generate six opaque full-canvas GIF frames with grayscale palette index
   `(13 * pixelIndex + 31 * frameIndex) % 256` in row-major order, both
   indices starting at zero. Use 40 ms delays and disposal codes 1, 2, 3
   repeated twice. Verify WIC reports full dimensions for every frame.
2. Link a console harness against the Release objects as in the image I/O
   jobs test. Use an STA like the UI, a WIC filename decoder with metadata
   cached on demand, and populate the canvas dimensions and frame metadata.
3. Time each call and assignment to `currentAnimatedConverter` with
   `steady_clock`. Require a non-null result. Include loop restarts, discard
   the first loop, and take the 57th sorted sample for p95.

This isolates CPU composition without a Direct2D bitmap. It excludes opening,
GPU upload, painting, seek replay and export snapshots. It measures time the
UI would spend inside the call, not end-to-end input latency. Small dirty
rectangles and other GIF encodings may give different results.

## Background preparation experiment

The deadline is checked only between replay frames. Reducing the batch size
cannot shorten a single decode. For a prototype, keep first-frame loading
unchanged and let one worker own a separate decoder, disposal state and
working canvas for subsequent frames. Prepare at most one frame ahead.
Avoid holding the UI's WIC mutex during preparation. Post completion to the
UI and keep presentation, timers and Direct2D upload there.

Keep the displayed pixels stable for repaint and export. Test handing off
only the changed rectangle including any disposed area. A full 4K PBGRA
handoff still costs about 31.6 MiB plus copying. Reject stale completions
after navigation or seeking and preserve disposal order even when late.
At the measured 4K median a worker alone cannot sustain 25 fps.

Compare input latency during pan and zoom, peak memory and frame cadence
against the synchronous path. Check pixel equality on transparent partial
frames, disposal 2 and 3, loop restart, backward seek and paused export.
Exercise rapid navigation and close while decoding.
