// Fault injection stays in this test translation unit; the release build uses Win32 directly.
#define NOMINMAX
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <cwchar>
static BOOL WINAPI Submit(PTP_SIMPLE_CALLBACK, PVOID, PTP_CALLBACK_ENVIRON);
static BOOL WINAPI Notify(HWND, UINT, WPARAM, LPARAM);
static int WINAPI Report(HWND, LPCWSTR, LPCWSTR, UINT);
#define PostMessageW Notify
#define MessageBoxW Report
#define TrySubmitThreadpoolCallback Submit
static BOOL WINAPI LoadRead(HANDLE, LPVOID, DWORD, LPDWORD, LPOVERLAPPED);
#define ReadFile LoadRead
#include <shlwapi.h>
static int CompareNames(PCWSTR, PCWSTR);
#define StrCmpLogicalW CompareNames
static int syntheticFiles = 0;
static BOOL WINAPI NextEntry(HANDLE search, WIN32_FIND_DATAW* data) {
    if (!syntheticFiles) return FindNextFileW(search, data);
    if (syntheticFiles < 0) return FALSE;
    data->dwFileAttributes = FILE_ATTRIBUTE_NORMAL;
    swprintf_s(data->cFileName, L"photo%d.bmp", syntheticFiles);
    if (!--syntheticFiles) syntheticFiles = -1;
    return TRUE;
}
#define FindNextFileW NextEntry
#include "../src/image_io.cpp"
#undef FindNextFileW
#undef StrCmpLogicalW
#undef ReadFile
static AppContext* cancelSort = nullptr;
static int comparisons = 0;
static int CompareNames(PCWSTR left, PCWSTR right) {
    if (wcspbrk(left, L"\\/") || wcspbrk(right, L"\\/")) std::abort();
    if (cancelSort && ++comparisons == 1) ++cancelSort->directoryScanId;
    return StrCmpLogicalW(left, right);
}
static ViewerApp* navigateDuringRead = nullptr;
static std::wstring nextPath;
static DWORD readCalls = 0, firstRead = 0;
static BOOL WINAPI LoadRead(HANDLE file, LPVOID data, DWORD size, LPDWORD count, LPOVERLAPPED overlap) {
    const BOOL ok = ReadFile(file, data, size, count, overlap);
    ++readCalls;
    if (auto app = std::exchange(navigateDuringRead, nullptr)) {
        firstRead = *count;
        app->LoadImageFromFile(nextPath);
    }
    return ok;
}
static std::wstring pngDestination;
static BOOL ChoosePng(OPENFILENAMEW* dialog) {
    return wcscpy_s(dialog->lpstrFile, dialog->nMaxFile, pngDestination.c_str()) == 0;
}
static ViewerApp* saveDuringWrite = nullptr;
static BOOL WINAPI SaveWrite(HANDLE file, LPCVOID data, DWORD size, LPDWORD count, LPOVERLAPPED overlap) {
    if (auto app = std::exchange(saveDuringWrite, nullptr)) app->SaveImage();
    return WriteFile(file, data, size, count, overlap);
}
#define WriteFile SaveWrite
#define GetSaveFileNameW ChoosePng
#include "../src/image_edit.cpp"
#undef WriteFile
#undef GetSaveFileNameW
#undef TrySubmitThreadpoolCallback
#undef PostMessageW
#undef MessageBoxW
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <stdexcept>

static bool rejectSubmission = false;
static bool holdSubmission = false;
static bool rejectNotification = false;
static int errorsShown = 0;
static PTP_SIMPLE_CALLBACK heldCallback = nullptr;
static PVOID heldContext = nullptr;
static thread_local bool failTaskAllocation = false;
static thread_local size_t failArraySize = 0;

void* operator new(size_t bytes, const std::nothrow_t&) noexcept {
    if (failTaskAllocation) { failTaskAllocation = false; return nullptr; }
    try { return ::operator new(bytes); } catch (...) { return nullptr; }
}
void* operator new[](size_t bytes) {
    if (failArraySize && bytes == failArraySize) { failArraySize = 0; throw std::bad_alloc(); }
    if (void* value = std::malloc(bytes)) return value;
    throw std::bad_alloc();
}
void operator delete[](void* value) noexcept { std::free(value); }
void operator delete[](void* value, size_t) noexcept { std::free(value); }

static BOOL WINAPI Submit(PTP_SIMPLE_CALLBACK callback, PVOID context, PTP_CALLBACK_ENVIRON environment) {
    if (rejectSubmission) { SetLastError(ERROR_NOT_ENOUGH_MEMORY); return FALSE; }
    if (holdSubmission) { heldCallback = callback; heldContext = context; return TRUE; }
    return TrySubmitThreadpoolCallback(callback, context, environment);
}
static BOOL WINAPI Notify(HWND window, UINT id, WPARAM wp, LPARAM lp) {
    if (rejectNotification && (id == WM_APP_IMAGE_READY || id == WM_APP_IO_READY)) return FALSE;
    return PostMessageW(window, id, wp, lp);
}
static int conflictAnswer = IDNO;
static int conflictCount = 0;
static int WINAPI Report(HWND, LPCWSTR, LPCWSTR, UINT flags) {
    if ((flags & MB_TYPEMASK) == MB_YESNO) {
        ++conflictCount;
        return conflictAnswer;
    }
    ++errorsShown;
    return IDOK;
}
static void Check(bool ok, const char* message) {
    if (!ok) { std::fprintf(stderr, "%s\n", message); std::exit(1); }
}
static void Wait(AppContext& ctx) {
    const auto deadline = GetTickCount64() + 10000;
    while (ctx.activeBackgroundThreads && GetTickCount64() < deadline) Sleep(1);
    Check(ctx.activeBackgroundThreads == 0, "task accounting returned to zero");
}
static MSG Completion(HWND window, UINT id) {
    MSG message{};
    Check(PeekMessageW(&message, window, id, id, PM_REMOVE) != FALSE, "UI receives completion");
    return message;
}

// A factory that cannot allocate a stream must return its HRESULT without dereferencing null.
class FailingFactory final : public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IWICImagingFactory> {
public:
    HRESULT STDMETHODCALLTYPE CreateDecoderFromFilename(LPCWSTR wzFilename, const GUID *pguidVendor, DWORD dwDesiredAccess, WICDecodeOptions metadataOptions, IWICBitmapDecoder **ppIDecoder) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateDecoderFromStream(IStream *pIStream, const GUID *pguidVendor, WICDecodeOptions metadataOptions, IWICBitmapDecoder **ppIDecoder) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateDecoderFromFileHandle(ULONG_PTR hFile, const GUID *pguidVendor, WICDecodeOptions metadataOptions, IWICBitmapDecoder **ppIDecoder) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateComponentInfo(REFCLSID clsidComponent, IWICComponentInfo **ppIInfo) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateDecoder(REFGUID guidContainerFormat, const GUID *pguidVendor, IWICBitmapDecoder **ppIDecoder) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateEncoder(REFGUID guidContainerFormat, const GUID *pguidVendor, IWICBitmapEncoder **ppIEncoder) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreatePalette(IWICPalette **ppIPalette) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateFormatConverter(IWICFormatConverter **ppIFormatConverter) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateBitmapScaler(IWICBitmapScaler **ppIBitmapScaler) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateBitmapClipper(IWICBitmapClipper **ppIBitmapClipper) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateBitmapFlipRotator(IWICBitmapFlipRotator **ppIBitmapFlipRotator) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateStream(IWICStream **ppIWICStream) override { *ppIWICStream = nullptr; return E_OUTOFMEMORY; }
    HRESULT STDMETHODCALLTYPE CreateColorContext(IWICColorContext **ppIWICColorContext) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateColorTransformer(IWICColorTransform **ppIWICColorTransform) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateBitmap(UINT uiWidth, UINT uiHeight, REFWICPixelFormatGUID pixelFormat, WICBitmapCreateCacheOption option, IWICBitmap **ppIBitmap) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateBitmapFromSource(IWICBitmapSource *pIBitmapSource, WICBitmapCreateCacheOption option, IWICBitmap **ppIBitmap) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateBitmapFromSourceRect(IWICBitmapSource *pIBitmapSource, UINT x, UINT y, UINT width, UINT height, IWICBitmap **ppIBitmap) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateBitmapFromMemory(UINT uiWidth, UINT uiHeight, REFWICPixelFormatGUID pixelFormat, UINT cbStride, UINT cbBufferSize, BYTE *pbBuffer, IWICBitmap **ppIBitmap) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateBitmapFromHBITMAP(HBITMAP hBitmap, HPALETTE hPalette, WICBitmapAlphaChannelOption options, IWICBitmap **ppIBitmap) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateBitmapFromHICON(HICON hIcon, IWICBitmap **ppIBitmap) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateComponentEnumerator(DWORD componentTypes, DWORD options, IEnumUnknown **ppIEnumUnknown) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateFastMetadataEncoderFromDecoder(IWICBitmapDecoder *pIDecoder, IWICFastMetadataEncoder **ppIFastEncoder) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateFastMetadataEncoderFromFrameDecode(IWICBitmapFrameDecode *pIFrameDecoder, IWICFastMetadataEncoder **ppIFastEncoder) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateQueryWriter(REFGUID guidMetadataFormat, const GUID *pguidVendor, IWICMetadataQueryWriter **ppIQueryWriter) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateQueryWriterFromReader(IWICMetadataQueryReader *pIQueryReader, const GUID *pguidVendor, IWICMetadataQueryWriter **ppIQueryWriter) override { return E_NOTIMPL; }
};

int wmain() {
    Check(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)), "COM");
    wil::unique_couninitialize_call cleanupCOM;
    ViewerApp app;
    auto& ctx = app.GetContext();
    ctx.hWnd = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0,
        HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);
    Check(ctx.hWnd != nullptr, "message window");
    {
        ComPtr<ID3D11Device> device;
        ComPtr<IDXGIDevice> dxgi;
        ComPtr<ID2D1Device> d2d;
        Check(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, nullptr)) &&
            SUCCEEDED(device.As(&dxgi)) && SUCCEEDED(D2D1CreateDevice(dxgi.Get(), nullptr, &d2d)) &&
            SUCCEEDED(d2d->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &ctx.renderTarget)), "detail device");
        const WICRect region{0, 0, 1, 1};
        holdSubmission = true;
        ctx.rawFileData.allocate(4);
        std::weak_ptr<BYTE[]> bytes = ctx.rawFileData.ptr;
        app.RequestDetail(region, region);
        auto first = heldContext;
        auto abandoned = ctx.detailDecode;
        app.InvalidateImageLoad();
        ctx.rawFileData.clear();
        app.RequestDetail(region, region);
        auto second = heldContext;
        app.ResetFileImage();
        app.RequestDetail(region, region);
        Check(!ctx.detailDecode && !ctx.detailFailed && ctx.ioState->detailJobs == 2 &&
            ctx.ioState->retryDetail && heldContext == second, "busy detail queue defers without submitting");
        heldCallback(nullptr, first);
        Check(bytes.expired() && !abandoned->ready && ctx.ioState->detailJobs == 1, "cancel releases input");
        Completion(ctx.hWnd, WM_APP_HIGH_RES_READY);
        heldCallback(nullptr, second);
        holdSubmission = false;
        rejectSubmission = true;
        app.RequestDetail(region, region);
        Check(ctx.detailFailed && ctx.ioState->detailJobs == 0, "failed detail submission returns slot");
        rejectSubmission = false;
        ctx.detailFailed = false;
        ctx.renderTarget.Reset();
    }
    HRESULT failure = S_OK;
    auto fail = [&](HRESULT hr) noexcept { failure = hr; };

    Check(ctx.RunBackgroundTask([] { throw std::bad_alloc(); }, fail), "submit allocation exception");
    Wait(ctx); Check(failure == E_OUTOFMEMORY, "allocation exception delivered");
    Check(ctx.RunBackgroundTask([] { throw std::runtime_error("worker"); }, fail), "submit other exception");
    Wait(ctx); Check(failure == E_FAIL, "other exception delivered");

    int destroyed = 0;
    struct Capture { int* count; ~Capture() { ++*count; } };
    Check(ctx.RunBackgroundTask([capture = std::make_unique<Capture>(&destroyed)] {}, fail), "submit owned capture");
    Wait(ctx); Check(destroyed == 1, "captures destroyed before task count reaches zero");

    failTaskAllocation = true;
    Check(!ctx.RunBackgroundTask([] {}, fail), "task allocation fails");
    Check(failure == E_OUTOFMEMORY && ctx.activeBackgroundThreads == 0, "task allocation failure reported and counted");
    rejectSubmission = true;
    Check(!ctx.RunBackgroundTask([] {}, fail), "submission fails");
    Check(failure == HRESULT_FROM_WIN32(ERROR_NOT_ENOUGH_MEMORY) && ctx.activeBackgroundThreads == 0,
        "submission error reported and counted");

    const auto file = std::filesystem::temp_directory_path() /
        (L"miv-failure-" + std::to_wstring(GetCurrentProcessId()) + L".svg");
    const std::string svg = "<svg xmlns='http://www.w3.org/2000/svg' width='1' height='1'/>";
    { std::ofstream output(file); output << svg; }
    const auto path = file.wstring();
    app.LoadImageFromFile(path);
    auto message = Completion(ctx.hWnd, WM_APP_IMAGE_READY);
    Check(message.wParam == static_cast<WPARAM>(AppContext::ImageLoadStatus::JobFailed), "load submission failure delivered to UI");
    Check(!ctx.imageLoadWorkerActive && !ctx.pendingImageLoad, "failed load submission releases queue");
    app.OnImageReady(static_cast<AppContext::ImageLoadStatus>(message.wParam), static_cast<int>(message.lParam));
    Check(!ctx.isLoading && errorsShown == 1, "UI exits loading and reports submission error");
    ctx.currentDirectory = file.parent_path().wstring();
    app.StartDirectoryScan();
    Check(!ctx.directoryScanPending, "failed directory submission clears pending flag");
    message = Completion(ctx.hWnd, WM_APP_DIR_READY);
    Check(message.wParam != 0 && message.lParam == ctx.directoryScanId, "folder error delivered to UI");
    rejectSubmission = false;

    const auto folder = file.parent_path() / file.stem();
    Check(std::filesystem::create_directory(folder), "create sort fixture");
    {
        syntheticFiles = 100000;
        std::wstring prefix;
        auto files = app.ScanDirectory(folder.wstring(), ctx.directoryScanId, SortCriteria::ByName, true, &prefix);
        syntheticFiles = 0;
        Check(files.size() == 100000 && prefix == folder.wstring() + L"\\" &&
            files.front() == L"photo1.bmp" && files.back() == L"photo100000.bmp", "compact natural order");
        ViewerApp compact;
        auto& listing = compact.GetContext();
        listing.stagedFilePrefix = std::move(prefix);
        listing.stagedImageFiles = std::move(files);
        listing.stagedDirectoryScanId = listing.directoryScanId;
        listing.loadingFilePath = (folder / L"photo10.bmp").wstring();
        listing.showImageCounter = false;
        compact.OnDirReady(listing.directoryScanId);
        Check(listing.currentImageIndex == 9 && listing.ImagePath(9) == listing.loadingFilePath,
            "compact path round trip");
    }
    for (int i = 0; i < 512; ++i) {
        std::ofstream fixture(folder / (std::to_wstring(i) + L".bmp"));
        Check(fixture.good(), "create sort entry");
    }
    cancelSort = &ctx;
    auto stale = app.ScanDirectory(folder.wstring(), ctx.directoryScanId, SortCriteria::ByName, true);
    cancelSort = nullptr;
    std::filesystem::remove_all(folder);
    Check(stale.empty() && comparisons > 0 && comparisons < 511, "obsolete sort stops before completion");

    // Run a held real image job on this thread to fail its full-file byte allocation deterministically.
    holdSubmission = true;
    app.LoadImageFromFile(path);
    Check(ctx.imageLoadWorkerActive && heldCallback, "load queued");
    failArraySize = svg.size();
    heldCallback(nullptr, heldContext);
    Wait(ctx);
    message = Completion(ctx.hWnd, WM_APP_IMAGE_READY);
    Check(message.wParam == static_cast<WPARAM>(AppContext::ImageLoadStatus::JobFailed), "full-file allocation failure delivered");
    Check(!ctx.imageLoadWorkerActive && !ctx.completedImageLoad && !ctx.pendingImageLoad, "failed decode releases state");
    app.OnImageReady(static_cast<AppContext::ImageLoadStatus>(message.wParam), static_cast<int>(message.lParam));
    Check(!ctx.isLoading && errorsShown == 2, "UI exits loading and reports allocation error");
    Check(DeleteFileW(path.c_str()), "failed decode closes file handle");
    { std::ofstream output(file); output << svg; }
    app.LoadImageFromFile(path);
    heldCallback(nullptr, heldContext); Wait(ctx);
    message = Completion(ctx.hWnd, WM_APP_IMAGE_READY);
    Check(message.wParam == static_cast<WPARAM>(AppContext::ImageLoadStatus::Ready), "next image loads after allocation failure");
    ctx.completedImageLoad.reset();

    // Navigate during the first read of a held job, before it returns to the worker.
    const auto large = path + L".tiff";
    { std::ofstream output(large); output.seekp(8 * 1024 * 1024); output.put('x'); }
    app.LoadImageFromFile(large);
    nextPath = path;
    navigateDuringRead = &app;
    readCalls = 0;
    heldCallback(nullptr, heldContext); Wait(ctx);
    message = Completion(ctx.hWnd, WM_APP_IMAGE_READY);
    Check(firstRead > 0 && firstRead < std::filesystem::file_size(large) && readCalls == 2,
        "one partial read of superseded file and one read of replacement");
    Check(message.lParam == ctx.loadSequenceId &&
        message.wParam == static_cast<WPARAM>(AppContext::ImageLoadStatus::Ready), "replacement loads immediately");
    ctx.completedImageLoad.reset();
    Check(DeleteFileW(large.c_str()), "superseded file released");

    // A full message queue cannot strand a completed image in the loading state.
    rejectNotification = true;
    app.LoadImageFromFile(path);
    heldCallback(nullptr, heldContext); Wait(ctx);
    Check(ctx.failedImageLoadSequence == ctx.loadSequenceId && !ctx.completedImageLoad,
        "notification failure retained for loading timer");
    app.WndProc(ctx.hWnd, WM_TIMER, LOADING_TIMER_ID, 0);
    Check(!ctx.isLoading && errorsShown == 3 && ctx.failedImageLoadSequence == -1,
        "loading timer reports notification failure and releases loading state");

    // No later successful completion should be needed to drain the I/O mailbox.
    for (int kind = 0; kind < 3; ++kind) {
        Check(ctx.RunIoTask(kind, [&] {
            ImageIoResult result;
            result.hr = S_OK;
            result.sequence = ctx.loadSequenceId;
            result.path = ctx.loadingFilePath;
            result.properties.cameraModel = L"recovered";
            return result;
        }), "submit job with failed completion post");
        heldCallback(nullptr, heldContext);
        Check(ctx.ioBusy[kind] && ctx.ioState->results[kind], "failed post retains result");
    }
    Check(ctx.ioState->notificationFailed, "mailbox records missed wakeup");
    const auto timerDeadline = GetTickCount64() + 5000;
    MSG tick{};
    while (GetTickCount64() < timerDeadline) {
        if (PeekMessageW(&tick, ctx.hWnd, WM_TIMER, WM_TIMER, PM_REMOVE) &&
            tick.wParam == IO_RECOVERY_TIMER_ID) break;
        Sleep(5);
    }
    Check(tick.wParam == IO_RECOVERY_TIMER_ID, "I/O recovery timer armed");
    app.WndProc(ctx.hWnd, WM_TIMER, tick.wParam, 0);
    Check(ctx.imageProperties.cameraModel == L"recovered" && !ctx.ioState->notificationFailed,
        "timer applies metadata and clears missed wakeup");
    for (int kind = 0; kind < 3; ++kind)
        Check(!ctx.ioBusy[kind] && !ctx.ioState->results[kind], "timer releases each I/O slot");
    rejectNotification = false;

    // Save scheduling/encoding failures preserve the destination and remove temporary files.
    Check(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&ctx.wicFactory))), "save WIC factory");
    BYTE pixels[8] = {0, 0, 0, 255, 255, 255, 255, 255};
    ComPtr<IWICBitmap> bitmap;
    Check(SUCCEEDED(ctx.wicFactory->CreateBitmapFromMemory(1, 2, GUID_WICPixelFormat32bppPBGRA,
        4, sizeof(pixels), pixels, &bitmap)), "save bitmap");
    const auto saveDir = file.wstring() + L".saves";
    Check(std::filesystem::create_directory(saveDir), "create isolated save directory");
    const auto savePath = (std::filesystem::path(saveDir) / L"test.png").wstring();
    { std::ofstream output(savePath); output << "original"; }
    ctx.imageFiles = {savePath}; ctx.currentImageIndex = 0;
    ctx.wicConverterOriginal = bitmap; ctx.originalWidth = 1; ctx.originalHeight = 2;
    ctx.rotationAngle = 90; ctx.originalContainerFormat = GUID_ContainerFormatPng;
    rejectSubmission = true;
    app.SaveImage();
    Completion(ctx.hWnd, WM_APP_PNG_SAVE_FAILED);
    Check(ctx.activeBackgroundThreads == 0 && std::filesystem::file_size(savePath) == 8,
        "failed save submission preserves destination");
    rejectSubmission = false;
    ctx.isDownscaled = true;
    ctx.rawFileData.allocate(4);
    memset(ctx.rawFileData.ptr.get(), 0, 4);
    app.SaveImage();
    Check(ctx.activeBackgroundThreads == 1, "invalid full-resolution input is deferred to save worker");
    ctx.isDownscaled = false;
    ctx.rawFileData.clear();
    heldCallback(nullptr, heldContext); Wait(ctx);
    Completion(ctx.hWnd, WM_APP_PNG_SAVE_FAILED);
    Check(std::filesystem::file_size(savePath) == 8, "decode failure preserves destination");
    ctx.originalContainerFormat = GUID{1};
    app.SaveImage(); heldCallback(nullptr, heldContext); Wait(ctx);
    Completion(ctx.hWnd, WM_APP_PNG_SAVE_FAILED);
    Check(std::filesystem::file_size(savePath) == 8, "encoder failure preserves destination");
    ctx.originalContainerFormat = GUID_ContainerFormatPng;
    app.SaveImage();
    ctx.isShuttingDown = true;
    heldCallback(nullptr, heldContext); Wait(ctx);
    ctx.isShuttingDown = false;
    Check(std::filesystem::file_size(savePath) == 8, "shutdown cancellation preserves destination");
    ctx.loadingFilePath = savePath;
    ctx.lastWriteTime = {};
    Check(ReadFileVersion(savePath, ctx.ioState->originalFile), "capture original version");
    app.SaveImage();
    saveDuringWrite = &app;
    ctx.originalContainerFormat = GUID{1};
    heldCallback(nullptr, heldContext); Wait(ctx);
    Completion(ctx.hWnd, WM_APP_PNG_SAVE_FAILED);
    Check(!saveDuringWrite && std::filesystem::file_size(savePath) == 8,
        "save superseded during encoding never publishes its output");
    app.SaveImage();
    ctx.rawFileData.allocate(4);
    std::weak_ptr<BYTE[]> replaced = ctx.rawFileData.ptr;
    app.SaveImage();
    ctx.rawFileData.clear();
    Check(!replaced.expired(), "pending save owns its input");
    ctx.originalContainerFormat = GUID_ContainerFormatPng;
    app.SaveImage();
    Check(replaced.expired() && ctx.activeBackgroundThreads == 1,
        "rapid saves release superseded data and share one worker");
    heldCallback(nullptr, heldContext); Wait(ctx);
    Completion(ctx.hWnd, WM_APP_IO_READY);
    Check(!ctx.lastWriteTime.dwHighDateTime, "worker leaves UI timestamp alone");
    ctx.loadingFilePath = L"other.png";
    app.OnIoReady();
    Check(!ctx.lastWriteTime.dwHighDateTime, "navigation rejects stale timestamp");
    ctx.loadingFilePath = savePath;
    app.SaveImage(); heldCallback(nullptr, heldContext); Wait(ctx);
    Completion(ctx.hWnd, WM_APP_IO_READY);
    app.OnIoReady();
    WIN32_FILE_ATTRIBUTE_DATA savedAttributes{};
    Check(GetFileAttributesExW(savePath.c_str(), GetFileExInfoStandard, &savedAttributes) &&
        CompareFileTime(&ctx.lastWriteTime, &savedAttributes.ftLastWriteTime) == 0,
        "UI applies current save timestamp");
    app.SaveImage();
    { std::ofstream output(savePath); output << "external"; }
    heldCallback(nullptr, heldContext); Wait(ctx);
    Completion(ctx.hWnd, WM_APP_IO_READY);
    app.OnIoReady();
    Check(conflictCount == 1 && std::filesystem::file_size(savePath) == 8, "decline external overwrite");
    conflictAnswer = IDYES;
    app.SaveImage(); heldCallback(nullptr, heldContext); Wait(ctx);
    Completion(ctx.hWnd, WM_APP_IO_READY);
    app.OnIoReady();
    Check(conflictCount == 2 && ctx.activeBackgroundThreads == 1, "confirmation queues retry");
    { std::ofstream output(savePath); output << "changed again"; }
    heldCallback(nullptr, heldContext); Wait(ctx);
    Completion(ctx.hWnd, WM_APP_IO_READY);
    app.OnIoReady();
    Check(conflictCount == 3 && std::filesystem::file_size(savePath) == 13, "retry checks again");
    heldCallback(nullptr, heldContext); Wait(ctx);
    Completion(ctx.hWnd, WM_APP_IO_READY);
    app.OnIoReady();
    Check(conflictCount == 3 && std::filesystem::file_size(savePath) > 13, "confirmed version replaced");
    auto replacement = ctx.ioState->originalFile;
    ++replacement.nFileIndexLow;
    Check(!SameFileVersion(ctx.ioState->originalFile, replacement), "same timestamps and size, different file");
    replacement = ctx.ioState->originalFile;
    --replacement.ftLastWriteTime.dwLowDateTime;
    Check(!SameFileVersion(ctx.ioState->originalFile, replacement), "older write time also conflicts");
    conflictAnswer = IDNO;
    Check(DeleteFileW(savePath.c_str()), "remove original");
    app.SaveImage(); heldCallback(nullptr, heldContext); Wait(ctx);
    Completion(ctx.hWnd, WM_APP_IO_READY);
    app.OnIoReady();
    Check(conflictCount == 4 && !std::filesystem::exists(savePath), "decline recreation");
    conflictAnswer = IDYES;
    app.SaveImage(); heldCallback(nullptr, heldContext); Wait(ctx);
    Completion(ctx.hWnd, WM_APP_IO_READY);
    app.OnIoReady();
    Check(conflictCount == 5 && ctx.activeBackgroundThreads == 1, "confirm recreation");
    heldCallback(nullptr, heldContext); Wait(ctx);
    Completion(ctx.hWnd, WM_APP_IO_READY);
    app.OnIoReady();
    Check(std::filesystem::exists(savePath), "recreated missing original");
    pngDestination = savePath + L".copy.png";
    ctx.imageFiles[0] = ctx.loadingFilePath = savePath + L".webp";
    app.SaveImage(); heldCallback(nullptr, heldContext); Wait(ctx);
    MSG command{};
    Check(std::filesystem::exists(pngDestination) &&
        !PeekMessageW(&command, ctx.hWnd, WM_COMMAND, WM_COMMAND, PM_REMOVE),
        "PNG copy leaves edits in view without posting refresh");
    std::filesystem::remove(pngDestination);
    ctx.imageFiles[0] = ctx.loadingFilePath = savePath;
    // The previous save produced a 2x1 PNG. Keep the 1x2 bitmap as a distinct preview.
    ctx.rawFileData.allocate(static_cast<size_t>(std::filesystem::file_size(savePath)));
    Check(!!std::ifstream(savePath, std::ios::binary).read(
        reinterpret_cast<char*>(ctx.rawFileData.ptr.get()), ctx.rawFileData.size()), "read save fixture");
    ctx.isDownscaled = true;
    app.SaveImage();
    ctx.rawFileData.clear();
    ctx.isDownscaled = false;
    ctx.rotationAngle = 0;
    heldCallback(nullptr, heldContext); Wait(ctx);
    Completion(ctx.hWnd, WM_APP_IO_READY);
    app.OnIoReady();
    ComPtr<IWICBitmapDecoder> savedDecoder;
    Check(SUCCEEDED(ctx.wicFactory->CreateDecoderFromFilename(savePath.c_str(), nullptr, GENERIC_READ,
        WICDecodeMetadataCacheOnDemand, &savedDecoder)), "save recovers after failed jobs");
    ComPtr<IWICBitmapFrameDecode> savedFrame;
    UINT savedWidth = 0, savedHeight = 0;
    Check(SUCCEEDED(savedDecoder->GetFrame(0, &savedFrame)) &&
        SUCCEEDED(savedFrame->GetSize(&savedWidth, &savedHeight)) && savedWidth == 1 && savedHeight == 2,
        "worker rotates captured original bytes using the queued edits");
    savedFrame.Reset();
    savedDecoder.Reset();
    // Hold each worker before encoding so both submission orders are deterministic.
    ctx.rotationAngle = 90;
    const auto alias = (std::filesystem::path(saveDir) / L"." / L"TEST.PNG").wstring();
    const auto other = (std::filesystem::path(saveDir) / L"other.png").wstring();
    app.SaveImage();
    auto saveCallback = heldCallback;
    auto saveContext = heldContext;
    const auto beforeAlias = errorsShown;
    ctx.imageFiles[0] = alias;
    app.SaveImage();
    ctx.imageFiles[0] = savePath;
    Check(errorsShown == beforeAlias + 1 && ctx.activeBackgroundThreads == 1,
        "case variants cannot redirect another Save worker");
    Check(!app.StartExport(app.CaptureExportSnapshot(), alias, GUID_ContainerFormatPng, false) &&
        !ctx.ioBusy[2], "Save rejects competing Save As with equivalent path");
    Check(app.StartExport(app.CaptureExportSnapshot(), other, GUID_ContainerFormatPng, false),
        "different export destination can run alongside Save");
    heldCallback(nullptr, heldContext);
    Completion(ctx.hWnd, WM_APP_IO_READY);
    app.OnIoReady();
    Check(std::filesystem::exists(other), "independent export completed");
    std::filesystem::remove(other);
    saveCallback(nullptr, saveContext); Wait(ctx);
    Completion(ctx.hWnd, WM_APP_IO_READY);
    app.OnIoReady();

    rejectSubmission = true;
    Check(!app.StartExport(app.CaptureExportSnapshot(), savePath, GUID_ContainerFormatPng, false),
        "rejected export submission");
    rejectSubmission = false;
    Check(app.StartExport(app.CaptureExportSnapshot(), savePath, GUID{1}, false),
        "failed submission releases destination");
    const auto beforeBusy = errorsShown;
    app.SaveImage();
    Check(ctx.activeBackgroundThreads == 0 && errorsShown == beforeBusy + 1,
        "Save As rejects competing Save before worker submission");
    heldCallback(nullptr, heldContext);
    Completion(ctx.hWnd, WM_APP_IO_READY);
    app.OnIoReady();
    app.SaveImage();
    Check(ctx.activeBackgroundThreads == 1, "failed export releases destination for Save");
    heldCallback(nullptr, heldContext); Wait(ctx);
    Completion(ctx.hWnd, WM_APP_IO_READY);
    app.OnIoReady();
    Check(pending.empty(), "all write reservations released");
    std::filesystem::remove(savePath);
    Check(std::filesystem::is_empty(saveDir), "failed/successful saves remove temporary files");
    std::filesystem::remove(saveDir);

    bool ran = false;
    Check(ctx.RunBackgroundTask([&] { ran = true; }, fail), "queue cancelled job");
    ctx.isShuttingDown = true;
    heldCallback(nullptr, heldContext);
    Wait(ctx); Check(!ran && failure == E_ABORT, "shutdown cancels job with cleanup");
    ctx.isShuttingDown = false;
    holdSubmission = false;

    // Keep a running worker alive beyond the former 1.5-second shutdown timeout.
    std::atomic<bool> started{false};
    auto capture = std::make_shared<int>(1);
    std::weak_ptr<int> lifetime = capture;
    Check(ctx.RunBackgroundTask([&, token = std::move(capture)] {
        started = true;
        while (!ctx.isShuttingDown) Sleep(1);
        Sleep(1700);
    }, fail), "submit slow shutdown job");
    while (!started && ctx.activeBackgroundThreads) Sleep(1);
    Check(started, "shutdown job started");
    ctx.DrainBackgroundTasks();
    Check(ctx.activeBackgroundThreads == 0 && lifetime.expired(), "shutdown waits for worker captures");

    auto factory = Microsoft::WRL::Make<FailingFactory>();
    std::shared_ptr<BYTE[]> bytes(new BYTE[1]);
    ComPtr<IStream> stream;
    Check(CreateOwnedMemoryStream(factory.Get(), bytes, 1, &stream) == E_OUTOFMEMORY && !stream,
        "WIC stream creation failure propagated");
    KillTimer(ctx.hWnd, LOADING_TIMER_ID);
    DestroyWindow(ctx.hWnd);
    std::filesystem::remove(file);
    std::puts("Background failure regressions passed");
}
