# Validation notes

These notes describe focused regression checks and local measurements for the
current source tree. They are developer documentation; feature instructions are
in the [README](../README.md), and the release overview is in the
[changelog](../CHANGELOG.md).

| Area | Instructions and recorded results |
| --- | --- |
| Startup residency, timer resolution, GIF timing, and profiling script | [Startup profile](startup_profile.md) |
| Folder scans, sort order, cancellation, and current-image retention | [Folder browsing](folder_browsing.md) |
| Background metadata, Auto Refresh, exports, and navigation during encoding | [Image I/O jobs](image_io_jobs.md) |
| Clipboard, SVG, GIF, resize, and export budgets | [Operation limits](operation_limits.md) |
| Worker submission failures, exceptions, cleanup, and recovery | [Background failures](background_failures.md) |
| Path validation, clipboard ownership, and recycling failures | [File actions](file_actions.md) |
| GPU setup, resize, draw/present failures, and device recreation | [GPU recovery](gpu_recovery.md) |
| HDR scanline decoding, pixel parity, and memory measurements | [HDR profile](hdr_profile.md) |
| Bundled decoder version, accepted formats, and decoder regressions | [stb decoder review](stb_decoder_review.md) |

Follow each note's build and link instructions from the repository root using a
Visual Studio native tools prompt for the matching architecture. Some tests
include implementation files for fault injection and must exclude those same
application objects when linking. There is no single command here that runs all
suites. Test executables and fixtures require no additional runtime dependency
in the shipped viewer.

Recorded results belong to the changes and build variants described in each
note; they are not a fresh test run of every subsequent working-tree change.
The very large JPEG measurements use repeated launches with warm file caches
and UI/paint probes, rather than controlled cold-start or display-scanout timing.
They should not be treated as general speed guarantees. In particular, the
final GPU recovery batch recorded roughly one-second zoom/paint stalls in both
builds, so that batch does not confirm smooth interactive zoom.

Store packaging, a physical GPU reset, and real deletion on non-recycling
volumes were not verified in the corresponding recorded checks. Consult the
individual notes for other coverage limits and fixture requirements. This
documentation update does not rerun those application or performance checks.
