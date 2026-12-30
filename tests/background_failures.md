# Background job failure handling

The shared worker launcher now catches allocation and other C++ exceptions and
calls a job-specific failure handler. Rejected submissions and task allocation
failures take the same failure path. Shutdown cancellation also invokes cleanup.
Worker captures are destroyed before the active-task count is decremented.

Image failures release pending/completed load state, clear the loading UI, and
report a resource error. A failed completion notification is retained for the
existing loading timer to consume. Directory failures release the pending scan
flag and report an error without replacing the current file list. Save failures
report an error, remove their temporary output and pending-save entry, and keep
the destination intact. Export temporary output also has scope-based cleanup.
The existing checked WIC stream creation path is covered by a failing factory.

`background_failures_tests.cpp` injects faults only in its own translation unit;
the production application has no test switches or new dependencies. It covers:

- Task allocation and thread-pool submission failures.
- Allocation and other exceptions in callbacks, including destruction of captures
  before the active-task count reaches zero.
- Full-file allocation failure, file-handle release, UI completion, and loading a
  subsequent image successfully.
- Rejected image/folder submissions and failed image completion notifications,
  including recovery through the actual loading timer handler.
- Rejected saves, encoder failure, cancellation during shutdown, destination
  preservation, temporary output removal, and a subsequent successful save.
- WIC stream creation returning `E_OUTOFMEMORY` with a null stream.

The test includes `image_io.cpp` and `image_edit.cpp` for local fault injection.
Compile it with C++20, `/EHsc /O2 /MT /utf-8` and the project's existing WIL include
path. Link the resulting object to the matching application objects **except**
`image_io.obj` and `image_edit.obj`, with `/SUBSYSTEM:CONSOLE /LTCG` and
`comctl32.lib`. Both x64 and Win32 release builds and fault tests passed.
The existing image I/O, folder browsing, and operation-limit suites passed on x64.

## Specified 21-gigapixel JPEG

The maintainer authorized these shared-worker changes with before/after testing.
The preview sizing, decoding limits, Deep Zoom selection, and zoom sizing rules
were preserved. The additional exception boundary includes the detached detail
worker used during zooming.

Tested the supplied
`21_Gigapixel_Total_Renovation_of_Girl_with_a_Pearl_Earring-Digital_Profoundism-Demo.jpg`
using `startup_profile.py`, three independent processes per x64 release build,
with loading-response probes and 24 zoom/paint steps per run. These are local
warm-cache observations, not controlled cold-start benchmarks.

| Measurement | Before | After |
| --- | ---: | ---: |
| Median first display | 2,233 ms | 2,124 ms |
| Worst loading UI probe | 2.20 ms | 2.93 ms |
| Median run's maximum zoom/paint response | 34.50 ms | 33.79 ms |
| Worst zoom/paint response | 42.68 ms | 34.41 ms |

The viewer stayed responsive while opening and zooming in all six runs, with no
observed loading or zoom regression. Raw measurements and disposable builds are
under `out/job-failures-{before,after}*`. Store packaging was not exercised.
