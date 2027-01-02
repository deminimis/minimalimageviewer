#include "../src/viewer.h"
#include <filesystem>
#include <cstdio>
#include <cstdlib>

static void Check(bool ok, const char* message) {
    if (!ok) { std::fprintf(stderr, "%s\n", message); std::exit(1); }
}

int wmain() {
    namespace fs = std::filesystem;
    ViewerApp app;
    auto& ctx = app.GetContext();
    const auto folder = fs::temp_directory_path() /
        (L"miv-folder-test-" + std::to_wstring(GetCurrentProcessId()));
    Check(fs::create_directory(folder), "create unique fixture directory");
    const wchar_t* names[] = { L"image2.PNG", L"image10.jpg", L"image1.png" };
    const DWORD sizes[] = { 30, 10, 20 };
    for (int i = 0; i < 3; ++i) {
        wil::unique_hfile file(CreateFileW((folder / names[i]).c_str(), GENERIC_WRITE,
            0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
        Check(static_cast<bool>(file), "create fixture");
        BYTE bytes[30]{};
        DWORD written = 0;
        Check(WriteFile(file.get(), bytes, sizes[i], &written, nullptr), "write fixture");
        ULARGE_INTEGER ticks{};
        ticks.QuadPart = 132000000000000000ULL + i * 10000000ULL;
        FILETIME time{ ticks.LowPart, ticks.HighPart };
        ticks.QuadPart = 131000000000000000ULL + ((i + 2) % 3) * 10000000ULL;
        FILETIME created{ ticks.LowPart, ticks.HighPart };
        Check(SetFileTime(file.get(), &created, nullptr, &time), "set fixture dates");
    }
    fs::create_directory(folder / L"directory.bmp");
    { std::FILE* file = nullptr; _wfopen_s(&file, (folder / L"ignored.txt").c_str(), L"wb");
      Check(file != nullptr, "create ignored fixture"); std::fclose(file); }

    auto expect = [&](const auto& files, std::initializer_list<int> order) {
        Check(files.size() == order.size(), "file filtering/count");
        size_t index = 0;
        for (int i : order) Check(fs::path(files[index++]).filename() == names[i], "sort order");
    };
    expect(app.ScanDirectory(folder.wstring(), 0, SortCriteria::ByName, true), { 2, 0, 1 });
    expect(app.ScanDirectory(folder.wstring(), 0, SortCriteria::ByName, false), { 1, 0, 2 });
    expect(app.ScanDirectory(folder.wstring(), 0, SortCriteria::ByFileSize, true), { 1, 2, 0 });
    expect(app.ScanDirectory(folder.wstring(), 0, SortCriteria::ByFileSize, false), { 0, 2, 1 });
    expect(app.ScanDirectory(folder.wstring(), 0, SortCriteria::ByDateModified, true), { 0, 1, 2 });
    expect(app.ScanDirectory(folder.wstring(), 0, SortCriteria::ByDateModified, false), { 2, 1, 0 });
    expect(app.ScanDirectory(folder.wstring(), 0, SortCriteria::ByDateCreated, true), { 1, 2, 0 });
    expect(app.ScanDirectory(folder.wstring(), 0, SortCriteria::ByDateCreated, false), { 0, 2, 1 });
    expect(app.ScanDirectory(folder.wstring(), 0, SortCriteria::ByExtension, true), { 1, 2, 0 });
    expect(app.ScanDirectory(folder.wstring(), 0, SortCriteria::ByExtension, false), { 0, 2, 1 });
    auto shuffled = app.ScanDirectory(folder.wstring(), 0, SortCriteria::Random, true);
    std::ranges::sort(shuffled);
    expect(shuffled, { 2, 1, 0 });
    Check(app.ScanDirectory(folder.wstring(), -1, SortCriteria::ByName, true).empty(), "cancelled scan");
    Check(app.ScanDirectory((folder / L"missing").wstring(), 0, SortCriteria::ByName, true).empty(), "missing directory");

    ctx.hWnd = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0,
        HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);
    Check(ctx.hWnd != nullptr, "message window");
    ctx.currentDirectory = folder.wstring();
    ctx.loadingFilePath = (folder / names[0]).wstring();
    ctx.imageFiles = { ctx.loadingFilePath };
    ctx.currentImageIndex = 0;
    ctx.rotationAngle = 90;
    ctx.isFlippedHorizontal = true;
    const int loadSequence = ctx.loadSequenceId;
    std::unique_lock holdWorker(ctx.wicMutex);
    app.WndProc(ctx.hWnd, WM_COMMAND, IDM_SORT_BY_RANDOM, 0);
    Check(ctx.currentSortCriteria == SortCriteria::Random, "random command");
    app.WndProc(ctx.hWnd, WM_COMMAND, IDM_SORT_BY_EXTENSION_DESC, 0);
    Check(ctx.currentSortCriteria == SortCriteria::ByExtension && !ctx.isSortAscending, "extension command");
    app.WndProc(ctx.hWnd, WM_COMMAND, IDM_SORT_BY_CREATED_ASC, 0);
    Check(ctx.currentSortCriteria == SortCriteria::ByDateCreated && ctx.isSortAscending, "creation command");
    for (int i = 0; i < 60; ++i) {
        app.WndProc(ctx.hWnd, WM_COMMAND, IDM_SORT_BY_NAME_ASC + i % 6, 0);
    }
    Check(ctx.activeBackgroundThreads == 1, "rapid sorts share one worker");
    holdWorker.unlock();
    const int scanId = ctx.directoryScanId;
    const auto deadline = GetTickCount64() + 10000;
    while (ctx.activeBackgroundThreads && GetTickCount64() < deadline) Sleep(1);
    Check(ctx.activeBackgroundThreads == 0, "scan worker timeout");
    app.OnDirReady(scanId - 1);
    Check(ctx.imageFiles.size() == 1, "obsolete result ignored");
    app.OnDirReady(scanId);
    expect(ctx.imageFiles, { 0, 2, 1 });
    Check(ctx.currentImageIndex == 0, "current image tracked after sort");
    Check(!ctx.directoryScanPending, "scan completion");
    app.OnDirReady(scanId);
    expect(ctx.imageFiles, { 0, 2, 1 });
    Check(ctx.loadSequenceId == loadSequence && !ctx.isLoading &&
        ctx.rotationAngle == 90 && ctx.isFlippedHorizontal, "sort preserves image state");

    ctx.currentSortCriteria = SortCriteria::Random;
    ctx.currentImageIndex = 2;
    app.WndProc(ctx.hWnd, WM_COMMAND, IDM_SLIDESHOW, 0);
    Check(ctx.currentImageIndex == 0, "random slideshow starts at current image");
    expect(ctx.imageFiles, { 1, 2, 0 });
    app.WndProc(ctx.hWnd, WM_COMMAND, IDM_SLIDESHOW, 0);
    ctx.currentSortCriteria = SortCriteria::ByName;
    std::swap(ctx.imageFiles.front(), ctx.imageFiles.back());
    ctx.wrapAroundNavigation = false;
    ctx.currentImageIndex = 2;
    app.WndProc(ctx.hWnd, WM_COMMAND, IDM_SLIDESHOW, 0);
    Check(ctx.isSlideshowActive, "start slideshow");
    app.WndProc(ctx.hWnd, WM_COMMAND, IDM_PLAY_PAUSE, 0);
    app.WndProc(ctx.hWnd, WM_TIMER, SLIDESHOW_TIMER_ID, 0);
    Check(ctx.slideshowPaused && ctx.isSlideshowActive, "paused slideshow ignores queued tick");
    app.WndProc(ctx.hWnd, WM_COMMAND, IDM_PLAY_PAUSE, 0);
    Check(!ctx.slideshowPaused, "resume slideshow");
    EnableWindow(ctx.hWnd, FALSE);
    app.WndProc(ctx.hWnd, WM_TIMER, SLIDESHOW_TIMER_ID, 0);
    Check(ctx.isSlideshowActive, "modal dialog blocks slideshow ticks");
    EnableWindow(ctx.hWnd, TRUE);
    app.WndProc(ctx.hWnd, WM_TIMER, SLIDESHOW_TIMER_ID, 0);
    Check(!ctx.isSlideshowActive && ctx.currentImageIndex == 2 &&
        ctx.loadSequenceId == loadSequence, "stop at last image without wrapping");

    app.StartDirectoryScan();
    app.InvalidateImageLoad();
    while (ctx.activeBackgroundThreads) Sleep(1);
    app.OnDirReady(ctx.directoryScanId - 1);
    expect(ctx.imageFiles, { 0, 2, 1 });
    Check(ctx.directoryScanPending, "navigation keeps interrupted sort pending");
    ctx.directoryScanPending = false;
    ctx.imageLoadWorkerActive = true; // Leave requests queued.
    ctx.pendingNavigationIndex = 1;
    app.OnImageReady(AppContext::ImageLoadStatus::Failed, ctx.loadSequenceId);
    Check(ctx.currentImageIndex == -1, "failed slide is not the displayed image");
    app.WndProc(ctx.hWnd, WM_COMMAND, IDM_NEXT_IMG, 0);
    Check(ctx.isLoading && ctx.pendingNavigationIndex == 2, "advance past failed slide");
    app.OnImageReady(AppContext::ImageLoadStatus::Failed, ctx.loadSequenceId);
    app.WndProc(ctx.hWnd, WM_COMMAND, IDM_FIRST_IMG, 0);
    Check(ctx.isLoading && ctx.pendingNavigationIndex == 0, "jump after failed slide");
    DestroyWindow(ctx.hWnd);
    fs::remove_all(folder);
    std::puts("Folder browsing checks passed");
}
