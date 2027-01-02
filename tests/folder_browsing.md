# Folder browsing regression checks

From an x64 Visual Studio native tools command prompt at the repository root:

```bat
msbuild src\MinimalImageViewer.vcxproj /p:Configuration=Release /p:Platform=x64 /p:OutDir=..\out\folder-after\ /p:IntDir=..\out\folder-after-obj\ /v:minimal /nologo
cl /nologo /std:c++20 /EHsc /O2 /MT /utf-8 /I packages\Microsoft.Windows.ImplementationLibrary.1.0.260126.7\include /c tests\folder_browsing_tests.cpp /Fo:out\folder-test.obj
link /nologo /LTCG /OPT:REF /OPT:ICF /SUBSYSTEM:CONSOLE /OUT:out\folder-tests.exe out\folder-test.obj out\folder-after-obj\*.obj comctl32.lib
out\folder-tests.exe
```

The test exercises the application's actual scanner and sort command handler.
It checks natural name, modification date, and size sorting in both directions;
file filtering; cancellation; missing directories; 60 successive sort commands;
obsolete and duplicate completion messages; current-image tracking; preservation
of the image load sequence, rotation, and flip; and pending-sort retention when
navigation invalidates a scan. Fixtures are small files in a temporary directory.

## Local validation, 2026-12-30

Release x64 built successfully and the regression checks passed. UI checks also
confirmed that all six sort commands retained the current image and view,
next-image navigation followed natural name order after sorting, and 60 sort
changes during large JPEG loading retained the requested image.

The maintainer's
`21_Gigapixel_Total_Renovation_of_Girl_with_a_Pearl_Earring-Digital_Profoundism-Demo.jpg`
was opened in three alternating before/after pairs, using separate viewer
processes. Each run probed UI responses while loading, performed 24 zoom-and-paint
steps, then probed UI responses for another second.

| Measurement | Before | After |
| --- | ---: | ---: |
| Median time to displayed image | 1.990 s | 2.005 s |
| Maximum UI response while opening | 104.8 ms | 92.8 ms |
| Maximum zoom-and-paint step | 41.9 ms | 34.5 ms |
| Maximum UI response after zooming | 19.3 ms | 27.3 ms |

The viewer stayed responsive in all six runs. The small opening-time difference
is within observed run-to-run variation; these measurements do not establish a
general speed improvement. Image decoding, preview scaling, and Deep Zoom logic
were preserved. Adjacent-image preloading remains disabled, and the README now
describes on-demand decoding instead.
