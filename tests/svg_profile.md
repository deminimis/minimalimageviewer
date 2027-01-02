# SVG geometry review

## Decision

Keep the current acceptance rules. The measurements warrant a targeted
rendering-work budget, but do not establish a safe rejection threshold.
A smaller limit on path characters or segment count would penalize dense
traces while missing much smaller drawings with expensive strokes.

ValidateSvg in src/image_io.cpp already shares 262,144 UTF-16 code units
across text, CDATA and most attribute values, including d and points.
Embedded raster hrefs have separate checks. This constrains input size.
Direct2D creates and draws the document on the viewer thread in
src/image_drawing.cpp. Curve flattening and dashed stroke expansion can
cost much more than parsing the input, including on subsequent zooms.

## Measurements

One Windows build 26300 host, Core i7-1185G7, hardware D3D11 and software
WARP. Each cell is the median of three independent processes. Times are
milliseconds. Peak is the whole process peak working set in MiB including
device setup and warmup, excluding dedicated GPU memory accounting.

| Fixture | Bytes | Hardware first | Hardware zoom | Hardware peak | WARP first | WARP zoom | WARP peak |
|---|---:|---:|---:|---:|---:|---:|---:|
| Trace 1,000 | 8,029 | 2.3 | 1.8 | 62.8 | 3.7 | 3.3 | 23.9 |
| Trace 32,000 | 253,182 | 37.5 | 23.7 | 74.2 | 115.6 | 80.8 | 32.5 |
| Polyline 32,000 | 253,190 | 27.9 | 20.2 | 73.7 | 72.3 | 52.4 | 32.9 |
| ID 260,000 characters | 260,138 | 1.6 | 1.2 | 64.7 | 0.6 | 0.3 | 26.2 |
| Long lines 4,096 | 30,840 | 7.1 | 7.5 | 64.4 | 24.9 | 31.4 | 26.1 |
| Dashed trace 4,096 | 32,535 | 68.2 | 13.1 | 71.6 | 10.3 | 6.8 | 26.7 |
| Cubics 1,024 | 25,208 | 47.1 | 37.3 | 90.5 | 84.6 | 78.8 | 32.8 |
| Cubics 4,096 | 100,472 | 161.9 | 129.8 | 130.3 | 412.4 | 497.6 | 54.1 |
| Dashed long lines 256 | 2,063 | 98.8 | 25.7 | 81.4 | 73.7 | 34.3 | 42.9 |
| Dashed long lines 1,024 | 7,823 | 145.2 | 78.9 | 114.0 | 187.7 | 121.4 | 100.9 |
| Dashed long lines 4,096 | 30,863 | 676.0 | 294.5 | 250.5 | 847.5 | 550.5 | 324.2 |

All fixtures passed validation and produced visible pixels. For the longest
dashed case, hardware validation took 0.36 ms and document creation 0.65 ms.
The drawing call sequence through EndDraw alone took 617 ms, before readback.
The large ID cost 11.9 ms to validate and 11.2 ms to create, with little
recurring cost. Its length alone gives little reason to tighten the limit.

## What to evaluate next

- Measure an aggregate estimate of stroke expansion across the document.
  For a simple repeated 4-on, 4-off pattern, divide path length in the
  stroke's coordinate system by eight to estimate painted intervals.
  The 4,096 long segments span at least 4 million units horizontally in
  total, roughly half a million intervals. The dashed trace has the same
  segment count and pattern with much shorter travel.
- Include implicit repeated coordinates, polylines, inherited styles and
  transforms. Measure curve subdivision separately across zoom levels.
  Counting command letters misses the implicit straight lines in this suite.
- Calibrate against representative maps, technical drawings, charts and
  illustrations on multiple devices before enforcing any cutoff. Test arcs,
  fills and varied dash patterns too. These synthetic strokes do not bound
  worst-case work or measure false rejection rates. Prefer a warning with
  an explicit choice for borderline files over a blanket ban on dashes.
  A measured slow first frame can inform redraw policy but cannot prevent
  that initial stall.

## Reproduction

From a Visual Studio x64 developer PowerShell at the repository root, build
the x64 Release objects using ./scripts/ci.ps1, then run
./tests/svg_profile.ps1 (or add -Drivers warp for software only).
The optional benchmark writes out/x64/svg_profile.csv. It uses the actual
validator and Direct2D APIs without modifying the viewer. Each process has
a 15-second timeout and warms up with a 64-segment trace.

The target and SVG viewport are both 1000 by 1000. First draw is at 1x.
Zoom is the median of five centered redraws from 1.2x to 2x in 0.2x steps.
Submission ends at EndDraw. Completed draw times include copying and mapping
the target to synchronize GPU work. The visibility check occurs after timing.
These are offscreen costs without file I/O, UI events, swap-chain presentation
or vsync. Run-to-run variation and first-use driver costs can be substantial.
