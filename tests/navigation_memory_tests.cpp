// Exercise the real load queue and completion handlers, optionally including Direct2D uploads.
#include "../src/viewer.h"
#include <psapi.h>
#include <filesystem>
#include <fstream>
#include <cstdio>
#include <cstdlib>

namespace fs = std::filesystem;
static int cycle;
static void Check(bool ok, const char* reason) {
    if (!ok) {
        std::fprintf(stderr, "Navigation cycle %d: %s (Win32 %lu)\n", cycle, reason, GetLastError());
        std::exit(1);
    }
}

static constexpr const wchar_t* files[] = { L"1.ppm", L"2.bmp", L"3.gif", L"10.qoi" };
static constexpr int count = ARRAYSIZE(files);

static void Fixtures(const fs::path& folder) {
    auto write = [&](int index, const std::vector<BYTE>& bytes) {
        std::ofstream out(folder / files[index], std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        out.close();
        Check(out.good(), "write fixture");
    };
    std::vector<BYTE> ppm = {'P','6','\n','5','1','2',' ','2','5','6','\n','2','5','5','\n'};
    ppm.resize(ppm.size() + 512 * 256 * 3, 91);
    write(0, ppm);

    // Wide enough to retain the compressed input for detail decoding.
    BITMAPINFOHEADER info{};
    info.biSize = sizeof(info);
    info.biWidth = 4096;
    info.biHeight = 32;
    info.biPlanes = 1;
    info.biBitCount = 24;
    info.biSizeImage = info.biWidth * info.biHeight * 3;
    BITMAPFILEHEADER header{};
    header.bfType = 0x4d42;
    header.bfOffBits = sizeof(header) + sizeof(info);
    header.bfSize = header.bfOffBits + info.biSizeImage;
    std::vector<BYTE> bmp(header.bfSize, 44);
    memcpy(bmp.data(), &header, sizeof(header));
    memcpy(bmp.data() + sizeof(header), &info, sizeof(info));
    write(1, bmp);

    std::vector<BYTE> gif = {'G','I','F','8','9','a',0,2,0,1,0x80,0,0,0,0,0,255,255,255};
    const BYTE frame[] = {0x21,0xf9,4,0,10,0,0,0,0x2c,0,0,0,0,1,0,1,0,0,2,2,0x44,1,0};
    for (int i = 0; i < 2; ++i) gif.insert(gif.end(), std::begin(frame), std::end(frame));
    gif.push_back(0x3b);
    write(2, gif);
    write(3, {'q','o','i','f',0,0,0,1,0,0,0,1,4,0,0xff,255,0,0,128,0,0,0,0,0,0,0,1});
}

struct Usage {
    SIZE_T commit;
    DWORD handles;
    DWORD gdi;
    DWORD user;
};

static Usage Sample() {
    HANDLE process = GetCurrentProcess();
    PROCESS_MEMORY_COUNTERS_EX mem{};
    DWORD handles = 0;
    Check(GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&mem), sizeof(mem)) &&
        GetProcessHandleCount(process, &handles), "sample process resources");
    return {mem.PrivateUsage, handles, GetGuiResources(process, GR_GDIOBJECTS), GetGuiResources(process, GR_USEROBJECTS)};
}

int wmain(int argc, wchar_t** argv) {
    const bool render = argc == 3 && wcscmp(argv[2], L"--render") == 0;
    Check(argc <= 2 || render, "usage: navigation_memory_tests [rounds [--render]]");
    const int rounds = argc >= 2 ? _wtoi(argv[1]) : 100;
    Check(rounds >= 20 && rounds <= 100000, "expected 20 to 100000 rounds");
    Check(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)), "COM");
    wil::unique_couninitialize_call cleanup;
    ViewerApp app;
    auto& ctx = app.GetContext();
    Check(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&ctx.wicFactory))), "WIC");
    ctx.hWnd = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 800, 600,
        render ? nullptr : HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);
    Check(ctx.hWnd != nullptr, "test window");
    if (render) {
        ctx.enableFadeAnimation = false;
        Check(SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,
            IID_PPV_ARGS(&ctx.d2dFactory))), "Direct2D");
        Check(SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(ctx.writeFactory.GetAddressOf()))), "DirectWrite");
    }
    const auto folder = fs::temp_directory_path() / (L"miv-navigation-" + std::to_wstring(GetCurrentProcessId()));
    Check(fs::create_directory(folder), "create private test directory");
    Fixtures(folder);
    int completed = 0;
    auto settle = [&](int expected) {
        const auto deadline = GetTickCount64() + 15000;
        MSG msg{};
        for (;;) {
            Check(GetTickCount64() < deadline, "load or directory scan timed out");
            if (PeekMessageW(&msg, ctx.hWnd, WM_APP, WM_APP + 100, PM_REMOVE)) {
                if (msg.message == WM_APP_IMAGE_READY)
                    Check(msg.wParam == static_cast<WPARAM>(AppContext::ImageLoadStatus::Ready), "decode failed");
                if (msg.message == WM_APP_DIR_READY) Check(!msg.wParam, "scan failed");
                app.WndProc(ctx.hWnd, msg.message, msg.wParam, msg.lParam);
            } else if (ctx.isLoading || ctx.directoryScanPending) {
                MsgWaitForMultipleObjectsEx(0, nullptr, 100, QS_POSTMESSAGE, MWMO_INPUTAVAILABLE);
            } else if (ctx.activeBackgroundThreads) {
                SwitchToThread();
            } else break;
        }
        Check(!ctx.imageLoadWorkerActive && !ctx.pendingImageLoad && !ctx.completedImageLoad &&
            !ctx.directoryWorkerActive && !ctx.pendingDirectoryScan, "queue not drained");
        Check(ctx.imageFiles.size() == count && ctx.currentImageIndex == expected &&
            ctx.ImagePath(expected) == ctx.loadingFilePath && ctx.loadingFilePath == (folder / files[expected]).wstring(),
            "wrong image or stale index");
        Check(ctx.isAnimated == (expected == 2) && !!ctx.animationDecoder == ctx.isAnimated &&
            !!ctx.animationCanvas == ctx.isAnimated && ctx.animationFrameMetadata.empty() == !ctx.isAnimated,
            "animation state leaked across navigation");
        Check(ctx.isDownscaled == (expected == 1) && ctx.rawFileData.empty() == (expected == 0 || expected == 3),
            "incorrect preview or retained file data");
        BYTE pixel[4]{};
        const WICRect first{0, 0, 1, 1};
        constexpr BYTE blue[] = {91, 44, 0, 0};
        Check(ctx.wicConverter && SUCCEEDED(ctx.wicConverter->CopyPixels(&first, 4, 4, pixel)) &&
            pixel[0] == blue[expected] && pixel[3] == (expected == 3 ? 128 : 255), "incorrect pixels");
        if (render) {
            Check(!ctx.d2dBitmap && !ctx.animationD2DBitmap, "previous GPU bitmap retained");
            app.Render();
            Check(ctx.renderTarget && !!ctx.d2dBitmap == !ctx.isAnimated &&
                !!ctx.animationD2DBitmap == ctx.isAnimated, "wrong GPU bitmap after render");
        }
        ++completed;
    };
    auto command = [&](WORD id) { app.WndProc(ctx.hWnd, WM_COMMAND, id, 0); };
    app.LoadImageFromFile((folder / files[0]).wstring());
    settle(0);
    const auto ini = folder / L"zoom.ini";
    WINDOWPLACEMENT placement{};
    bool fullscreen{}, onTop{};
    std::ofstream(ini) << "[Settings]\nDefaultZoomMode=FitNoUpscale\nFullscreenZoomMode=Fit\n";
    app.ReadSettings(ini.wstring(), placement, fullscreen, onTop);
    app.ApplyZoomForNewImage(false);
    Check(ctx.zoomMode == ZoomMode::Adaptive && ctx.zoomFactor == 1, "windowed fit without enlargement");
    ctx.isFullScreen = true;
    app.ApplyZoomForNewImage(false);
    Check(ctx.zoomMode == ZoomMode::Fit && ctx.zoomFactor > 1, "fullscreen fit");
    ctx.preserveZoomBetweenImages = true;
    ctx.isFullScreen = false;
    app.UpdateZoomOnResize(true);
    Check(ctx.zoomMode == ZoomMode::Adaptive && ctx.zoomFactor == 1, "restore windowed default");
    ctx.preserveZoomOnResize = true;
    ctx.isFullScreen = true;
    app.UpdateZoomOnResize(true);
    Check(ctx.zoomMode == ZoomMode::Adaptive && ctx.zoomFactor == 1, "preserve zoom on toggle");
    ctx.isFullScreen = false;
    std::ofstream(ini) << "[Settings]\nDefaultZoomMode=0\nFullscreenZoomMode=invalid\n";
    app.ReadSettings(ini.wstring(), placement, fullscreen, onTop);
    Check(!ctx.fullscreenZoomMode && ctx.defaultZoomMode == ZoomMode::Fit, "invalid fullscreen fallback");
    Check(fs::remove(ini), "remove test settings");
    ctx.wrapAroundNavigation = false;
    const int firstSequence = ctx.loadSequenceId;
    command(IDM_PREV_IMG);
    Check(ctx.loadSequenceId == firstSequence, "wrapped despite disabled wrapping");
    ctx.wrapAroundNavigation = true;

    command(IDM_LAST_IMG);
    settle(count - 1);
    command(IDM_FIRST_IMG);
    settle(0);
    command(IDM_NEXT_10_IMG);
    settle(count - 1);
    command(IDM_PREV_10_IMG);
    settle(0);

    // Repeat page jumps before dispatching any completions.
    const auto filesBeforeJump = ctx.imageFiles;
    ctx.imageFiles.resize(24, filesBeforeJump[1]);
    command(IDM_NEXT_10_IMG);
    Check(ctx.pendingNavigationIndex == 10, "Page Down distance");
    command(IDM_NEXT_10_IMG);
    Check(ctx.pendingNavigationIndex == 20, "repeated Page Down");
    command(IDM_PREV_10_IMG);
    Check(ctx.pendingNavigationIndex == 10, "Page Up distance");
    command(IDM_FIRST_IMG);
    ctx.imageFiles = filesBeforeJump;
    settle(0);

    // Force a superseded completion to coexist with the next request.
    command(IDM_NEXT_IMG);
    MSG stale{};
    const auto deadline = GetTickCount64() + 15000;
    while (!PeekMessageW(&stale, ctx.hWnd, WM_APP_IMAGE_READY, WM_APP_IMAGE_READY, PM_REMOVE)) {
        Check(GetTickCount64() < deadline, "missing first completion");
        MsgWaitForMultipleObjectsEx(0, nullptr, 100, QS_POSTMESSAGE, MWMO_INPUTAVAILABLE);
    }
    command(IDM_PREV_IMG);
    app.WndProc(ctx.hWnd, stale.message, stale.wParam, stale.lParam);
    Check(ctx.isLoading && ctx.pendingNavigationIndex == 0, "stale completion ended current load");
    settle(0);

    // Keep (75%, 25%) centered from 512x256 to 4096x32 and back.
    ctx.preserveZoomBetweenImages = true;
    ctx.preservePanBetweenImages = true;
    ctx.zoomMode = ZoomMode::Manual;
    ctx.zoomFactor = 2.0f;
    ctx.offsetX = -256;
    ctx.offsetY = 128;
    command(IDM_NEXT_IMG);
    settle(1);
    Check(ctx.offsetX == -2048 && ctx.offsetY == 16, "relative center changed");
    command(IDM_PREV_IMG);
    settle(0);
    Check(ctx.offsetX == -256 && ctx.offsetY == 128, "pan round trip failed");
    ctx.preservePanBetweenImages = false;
    command(IDM_NEXT_IMG);
    settle(1);
    Check(ctx.offsetX == 0 && ctx.offsetY == 0 && ctx.zoomFactor == 2, "zoom-only navigation");
    ctx.preserveZoomBetweenImages = false;
    command(IDM_PREV_IMG);
    settle(0);

    Usage baseline{}, peak{};
    constexpr int warmup = 12;
    for (cycle = 1; cycle <= warmup + rounds; ++cycle) {
        for (int direction : {1, -1}) {
            for (int step = 1; step <= count; ++step) {
                std::weak_ptr<BYTE[]> old = ctx.rawFileData.ptr;
                command(direction > 0 ? IDM_NEXT_IMG : IDM_PREV_IMG);
                settle((count + direction * step) % count);
                Check(old.expired(), "previous file buffer retained");
            }
        }
        // No dispatch between commands. The last target must win even across wraparound.
        for (int i = 0; i < 13; ++i) command(IDM_NEXT_IMG);
        command(IDM_SORT_BY_NAME_ASC);
        settle(1);
        for (int i = 0; i < 9; ++i) command(IDM_PREV_IMG);
        settle(0);
        if (cycle < warmup) continue;
        const Usage now = Sample();
        if (cycle == warmup) baseline = now;
        peak.commit = std::max(peak.commit, now.commit);
        peak.handles = std::max(peak.handles, now.handles);
        peak.gdi = std::max(peak.gdi, now.gdi);
        peak.user = std::max(peak.user, now.user);
        if (cycle == warmup || cycle == warmup + rounds || (cycle - warmup) % 100 == 0) {
            std::printf("%d loads: %.2f MiB private, %lu handles, %lu GDI, %lu USER\n",
                completed, now.commit / 1048576.0, now.handles, now.gdi, now.user);
            std::fflush(stdout);
        }
        Check(now.commit <= baseline.commit + 32 * 1048576, "private memory grew over 32 MiB");
        Check(now.handles <= baseline.handles + 24 && now.gdi <= baseline.gdi + 4 &&
            now.user <= baseline.user + 4, "handle growth exceeded allowance");
    }
    // Cancel on shutdown while a request is guaranteed to be queued.
    {
        std::lock_guard guard(ctx.wicMutex);
        command(IDM_NEXT_IMG);
        Check(ctx.pendingImageLoad.has_value(), "missing queued load");
        app.CleanupLoadingThread();
    }
    ctx.DrainBackgroundTasks();
    Check(!ctx.pendingImageLoad && !ctx.completedImageLoad && !ctx.imageLoadWorkerActive,
        "shutdown retained a request or worker");
    app.ResetFileImage();
    if (render) app.DiscardDeviceResources();
    DestroyWindow(ctx.hWnd);
    for (auto name : files) Check(fs::remove(folder / name), "file still locked");
    Check(fs::remove(folder), "unexpected files left behind");
    std::printf("Navigation passed. Sampled peaks %.2f MiB, %lu handles, %lu GDI, %lu USER\n",
        peak.commit / 1048576.0, peak.handles, peak.gdi, peak.user);
}
