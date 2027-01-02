# HDR fallback memory profile

The HDR fallback now sends each decoded float scanline into the existing WIC
bitmap, instead of retaining a three-channel float image alongside that bitmap.
The local `stbi__hdr_load_rows` extension shares stb's existing HDR parser and
RLE decoder; the standard stb loading API keeps its full-image behavior.
A sink can abort between rows, and the decoder frees its scratch storage.

The 40,000,000-pixel limit, Reinhard tone curve, display gamma, opaque PBGRA
output, and 3840-pixel Fant downscaling are unchanged. JPEG, Deep Zoom, and
shared viewer threading were not changed. No dependencies were added.

At 8000 x 5000, raster storage before downscaling changes from approximately
610.35 MiB (float RGB plus PBGRA) to 152.71 MiB (PBGRA plus float/RGBE scanlines).
Compressed input, decoder overhead, and the rest of the viewer are additional.

## Reproduce the decoder checks and profile

From an x64 Visual Studio native tools prompt at the repository root:

```bat
cl /nologo /std:c++20 /EHsc /O2 /MT tests\hdr_decode_tests.cpp /Fo:out\hdr-tests.obj /Fe:out\hdr-tests.exe
out\hdr-tests.exe
out\hdr-tests.exe before
out\hdr-tests.exe after
```

The profile modes run in separate processes so `PeakPagefileUsage` from
`GetProcessMemoryInfo` gives an independent process commit high-water mark.
They exercise the original full-float allocation pattern and the new row sink,
respectively, using a real WIC PBGRA bitmap and the same tone-mapping math.
Tone time is the sum of scanline conversion times; total time includes HDR
decoding, bitmap allocation/locking, and tone mapping, before downscaling.
The generated 8000 x 5000 RLE fixture occupies 78.12 MiB of encoded input.
An output checksum verifies that the resulting PBGRA pixels match.

Regression checks compare every float component for flat and RLE data,
widths from 1 through 32768, and requested channel counts 1 through 4.
They also verify row order, bounded scratch allocation, cancellation cleanup,
float/RGBE allocation failures, and corrupt/truncated RLE cleanup.

## Measurements

Measured on Windows with an optimized x64 build on 2026-12-30. Each before/after
pair ran sequentially, after builds completed. Timing varied with host load;
these are local measurements, not a general speed guarantee.

Five independent process runs per profile mode (medians):

| Decoder profile | Before | After |
| --- | ---: | ---: |
| Peak process commit | 718.69 MiB | 260.00 MiB |
| Peak working set | 695.80 MiB | 238.13 MiB |
| Decode + bitmap + tone mapping | 6.080 s | 4.196 s |
| Tone mapping alone | 4.305 s | 3.250 s |

All ten output checksums were `8062603ce5ea7c1`. Peak commit includes encoded
input, its vector capacity, WIC, and process overhead. The memory reduction
is approximately 458.7 MiB, consistent with removing the full float raster.

The actual viewer was also tested three times per variant with a separate
8000 x 5000 HDR file containing 2.42 MiB of RLE input. Median full-process peak
commit was 665.51 -> 278.09 MiB (about 58% lower), including display
resources. Median time to the first displayed image was
2.956 -> 2.468 s. Both variants displayed the image successfully and
answered UI probes throughout loading. The largest loading UI probe was
127.2 ms before and 140.0 ms after.

## Very large JPEG regression

Used the maintainer's
`21_Gigapixel_Total_Renovation_of_Girl_with_a_Pearl_Earring-Digital_Profoundism-Demo.jpg`.
Three alternating before/after Release x64 runs opened the file, checked UI
message responses during loading, and performed 24 zoom-and-paint steps per
run, followed by another second of UI probes.

| Viewer check | Before | After |
| --- | ---: | ---: |
| Median time to first displayed image | 3.092 s | 2.700 s |
| Largest loading UI probe | 137.2 ms | 166.4 ms |
| Largest zoom + paint call | 34.2 ms | 35.0 ms |
| Largest UI probe after zoom | 0.4 ms | 20.1 ms |

The viewer stayed responsive when opening and zooming the reference JPEG.
JPEG loading/rendering logic was unchanged; timing differences should be read
in the context of host-load variation.

Release x64 and Win32 builds passed, as did the standalone regression checks
and `git diff --check`. The Win32 build reported an existing signed/unsigned
comparison warning in `ui_handlers.cpp`. Store packaging was not run.
