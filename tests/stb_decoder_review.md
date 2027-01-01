# Bundled decoder review (2026-12-30)

`src/stb_image.h` is updated from 2.30 to **2.34**, pinned to upstream commit
[`1da9ade1e66195252114f5da497f244704a6c58d`](https://github.com/nothings/stb/commit/1da9ade1e66195252114f5da497f244704a6c58d).
The pristine header SHA-256 is
`dfc2aadda6295f67f677587773f25e5bf8c8ad427ed0db7c518525c91e72e020`.
The vendor diff contains the existing HDR row-sink extension, adapted to the new
upstream pixel loop, and two trailing-whitespace cleanups. Both upstream licenses
are retained. No dependency was added.

## Changes reviewed

Reviewed the intervening header diff and upstream commit history:

- **2.31:** removes PIC; hardens parsers and allocations; fixes TGA/HDR short reads
  and HDR RLE fallback; fixes TGA orientation and allocation cleanup; adds ASCII
  PGM/PPM, PNM range scaling and native-endian 16-bit conversion; corrects HDR
  reconstruction and introduces an exponent lookup table. Also repairs GIF
  disposal, recursion and allocation paths, PNG palette initialization and
  shared error text, BMP parsing, JPEG error handling, and component validation.
- **2.32:** fixes the `req_comp=0` regression and format-selection build
  combinations; rejects invalid BMP offsets.
- **2.33:** rejects empty decoded images, tightens GIF code-size and BMP dimension
  checks, and optimizes LDR-to-float gamma conversion.
- **2.34:** repairs the BMP height check introduced immediately before it.

References: [upstream history](https://github.com/nothings/stb/commits/1da9ade1e66195252114f5da497f244704a6c58d/stb_image.h),
[TGA/HDR fixes](https://github.com/nothings/stb/commit/cd4484571c),
[HDR reconstruction](https://github.com/nothings/stb/commit/ade8b91187),
[PNM endian fix](https://github.com/nothings/stb/commit/975c89e970),
[PIC removal](https://github.com/nothings/stb/commit/dded90edae).

## Accepted formats and API reachability

`stb_decoder.h` is shared by the viewer and decoder tests. Only TGA, PSD, PNM,
and HDR compile. The viewer checks the extension and `stbi_info2_from_memory`
type before decoding. HDR always uses the float row sink and viewer tone mapping;
it cannot enter the generic RGBA loader. PNM accepts P2/P3/P5/P6, including 16-bit
samples. PIC and unsupported PBM (P1/P4) are removed from folder navigation.

JPEG, PNG, BMP, GIF, TIFF and ICO use WIC. WIC failures no longer invoke stb;
this intentionally removes the old damaged-metadata salvage behavior. Standard
formats renamed to custom extensions are rejected before the custom pixel decode.
Windows codec support for other formats is unaffected.

The production pixel APIs are `stbi_load_from_memory` (3 channels for RGB inputs,
4 otherwise) and the local
`stbi__hdr_load_rows(..., 3, ...)`, plus `stbi_image_free`. The viewer never calls
`stbi_load_gif_from_memory`, enables stb vertical flipping, or uses stb file or
callback I/O. Before this change, single-image GIF parsing was still reachable
through `stbi_load_from_memory` regardless of extension.

| Advisory | Applicability to these calls |
| --- | --- |
| CVE-2023-45663 / GHSL-2023-147 | TGA/HDR short reads were reachable. Upstream now checks TGA reads and initializes HDR samples through byte reads. Tests cover both. |
| CVE-2023-45661, -45662, -45664, -45666, -45667 | Reported multi-frame GIF API paths were not called. GIF is now excluded entirely from stb. |
| GHSL-2023-149 | PIC failure conversion was reachable through autodetection; upstream removes PIC. |
| CVE-2026-5185, CVE-2026-5313 | GIF parser advisories; compiled out, including the single-frame entry path. |
| CVE-2021-42716 | Historical PNM conversion issue; retained upstream fixes and a 16-bit PGM-to-RGBA regression. |

Sources: [GitHub Security Lab advisory](https://securitylab.github.com/advisories/GHSL-2023-145_GHSL-2023-151_stb_image_h/),
[CVE-2026-5185](https://ubuntu.com/security/CVE-2026-5185),
[CVE-2026-5313](https://cve.report/CVE-2026-5313),
[CVE-2021-42716](https://vulnerability.circl.lu/vuln/CVE-2021-42716).
These are reachability findings, not a claim that remaining decoders are free of
all vulnerabilities. stb_vorbis and other stb libraries are not part of this review.

## Validation

From a Visual Studio native tools prompt:

```bat
cl /nologo /std:c++20 /EHsc /O2 /MT tests\stb_decoder_tests.cpp /Fo:out\stb-tests.obj /Fe:out\stb-tests.exe
out\stb-tests.exe
cl /nologo /std:c++20 /EHsc /O2 /MT tests\hdr_decode_tests.cpp /Fo:out\hdr-tests.obj /Fe:out\hdr-tests.exe
out\hdr-tests.exe
```

Pass optional valid JPEG/PNG/BMP/GIF fixture paths to `stb-tests.exe` to verify
that excluded decoders reject them through metadata, load and renamed-file paths.

Release x64 and Win32 application builds passed. Win32 retains the existing C4018
warning in `ui_handlers.cpp`. Decoder tests passed on x64 and x86; both decoder
and HDR suites also passed with MSVC AddressSanitizer on x64. HDR checks cover
row/full-raster pixel parity, bounded scratch storage, cancellation, allocation
failures, corrupt/truncated data and RLE-to-flat transitions. The upstream HDR
reconstruction correction can slightly change displayed HDR values; viewer tone
mapping and sizing limits are preserved.

The live x64 viewer opened generated JPEG, PNG, BMP, GIF, TGA, PSD, PGM, PPM, PNM,
and HDR fixtures and painted successfully. Renamed PNG-as-PSD, PNM-as-HDR,
BMP-as-TGA and GIF-as-PNM files were rejected while the UI remained responsive.
`git diff --check` passed. Release x64 size changed from 857,600 to 800,768 bytes.
No Store package was built.

### Maintainer's very large JPEG

Tested the supplied
`21_Gigapixel_Total_Renovation_of_Girl_with_a_Pearl_Earring-Digital_Profoundism-Demo.jpg`
using `startup_profile.py`: eight alternating launches of each build in two
batches (three and five pairs), with no concurrent builds. Each run waited for
the loaded-image title and a completed synchronous paint, probed the UI during
loading, then sent 24 zoom-and-paint steps. These are warm-cache process timings,
not display-scanout or controlled cold-start measurements.

| Measurement | Before | After |
| --- | ---: | ---: |
| Median first-image time | 3.216 s | 3.007 s |
| First-image range | 2.447–4.141 s | 2.497–3.752 s |
| Largest loading UI probe | 11.62 ms | 11.37 ms |
| Largest zoom-and-paint call | 183.84 ms | 51.02 ms |

The viewer stayed responsive when opening and zooming this image. The overlapping
timing ranges show no reproducible slowdown; they do not establish a speedup.
The successful WIC JPEG preview, Deep Zoom and full-resolution paths, thresholds,
and shared threading logic are preserved. The authorized decoder edit changes
custom-format decoding and removes the stb fallback after WIC failure.

Raw measurements and disposable build/test outputs are under
`out/stb-review/`, `out/stb-before/`, `out/stb-after/` and `out/stb-win32/`.
