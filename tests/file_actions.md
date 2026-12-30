# File action regression checks

The viewer supports image paths shorter than `MAX_PATH` (260 UTF-16 code units,
excluding the terminator). The loader rejects empty paths, embedded nulls, and
longer paths before changing image or load state. File drops and clipboard file
pastes use this same validation.

Deletion explicitly requests recycling and an Explorer undo record. A per-item
progress sink refuses permanent deletion. The viewer removes an image from its
file list only after a successful per-item result with a recycled Shell item and
a successful cancellation-status query. Failures leave the image in the viewer
and show an error. Clipboard copy frees its allocation when ownership transfer
fails and leaves successful transfers owned by Windows.

`file_actions_tests.cpp` exercises the actual loader and UI action methods with
test-local Shell and clipboard fault injection. It covers invalid loader input,
long file drops and pastes, preservation of active load state, clipboard payload
round trips and both ownership outcomes, unavailable recycling, operation and
per-item failures, failed cancellation queries, cancellation, missing recycled
items, and a nonzero Shell success code. The deletion tests use a temporary file
and mock Shell operations; they do not delete or recycle real files. A real
non-recycling volume and a full Recycle Bin have not been exercised.

From a Visual Studio native tools PowerShell for the desired architecture:

```powershell
$platform = 'x64' # Use Win32 in an x86 native tools environment.
msbuild src/MinimalImageViewer.vcxproj /p:Configuration=Release /p:Platform=$platform "/p:IntDir=..\out\file-actions-$platform-obj\" /m:1 /nr:false /v:minimal /nologo
cl /nologo /std:c++20 /EHsc /O2 /MT /utf-8 /I packages/Microsoft.Windows.ImplementationLibrary.1.0.260126.7/include /c tests/file_actions_tests.cpp /Fo:out/file-actions-tests.obj
$objectDir = "out/file-actions-$platform-obj"
$objects = Get-ChildItem $objectDir -Filter *.obj | Where-Object { $_.BaseName -notin 'ui_actions','image_io' }
link /nologo /LTCG /OPT:REF /OPT:ICF /SUBSYSTEM:CONSOLE /OUT:out/file-actions-tests.exe out/file-actions-tests.obj $objects.FullName comctl32.lib
./out/file-actions-tests.exe
```
