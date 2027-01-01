# Navigation and memory regression tests

The x64 suite in scripts/ci.ps1 runs navigation_memory_tests with 100 measured
rounds. Run an extended session from the repository root after the x64 build.

```powershell
./out/x64/navigation_memory_tests.exe 1000
./out/x64/navigation_memory_tests.exe 30 --render
```

The argument selects 20 to 100,000 measured rounds. Each round sends 30
navigation commands and checks 10 settled loads. Twelve warmup rounds and
two setup loads precede sampling. The test reports private commit, process
handles, GDI objects and USER objects at the same point in each round,
after returning to the first image and draining the workers.

The default test uses a message-only window. The optional --render mode uses
a hidden top-level window and the viewer's Direct2D device and swap chain.
It verifies that old bitmap references are cleared before each render and
the appropriate still or animation bitmap is created. It takes longer and
requires a graphics-capable session. Neither mode measures dedicated video
memory, playback frame timing or visible frame presentation.

## Coverage

- Generate a private folder with a 512 × 256 PPM, 4096 × 32 BMP preview,
  two-frame GIF and translucent QOI. Exercise a real natural-order folder
  scan, WIC decoders, custom decoders and the viewer's thread pool.
- Exercise both navigation directions and both ends of the list. Check
  wraparound and the disabled boundary. Hold a completed message until a
  newer load has started and verify it cannot replace the new request.
- Send bursts without dispatching completions, including a sort during a
  pending load. Check path, index, decoded pixel values, preview state,
  animation state and worker queues. Fail on a 15-second load or scan timeout.
- Verify previous file buffers expire using weak references. Cancel a queued
  load at shutdown and verify that all fixture files can be removed.
- Fail if any settled sample exceeds the post-warmup baseline by more than
  32 MiB private commit, 24 process handles, four GDI or four USER objects.
  These allowances accommodate allocator and thread pool variation. They
  apply to the test process only. Small leaks below these limits may need
  more rounds to become visible. Peaks are sampled between rounds and
  exclude transient allocations during decoding.

## Local x64 Release measurements

| Mode | Settled loads | Private MiB after warmup / final / peak | Handles after warmup / final / peak |
| --- | ---: | ---: | ---: |
| CI default | 1,122 | 4.02 / 6.70 / 6.70 | 320 / 320 / 320 |
| Extended | 10,122 | 3.89 / 7.15 / 7.26 | 320 / 315 / 322 |
| Direct2D | 422 | 57.10 / 56.88 / 57.28 | 442 / 442 / 442 |

All three passed. These are individual runs on one machine. Run the optional
test after CI finishes because the linker replaces the test executable.
