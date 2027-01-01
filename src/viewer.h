#pragma once

#include "version.h"

#include <sdkddkver.h>
#ifdef _WIN32_WINNT
#undef _WIN32_WINNT
#endif
#define _WIN32_WINNT 0x0A00
#ifdef WINVER
#undef WINVER
#endif
#define WINVER 0x0A00

#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <shlwapi.h>
#include <wincodec.h>
#include <wincodecsdk.h>
#include <shellapi.h>
#include <propvarutil.h>
#include <shlobj.h>
#include <vector>
#include <span>
#include <string>
#include <algorithm>
#include <cmath>
#include <optional>
#include <new>
#include <d2d1.h>
#include <dwrite.h>
#include <dwmapi.h>
#include <d2d1_1.h>
#include <d2d1_3.h> 
#include <d2d1effects.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <mutex>
#include <condition_variable>
#include <memory>
#include <atomic>
#include <chrono>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
#include <wil/resource.h>
#include "resource.h"
#include "translations.h"
#include <compare>
#include <ranges>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "propsys.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dxguid.lib")

// Shared by the Open dialog, folder navigation, and RAW load error handling.
#define CAMERA_RAW_FILE_PATTERNS \
    L"*.cr2;*.cr3;*.crw;*.nef;*.nrw;*.dng;*.arw;*.sr2;*.srf;*.orf;*.rw2;*.raf;*.pef;*.srw;*.rwl"

constexpr UINT WM_APP_IMAGE_LOADED = (WM_APP + 1);
constexpr UINT WM_APP_IMAGE_READY = (WM_APP + 7);
constexpr UINT WM_APP_DIR_READY = (WM_APP + 8);
constexpr UINT WM_APP_HIGH_RES_READY = (WM_APP + 9);
constexpr UINT WM_APP_IO_READY = (WM_APP + 11);
constexpr UINT WM_APP_PNG_SAVE_FAILED = (WM_APP + 10);

constexpr UINT ANIMATION_TIMER_ID = 1;
constexpr UINT AUTO_REFRESH_TIMER_ID = 3;
constexpr UINT LOADING_TIMER_ID = 4;
constexpr UINT NAV_DEBOUNCE_TIMER_ID = 6;
constexpr UINT KEYBINDING_TIMER_ID = 7;
constexpr int MaxSlideshowSeconds = USER_TIMER_MAXIMUM / 1000;
constexpr UINT SLIDESHOW_TIMER_ID = 8;
constexpr UINT PASTE_RETRY_TIMER_ID = 9;
constexpr UINT ANIMATION_COMPOSE_TIMER_ID = 10;
constexpr UINT IO_RECOVERY_TIMER_ID = 11;

enum class BackgroundColor {
    Grey = 0,
    Black = 1,
    White = 2,
    Transparent = 3,
    TransparentDark = 4
};

enum class SortCriteria {
    ByName = 0,
    ByDateModified = 1,
    ByFileSize = 2,
    ByDateCreated,
    ByExtension,
    Random
};

enum class ZoomMode {
    Fit = 0,
    Actual = 1,
    Adaptive = 2,
    Manual
};

enum ActionID {
    Act_Next = 0, Act_Prev, Act_ZoomIn, Act_ZoomOut, Act_Fit, Act_Actual,
    Act_Fullscreen, Act_RotateCW, Act_RotateCCW, Act_Flip, Act_Crop, Act_CustomZoom, Act_Exit,
    Act_Open, Act_Refresh, Act_Copy, Act_Paste, Act_Save, Act_SaveAs, Act_Delete, Act_Undo, Act_Redo,
    Act_CenterImage, Act_ToggleOSD, Act_PlayPause, Act_ResumeAnim,
    Act_AnimNext, Act_AnimPrev, Act_AnimFirst, Act_ContextMenu, Act_Slideshow,
    Act_Resize, Act_Preferences, Act_SortNameAsc, Act_SortNameDesc, Act_SortDateAsc,
    Act_SortDateDesc, Act_SortSizeAsc, Act_SortSizeDesc, Act_ToggleZoom, Act_ImageDetails,
    Act_First, Act_Last, Act_Prev10, Act_Next10, Act_Rename,
    Act_CopyPath, Act_CopyFilename, Act_CopyFolder, Act_ExternalEditor,
    Act_SortCreatedAsc, Act_SortCreatedDesc, Act_SortExtensionAsc, Act_SortExtensionDesc, Act_SortRandom,
    Act_Count
};

extern int g_languageOverride;

class ImageProperties {
public:
    std::wstring filePath;
    std::wstring dimensions = L"N/A";
    std::wstring aspectRatio = L"N/A";
    std::wstring fileSize = L"N/A";
    std::wstring createdDate = L"N/A";
    std::wstring modifiedDate = L"N/A";
    std::wstring accessedDate = L"N/A";
    std::wstring attributes;
    std::wstring imageFormat = L"N/A";
    std::wstring bitDepth = L"N/A";
    std::wstring dpi = L"N/A";
    std::wstring orientation = L"N/A";
    std::wstring cameraMake = L"N/A";
    std::wstring cameraModel = L"N/A";
    std::wstring dateTaken = L"N/A";
    std::wstring fStop = L"N/A";
    std::wstring exposureTime = L"N/A";
    std::wstring iso = L"N/A";
    std::wstring software = L"N/A";
    std::wstring focalLength = L"N/A";
    std::wstring focalLength35mm = L"N/A";
    std::wstring exposureBias = L"N/A";
    std::wstring meteringMode = L"N/A";
    std::wstring flash = L"N/A";
    std::wstring exposureProgram = L"N/A";
    std::wstring whiteBalance = L"N/A";
    std::wstring author = L"N/A";
    std::wstring copyright = L"N/A";
    std::wstring lensModel = L"N/A";
    std::wstring lensMake = L"N/A";
    std::wstring digitalZoom = L"N/A";
    std::wstring subjectDistance = L"N/A";
    std::wstring contrast = L"N/A";
    std::wstring saturation = L"N/A";
    std::wstring sharpness = L"N/A";
    std::wstring lightSource = L"N/A";
    std::wstring maxAperture = L"N/A";
    std::wstring exifVersion = L"N/A";
    std::wstring cameraSerial = L"N/A";
    std::wstring gpsCoordinates = L"N/A";
    std::wstring gpsAltitude = L"N/A";
    std::wstring title;
    std::wstring subject;
    std::wstring comment;
    std::wstring keywords;
    std::wstring rating;
    std::wstring colorSpace;
    std::wstring compression;
    std::wstring brightness;
    std::wstring gainControl;
    std::wstring flashEnergy;
    std::wstring flashMake;
    std::wstring flashModel;
    std::wstring gpsDate;
    std::wstring gpsDirection;
    std::wstring gpsSpeed;
};

// Jobs own their inputs and this mailbox; they never retain the window or app object.
struct ImageIoResult {
    HRESULT hr = E_FAIL;
    int sequence = 0;
    std::wstring path;
    FILETIME writeTime{};
    bool changed = false;
    ImageProperties properties;
    bool wallpaper = false;
    bool loadExport = false;
    UINT percentage = 0;
};
struct SaveConflict {
    std::wstring path;
    int sequence;
    BY_HANDLE_FILE_INFORMATION observed;
};
struct ImageIoState {
    std::mutex mutex;
    std::condition_variable exportFinished;
    bool notificationFailed = false;
    HWND window = nullptr;
    unsigned detailJobs = 0;
    bool retryDetail = false;
    int savedSequence = -1;
    std::wstring savedPath;
    FILETIME savedWriteTime{};
    BY_HANDLE_FILE_INFORMATION originalFile{};
    std::optional<SaveConflict> conflict;
    std::optional<ImageIoResult> results[3]; // metadata, refresh, export
};
struct ExportSnapshot {
    ComPtr<IWICBitmapSource> source;
    std::shared_ptr<BYTE[]> bytes;
    DWORD byteCount = 0;
    bool protectOriginal = false;
    bool independentDecode = false;
    std::optional<WICRect> crop;
    int rotation = 0;
    bool flip = false;
    int sequence = 0;
    std::wstring originalPath;
};

// Skip zero-initialization
struct FastByteBuffer {
    std::shared_ptr<BYTE[]> ptr;
    size_t len = 0;

    FastByteBuffer() = default;

    // Move constructor
    FastByteBuffer(FastByteBuffer&& other) noexcept : ptr(std::move(other.ptr)), len(other.len) {
        other.len = 0;
    }

    // Move assignment
    FastByteBuffer& operator=(FastByteBuffer&& other) noexcept {
        if (this != &other) {
            ptr = std::move(other.ptr);
            len = other.len;
            other.len = 0;
        }
        return *this;
    }

    BYTE* data() const { return ptr.get(); }
    size_t size() const { return len; }
    bool empty() const { return len == 0; }
    void clear() { ptr.reset(); len = 0; }

    void allocate(size_t new_size) {
        ptr.reset(new BYTE[new_size]);
        len = new_size;
    }
};

// The returned stream shares ownership of the allocation without copying it.
HRESULT CreateOwnedMemoryStream(IWICImagingFactory* factory, std::shared_ptr<BYTE[]> bytes,
    DWORD size, IStream** stream);

struct AppContext {
    HINSTANCE hInst = nullptr;
    HWND hWnd = nullptr;
    ComPtr<IWICImagingFactory> wicFactory = nullptr;
    ComPtr<ID2D1Factory1> d2dFactory = nullptr;
    ComPtr<IDWriteFactory> writeFactory = nullptr;
    ComPtr<ID2D1DeviceContext> renderTarget = nullptr;
    ComPtr<IDXGISwapChain1> swapChain = nullptr;
    ComPtr<ID2D1Bitmap> d2dBitmap = nullptr;
    int pendingNavIndex = -1;
    ULONGLONG pasteRetryUntil = 0;
    FastByteBuffer rawFileData;
    ComPtr<IWICBitmapSource> wicConverter = nullptr;
    ComPtr<IWICBitmapSource> wicConverterOriginal = nullptr;
    ComPtr<IStream> wicStream;
    ComPtr<ID2D1Bitmap1> detailBitmap;
    WICRect detailRect{};
    bool detailFailed = false;
    struct DetailDecode {
        std::mutex mutex;
        HWND notifyWindow = nullptr;
        int sequence = 0;
        WICRect region{};
        std::unique_ptr<BYTE[]> pixels;
        bool ready = false;
    };
    std::shared_ptr<DetailDecode> detailDecode;
    UINT originalWidth = 0;
    UINT originalHeight = 0;
    bool isDownscaled = false;
    float downscaleRatio = 1.0f;
    ComPtr<IDWriteTextFormat> textFormat = nullptr;
    ComPtr<ID2D1SolidColorBrush> textBrush = nullptr;
    ComPtr<ID2D1BitmapBrush> checkerboardBrush = nullptr;
    BackgroundColor bgColor = BackgroundColor::Grey;
    std::vector<std::wstring> imageFiles;
    // Empty for full-path lists. Compact lists share one prefix including the separator.
    std::wstring imageFilePrefix;
    std::wstring ImagePath(size_t index) const {
        return imageFilePrefix.empty() ? imageFiles[index] : imageFilePrefix + imageFiles[index];
    }
    int currentImageIndex = -1;
    int pendingNavigationIndex = -1;
    float zoomFactor = 1.0f;
    int rotationAngle = 0;
    float offsetX = 0.0f;
    float offsetY = 0.0f;
    bool readingMode = false;
    bool readingFit = false;
    int readingStepPercent = 90;
    bool isFullScreen = false;
    bool borderless = false;
    bool showToolbar = false;
    LONG savedStyle = 0;
    WINDOWPLACEMENT windowPlacement = { sizeof(WINDOWPLACEMENT) };
    std::wstring currentFilePathOverride;
    UINT currentOrientation = 1;
    bool startFullScreen = false;
    bool independentLaunch = false;
    bool hideContextMenu = false;
    POINT startupImagePosition{};
    int startupSizeSequence = 0;
    bool alwaysOnTop = false;
    bool isDraggingImage = false;
    bool isSelectingZoom = false;
    RECT zoomRect{};
    bool rightClickScrolled = false; 
    std::wstring settingsPath;
    std::wstring currentDirectory;
    SortCriteria currentSortCriteria = SortCriteria::ByName;
    bool isSortAscending = true;
    ZoomMode defaultZoomMode = ZoomMode::Fit;
    std::optional<ZoomMode> fullscreenZoomMode;
    ZoomMode AutomaticZoomMode() const {
        return isFullScreen ? fullscreenZoomMode.value_or(defaultZoomMode) : defaultZoomMode;
    }
    ZoomMode zoomMode = ZoomMode::Fit;
    bool hasShownImage = false;

    wil::unique_haccel hAccelTable;

    // Loading State
    std::atomic<bool> isLoading{ false };
    std::atomic<int> loadSequenceId{ 0 };
    std::recursive_mutex wicMutex{};
    ULONGLONG loadStartTime = 0;

    std::wstring loadingFilePath;
    const wchar_t* LoadingEntry() const {
        return imageFilePrefix.empty() ? loadingFilePath.c_str() : PathFindFileNameW(loadingFilePath.c_str());
    }
    std::wstring imageTitleDetails;
    int titleZoomPercent = -1;
    GUID originalContainerFormat = {};
    bool startAtEnd = false;

    std::vector<std::wstring> stagedImageFiles;
    std::wstring stagedFilePrefix;
    struct DirectoryRequest {
        std::wstring directory;
        int id;
        SortCriteria criteria;
        bool ascending;
    };
    // Protected by wicMutex. Only the latest waiting request is retained.
    std::optional<DirectoryRequest> pendingDirectoryScan;
    bool directoryWorkerActive = false;
    std::atomic<int> directoryScanId{ 0 };
    std::atomic<bool> directoryScanPending{ false };
    int stagedDirectoryScanId = -1;

    bool isSvg = false;
    FastByteBuffer svgData;
    bool svgCreationAttempted = false;
    ComPtr<ID2D1SvgDocument> svgDocument = nullptr;

    HWND hDetailsDialog = nullptr;

    struct AnimationFrameMetadata {
        UINT delay = 100;
        UINT disposal = 0;
        UINT left = 0;
        UINT top = 0;
        UINT width = 0;
        UINT height = 0;
    };

    enum class ImageLoadStatus { Failed, Ready, CodecHelp, HdrTooLarge, JobFailed };
    std::atomic<int> failedImageLoadSequence{ -1 };

    struct ImageLoadRequest {
        int sequence;
        std::wstring path;
    };

    struct ImageLoadResult {
        int sequence = 0;
        // The WIC stream and converter can reference these bytes.
        FastByteBuffer rawData;
        FastByteBuffer svgData;
        ComPtr<IStream> stream;
        ComPtr<IWICBitmapSource> converter;
        std::vector<AnimationFrameMetadata> frames;
        std::vector<UINT> delays;
        GUID containerFormat = {};
        UINT width = 0;
        UINT height = 0;
        UINT bitsPerPixel = 0;
        WIN32_FILE_ATTRIBUTE_DATA attributes{};
        BY_HANDLE_FILE_INFORMATION originalFile{};
        double dpiX = 0, dpiY = 0;
        UINT orientation = 1;
        bool downscaled = false;
        float downscaleRatio = 1.0f;
    };

    // Protected by wicMutex. The worker takes only the latest pending request.
    bool imageLoadWorkerActive = false;
    std::optional<ImageLoadRequest> pendingImageLoad;
    std::optional<ImageLoadResult> completedImageLoad;

    // Animation State
    bool isAnimated = false;
    bool isAnimationPaused = false;
    std::chrono::steady_clock::time_point animationDeadline{};
    ComPtr<ID2D1Bitmap> animationD2DBitmap;
    std::vector<AnimationFrameMetadata> animationFrameMetadata;
    ComPtr<IWICBitmap> animationCanvas;
    std::vector<BYTE> animationCanvasPrev;
    std::vector<BYTE> animationScratch;
    bool animationCompositePending = false;
    int lastCompositedFrame = -1;
    ComPtr<IWICBitmapDecoder> animationDecoder;
    ComPtr<IWICBitmapSource> currentAnimatedConverter;
    std::vector<UINT> animationFrameDelays;
    UINT currentAnimationFrame = 0;

    std::atomic<bool> isInitialized{ false };
    bool isOsdVisible = false;
    bool showImageCounter = true;
    bool isOsdCacheValid = false;
    std::wstring cachedOsdText;
    ComPtr<IDWriteTextLayout> osdLayout;
    DWRITE_TEXT_METRICS osdMetrics{};

    bool isFlippedHorizontal = false;

    ComPtr<ID2D1SolidColorBrush> cropRectBrush;
    ComPtr<ID2D1SolidColorBrush> fadeBrush;
    wil::unique_hbrush darkBrush;
    bool isCropMode = false;
    bool isSelectingCropRect = false;
    SIZE cropRatio = {}; // Ratio in source image coordinates, or zero for freeform.
    bool cropOriginalRatio = false;
    SIZE fixedCropSize = {}; // Source pixels, zero for adjustable selections.
    D2D1_RECT_F cropRect = {};
    std::optional<D2D1_RECT_F> cropRedoRect;
    D2D1_POINT_2F cropAnchor = {};
    D2D1_POINT_2F cropDragPoint = {};
    D2D1_POINT_2F cropDragOffset = {};
    POINT cropPointer = {};

    bool isFading = false;
    ULONGLONG fadeStartTime = 0;
    bool isAutoRefresh = false;
    bool playlistActive = false;
    bool slideshowPaused = false;
    bool isSlideshowActive = false;
    int slideshowIntervalSeconds = 3;
    bool smoothScaling = true;
    bool enableFadeAnimation = true;
    bool askToDelete = true;
    bool preserveZoomOnResize = false;
    bool preserveZoomBetweenImages = false;
    bool preservePanBetweenImages = false;
    bool wrapAroundNavigation = true;
    bool wheelNavigatesImages = false;
    bool showResizePercentage = false;
    FILETIME lastWriteTime = { 0 };
    WIN32_FILE_ATTRIBUTE_DATA imageAttributes{};
    ImageProperties imageProperties;
    int metadataRequestedSequence = -1;
    std::shared_ptr<ImageIoState> ioState = std::make_shared<ImageIoState>();
    bool ioBusy[3]{};

    // The UI thread is the only consumer once the message loop has exited.
    HRESULT FinishPendingExport() {
        if (!ioBusy[2]) return S_OK;
        std::unique_lock lock(ioState->mutex);
        auto& result = ioState->results[2];
        ioState->exportFinished.wait(lock, [&] { return result.has_value(); });
        const HRESULT hr = result->hr;
        result.reset();
        ioBusy[2] = false;
        return hr;
    }

    template<class Func> bool RunIoTask(int kind, Func&& work) {
        if (ioBusy[kind]) return false;
        auto state = ioState;
        { std::lock_guard lock(state->mutex); state->window = hWnd; }
        auto task = [state, kind, job = std::forward<Func>(work)]() mutable {
            ImageIoResult result;
            const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            if (SUCCEEDED(hr)) {
                wil::unique_couninitialize_call cleanup;
                // Destroy the invoked closure before COM teardown and result publication.
                try { auto invoke = std::move(job); result = invoke(); }
                catch (const std::bad_alloc&) { result.hr = E_OUTOFMEMORY; }
                catch (...) { result.hr = E_FAIL; }
            } else result.hr = hr;
            std::lock_guard lock(state->mutex);
            if (kind == 2 || state->window) {
                state->results[kind] = std::move(result);
                if (kind == 2) state->exportFinished.notify_one();
                if (state->window && !PostMessageW(state->window, WM_APP_IO_READY, 0, 0))
                    state->notificationFailed = true;
            }
        };
        using Task = decltype(task);
        auto* pending = new (std::nothrow) Task(std::move(task));
        if (!pending) return false;
        // Arm on the UI thread before submission. Other jobs share the same deadline.
        const bool first = !ioBusy[0] && !ioBusy[1] && !ioBusy[2];
        if (first && (!hWnd || !SetTimer(hWnd, IO_RECOVERY_TIMER_ID, 500, nullptr))) {
            delete pending;
            return false;
        }
        if (!TrySubmitThreadpoolCallback([](PTP_CALLBACK_INSTANCE, void* context) {
            std::unique_ptr<Task> owned(static_cast<Task*>(context));
            (*owned)();
        }, pending, nullptr)) {
            if (first) KillTimer(hWnd, IO_RECOVERY_TIMER_ID);
            delete pending;
            return false;
        }
        ioBusy[kind] = true;
        return true;
    }
    bool preserveView = false;
    WORD hotkeys[Act_Count]{};
    struct {
        WORD middleClick = IDM_TOGGLE_ZOOM;
        WORD xButton1 = IDM_PREV_IMG;
        WORD xButton2 = IDM_NEXT_IMG;
        WORD doubleClick = IDM_FIT_TO_WINDOW;
        WORD ctrlDoubleClick = IDM_FIT_TO_WINDOW;
    } mouse;
    std::vector<WORD> bindingOverrides[Act_Count];
    WORD menuHotkeys[Act_Count]{};

    // Thread Management
    std::atomic<int> activeBackgroundThreads{ 0 };
    std::atomic<bool> isShuttingDown{ false };

    // Called after the UI message loop stops submitting work, without holding
    // any locks needed by workers or their failure handlers.
    void DrainBackgroundTasks() {
        isShuttingDown = true;
        while (activeBackgroundThreads != 0) Sleep(10);
    }

    // Failure handlers also run for rejected submissions and shutdown cancellation.
    // They must not throw, and may run on either the submitting or worker thread.
    template <typename Func, typename Failure>
    bool RunBackgroundTask(Func&& task, Failure&& onFailure) {
        auto wrapper = [this, t = std::forward<Func>(task),
            fail = std::forward<Failure>(onFailure)](HRESULT hr) mutable noexcept {
            if (isShuttingDown) hr = E_ABORT;
            if (SUCCEEDED(hr)) {
                try { t(); }
                catch (const std::bad_alloc&) { hr = E_OUTOFMEMORY; }
                catch (...) { hr = E_FAIL; }
            }
            if (FAILED(hr)) fail(hr);
        };

        struct Work { AppContext* owner; decltype(wrapper) run; };
        auto* pTask = new (std::nothrow) Work{ this, std::move(wrapper) };
        if (!pTask) {
            wrapper(E_OUTOFMEMORY);
            return false;
        }

        // Decrement last: shutdown must also wait for captured resources to die.
        auto callback = [](PTP_CALLBACK_INSTANCE, PVOID context) noexcept {
            auto* pending = static_cast<Work*>(context);
            auto* owner = pending->owner;
            auto finished = wil::scope_exit([owner] { --owner->activeBackgroundThreads; });
            std::unique_ptr<Work> owned(pending);
            owned->run(S_OK);
        };

        // Windows Thread Pool
        activeBackgroundThreads++;
        if (!TrySubmitThreadpoolCallback(callback, pTask, nullptr)) {
            const DWORD error = GetLastError();
            pTask->run(error ? HRESULT_FROM_WIN32(error) : E_FAIL);
            delete pTask;
            activeBackgroundThreads--;
            return false;
        }
        return true;
    }
};

class ViewerApp {
public:
    ViewerApp() = default;
    ~ViewerApp() = default;

    // App entry/message routing
    int Run(HINSTANCE hInstance, int nCmdShow, LPWSTR lpCmdLine);
    static LRESULT CALLBACK StaticWndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam);

    // Core methods 
    void CenterImage(bool resetZoom);
    void SetActualSize();
    void SetZoomLevel(float zoom);
    void ToggleFullScreen();
    void SizeStartupWindowToImage();
    void UpdateWindowTitle();
    void SetImageTitleDetails(UINT bitsPerPixel, LONGLONG fileSize = 0);
    void UpdateWindowTitleOnZoom();
    void OpenFileAction();
    void LoadImageAtIndex(int index, bool startAtEnd = false, int navigationIndex = -1) {
        if (m_ctx.playlistActive) navigationIndex = index;
        if (m_ctx.imageFilePrefix.empty()) LoadImageFromFile(m_ctx.imageFiles[index], startAtEnd, navigationIndex);
        else LoadImageFromFile(m_ctx.ImagePath(index), startAtEnd, navigationIndex);
    }
    void LoadImageFromFile(const std::wstring& filePath, bool startAtEnd = false, int navigationIndex = -1);
    void FinalizeImageLoad(bool success, int foundIndex);
    void OnImageReady(AppContext::ImageLoadStatus status, int seqId);
    void InvalidateImageLoad();
    void FailImageLoadWorker() noexcept;
    void ResetFileImage();
    void RequestDetail(WICRect region, const WICRect& visible);
    void CancelDetail();
    void FinishDetailDecode();
    void UpdateDetail(const D2D1::Matrix3x2F& transform, D2D1_SIZE_F viewport);
    void OnDirReady(int scanId);
    void StartDirectoryScan();
    void CleanupLoadingThread();
    std::vector<std::wstring> ScanDirectory(const std::wstring& directoryPath,
        int scanId, SortCriteria criteria, bool ascending, std::wstring* sharedPrefix = nullptr);
    void SaveImage(const BY_HANDLE_FILE_INFORMATION* approved = nullptr);
    void SaveImageAs();
    void ResizeImageAction();
    void ApplyEffectsToView();
    void ClearCrop();
    void PlaceFixedCrop(float left, float top, UINT width, UINT height);
    bool HasCrop() const;
    void SetCropRatio(SIZE ratio, UINT width, UINT height, bool rotating);
    bool GetCropImageSize(UINT& width, UINT& height);
    D2D1::Matrix3x2F CropWindowTransform(UINT width, UINT height);
    int HitTestCropHandle(D2D1_POINT_2F pointer, const D2D1::Matrix3x2F& transform) const;
    LPCWSTR CropCursorAt(POINT pt);
    void StartCropDrag(POINT pt);
    void UpdateCropDrag(POINT pt);
    void DrawCropOverlay(ID2D1Bitmap* bitmap, D2D1::Matrix3x2F transform,
        float pixelsToBitmapX, float pixelsToBitmapY, bool showHighRes);
    void StartAnimationTimer();
    void StopAnimationTimer();
    void ScheduleAnimationFrame();
    void UpdateViewToCurrentFrame();
    void RenameCurrentImage();
    void DeleteCurrentImage();
    void HandleDropFiles(HDROP hDrop);
    void HandlePaste();
    void HandleCopy(WORD cmd = IDM_COPY);
    void OpenFileLocationAction();
    void OpenExternalEditor();
    void SetWallpaper();
    void ShowImageProperties();
    void OpenPreferencesDialog();
    void ShowShortcutHelp(HWND owner);
    static INT_PTR CALLBACK ShortcutHelpProc(HWND, UINT, WPARAM, LPARAM);
    void GetShortcutLabels(std::wstring (&labels)[Act_Count]);
    void OpenKeybindingsDialog();
    std::wstring GetHotkeyString(WORD hk);
    void OpenZoomDialog();
    void Render();
    void CreateDeviceResources();
    void DiscardDeviceResources();
    void FitImageToWindow(ZoomMode mode = ZoomMode::Fit);
    void UpdateZoomOnResize(bool fullscreenChanged = false);
    void ApplyZoomForNewImage(bool backwards);
    enum class ReadingPosition { Top, Bottom, Keep };
    void FitReadingPage(ReadingPosition position);
    bool StepReadingPage(int direction);
    bool GetReadingPageSize(float& fitZoom, float& viewportHeight, UINT& imageHeight);
    void ZoomImage(float factor, POINT pt);
    void RotateImage(bool clockwise);
    void FlipImage();
    bool GetCurrentImageSize(UINT* width, UINT* height);
    ImageProperties GetCurrentOsdProperties();
    void OnIoReady(bool recovery = false);
    void ProbeAutoRefresh();
    ExportSnapshot CaptureExportSnapshot(const WICRect* crop = nullptr);
    bool StartExport(ExportSnapshot snapshot, const std::wstring& path, const GUID& format,
        bool loadExport, UINT width = 0, UINT height = 0, bool wallpaper = false, UINT percentage = 0);
    void UpdateTitleBarTheme(HWND hWnd, BackgroundColor bgColor);
    bool ReadSingleInstanceSetting() const;
    void WriteSingleInstanceSetting(bool enabled);
    void ReadSettings(const std::wstring& path, WINDOWPLACEMENT& wp, bool& fullscreen, bool& alwaysOnTop);
    void WriteSettings(const std::wstring& path, const WINDOWPLACEMENT& wp, bool fullscreen, bool alwaysOnTop);
    HRESULT CreateDecoderFromFile(const wchar_t* filePath, IWICBitmapDecoder** ppDecoder);
    void RegisterFileAssociations();
    // Dialog Callbacks
    static INT_PTR CALLBACK PreferencesDialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam);
    static INT_PTR CALLBACK KeybindingsDialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam);
    static INT_PTR CALLBACK ZoomDialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam);

    // A null result with animationCompositePending set requires another batch after yielding.
    ComPtr<IWICBitmapSource> GetCompositedAnimationFrame(UINT targetIndex);

private:
    void RunImageLoadWorker();
    AppContext::ImageLoadStatus DecodeImage(const AppContext::ImageLoadRequest& request, AppContext::ImageLoadResult& result);

    // Run initializes COM after processing command-line-only requests.
    // Destroy the context and all its interfaces before leaving the UI apartment.
    std::optional<wil::unique_couninitialize_call> uiApartment;
    AppContext m_ctx;
    HWND m_toolbar = nullptr;
    wil::unique_hfont m_toolbarIconFont;

public:
    AppContext& GetContext() { return m_ctx; }
    const AppContext& GetContext() const { return m_ctx; }

private:
    // UI Handlers
    void OnPaint(HWND hWnd);
    void HandleCommand(WORD cmd, std::span<const SIZE> customRatios = {});
    void StartRandomOrderAtCurrentImage();
    void UpdateSlideshowTimer();
    bool ReadPlaylist(const std::wstring& path);
    void NavigateImage(int direction, bool allowWrap);
    void UpdateAcceleratorTable();
    void OnContextMenu(HWND hWnd, POINT pt, bool cropMenu = false);
    void UpdateToolbar(bool updateDpi = false);
    bool CanShowImageDetails() const;
    bool CanUseCurrentFile() const {
        return !m_ctx.isLoading && m_ctx.currentImageIndex >= 0 &&
            static_cast<size_t>(m_ctx.currentImageIndex) < m_ctx.imageFiles.size();
    }
    void ShowImageDetails();
    static INT_PTR CALLBACK ImageDetailsDialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam);

    // Drawing Helpers
    void DrawOsdOverlay(ID2D1DeviceContext* renderTarget, float bottomInset);

    // Edit Helpers
    static ComPtr<IWICFormatConverter> ConvertToFormat(
        IWICImagingFactory* pFactory,
        IWICBitmapSource* pSource,
        REFWICPixelFormatGUID format = GUID_WICPixelFormat32bppPBGRA,
        WICBitmapPaletteType palette = WICBitmapPaletteTypeCustom)
    {
        ComPtr<IWICFormatConverter> pConverter;
        if (SUCCEEDED(pFactory->CreateFormatConverter(&pConverter))) {
            ComPtr<IWICPalette> pWicPalette;
            // Attempt to retrieve the palette from source 
            if (palette == WICBitmapPaletteTypeCustom) {
                if (SUCCEEDED(pFactory->CreatePalette(&pWicPalette))) {
                    if (FAILED(pSource->CopyPalette(pWicPalette.Get()))) {
                        pWicPalette = nullptr; // Source is not indexed, no palette needed
                    }
                }
            }
            if (SUCCEEDED(pConverter->Initialize(pSource, format, WICBitmapDitherTypeNone, pWicPalette.Get(), 0.f, palette))) {
                return pConverter;
            }
        }
        return nullptr;
    }

    static HRESULT EncodeImage(IWICImagingFactory* factory, ComPtr<IWICBitmapSource> source, IStream* stream, const GUID& containerFormat);

    // IO Helpers
    bool IsSequenceValid(int seqId);
    HRESULT CreateDecoderFromStream_FullFileRead(IWICImagingFactory* pFactory, const wchar_t* filePath, IWICBitmapDecoder** ppDecoder, int seqId);
};
