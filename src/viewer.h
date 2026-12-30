#pragma once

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
#include <string>
#include <algorithm>
#include <cmath>
#include <optional>
#include <d2d1.h>
#include <dwrite.h>
#include <dwmapi.h>
#include <d2d1_1.h>
#include <d2d1_3.h> 
#include <d2d1effects.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <mutex>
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
#pragma comment(lib, "winmm.lib")
#include <timeapi.h>

// Shared by the Open dialog, folder navigation, and RAW load error handling.
#define CAMERA_RAW_FILE_PATTERNS \
    L"*.cr2;*.cr3;*.crw;*.nef;*.nrw;*.dng;*.arw;*.sr2;*.srf;*.orf;*.rw2;*.raf;*.pef;*.srw;*.rwl"

constexpr UINT WM_APP_IMAGE_LOADED = (WM_APP + 1);
constexpr UINT WM_APP_IMAGE_LOAD_FAILED = (WM_APP + 2);
constexpr UINT WM_APP_IMAGE_READY = (WM_APP + 7);
constexpr UINT WM_APP_DIR_READY = (WM_APP + 8);
constexpr UINT WM_APP_HIGH_RES_READY = (WM_APP + 9);
constexpr UINT WM_APP_PNG_SAVE_FAILED = (WM_APP + 10);

constexpr UINT ANIMATION_TIMER_ID = 1;
constexpr UINT AUTO_REFRESH_TIMER_ID = 3;
constexpr UINT LOADING_TIMER_ID = 4;
constexpr UINT NAV_DEBOUNCE_TIMER_ID = 6;
constexpr UINT KEYBINDING_TIMER_ID = 7;
constexpr UINT SLIDESHOW_TIMER_ID = 8;
constexpr UINT PASTE_RETRY_TIMER_ID = 9;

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
    ByFileSize = 2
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
    Act_SortDateDesc, Act_SortSizeAsc, Act_SortSizeDesc, Act_ToggleZoom,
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
    ComPtr<IWICBitmapSource> wicConverter = nullptr;
    ComPtr<IWICBitmapSource> wicConverterOriginal = nullptr;
    FastByteBuffer rawFileData;
    FastByteBuffer stagedRawFileData;
    ComPtr<IWICStream> wicStream;
    ComPtr<IWICStream> stagedWicStream;
    ComPtr<ID2D1ImageSourceFromWic> highResImageSource = nullptr;
    UINT originalWidth = 0;
    UINT originalHeight = 0;
    bool isDownscaled = false;
    float downscaleRatio = 1.0f;
    float stagedDownscaleRatio = 1.0f;
    bool stagedDownscaled = false;
    ComPtr<IDWriteTextFormat> textFormat = nullptr;
    ComPtr<ID2D1SolidColorBrush> textBrush = nullptr;
    ComPtr<ID2D1BitmapBrush> checkerboardBrush = nullptr;
    BackgroundColor bgColor = BackgroundColor::Grey;
    std::vector<std::wstring> imageFiles;
    int currentImageIndex = -1;
    float zoomFactor = 1.0f;
    int rotationAngle = 0;
    float offsetX = 0.0f;
    float offsetY = 0.0f;
    bool readingMode = false;
    bool readingFit = false;
    int readingStepPercent = 90;
    bool isFullScreen = false;
    bool borderless = false;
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
    bool rightClickScrolled = false; 
    std::wstring settingsPath;
    std::wstring currentDirectory;
    SortCriteria currentSortCriteria = SortCriteria::ByName;
    bool isSortAscending = true;
    ZoomMode defaultZoomMode = ZoomMode::Fit;
    ZoomMode zoomMode = ZoomMode::Fit;
    bool hasShownImage = false;

    wil::unique_haccel hAccelTable;

    // Loading State
    std::atomic<bool> isLoading{ false };
    std::atomic<int> loadSequenceId{ 0 };
    std::recursive_mutex wicMutex{};
    ULONGLONG loadStartTime = 0;

    std::wstring loadingFilePath;
    std::wstring imageTitleDetails;
    int titleZoomPercent = -1;
    GUID originalContainerFormat = {};
    bool startAtEnd = false;

 
    std::vector<std::vector<BYTE>> stagedFrames;
    std::vector<UINT> stagedDelays;
    UINT stagedWidth = 0;
    UINT stagedHeight = 0;
    UINT stagedBitsPerPixel = 0;
    UINT stagedOrientation = 1;
    ComPtr<IWICFormatConverter> stagedStaticConverter; // Fast static 

    std::vector<std::wstring> stagedImageFiles;
    int stagedFoundIndex = -1;

    // Preloading
    ComPtr<IWICFormatConverter> preloadedNextConverter;
    ComPtr<IWICFormatConverter> preloadedPrevConverter;
    GUID preloadedNextFormat = {};
    GUID preloadedPrevFormat = {};
    std::wstring preloadedNextPath;
    std::wstring preloadedPrevPath;

    // SVG State
    bool isSvg = false;
    ComPtr<ID2D1SvgDocument> svgDocument = nullptr;
    FastByteBuffer svgData;
    FastByteBuffer stagedSvgData;
    UINT preloadedNextOrientation = 1;
    UINT preloadedPrevOrientation = 1;
    std::atomic<bool> cancelPreloading{ false };
    std::recursive_mutex preloadMutex{};

    HWND hPropsWnd = nullptr;

    struct AnimationFrameMetadata {
        UINT delay = 100;
        UINT disposal = 0;
        UINT left = 0;
        UINT top = 0;
        UINT width = 0;
        UINT height = 0;
    };

    // Animation State
    bool isAnimated = false;
    bool isAnimationPaused = false;
    std::chrono::steady_clock::time_point animationDeadline{};
    std::vector<ComPtr<ID2D1Bitmap>> animationD2DBitmaps;
    std::vector<AnimationFrameMetadata> animationFrameMetadata;
    std::vector<AnimationFrameMetadata> stagedFrameMetadata;
    std::vector<BYTE> animationCanvas;
    std::vector<BYTE> animationCanvasPrev;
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
    D2D1_RECT_F cropRect = {};
    std::optional<D2D1_RECT_F> cropRedoRect;
    D2D1_POINT_2F cropAnchor = {};
    D2D1_POINT_2F cropDragPoint = {};
    D2D1_POINT_2F cropDragOffset = {};
    POINT cropPointer = {};

    bool isFading = false;
    ULONGLONG fadeStartTime = 0;
    bool isAutoRefresh = false;
    bool isSlideshowActive = false;
    int slideshowIntervalSeconds = 3;
    bool smoothScaling = true;
    bool enableFadeAnimation = true;
    bool askToDelete = true;
    bool preserveZoomOnResize = false;
    bool preserveZoomBetweenImages = false;
    bool wrapAroundNavigation = true;
    bool wheelNavigatesImages = false;
    bool showResizePercentage = false;
    FILETIME lastWriteTime = { 0 };
    bool preserveView = false;
    WORD hotkeys[Act_Count]{};
    std::vector<WORD> bindingOverrides[Act_Count];
    WORD menuHotkeys[Act_Count]{};

    // Thread Management
    std::atomic<int> activeBackgroundThreads{ 0 };
    std::atomic<bool> isShuttingDown{ false };

    template <typename Func>
    void RunBackgroundTask(Func&& task) {
        activeBackgroundThreads++;

        // Wrap for hutdown checks
        auto wrapper = [this, t = std::forward<Func>(task)]() mutable {
            if (!isShuttingDown) {
                t();
            }
            activeBackgroundThreads--;
            };

        using WrapperType = decltype(wrapper);
        auto* pTask = new WrapperType(std::move(wrapper));

        // Callback for Thread Pool API
        auto callback = [](PTP_CALLBACK_INSTANCE, PVOID context) {
            auto* pFunc = static_cast<WrapperType*>(context);
            (*pFunc)();
            delete pFunc;
            };

        // Windows Thread Pool
        if (!TrySubmitThreadpoolCallback(callback, pTask, nullptr)) {
            // Fallback 
            delete pTask;
            activeBackgroundThreads--;
        }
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
    void LoadImageFromFile(const std::wstring& filePath, bool startAtEnd = false);
    void FinalizeImageLoad(bool success, int foundIndex);
    void OnImageReady(bool success, int seqId);
    void OnDirReady(int seqId);
    void CleanupLoadingThread();
    void CleanupPreloadingThreads();
    void StartPreloading();
    std::vector<std::wstring> ScanDirectory(const std::wstring& directoryPath, int seqId);
    void SaveImage();
    void SaveImageAs();
    void ResizeImageAction();
    void ApplyEffectsToView();
    void ClearCrop();
    bool HasCrop() const;
    bool GetCropImageSize(UINT& width, UINT& height);
    D2D1::Matrix3x2F CropWindowTransform(UINT width, UINT height);
    void StartCropDrag(POINT pt);
    void UpdateCropDrag(POINT pt);
    void DrawCropOverlay(ID2D1Bitmap* bitmap, D2D1::Matrix3x2F transform,
        float pixelsToBitmapX, float pixelsToBitmapY, bool showHighRes);
    void StartAnimationTimer();
    void StopAnimationTimer();
    void ScheduleAnimationFrame();
    void UpdateViewToCurrentFrame();
    void DeleteCurrentImage();
    void HandleDropFiles(HDROP hDrop);
    void HandlePaste();
    void HandleCopy();
    void OpenFileLocationAction();
    void SetWallpaper();
    void ShowImageProperties();
    void OpenPreferencesDialog();
    void OpenKeybindingsDialog();
    std::wstring GetHotkeyString(WORD hk);
    void OpenZoomDialog();
    void Render();
    void CreateDeviceResources();
    void DiscardDeviceResources();
    void FitImageToWindow(ZoomMode mode = ZoomMode::Fit);
    void UpdateZoomOnResize();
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
    static LRESULT CALLBACK PropsWndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam);

    ComPtr<IWICBitmapSource> GetCompositedAnimationFrame(UINT targetIndex);

private:
    AppContext m_ctx;

public:
    AppContext& GetContext() { return m_ctx; }
    const AppContext& GetContext() const { return m_ctx; }

private:
    // UI Handlers
    void OnPaint(HWND hWnd);
    void HandleCommand(WORD cmd);
    void NavigateImage(int direction, bool allowWrap);
    void UpdateAcceleratorTable();
    void OnContextMenu(HWND hWnd, POINT pt, bool cropMenu = false);

    // Drawing Helpers
    void DrawOsdOverlay(ID2D1DeviceContext* renderTarget, float bottomInset);

    // Edit Helpers
    inline ComPtr<IWICFormatConverter> ConvertToFormat(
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

    HRESULT EncodeAndSaveImage(ComPtr<IWICBitmapSource> source, const std::wstring& filePath, const GUID& containerFormat);
    ComPtr<IWICBitmapSource> GetSaveSource(const WICRect* crop = nullptr);
    bool SaveImageWithResize(const std::wstring& filePath, const GUID& containerFormat, UINT newWidth, UINT newHeight);
    ComPtr<IWICBitmapSource> ApplyTransform(ComPtr<IWICBitmapSource> source);

    // IO Helpers
    bool IsSequenceValid(int seqId);
    HRESULT CreateDecoderFromStream_FullFileRead(IWICImagingFactory* pFactory, const wchar_t* filePath, IWICBitmapDecoder** ppDecoder, int seqId);
};
