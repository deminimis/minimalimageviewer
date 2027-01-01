// Fault injection stays in this test translation unit; the release build uses Win32 directly.
#define NOMINMAX
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
static BOOL WINAPI Submit(PTP_SIMPLE_CALLBACK, PVOID, PTP_CALLBACK_ENVIRON);
static BOOL WINAPI Notify(HWND, UINT, WPARAM, LPARAM);
static int WINAPI Report(HWND, LPCWSTR, LPCWSTR, UINT);
#define PostMessageW Notify
#define MessageBoxW Report
#define TrySubmitThreadpoolCallback Submit
#include "../src/image_io.cpp"
static std::wstring pngDestination;
static BOOL ChoosePng(OPENFILENAMEW* dialog) {
    return wcscpy_s(dialog->lpstrFile, dialog->nMaxFile, pngDestination.c_str()) == 0;
}
#define GetSaveFileNameW ChoosePng
#include "../src/image_edit.cpp"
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
    if (rejectNotification && id == WM_APP_IMAGE_READY) return FALSE;
    return PostMessageW(window, id, wp, lp);
}
static int WINAPI Report(HWND, LPCWSTR, LPCWSTR, UINT) { ++errorsShown; return IDOK; }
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

    // A full message queue cannot strand a completed image in the loading state.
    rejectNotification = true;
    app.LoadImageFromFile(path);
    heldCallback(nullptr, heldContext); Wait(ctx);
    Check(ctx.failedImageLoadSequence == ctx.loadSequenceId && !ctx.completedImageLoad,
        "notification failure retained for loading timer");
    app.WndProc(ctx.hWnd, WM_TIMER, LOADING_TIMER_ID, 0);
    Check(!ctx.isLoading && errorsShown == 3 && ctx.failedImageLoadSequence == -1,
        "loading timer reports notification failure and releases loading state");
    rejectNotification = false;

    // Save scheduling/encoding failures preserve the destination and remove temporary files.
    Check(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&ctx.wicFactory))), "save WIC factory");
    BYTE pixels[8] = {0, 0, 0, 255, 255, 255, 255, 255};
    ComPtr<IWICBitmap> bitmap;
    Check(SUCCEEDED(ctx.wicFactory->CreateBitmapFromMemory(1, 2, GUID_WICPixelFormat32bppPBGRA,
        4, sizeof(pixels), pixels, &bitmap)), "save bitmap");
    const auto savePath = file.wstring() + L".png";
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
    app.SaveImage();
    const auto firstCallback = heldCallback;
    const auto firstContext = heldContext;
    app.SaveImage();
    firstCallback(nullptr, firstContext);
    Check(std::filesystem::file_size(savePath) == 8, "superseded save skips commit");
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
    pngDestination = savePath + L".copy.png";
    ctx.imageFiles[0] = ctx.loadingFilePath = savePath + L".webp";
    app.SaveImage(); heldCallback(nullptr, heldContext); Wait(ctx);
    MSG command{};
    Check(std::filesystem::exists(pngDestination) &&
        !PeekMessageW(&command, ctx.hWnd, WM_COMMAND, WM_COMMAND, PM_REMOVE),
        "PNG copy leaves edits in view without posting refresh");
    std::filesystem::remove(pngDestination);
    ctx.imageFiles[0] = ctx.loadingFilePath = savePath;
    ComPtr<IWICBitmapDecoder> savedDecoder;
    Check(SUCCEEDED(ctx.wicFactory->CreateDecoderFromFilename(savePath.c_str(), nullptr, GENERIC_READ,
        WICDecodeMetadataCacheOnDemand, &savedDecoder)), "save recovers after failed jobs");
    savedDecoder.Reset();
    for (const auto& entry : std::filesystem::directory_iterator(file.parent_path())) {
        Check(!(entry.path().filename().wstring().starts_with(file.filename().wstring()) &&
            entry.path().extension() == L".tmp_save"), "failed/successful saves remove temporary files");
    }
    std::filesystem::remove(savePath);

    bool ran = false;
    Check(ctx.RunBackgroundTask([&] { ran = true; }, fail), "queue cancelled job");
    ctx.isShuttingDown = true;
    heldCallback(nullptr, heldContext);
    Wait(ctx); Check(!ran && failure == E_ABORT, "shutdown cancels job with cleanup");
    ctx.isShuttingDown = false;
    holdSubmission = false;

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
