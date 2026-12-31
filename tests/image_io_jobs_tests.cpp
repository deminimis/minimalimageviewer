#include "../src/viewer.h"
#include <filesystem>
#include <cstdio>
#include <cstdlib>

static void Check(bool ok, const char* message) {
    if (!ok) { std::fprintf(stderr, "%s\n", message); std::exit(1); }
}
static ImageIoResult Wait(ViewerApp& app, int kind) {
    auto state = app.GetContext().ioState;
    const auto deadline = GetTickCount64() + 15000;
    for (;;) {
        { std::lock_guard lock(state->mutex);
          if (state->results[kind]) {
              auto result = std::move(*state->results[kind]);
              state->results[kind].reset();
              app.GetContext().ioBusy[kind] = false;
              return result;
          } }
        Check(GetTickCount64() < deadline, "worker timed out");
        Sleep(1);
    }
}
int wmain() {
    Check(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)), "COM");
    wil::unique_couninitialize_call cleanup;
    ViewerApp app;
    auto& ctx = app.GetContext();
    ctx.hWnd = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0,
        HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);
    Check(ctx.hWnd != nullptr, "message window");
    Check(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&ctx.wicFactory))), "WIC");
    BYTE pixels[] = { 1,0,0,255, 2,0,0,255, 3,0,0,255, 4,0,0,255, 5,0,0,255, 6,0,0,255 };
    ComPtr<IWICBitmap> bitmap;
    Check(SUCCEEDED(ctx.wicFactory->CreateBitmapFromMemory(3, 2, GUID_WICPixelFormat32bppPBGRA,
        12, sizeof(pixels), pixels, &bitmap)), "fixture pixels");
    ctx.wicConverterOriginal = bitmap;
    ctx.originalWidth = 3; ctx.originalHeight = 2;
    ctx.loadingFilePath = L"Z:\\missing\\snapshot.png";
    ctx.imageProperties.bitDepth = L"24-bit";
    ctx.imageProperties.dpi = L"72 x 72 DPI";
    ctx.imageAttributes.dwFileAttributes = FILE_ATTRIBUTE_READONLY;
    ctx.imageAttributes.nFileSizeLow = 1234;
    ctx.metadataRequestedSequence = ctx.loadSequenceId;
    auto props = app.GetCurrentOsdProperties();
    Check(props.bitDepth == L"24-bit" && props.dpi == L"72 x 72 DPI" &&
        props.attributes == L"Read-only; " && props.fileSize.find(L"1234") != std::wstring::npos,
        "OSD must use cached metadata even when source file is unavailable");

    const auto folder = std::filesystem::temp_directory_path() / (L"miv-io-" + std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directory(folder);
    auto verify = [&](const wchar_t* name, UINT width, UINT height, const std::vector<BYTE>& expected) {
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> frame;
        Check(SUCCEEDED(ctx.wicFactory->CreateDecoderFromFilename((folder / name).c_str(), nullptr,
            GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)), "decode export");
        Check(SUCCEEDED(decoder->GetFrame(0, &frame)), "export frame");
        UINT w, h; frame->GetSize(&w, &h);
        Check(w == width && h == height, "export dimensions");
        ComPtr<IWICFormatConverter> converter;
        ctx.wicFactory->CreateFormatConverter(&converter);
        Check(SUCCEEDED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA,
            WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)), "export converter");
        std::vector<BYTE> actual(width * height * 4);
        Check(SUCCEEDED(converter->CopyPixels(nullptr, width * 4, static_cast<UINT>(actual.size()), actual.data())), "export pixels");
        if (!expected.empty()) for (size_t i = 0; i < expected.size(); ++i)
            Check(actual[i * 4] == expected[i], "snapshot/crop/transform pixels");
    };
    ctx.rotationAngle = 90; ctx.isFlippedHorizontal = true;
    auto snapshot = app.CaptureExportSnapshot();
    Check(app.StartExport(snapshot, (folder / L"snapshot.png").wstring(), GUID_ContainerFormatPng, true), "start export");
    // Navigation and transform changes cannot alter the submitted job.
    ctx.rotationAngle = 0; ctx.isFlippedHorizontal = false;
    ctx.wicConverterOriginal.Reset(); ++ctx.loadSequenceId;
    auto result = Wait(app, 2);
    Check(SUCCEEDED(result.hr), "snapshot export success");
    verify(L"snapshot.png", 2, 3, { 1,4,2,5,3,6 });
    { std::lock_guard lock(ctx.ioState->mutex); ctx.ioState->results[2] = result; }
    app.OnIoReady();
    Check(!ctx.isLoading && ctx.loadingFilePath == L"Z:\\missing\\snapshot.png", "stale export must not navigate");

    snapshot.rotation = 0; snapshot.flip = false; snapshot.sequence = ctx.loadSequenceId;
    Check(app.StartExport(snapshot, (folder / L"resize.png").wstring(), GUID_ContainerFormatPng, false, 6, 4), "resize start");
    Check(SUCCEEDED(Wait(app, 2).hr), "resize success");
    verify(L"resize.png", 6, 4, {});
    snapshot.crop = WICRect{1,0,2,2};
    Check(app.StartExport(snapshot, (folder / L"crop.png").wstring(), GUID_ContainerFormatPng, false), "crop start");
    Check(SUCCEEDED(Wait(app, 2).hr), "crop success");
    verify(L"crop.png", 2, 2, {2,3,5,6});

    // Invalid encoders leave existing output untouched.
    Check(app.StartExport(snapshot, (folder / L"crop.png").wstring(), GUID_NULL, false), "failed export start");
    Check(FAILED(Wait(app, 2).hr), "invalid encoder must fail");
    verify(L"crop.png", 2, 2, {2,3,5,6});
    for (const auto& entry : std::filesystem::directory_iterator(folder))
        Check(entry.path().extension() == L".png", "temporary output cleanup");


    // Full-resolution crops decode from retained bytes, even after the file is removed.
    const auto encodedPath = folder / L"crop.png";
    wil::unique_hfile encoded(CreateFileW(encodedPath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr));
    const DWORD size = GetFileSize(encoded.get(), nullptr);
    snapshot.bytes.reset(new BYTE[size]); snapshot.byteCount = size;
    DWORD read = 0;
    Check(ReadFile(encoded.get(), snapshot.bytes.get(), size, &read, nullptr) && read == size, "read snapshot bytes");
    encoded.reset();
    Check(DeleteFileW(encodedPath.c_str()), "delete original crop");
    ctx.rawFileData.ptr = snapshot.bytes;
    ctx.rawFileData.len = size;
    Check(SUCCEEDED(CreateOwnedMemoryStream(ctx.wicFactory.Get(), snapshot.bytes, size, &ctx.wicStream)), "source stream");
    ctx.isDownscaled = true;
    ComPtr<IWICBitmap> preview;
    Check(SUCCEEDED(ctx.wicFactory->CreateBitmapFromMemory(1, 1, GUID_WICPixelFormat32bppPBGRA,
        4, 4, pixels, &preview)), "preview");
    ctx.wicConverterOriginal = preview;
    ctx.originalWidth = ctx.originalHeight = 2;
    ctx.originalContainerFormat = GUID_ContainerFormatPng;
    ctx.imageFiles = { (folder / L"full.png").wstring() };
    ctx.currentImageIndex = 0;
    snapshot = app.CaptureExportSnapshot();
    Check(app.StartExport(snapshot, (folder / L"full.png").wstring(), GUID_ContainerFormatPng, false), "uncropped export");
    Check(SUCCEEDED(Wait(app, 2).hr), "full export success");
    verify(L"full.png", 2, 2, {2,3,5,6});
    ctx.rotationAngle = 90;
    app.SaveImage();
    const auto saveDeadline = GetTickCount64() + 15000;
    while (ctx.activeBackgroundThreads && GetTickCount64() < saveDeadline) Sleep(1);
    Check(!ctx.activeBackgroundThreads, "save timeout");
    verify(L"full.png", 2, 2, {5,2,6,3});
    ctx.rotationAngle = 0;
    ctx.isAnimated = true;
    ctx.currentAnimatedConverter = preview;
    ctx.loadingFilePath = ctx.imageFiles.front();
    Check(app.StartExport(app.CaptureExportSnapshot(), ctx.loadingFilePath, GUID_ContainerFormatPng, false),
        "animation export start");
    Check(Wait(app, 2).hr == E_ACCESSDENIED, "animation overwrite refused");
    ctx.isAnimated = false;
    ctx.currentAnimatedConverter.Reset();
    ctx.wicStream.Reset();
    ctx.rawFileData.clear();
    ctx.isDownscaled = false;
    snapshot.crop = WICRect{1,0,1,2};
    Check(app.StartExport(snapshot, (folder / L"full-crop.png").wstring(), GUID_ContainerFormatPng, false), "full crop start");
    snapshot.bytes.reset();
    Check(SUCCEEDED(Wait(app, 2).hr), "full crop success after source removal");
    verify(L"full-crop.png", 1, 2, {3,6});

    ctx.loadingFilePath = (folder / L"resize.png").wstring();
    ctx.lastWriteTime = {};
    ctx.isAutoRefresh = true;
    app.ProbeAutoRefresh();
    Check(Wait(app, 1).changed, "changed file refresh probe");
    wil::unique_hfile locked(CreateFileW(ctx.loadingFilePath.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr));
    Check(static_cast<bool>(locked), "lock refresh source");
    app.ProbeAutoRefresh();
    Check(!Wait(app, 1).changed, "refresh waits for locked file");
    locked.reset();

    // A blocked probe is bounded and never blocks the submitting thread.
    wil::unique_handle gate(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    Check(ctx.RunIoTask(1, [handle = gate.get()] { WaitForSingleObject(handle, 10000); return ImageIoResult{}; }), "blocked probe start");
    Check(!ctx.RunIoTask(1, [] { return ImageIoResult{}; }), "only one probe at a time");
    SetEvent(gate.get()); Wait(app, 1);

    // Old metadata/refresh completions cannot affect a new image.
    ctx.imageProperties.cameraModel = L"current";
    ctx.isAutoRefresh = true;
    { std::lock_guard lock(ctx.ioState->mutex);
      ImageIoResult old; old.sequence = ctx.loadSequenceId - 1; old.hr = S_OK;
      old.path = ctx.loadingFilePath; old.changed = true; old.writeTime.dwHighDateTime = MAXDWORD;
      old.properties.cameraModel = L"obsolete";
      ctx.ioState->results[0] = old; ctx.ioState->results[1] = old; }
    app.OnIoReady();
    Check(ctx.imageProperties.cameraModel == L"current" && !ctx.isLoading, "stale metadata/refresh ignored");

    ctx.loadingFilePath = L"Clipboard Image";
    Check(app.GetCurrentOsdProperties().filePath.empty(), "clipboard must not inherit prior file metadata");

    // A worker can outlive the window and app without dereferencing either.
    auto abandoned = std::make_unique<ViewerApp>();
    abandoned->GetContext().hWnd = ctx.hWnd;
    auto detachedState = abandoned->GetContext().ioState;
    wil::unique_handle finish(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    Check(abandoned->GetContext().RunIoTask(0, [handle = finish.get()] {
        WaitForSingleObject(handle, 10000);
        ImageIoResult result; result.hr = S_OK;
        return result;
    }), "detached worker start");
    { std::lock_guard lock(detachedState->mutex); detachedState->window = nullptr; }
    abandoned.reset();
    SetEvent(finish.get());
    const auto deadline = GetTickCount64() + 15000;
    while (detachedState.use_count() > 1 && GetTickCount64() < deadline) Sleep(1);
    Check(detachedState.use_count() == 1, "worker completed after app destruction");
    { std::lock_guard lock(detachedState->mutex);
      Check(!detachedState->results[0], "closed window receives no completion"); }
    { std::lock_guard lock(ctx.ioState->mutex); ctx.ioState->window = nullptr; }
    DestroyWindow(ctx.hWnd);
    std::filesystem::remove_all(folder);
    std::puts("Background metadata, refresh, and export checks passed");
}
