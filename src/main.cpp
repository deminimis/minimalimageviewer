#include "viewer.h"

#include <random>
#include <cerrno>
#include <climits>
#include <cwchar>

namespace {
constexpr wchar_t viewerClass[] = L"MinimalImageViewer";
constexpr wchar_t independentViewerClass[] = L"MinimalImageViewerIndependent";
constexpr wchar_t launchUsage[] = LR"(MinimalImageViewer.exe [options] [image]

--file PATH             Open an image
--playlist PATH         Open a UTF-8 list of image paths
--slideshow=N           Start slideshow with N seconds per image
--shuffle               Randomize folder or playlist once
--fullscreen            Start in borderless fullscreen
--no-context-menu       Hide the viewer's context menu
--new-instance          Start an independent viewer
--window-rect=X,Y,W,H   Start borderless at a desktop pixel rectangle
--window-position=X,Y   Start borderless and size to the first image
--help                  Show this message)";

void ShowLaunchMessage(std::wstring_view message, bool isError) {
    const DWORD stream = isError ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE;
    HANDLE output = GetStdHandle(stream);
    if (GetFileType(output) == FILE_TYPE_UNKNOWN && AttachConsole(ATTACH_PARENT_PROCESS)) {
        output = GetStdHandle(stream);
    }

    std::wstring line(message);
    line += L"\r\n";
    DWORD written = 0;
    DWORD mode = 0;
    if (GetConsoleMode(output, &mode)) {
        if (WriteConsoleW(output, line.data(), static_cast<DWORD>(line.size()), &written, nullptr)) return;
    }
    else if (GetFileType(output) != FILE_TYPE_UNKNOWN) {
        const int length = static_cast<int>(line.size());
        const int bytes = WideCharToMultiByte(CP_UTF8, 0, line.data(), length, nullptr, 0, nullptr, nullptr);
        if (bytes > 0) {
            std::string utf8(bytes, '\0');
            WideCharToMultiByte(CP_UTF8, 0, line.data(), length, utf8.data(), bytes, nullptr, nullptr);
            // A script may have closed its output pipe. Never block it with a dialog.
            WriteFile(output, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
            return;
        }
    }
    MessageBoxW(nullptr, line.c_str(), L"Minimal Image Viewer", MB_OK | (isError ? MB_ICONERROR : MB_ICONINFORMATION));
}

struct LaunchOptions {
    std::wstring filePath;
    RECT windowRect{};
    int slideshowSeconds = 0;
    bool playlist = false;
    bool shuffle = false;
    bool hasWindowRect = false;
    bool sizeToImage = false;
    bool fullscreen = false;
    bool noContextMenu = false;
    bool newInstance = false;
    bool help = false;
};

bool ParseWindowRect(const wchar_t* value, bool sizeToImage, RECT& rect) {
    long fields[4]{};
    const int fieldCount = sizeToImage ? 2 : 4;
    for (int i = 0; i < fieldCount; ++i) {
        wchar_t* end = nullptr;
        errno = 0;
        fields[i] = std::wcstol(value, &end, 10);
        if (end == value || errno == ERANGE || *end != (i == fieldCount - 1 ? L'\0' : L',')) return false;
        value = end + 1;
    }
    const auto [x, y, width, height] = fields;
    if (sizeToImage) {
        rect = { x, y, x, y };
        return x != INT_MIN && y != INT_MIN;
    }
    if (x == INT_MIN || y == INT_MIN || width <= 0 || height <= 0 ||
        x > INT_MAX - width || y > INT_MAX - height) return false;
    rect = { x, y, x + width, y + height };
    return true;
}

const wchar_t* ParseLaunchOptions(const wchar_t* commandLine, LaunchOptions& options) {
    std::wstring_view tail(commandLine);
    const size_t first = tail.find_first_not_of(L" \t");
    if (first == tail.npos) return nullptr;

    // Explorer and older scripts pass one path as the entire command-line tail.
    tail.remove_prefix(first);
    if (!tail.starts_with(L"--")) {
        tail = tail.substr(0, tail.find_last_not_of(L" \t") + 1);
        if (tail.size() >= 2 && tail.front() == L'"' && tail.back() == L'"') {
            tail = tail.substr(1, tail.size() - 2);
        }
        options.filePath = tail;
    }
    else {
        int argc = 0;
        auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (!argv) return L"Could not read the command line.";
        auto freeArgs = wil::scope_exit([&] { LocalFree(argv); });
        bool positionalOnly = false;
        constexpr std::wstring_view rectPrefix = L"--window-rect=";
        constexpr std::wstring_view positionPrefix = L"--window-position=";
        for (int i = 1; i < argc; ++i) {
            const std::wstring_view arg(argv[i]);
            if (!positionalOnly && arg == L"--") positionalOnly = true;
            else if (!positionalOnly && arg == L"--fullscreen") options.fullscreen = true;
            else if (!positionalOnly && arg == L"--no-context-menu") options.noContextMenu = true;
            else if (!positionalOnly && arg == L"--new-instance") options.newInstance = true;
            else if (!positionalOnly && arg == L"--shuffle") options.shuffle = true;
            else if (!positionalOnly && arg.starts_with(L"--slideshow=")) {
                const auto seconds = arg.substr(std::wstring_view(L"--slideshow=").size());
                const long value = wcstol(seconds.data(), nullptr, 10);
                if (options.slideshowSeconds || seconds.find_first_not_of(L"0123456789") != seconds.npos ||
                    value < 1 || value > MaxSlideshowSeconds) return L"Use --slideshow=1 through --slideshow=2147483.";
                options.slideshowSeconds = static_cast<int>(value);
            }
            else if (!positionalOnly && arg == L"--help") options.help = true;
            else if (!positionalOnly && (arg.starts_with(rectPrefix) || arg.starts_with(positionPrefix))) {
                if (options.hasWindowRect) return L"Choose one window placement option.";
                options.sizeToImage = arg.starts_with(positionPrefix);
                const auto prefix = options.sizeToImage ? positionPrefix : rectPrefix;
                if (!ParseWindowRect(arg.data() + prefix.size(), options.sizeToImage, options.windowRect)) {
                    return options.sizeToImage ? L"Use --window-position=X,Y." :
                        L"Use --window-rect=X,Y,W,H with positive width and height.";
                }
                options.hasWindowRect = true;
            }
            else {
                if (!positionalOnly && (arg == L"--file" || arg == L"--playlist")) {
                    options.playlist = arg == L"--playlist";
                    if (++i == argc || std::wstring_view(argv[i]).starts_with(L"--")) {
                        return L"--file or --playlist requires a path.";
                    }
                }
                else if (!positionalOnly && arg.starts_with(L"--")) return L"Unknown command-line option.";
                if (!options.filePath.empty() || !*argv[i]) return L"Specify one image path.";
                options.filePath = argv[i];
            }
        }
    }

    if ((options.slideshowSeconds || options.shuffle) && options.filePath.empty() && !options.help)
        return L"Specify an image or --playlist PATH.";
    if (options.fullscreen && options.hasWindowRect) return L"Choose fullscreen or a window placement option.";
    if (options.sizeToImage && options.filePath.empty()) return L"--window-position requires an image path.";
    if (!options.filePath.empty() && !options.help) {
        // Resolve relative paths in the launching process before single-instance forwarding.
        wchar_t absolutePath[MAX_PATH];
        const DWORD size = GetFullPathNameW(options.filePath.c_str(), ARRAYSIZE(absolutePath), absolutePath, nullptr);
        if (!size || size >= ARRAYSIZE(absolutePath)) return L"The image path is invalid or too long.";
        options.filePath = absolutePath;
    }
    return nullptr;
}
}

int g_languageOverride = -1;

// define dark mode for older Windows
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif

void ViewerApp::CenterImage(bool resetZoom) {
    if (resetZoom) {
        m_ctx.readingFit = false;
        m_ctx.zoomMode = ZoomMode::Actual;
        m_ctx.zoomFactor = 1.0f;
    }
    m_ctx.offsetX = 0.0f;
    m_ctx.offsetY = 0.0f;
    if (resetZoom) UpdateWindowTitleOnZoom();
    InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
}

void ViewerApp::SetActualSize() {
    m_ctx.readingFit = false;
    m_ctx.zoomMode = ZoomMode::Actual;
    m_ctx.zoomFactor = 1.0f;
    m_ctx.offsetX = 0.0f;
    m_ctx.offsetY = 0.0f;
    UpdateWindowTitleOnZoom();
    InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
}

void ViewerApp::SetZoomLevel(float zoom) {
    m_ctx.readingFit = false;
    m_ctx.zoomMode = ZoomMode::Manual;
    m_ctx.zoomFactor = zoom;
    m_ctx.offsetX = 0.0f;
    m_ctx.offsetY = 0.0f;
    UpdateWindowTitleOnZoom();
    InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
}

void ViewerApp::UpdateTitleBarTheme(HWND hWnd, BackgroundColor bgColor) {
    BOOL useDarkMode = bgColor == BackgroundColor::Black || bgColor == BackgroundColor::Grey ||
        bgColor == BackgroundColor::TransparentDark;
    DwmSetWindowAttribute(hWnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &useDarkMode, sizeof(useDarkMode));
}

int ViewerApp::Run(HINSTANCE hInstance, int nCmdShow, LPWSTR lpCmdLine) {
    LaunchOptions launch;
    if (const wchar_t* error = ParseLaunchOptions(lpCmdLine, launch)) {
        const std::wstring message = std::wstring(error) + L"\n\n" + launchUsage;
        ShowLaunchMessage(message, true);
        return 1;
    }
    if (launch.help) {
        ShowLaunchMessage(launchUsage, false);
        return 0;
    }
    if (launch.playlist && !ReadPlaylist(launch.filePath)) {
        ShowLaunchMessage(L"Could not read playlist. Use UTF-8 and one valid image path per line.", true);
        return 1;
    }
    m_ctx.independentLaunch = launch.playlist || launch.shuffle || launch.slideshowSeconds ||
        launch.newInstance || launch.fullscreen || launch.noContextMenu || launch.hasWindowRect;
    m_ctx.hideContextMenu = launch.noContextMenu;
    m_ctx.hInst = hInstance;

    wchar_t exePath[MAX_PATH] = { 0 };
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    PathRemoveFileSpecW(exePath);

    std::wstring portableSettingsPath = std::wstring(exePath) + L"\\MIV-settings.ini";
    bool canUsePortable = false;
    // Write-Test: Attempt to open or create the file with write access 
    HANDLE hTest = CreateFileW(portableSettingsPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hTest != INVALID_HANDLE_VALUE) {
        // Success if writable
        CloseHandle(hTest);
        canUsePortable = true;
    }

    // Route based on permissions
    if (canUsePortable) {
        m_ctx.settingsPath = portableSettingsPath;
    }
    else {
        // Fallback if read-only (MSIX App).
        PWSTR localAppDataPath = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppDataPath))) {
            std::wstring appDataFolder = std::wstring(localAppDataPath) + L"\\deminimis\\MinimalImageViewer";
            CoTaskMemFree(localAppDataPath);

            // Ensure directory structure exists before writing settings
            SHCreateDirectoryExW(nullptr, appDataFolder.c_str(), nullptr);

            m_ctx.settingsPath = appDataFolder + L"\\MIV-settings.ini";
        }
        else {
            // Absolute failsafe 
            m_ctx.settingsPath = portableSettingsPath;
        }
    }

    ReadSettings(m_ctx.settingsPath, m_ctx.windowPlacement, m_ctx.startFullScreen, m_ctx.alwaysOnTop);
    float sysDpiScale = GetDpiForSystem() / 96.0f;

    if (!m_ctx.independentLaunch && ReadSingleInstanceSetting()) {
        HWND existingWnd = FindWindowW(viewerClass, nullptr);
        if (existingWnd) {
            bool forwarded = launch.filePath.empty();
            if (!launch.filePath.empty()) {
                COPYDATASTRUCT cds{};
                cds.dwData = 1;
                cds.cbData = (static_cast<DWORD>(launch.filePath.size()) + 1) * sizeof(wchar_t);
                cds.lpData = launch.filePath.data();
                DWORD_PTR accepted = FALSE;
                forwarded = SendMessageTimeoutW(existingWnd, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&cds),
                    SMTO_ABORTIFHUNG | SMTO_ERRORONEXIT, 2000, &accepted) && accepted;
            }
            if (forwarded) {
                if (IsIconic(existingWnd)) {
                    ShowWindowAsync(existingWnd, SW_RESTORE);
                }
                SetForegroundWindow(existingWnd);
                return 0;
            }
            m_ctx.independentLaunch = true;
        }
    }

    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
        return 1;
    }
    uiApartment.emplace();

    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&m_ctx.wicFactory)))) {
        MessageBoxW(nullptr, L"Failed to create WIC Imaging Factory.", L"Error", MB_OK | MB_ICONERROR);
        return 1;
    }

    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), (void**)&m_ctx.d2dFactory))) {
        MessageBoxW(nullptr, L"Failed to create Direct2D Factory.", L"Error", MB_OK | MB_ICONERROR);
        return 1;
    }

    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(m_ctx.writeFactory.GetAddressOf())))) {
        MessageBoxW(nullptr, L"Failed to create DirectWrite Factory.", L"Error", MB_OK | MB_ICONERROR);
        return 1;
    }

    WNDCLASSEXW wcex = { sizeof(WNDCLASSEXW) };
    wcex.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wcex.lpfnWndProc = ViewerApp::StaticWndProc;
    wcex.hInstance = hInstance;
    wcex.hIcon = LoadIcon(hInstance, MAKEINTRESOURCE(IDI_APPICON));
    wcex.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wcex.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wcex.lpszClassName = m_ctx.independentLaunch ? independentViewerClass : viewerClass;
    RegisterClassExW(&wcex);

    DWORD exStyle = (m_ctx.alwaysOnTop) ? WS_EX_TOPMOST : 0;
    int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
    int w = static_cast<int>(800 * sysDpiScale);
    int h = static_cast<int>(600 * sysDpiScale);

    if (launch.hasWindowRect) {
        const RECT& rect = launch.windowRect;
        x = rect.left;
        y = rect.top;
        if (!launch.sizeToImage) {
            w = rect.right - rect.left;
            h = rect.bottom - rect.top;
        }
    }
    else if (m_ctx.windowPlacement.rcNormalPosition.left != CW_USEDEFAULT) {
        x = m_ctx.windowPlacement.rcNormalPosition.left;
        y = m_ctx.windowPlacement.rcNormalPosition.top;
        w = m_ctx.windowPlacement.rcNormalPosition.right - m_ctx.windowPlacement.rcNormalPosition.left;
        h = m_ctx.windowPlacement.rcNormalPosition.bottom - m_ctx.windowPlacement.rcNormalPosition.top;
    }

    m_ctx.hWnd = CreateWindowExW(
        exStyle,
        wcex.lpszClassName,
        L"Minimal Image Viewer v" MIV_VERSION,
        launch.hasWindowRect ? WS_POPUP : WS_OVERLAPPEDWINDOW,
        x, y, w, h,
        nullptr, nullptr, hInstance, this
    );
    if (!m_ctx.hWnd) {
        MessageBoxW(nullptr, L"Failed to create window.", L"Error", MB_OK | MB_ICONERROR);
        return 1;
    }

    DragAcceptFiles(m_ctx.hWnd, TRUE);
    UpdateTitleBarTheme(m_ctx.hWnd, m_ctx.bgColor);

    // Apply the startup placement without exposing the surface before the first frame.
    BOOL cloak = TRUE;
    const bool cloaked = SUCCEEDED(DwmSetWindowAttribute(m_ctx.hWnd, DWMWA_CLOAK, &cloak, sizeof(cloak)));

    m_ctx.isInitialized = true;

    if (!launch.hasWindowRect && m_ctx.windowPlacement.rcNormalPosition.left != CW_USEDEFAULT) {
        SetWindowPlacement(m_ctx.hWnd, &m_ctx.windowPlacement);
    }

    if (launch.fullscreen || (!launch.hasWindowRect && m_ctx.startFullScreen)) {
        ToggleFullScreen();
    }
    else if (launch.hasWindowRect || m_ctx.windowPlacement.rcNormalPosition.left == CW_USEDEFAULT) {
        ShowWindow(m_ctx.hWnd, launch.hasWindowRect ? SW_SHOWNORMAL : nCmdShow);
    }

    if (m_ctx.showToolbar) UpdateToolbar();
    Render();
    UpdateWindow(m_ctx.hWnd);
    if (cloaked) {
        cloak = FALSE;
        DwmSetWindowAttribute(m_ctx.hWnd, DWMWA_CLOAK, &cloak, sizeof(cloak));
    }

    if (!launch.filePath.empty()) {
        if (launch.playlist) {
            if (launch.shuffle) {
                LARGE_INTEGER seed{};
                QueryPerformanceCounter(&seed);
                std::shuffle(m_ctx.imageFiles.begin(), m_ctx.imageFiles.end(), std::minstd_rand(seed.LowPart));
            }
            m_ctx.playlistActive = true;
            LoadImageAtIndex(0);
        }
        else {
            if (launch.shuffle) m_ctx.currentSortCriteria = SortCriteria::Random;
            LoadImageFromFile(launch.filePath);
        }
        if (launch.slideshowSeconds) {
            m_ctx.slideshowIntervalSeconds = launch.slideshowSeconds;
            HandleCommand(IDM_SLIDESHOW);
        }
        if (launch.sizeToImage) {
            m_ctx.startupImagePosition = { launch.windowRect.left, launch.windowRect.top };
            m_ctx.startupSizeSequence = m_ctx.loadSequenceId;
        }
    }

    InvalidateRect(m_ctx.hWnd, nullptr, FALSE);

    UpdateAcceleratorTable();

    MSG msg{};
    while (GetMessage(&msg, nullptr, 0, 0)) {
        if (!m_ctx.hAccelTable || !TranslateAcceleratorW(m_ctx.hWnd, m_ctx.hAccelTable.get(), &msg)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
    }

    m_ctx.isShuttingDown = true;
    CleanupLoadingThread();

    if (FAILED(m_ctx.FinishPendingExport())) {
        MessageBoxW(nullptr, L"The image export or wallpaper update failed while closing Minimal Image Viewer.",
            L"Export Error", MB_OK | MB_ICONERROR);
    }
    m_ctx.DrainBackgroundTasks();
    DiscardDeviceResources();

    m_ctx.wicConverter = nullptr;
    m_ctx.wicConverterOriginal = nullptr;
    m_ctx.animationFrameMetadata.clear();
    m_ctx.animationFrameDelays.clear();
    m_ctx.writeFactory = nullptr;
    m_ctx.d2dFactory = nullptr;
    m_ctx.wicFactory = nullptr;

    return static_cast<int>(msg.wParam);
    }

int APIENTRY wWinMain(_In_ HINSTANCE hInstance, _In_opt_ HINSTANCE, _In_ LPWSTR lpCmdLine, _In_ int nCmdShow) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    ViewerApp app;
    return app.Run(hInstance, nCmdShow, lpCmdLine);
}
