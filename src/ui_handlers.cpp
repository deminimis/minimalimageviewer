#include "viewer.h"
#include "exif_utils.h"
#include <string>
#include <string_view>
#include <numeric>
#include <stdio.h>
#include <commctrl.h>

#pragma comment(lib, "comctl32.lib")

static constexpr struct {
    int command;
    StrId label;
    wchar_t icon;
} ToolbarActions[] = {
    { IDM_PREV_IMG, StrId::PrevImage, L'\uE72B' },
    { IDM_NEXT_IMG, StrId::NextImage, L'\uE72A' },
    { IDM_ZOOM_IN, StrId::ZoomIn, L'\uE8A3' },
    { IDM_ZOOM_OUT, StrId::ZoomOut, L'\uE71F' },
    { IDM_ROTATE_CW, StrId::RotateCW, L'\uE7AD' },
    { IDM_FIT_TO_WINDOW, StrId::FitToWindow, L'\uE9A6' },
};

void ViewerApp::UpdateToolbar(bool updateDpi) {
    const bool enabled = m_ctx.showToolbar && !m_ctx.hideContextMenu;
    if (m_toolbar && (!enabled || updateDpi)) {
        DestroyWindow(m_toolbar);
        m_toolbar = nullptr;
        m_toolbarIconFont.reset();
    }
    if (!enabled) return;

    const UINT dpi = GetDpiForWindow(m_ctx.hWnd);
    const int margin = MulDiv(8, dpi, 96);
    if (!m_toolbar) {
        INITCOMMONCONTROLSEX controls{ sizeof(controls), ICC_BAR_CLASSES };
        if (!InitCommonControlsEx(&controls)) return;
        m_toolbar = CreateWindowExW(0, TOOLBARCLASSNAMEW, Tr(StrId::ShowToolbar),
            WS_CHILD | WS_BORDER | TBSTYLE_FLAT | TBSTYLE_TOOLTIPS |
            CCS_NOPARENTALIGN | CCS_NORESIZE | CCS_NODIVIDER,
            0, 0, 0, 0, m_ctx.hWnd, nullptr, m_ctx.hInst, nullptr);
        if (!m_toolbar) return;

        m_toolbarIconFont.reset(CreateFontW(-MulDiv(16, dpi, 96), 0, 0, 0, FW_NORMAL,
            FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe MDL2 Assets"));
        SendMessageW(m_toolbar, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
        SendMessageW(m_toolbar, TB_SETEXTENDEDSTYLE, 0, TBSTYLE_EX_MIXEDBUTTONS);
        SendMessageW(m_toolbar, TB_SETMAXTEXTROWS, 0, 0);
        SendMessageW(m_toolbar, TB_SETBITMAPSIZE, 0, MAKELPARAM(MulDiv(28, dpi, 96), MulDiv(26, dpi, 96)));
        for (const auto& action : ToolbarActions) {
            TBBUTTON button{ I_IMAGENONE, action.command, TBSTATE_ENABLED, BTNS_BUTTON,
                {}, 0, reinterpret_cast<INT_PTR>(Tr(action.label)) };
            SendMessageW(m_toolbar, TB_ADDBUTTONSW, 1, reinterpret_cast<LPARAM>(&button));
        }
    }

    SIZE size{};
    SendMessageW(m_toolbar, TB_GETMAXSIZE, 0, reinterpret_cast<LPARAM>(&size));
    size.cx += 2 * GetSystemMetricsForDpi(SM_CXBORDER, dpi);
    size.cy += 2 * GetSystemMetricsForDpi(SM_CYBORDER, dpi);
    RECT client{};
    GetClientRect(m_ctx.hWnd, &client);
    const bool fits = size.cx <= client.right && size.cy + margin <= client.bottom;
    SetWindowPos(m_toolbar, nullptr, (client.right - size.cx) / 2, margin, size.cx, size.cy,
        SWP_NOZORDER | SWP_NOACTIVATE | (fits ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
}

static constexpr struct {
    const wchar_t* label;
    SIZE ratio;
} CropRatios[] = {
    { nullptr, { 0, 0 } },
    { nullptr, { 0, 0 } }, // Original
    { L"1:1", { 1, 1 } },
    { L"3:2", { 3, 2 } },
    { L"4:3", { 4, 3 } },
    { L"4:5", { 4, 5 } },
    { L"7:5", { 7, 5 } },
    { L"16:9", { 16, 9 } },
    { L"3:4", { 3, 4 } },
    { L"5:4", { 5, 4 } },
    { L"9:16", { 9, 16 } },
};

static constexpr UINT OriginalRatioIndex = 1;

static SIZE ReducedRatio(SIZE ratio) {
    const LONG divisor = std::gcd(ratio.cx, ratio.cy);
    return { ratio.cx / divisor, ratio.cy / divisor };
}

static UINT ReadCropPairs(const wchar_t* path, std::span<SIZE> pairs, bool fixed) {
    UINT count = 0;
    if (fixed) {
        pairs[count++] = { 1920, 1080 };
        pairs[count++] = { 512, 512 };
        pairs[count++] = { 1280, 720 };
    }
    wchar_t list[512];
    const DWORD length = GetPrivateProfileStringW(L"Crop", fixed ? L"FixedSizes" : L"CustomRatios",
        L"", list, ARRAYSIZE(list), path);
    // Don't treat a truncated final entry as a different ratio.
    if (length == ARRAYSIZE(list) - 1) {
        wchar_t* last = wcsrchr(list, L',');
        if (!last) return count;
        *last = 0;
    }
    wchar_t* context = nullptr;
    for (auto item = wcstok_s(list, L",", &context); item && count < pairs.size();
         item = wcstok_s(nullptr, L",", &context)) {
        auto number = [&]() -> LONG {
            item += wcsspn(item, L" \t");
            if (*item < L'0' || *item > L'9') return 0;
            const auto value = wcstoul(item, &item, 10);
            item += wcsspn(item, L" \t");
            return value <= LONG_MAX ? static_cast<LONG>(value) : 0;
        };
        const LONG x = number();
        if (!x || !*item || !wcschr(fixed ? L"xX×" : L":", *item)) continue;
        ++item;
        const LONG y = number();
        if (!y || *item) continue;
        const SIZE pair{ x, y };
        const SIZE key = fixed ? pair : ReducedRatio(pair);
        auto matches = [&](SIZE r) { return r.cx == key.cx && r.cy == key.cy; };
        bool duplicate = false;
        if (!fixed) for (const auto& preset : CropRatios) duplicate |= matches(preset.ratio);
        for (SIZE r : pairs.first(count)) duplicate |= matches(fixed ? r : ReducedRatio(r));
        if (!duplicate) pairs[count++] = pair;
    }
    return count;
}

static SIZE CropRatioAt(UINT index, std::span<const SIZE> customRatios) {
    return index < ARRAYSIZE(CropRatios) ? CropRatios[index].ratio
        : ReducedRatio(customRatios[index - ARRAYSIZE(CropRatios)]);
}

static SIZE SwapRatioIfRotated(SIZE ratio, int rotation) {
    if (rotation % 180 != 0) std::swap(ratio.cx, ratio.cy);
    return ratio;
}

void ViewerApp::StartAnimationTimer() {
    if (!m_ctx.isAnimated || m_ctx.isAnimationPaused || m_ctx.animationCompositePending || m_ctx.animationFrameDelays.empty() ||
        m_ctx.isLoading || IsIconic(m_ctx.hWnd)) return;

    m_ctx.animationDeadline = std::chrono::steady_clock::now() +
        std::chrono::milliseconds(m_ctx.animationFrameDelays[m_ctx.currentAnimationFrame]);
    ScheduleAnimationFrame();
}

void ViewerApp::StopAnimationTimer() {
    KillTimer(m_ctx.hWnd, ANIMATION_TIMER_ID);
    m_ctx.animationDeadline = {};
}

void ViewerApp::ScheduleAnimationFrame() {
    using namespace std::chrono;
    const auto remaining = ceil<milliseconds>(m_ctx.animationDeadline - steady_clock::now());
    const auto wait = std::max(remaining, milliseconds(USER_TIMER_MINIMUM));
    if (!SetTimer(m_ctx.hWnd, ANIMATION_TIMER_ID, static_cast<UINT>(wait.count()), nullptr)) {
        StopAnimationTimer();
    }
}

void ViewerApp::OnPaint(HWND hWnd) {
    PAINTSTRUCT ps{};
    HDC hdc = BeginPaint(hWnd, &ps);

    if (m_ctx.isInitialized) {
        Render();
    }

    EndPaint(hWnd, &ps);
}

void ViewerApp::StartRandomOrderAtCurrentImage() {
    if (m_ctx.isSlideshowActive && !m_ctx.playlistActive && !m_ctx.isLoading &&
        !m_ctx.directoryScanPending && m_ctx.currentSortCriteria == SortCriteria::Random &&
        m_ctx.currentImageIndex > 0) {
        std::swap(m_ctx.imageFiles.front(), m_ctx.imageFiles[m_ctx.currentImageIndex]);
        m_ctx.currentImageIndex = 0;
        if (m_ctx.showImageCounter) InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
    }
}

void ViewerApp::UpdateSlideshowTimer() {
    if (!m_ctx.isSlideshowActive || m_ctx.slideshowPaused) {
        KillTimer(m_ctx.hWnd, SLIDESHOW_TIMER_ID);
        return;
    }
    auto& seconds = m_ctx.slideshowIntervalSeconds;
    seconds = std::clamp(seconds, 1, MaxSlideshowSeconds);
    if (!SetTimer(m_ctx.hWnd, SLIDESHOW_TIMER_ID, seconds * 1000, nullptr))
        m_ctx.isSlideshowActive = false;
}

// A failed decode clears the displayed index. Keep the attempted position
// for navigation without enabling file actions on an undisplayed image.
static int NavigationOrigin(const AppContext& ctx) {
    const int index = (ctx.isLoading || ctx.currentImageIndex < 0) && ctx.pendingNavigationIndex >= 0
        ? ctx.pendingNavigationIndex : ctx.currentImageIndex;
    return static_cast<size_t>(index) < ctx.imageFiles.size() ? index : -1;
}

void ViewerApp::NavigateImage(int direction, bool allowWrap) {
    const int origin = NavigationOrigin(m_ctx);
    if (origin < 0) return;
    int size = static_cast<int>(m_ctx.imageFiles.size());
    int targetIndex = origin + direction;
    if (targetIndex < 0 || targetIndex >= size) {
        if (!allowWrap) {
            return;
        }
        targetIndex = (targetIndex + size) % size;
    }

    LoadImageAtIndex(targetIndex, direction < 0, targetIndex);
}

void ViewerApp::SetCropRatio(SIZE ratio, UINT width, UINT height, bool rotating) {
    auto& rect = m_ctx.cropRect;
    if (ratio.cx && HasCrop()) {
        const float ratioWidth = static_cast<float>(ratio.cx);
        const float ratioHeight = static_cast<float>(ratio.cy);
        float availableWidth = rect.right - rect.left;
        float availableHeight = rect.bottom - rect.top;
        // Preserve the selection size through quarter turns whenever it fits.
        if (rotating) {
            std::swap(availableWidth, availableHeight);
            availableWidth = std::min(availableWidth, static_cast<float>(width));
            availableHeight = std::min(availableHeight, static_cast<float>(height));
        }
        float units = std::min(availableWidth / ratioWidth, availableHeight / ratioHeight);
        if (!m_ctx.cropOriginalRatio) units = std::max(1.0f, std::floor(units));
        const float cropWidth = std::max(1.0f, std::round(units * ratioWidth));
        const float cropHeight = std::max(1.0f, std::round(units * ratioHeight));
        const float left = std::clamp(std::round((rect.left + rect.right - cropWidth) / 2), 0.0f, width - cropWidth);
        const float top = std::clamp(std::round((rect.top + rect.bottom - cropHeight) / 2), 0.0f, height - cropHeight);
        rect = D2D1::RectF(left, top, left + cropWidth, top + cropHeight);
    }
    m_ctx.cropRatio = ratio;
    m_ctx.cropRedoRect.reset();
}

void ViewerApp::HandleCommand(WORD cmd, std::span<const SIZE> customRatios) {
    if (m_ctx.isSelectingZoom) {
        ReleaseCapture();
        if (cmd == IDM_EXIT) return;
    }
    if (cmd >= IDM_CROP_RATIO_FIRST && cmd < IDM_CROP_RATIO_FIRST + ARRAYSIZE(CropRatios) + customRatios.size()) {
        UINT width, height;
        if (m_ctx.isLoading || m_ctx.isSelectingCropRect || !GetCropImageSize(width, height)) return;
        const UINT index = cmd - IDM_CROP_RATIO_FIRST;
        const bool original = index == OriginalRatioIndex;
        const auto ratio = original ? SIZE{ static_cast<LONG>(width), static_cast<LONG>(height) }
            : SwapRatioIfRotated(CropRatioAt(index, customRatios), m_ctx.rotationAngle);
        if (width < static_cast<UINT>(ratio.cx) || height < static_cast<UINT>(ratio.cy)) return;
        if (m_ctx.isCropMode && !m_ctx.fixedCropSize.cx && original == m_ctx.cropOriginalRatio &&
            ratio.cx == m_ctx.cropRatio.cx && ratio.cy == m_ctx.cropRatio.cy) return;

        m_ctx.fixedCropSize = {};
        m_ctx.cropOriginalRatio = original;
        SetCropRatio(ratio, width, height, false);
        m_ctx.isCropMode = true;
        SetCursor(LoadCursor(nullptr, IDC_CROSS));
        InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
        return;
    }

    switch (cmd) {
    case IDM_OPEN:          OpenFileAction(); break;
    case IDM_REFRESH:
        if (!m_ctx.imageFiles.empty() && m_ctx.currentImageIndex != -1) {
            if (m_ctx.playlistActive) {
                LoadImageAtIndex(m_ctx.currentImageIndex);
                break;
            }
            std::wstring currentFile = m_ctx.ImagePath(m_ctx.currentImageIndex);
            m_ctx.imageFiles.clear(); // force rescan 
            LoadImageFromFile(currentFile);
        }
        break;
    case IDM_COPY:
    case IDM_COPY_PATH:
    case IDM_COPY_FILENAME:
    case IDM_COPY_FOLDER:   HandleCopy(cmd); break;
    case IDM_PASTE:
        m_ctx.pasteRetryUntil = GetTickCount64() + 300;
        HandlePaste();
        break;
    case IDM_FIRST_IMG:
    case IDM_LAST_IMG:
    case IDM_PREV_10_IMG:
    case IDM_NEXT_10_IMG: {
        const int origin = NavigationOrigin(m_ctx);
        if (origin < 0) break;
        const int last = static_cast<int>(m_ctx.imageFiles.size()) - 1;
        int target;
        if (cmd == IDM_FIRST_IMG) target = 0;
        else if (cmd == IDM_LAST_IMG) target = last;
        else if (cmd == IDM_PREV_10_IMG) target = std::max(0, origin - 10);
        else target = origin >= last - 10 ? last : origin + 10;
        if (target != origin) LoadImageAtIndex(target, target < origin, target);
        break;
    }
    case IDM_NEXT_IMG:
    case IDM_PREV_IMG: {
        const int direction = cmd == IDM_NEXT_IMG ? 1 : -1;
        if (m_ctx.readingMode && m_ctx.isLoading) break;
        if (!m_ctx.readingFit || m_ctx.isCropMode || !StepReadingPage(direction)) {
            NavigateImage(direction, m_ctx.wrapAroundNavigation);
        }
        break;
    }
    case IDM_ZOOM_IN: {
        RECT cr; GetClientRect(m_ctx.hWnd, &cr);
        POINT centerPt = { (cr.right - cr.left) / 2, (cr.bottom - cr.top) / 2 };
        ZoomImage(1.25f, centerPt);
        break;
    }
    case IDM_ZOOM_OUT: {
        RECT cr; GetClientRect(m_ctx.hWnd, &cr);
        POINT centerPt = { (cr.right - cr.left) / 2, (cr.bottom - cr.top) / 2 };
        ZoomImage(0.8f, centerPt);
        break;
    }
    case IDM_ACTUAL_SIZE:   SetActualSize(); break;
    case IDM_ZOOM_200:      SetZoomLevel(2.0f); break;
    case IDM_ZOOM_300:      SetZoomLevel(3.0f); break;
    case IDM_FIT_TO_WINDOW: FitImageToWindow(); break;
    case IDM_SHOW_TOOLBAR:
        m_ctx.showToolbar = !m_ctx.showToolbar;
        UpdateToolbar();
        break;
    case IDM_TOGGLE_ZOOM:
        if (!m_ctx.readingFit && (m_ctx.zoomMode == ZoomMode::Fit || m_ctx.zoomMode == ZoomMode::Adaptive)) {
            SetActualSize();
        } else {
            FitImageToWindow();
        }
        break;
    case IDM_READING_MODE:
        if (m_ctx.readingMode) FitImageToWindow();
        else {
            m_ctx.readingMode = true;
            m_ctx.readingFit = true;
            FitReadingPage(ReadingPosition::Top);
        }
        break;
    case IDM_READING_STEP_25:  m_ctx.readingStepPercent = 25; break;
    case IDM_READING_STEP_50:  m_ctx.readingStepPercent = 50; break;
    case IDM_READING_STEP_75:  m_ctx.readingStepPercent = 75; break;
    case IDM_READING_STEP_80:  m_ctx.readingStepPercent = 80; break;
    case IDM_READING_STEP_90:  m_ctx.readingStepPercent = 90; break;
    case IDM_READING_STEP_100: m_ctx.readingStepPercent = 100; break;
    case IDM_FULLSCREEN:    ToggleFullScreen(); break;
    case IDM_BORDERLESS:
        if ((GetWindowLongW(m_ctx.hWnd, GWL_STYLE) & WS_CAPTION) == WS_CAPTION) {
            m_ctx.borderless = !m_ctx.borderless;
            SetWindowPos(m_ctx.hWnd, nullptr, 0, 0, 0, 0,
                SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
            WritePrivateProfileStringW(L"Settings", L"Borderless", m_ctx.borderless ? L"1" : L"0",
                m_ctx.settingsPath.c_str());
        }
        break;
    case IDM_RENAME_IMG:    RenameCurrentImage(); break;
    case IDM_DELETE_IMG:    DeleteCurrentImage(); break;
    case IDM_EXIT:
        if (m_ctx.isCropMode) HandleCommand(IDM_CROP);
        else SendMessage(m_ctx.hWnd, WM_CLOSE, 0, 0);
        break;
    case IDM_ROTATE_CW:     RotateImage(true); break;
    case IDM_ROTATE_CCW:    RotateImage(false); break;
    case IDM_FLIP:          FlipImage(); break;
    case IDM_CROP: {
        UINT width, height;
        if (!m_ctx.isCropMode && !GetCropImageSize(width, height)) break;
        ClearCrop();
        m_ctx.cropRatio = {};
        m_ctx.fixedCropSize = {};
        m_ctx.cropOriginalRatio = false;
        m_ctx.isCropMode = !m_ctx.isCropMode;
        SetCursor(LoadCursor(nullptr, m_ctx.isCropMode ? IDC_CROSS : IDC_ARROW));
        InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
        break;
    }
    case IDM_RESIZE:        ResizeImageAction(); break;
    case IDM_SAVE:          SaveImage(); break;
    case IDM_SAVE_AS:       SaveImageAs(); break;
    case IDM_SET_WALLPAPER: SetWallpaper(); break;
    case IDM_OPEN_WITH: {
        if (!CanUseCurrentFile()) break;
        const std::wstring filePath = m_ctx.loadingFilePath;
        const OPENASINFO openWith = { filePath.c_str(), nullptr, OAIF_EXEC };
        SHOpenWithDialog(m_ctx.hWnd, &openWith);
        break;
    }
    case IDM_OPEN_LOCATION: OpenFileLocationAction(); break;
    case IDM_EXTERNAL_EDITOR: OpenExternalEditor(); break;
    case IDM_PROPERTIES:    ShowImageProperties(); break;
    case IDM_IMAGE_DETAILS: ShowImageDetails(); break;
    case IDM_SLIDESHOW:
        m_ctx.isSlideshowActive = !m_ctx.isSlideshowActive;
        m_ctx.slideshowPaused = false;
        StartRandomOrderAtCurrentImage();
        UpdateSlideshowTimer();
        break;
    case IDM_PREFERENCES:   OpenPreferencesDialog(); break;
    case IDM_KEYBINDINGS:   OpenKeybindingsDialog(); break;
    case IDM_CUSTOM_ZOOM:   OpenZoomDialog(); break;
    case IDM_CONTEXT_MENU: {
        RECT rc;
        GetClientRect(m_ctx.hWnd, &rc);
        POINT pt = { (rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2 };
        ClientToScreen(m_ctx.hWnd, &pt);
        OnContextMenu(m_ctx.hWnd, pt);
        break;
    }

    case IDM_UNDO: {
        if (!m_ctx.isCropMode) break;
        const bool hasSelection = HasCrop();
        if (hasSelection || m_ctx.isSelectingCropRect) {
            const auto selection = m_ctx.cropRect;
            ClearCrop();
            if (hasSelection) m_ctx.cropRedoRect = selection;
            InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
        }
        break;
    }
    case IDM_REDO:
        if (m_ctx.isCropMode && m_ctx.cropRedoRect) {
            m_ctx.cropRect = *m_ctx.cropRedoRect;
            m_ctx.cropRedoRect.reset();
            InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
        }
        break;
    case IDM_CENTER_IMAGE:  CenterImage(true); break;
    case IDM_TOGGLE_OSD:
        m_ctx.isOsdVisible = !m_ctx.isOsdVisible;
        InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
        break;
    case IDM_PLAY_PAUSE:
        if (m_ctx.isSlideshowActive && !m_ctx.isLoading && m_ctx.animationFrameDelays.size() <= 1) {
            m_ctx.slideshowPaused = !m_ctx.slideshowPaused;
            UpdateSlideshowTimer();
            break;
        }
        if (m_ctx.animationFrameDelays.size() > 1) {
            if (!m_ctx.isAnimationPaused) {
                m_ctx.isAnimationPaused = true;
                StopAnimationTimer();
            }
            else {
                m_ctx.currentAnimationFrame = (m_ctx.currentAnimationFrame + 1) % m_ctx.animationFrameDelays.size();
                UpdateViewToCurrentFrame();
            }
        }
        break;
    case IDM_RESUME_ANIM:
        if (m_ctx.animationFrameDelays.size() > 1 && m_ctx.isAnimationPaused) {
            m_ctx.isAnimationPaused = false;
            StartAnimationTimer();
        }
        break;
    case IDM_ANIM_NEXT_FRAME:
        if (m_ctx.isAnimated && !m_ctx.animationFrameDelays.empty()) {
            const UINT frameCount = static_cast<UINT>(m_ctx.animationFrameDelays.size());

            m_ctx.isAnimationPaused = true;
            StopAnimationTimer();
            m_ctx.currentAnimationFrame = (m_ctx.currentAnimationFrame + 1) % frameCount;
            UpdateViewToCurrentFrame();
        }
        break;
    case IDM_ANIM_PREV_FRAME:
        if (m_ctx.isAnimated && !m_ctx.animationFrameDelays.empty()) {
            const UINT frameCount = static_cast<UINT>(m_ctx.animationFrameDelays.size());

            m_ctx.isAnimationPaused = true;
            StopAnimationTimer();
            m_ctx.currentAnimationFrame = (m_ctx.currentAnimationFrame + frameCount - 1) % frameCount;
            UpdateViewToCurrentFrame();
        }
        break;
    case IDM_ANIM_FIRST_FRAME:
        if (m_ctx.isAnimated && !m_ctx.animationFrameDelays.empty()) {
            m_ctx.isAnimationPaused = true;
            StopAnimationTimer();
            m_ctx.currentAnimationFrame = 0;
            UpdateViewToCurrentFrame();
        }
        break;
    case IDM_SORT_BY_NAME_ASC:
    case IDM_SORT_BY_NAME_DESC:
    case IDM_SORT_BY_DATE_ASC:
    case IDM_SORT_BY_DATE_DESC:
    case IDM_SORT_BY_SIZE_ASC:
    case IDM_SORT_BY_SIZE_DESC:
    case IDM_SORT_BY_CREATED_ASC:
    case IDM_SORT_BY_CREATED_DESC:
    case IDM_SORT_BY_EXTENSION_ASC:
    case IDM_SORT_BY_EXTENSION_DESC:
    case IDM_SORT_BY_RANDOM:
    {
        if (m_ctx.playlistActive) break;
        m_ctx.isSortAscending = cmd == IDM_SORT_BY_NAME_ASC || cmd == IDM_SORT_BY_DATE_ASC ||
            cmd == IDM_SORT_BY_SIZE_ASC || cmd == IDM_SORT_BY_CREATED_ASC || cmd == IDM_SORT_BY_EXTENSION_ASC ||
            cmd == IDM_SORT_BY_RANDOM;
        if (cmd == IDM_SORT_BY_NAME_ASC || cmd == IDM_SORT_BY_NAME_DESC) m_ctx.currentSortCriteria = SortCriteria::ByName;
        else if (cmd == IDM_SORT_BY_DATE_ASC || cmd == IDM_SORT_BY_DATE_DESC) m_ctx.currentSortCriteria = SortCriteria::ByDateModified;
        else if (cmd == IDM_SORT_BY_CREATED_ASC || cmd == IDM_SORT_BY_CREATED_DESC) m_ctx.currentSortCriteria = SortCriteria::ByDateCreated;
        else if (cmd == IDM_SORT_BY_EXTENSION_ASC || cmd == IDM_SORT_BY_EXTENSION_DESC) m_ctx.currentSortCriteria = SortCriteria::ByExtension;
        else if (cmd == IDM_SORT_BY_RANDOM) m_ctx.currentSortCriteria = SortCriteria::Random;
        else m_ctx.currentSortCriteria = SortCriteria::ByFileSize;

        // Keep the navigation indices stable until OnImageReady starts the scan.
        if (m_ctx.isLoading) m_ctx.directoryScanPending = true;
        else StartDirectoryScan();
        break;
    }
    }
}



void ViewerApp::OnContextMenu(HWND hWnd, POINT pt, bool cropMenu) {
    if (m_ctx.hideContextMenu) return;
    HMENU hMenu = CreatePopupMenu();

    auto addAction = [&](HMENU menu, UINT id, ActionID act, const wchar_t* text, UINT flags = MF_STRING) {
        std::wstring hk = GetHotkeyString(m_ctx.menuHotkeys[act]);
        std::wstring label = text;
        if (!hk.empty()) label += L"\t" + hk;
        AppendMenuW(menu, flags, id, label.c_str());
        };

    SIZE custom[16];
    const std::span<const SIZE> customRatios(custom, ReadCropPairs(m_ctx.settingsPath.c_str(), custom, false));
    SIZE sizes[19];
    const UINT sizeCount = ReadCropPairs(m_ctx.settingsPath.c_str(), sizes, true);
    UINT width = 0, height = 0;
    const bool canCrop = !m_ctx.isLoading && !m_ctx.isSelectingCropRect && GetCropImageSize(width, height);
    auto fits = [&](SIZE size) {
        return canCrop && !(m_ctx.isDownscaled && !m_ctx.wicStream) &&
            width >= static_cast<UINT>(size.cx) && height >= static_cast<UINT>(size.cy);
    };
    auto addFixedSizes = [&](HMENU menu) {
        HMENU submenu = CreatePopupMenu();
        for (UINT i = 0; i < sizeCount; ++i) {
            const SIZE size = SwapRatioIfRotated(sizes[i], m_ctx.rotationAngle);
            const bool selected = m_ctx.isCropMode && size.cx == m_ctx.fixedCropSize.cx && size.cy == m_ctx.fixedCropSize.cy;
            wchar_t label[40];
            swprintf_s(label, L"%ld × %ld", sizes[i].cx, sizes[i].cy);
            AppendMenuW(submenu, MF_STRING | (fits(size) ? MF_ENABLED : MF_GRAYED) | (selected ? MF_CHECKED : 0),
                IDM_CROP_SIZE_FIRST + i, label);
        }
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(submenu), Tr(StrId::FixedCropSize));
    };
    auto addCropRatios = [&](HMENU menu) {
        for (UINT i = 0; i < ARRAYSIZE(CropRatios) + customRatios.size(); ++i) {
            const auto ratio = SwapRatioIfRotated(CropRatioAt(i, customRatios), m_ctx.rotationAngle);
            const bool original = i == OriginalRatioIndex;
            const wchar_t* label;
            wchar_t buffer[96];
            if (i >= ARRAYSIZE(CropRatios)) {
                const SIZE display = customRatios[i - ARRAYSIZE(CropRatios)];
                swprintf_s(buffer, L"%ld:%ld", display.cx, display.cy);
                label = buffer;
            }
            else if (original) {
                label = Tr(StrId::CropOriginal);
                if (canCrop) {
                    const UINT divisor = std::gcd(width, height);
                    const SIZE display = SwapRatioIfRotated(
                        { static_cast<LONG>(width / divisor), static_cast<LONG>(height / divisor) }, m_ctx.rotationAngle);
                    swprintf_s(buffer, L"%s (%ld:%ld)", label, display.cx, display.cy);
                    label = buffer;
                }
            }
            else label = i ? CropRatios[i].label : Tr(StrId::CropFreeform);
            const bool enabled = canCrop && width >= static_cast<UINT>(ratio.cx) && height >= static_cast<UINT>(ratio.cy);
            const bool selected = m_ctx.isCropMode
                ? !m_ctx.fixedCropSize.cx && (m_ctx.cropOriginalRatio ? original : !original && ratio.cx == m_ctx.cropRatio.cx && ratio.cy == m_ctx.cropRatio.cy)
                : i == 0;
            AppendMenuW(menu, MF_STRING | (enabled ? MF_ENABLED : MF_GRAYED) | (selected ? MF_CHECKED : MF_UNCHECKED),
                IDM_CROP_RATIO_FIRST + i, label);
        }
    };

    auto showMenu = [&] {
        const int cmd = TrackPopupMenu(hMenu, TPM_RIGHTBUTTON | TPM_RETURNCMD, pt.x, pt.y, 0, hWnd, nullptr);
        DestroyMenu(hMenu);
        if (cmd >= IDM_CROP_SIZE_FIRST && static_cast<UINT>(cmd - IDM_CROP_SIZE_FIRST) < sizeCount) {
            const SIZE size = SwapRatioIfRotated(sizes[cmd - IDM_CROP_SIZE_FIRST], m_ctx.rotationAngle);
            if (m_ctx.isSelectingCropRect || !GetCropImageSize(width, height) || !fits(size)) return;
            if (m_ctx.isSelectingZoom) ReleaseCapture();
            const auto& rect = m_ctx.cropRect;
            const float cx = HasCrop() ? (rect.left + rect.right) / 2 : width / 2.0f;
            const float cy = HasCrop() ? (rect.top + rect.bottom) / 2 : height / 2.0f;
            m_ctx.cropRatio = {};
            m_ctx.cropOriginalRatio = false;
            m_ctx.fixedCropSize = size;
            m_ctx.cropRedoRect.reset();
            m_ctx.isCropMode = true;
            PlaceFixedCrop(cx - size.cx / 2.0f, cy - size.cy / 2.0f, width, height);
            InvalidateRect(hWnd, nullptr, FALSE);
        }
        else if (cmd > 0) HandleCommand(static_cast<WORD>(cmd), customRatios);
    };

    if (cropMenu) {
        addCropRatios(hMenu);
        addFixedSizes(hMenu);
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        addAction(hMenu, IDM_SAVE_AS, Act_SaveAs, Tr(StrId::SaveAs),
            HasCrop() && !m_ctx.isSelectingCropRect ? MF_STRING : MF_STRING | MF_GRAYED);
        addAction(hMenu, IDM_CROP, Act_Crop, Tr(StrId::ExitCrop));
        showMenu();
        return;
    }

    addAction(hMenu, IDM_OPEN, Act_Open, Tr(StrId::OpenImage));
    addAction(hMenu, IDM_REFRESH, Act_Refresh, Tr(StrId::Refresh));
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    const UINT copyFlags = m_ctx.loadingFilePath.empty() || m_ctx.loadingFilePath == L"Clipboard Image"
        ? MF_GRAYED : MF_STRING;
    addAction(hMenu, IDM_COPY, Act_Copy, Tr(StrId::Copy), copyFlags);
    addAction(hMenu, IDM_COPY_PATH, Act_CopyPath, Tr(StrId::CopyPath), copyFlags);
    addAction(hMenu, IDM_COPY_FILENAME, Act_CopyFilename, Tr(StrId::CopyFilename), copyFlags);
    addAction(hMenu, IDM_COPY_FOLDER, Act_CopyFolder, Tr(StrId::CopyFolder), copyFlags);
    addAction(hMenu, IDM_PASTE, Act_Paste, Tr(StrId::Paste));
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    addAction(hMenu, IDM_NEXT_IMG, Act_Next, Tr(StrId::NextImage));
    addAction(hMenu, IDM_PREV_IMG, Act_Prev, Tr(StrId::PrevImage));
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);

    HMENU hSortMenu = CreatePopupMenu();
    auto addSortItem = [&](UINT id, ActionID action, SortCriteria crit, bool asc, LPCWSTR text) {
        UINT flags = MF_STRING | ((m_ctx.currentSortCriteria == crit && m_ctx.isSortAscending == asc) ? MF_CHECKED : MF_UNCHECKED);
        addAction(hSortMenu, id, action, text, flags);
        };
    addSortItem(IDM_SORT_BY_NAME_ASC, Act_SortNameAsc, SortCriteria::ByName, true, Tr(StrId::SortNameAsc));
    addSortItem(IDM_SORT_BY_NAME_DESC, Act_SortNameDesc, SortCriteria::ByName, false, Tr(StrId::SortNameDesc));
    addSortItem(IDM_SORT_BY_DATE_ASC, Act_SortDateAsc, SortCriteria::ByDateModified, true, Tr(StrId::SortDateAsc));
    addSortItem(IDM_SORT_BY_DATE_DESC, Act_SortDateDesc, SortCriteria::ByDateModified, false, Tr(StrId::SortDateDesc));
    addSortItem(IDM_SORT_BY_SIZE_ASC, Act_SortSizeAsc, SortCriteria::ByFileSize, true, Tr(StrId::SortSizeAsc));
    addSortItem(IDM_SORT_BY_SIZE_DESC, Act_SortSizeDesc, SortCriteria::ByFileSize, false, Tr(StrId::SortSizeDesc));
    addSortItem(IDM_SORT_BY_CREATED_ASC, Act_SortCreatedAsc, SortCriteria::ByDateCreated, true, Tr(StrId::SortCreatedAsc));
    addSortItem(IDM_SORT_BY_CREATED_DESC, Act_SortCreatedDesc, SortCriteria::ByDateCreated, false, Tr(StrId::SortCreatedDesc));
    addSortItem(IDM_SORT_BY_EXTENSION_ASC, Act_SortExtensionAsc, SortCriteria::ByExtension, true, Tr(StrId::SortExtensionAsc));
    addSortItem(IDM_SORT_BY_EXTENSION_DESC, Act_SortExtensionDesc, SortCriteria::ByExtension, false, Tr(StrId::SortExtensionDesc));
    addSortItem(IDM_SORT_BY_RANDOM, Act_SortRandom, SortCriteria::Random, true, Tr(StrId::SortRandom));
    AppendMenuW(hMenu, MF_POPUP | (m_ctx.playlistActive ? MF_GRAYED : 0), (UINT_PTR)hSortMenu, Tr(StrId::SortBy));
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);

    HMENU hEditMenu = CreatePopupMenu();
    addAction(hEditMenu, IDM_ROTATE_CW, Act_RotateCW, Tr(StrId::RotateCW));
    addAction(hEditMenu, IDM_ROTATE_CCW, Act_RotateCCW, Tr(StrId::RotateCCW));
    addAction(hEditMenu, IDM_FLIP, Act_Flip, Tr(StrId::Flip));
    addAction(hEditMenu, IDM_CROP, Act_Crop, Tr(StrId::Crop));
    HMENU hCropRatioMenu = CreatePopupMenu();
    addCropRatios(hCropRatioMenu);
    AppendMenuW(hEditMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hCropRatioMenu), Tr(StrId::CropAspectRatio));
    addFixedSizes(hEditMenu);
    addAction(hEditMenu, IDM_RESIZE, Act_Resize, Tr(StrId::ResizeImage));
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hEditMenu, Tr(StrId::Edit));

    HMENU hViewMenu = CreatePopupMenu();
    addAction(hViewMenu, IDM_ZOOM_IN, Act_ZoomIn, Tr(StrId::ZoomIn));
    addAction(hViewMenu, IDM_ZOOM_OUT, Act_ZoomOut, Tr(StrId::ZoomOut));
    addAction(hViewMenu, IDM_ACTUAL_SIZE, Act_Actual, Tr(StrId::ActualSize));
    AppendMenuW(hViewMenu, MF_STRING, IDM_ZOOM_200, Tr(StrId::Zoom200));
    AppendMenuW(hViewMenu, MF_STRING, IDM_ZOOM_300, Tr(StrId::Zoom300));
    addAction(hViewMenu, IDM_FIT_TO_WINDOW, Act_Fit, Tr(StrId::FitToWindow));
    addAction(hViewMenu, IDM_TOGGLE_ZOOM, Act_ToggleZoom, Tr(StrId::ToggleZoom));
    AppendMenuW(hViewMenu, MF_STRING | (m_ctx.readingMode ? MF_CHECKED : MF_UNCHECKED),
        IDM_READING_MODE, Tr(StrId::ReadingMode));
    if (m_ctx.readingMode) {
        HMENU hReadingStep = CreatePopupMenu();
        const auto addStep = [&](UINT command, int percent, const wchar_t* label) {
            const UINT checked = m_ctx.readingStepPercent == percent ? MF_CHECKED : MF_UNCHECKED;
            AppendMenuW(hReadingStep, MF_STRING | checked, command, label);
        };
        addStep(IDM_READING_STEP_25, 25, L"25%");
        addStep(IDM_READING_STEP_50, 50, L"50%");
        addStep(IDM_READING_STEP_75, 75, L"75%");
        addStep(IDM_READING_STEP_80, 80, L"80%");
        addStep(IDM_READING_STEP_90, 90, L"90%");
        addStep(IDM_READING_STEP_100, 100, L"100%");
        AppendMenuW(hViewMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hReadingStep), Tr(StrId::ReadingScrollStep));
    }
    AppendMenuW(hViewMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hViewMenu, MF_STRING | (m_ctx.showToolbar ? MF_CHECKED : MF_UNCHECKED),
        IDM_SHOW_TOOLBAR, Tr(StrId::ShowToolbar));
    addAction(hViewMenu, IDM_FULLSCREEN, Act_Fullscreen, Tr(StrId::FullScreen));
    const bool hasWindowFrame = (GetWindowLongW(hWnd, GWL_STYLE) & WS_CAPTION) == WS_CAPTION;
    AppendMenuW(hViewMenu, MF_STRING | (hasWindowFrame ? MF_ENABLED : MF_GRAYED) |
        (m_ctx.borderless ? MF_CHECKED : MF_UNCHECKED), IDM_BORDERLESS, Tr(StrId::Borderless));
    std::wstring slideshow = Tr(StrId::ToggleSlideshow);
    if (m_ctx.isSlideshowActive) {
        slideshow += L" (" + std::to_wstring(m_ctx.slideshowIntervalSeconds) + L" s)";
        if (m_ctx.slideshowPaused) slideshow += L" ⏸";
    }
    addAction(hViewMenu, IDM_SLIDESHOW, Act_Slideshow, slideshow.c_str());
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hViewMenu, Tr(StrId::View));

    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    addAction(hMenu, IDM_SAVE, Act_Save, Tr(StrId::Save));
    addAction(hMenu, IDM_SAVE_AS, Act_SaveAs, Tr(StrId::SaveAs));
    AppendMenuW(hMenu, MF_STRING, IDM_SET_WALLPAPER, Tr(StrId::SetWallpaper));

    UINT locationFlags = CanUseCurrentFile() ? MF_STRING : MF_STRING | MF_GRAYED;
    AppendMenuW(hMenu, locationFlags, IDM_OPEN_WITH, Tr(StrId::OpenWith));
    AppendMenuW(hMenu, locationFlags, IDM_OPEN_LOCATION, Tr(StrId::OpenFileLocation));
    std::wstring imageDetails = Tr(StrId::ImageDetails);
    imageDetails += L'…';
    addAction(hMenu, IDM_IMAGE_DETAILS, Act_ImageDetails, imageDetails.c_str(),
        CanShowImageDetails() ? MF_STRING : MF_STRING | MF_GRAYED);
    AppendMenuW(hMenu, locationFlags, IDM_PROPERTIES, Tr(StrId::Properties));

    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    addAction(hMenu, IDM_PREFERENCES, Act_Preferences, Tr(StrId::Preferences));
    AppendMenuW(hMenu, MF_STRING, IDM_KEYBINDINGS, Tr(StrId::Keybindings));
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);

    addAction(hMenu, IDM_RENAME_IMG, Act_Rename, Tr(StrId::RenameImage), locationFlags);
    addAction(hMenu, IDM_DELETE_IMG, Act_Delete, Tr(StrId::DeleteImage), locationFlags);
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    addAction(hMenu, IDM_EXIT, Act_Exit, Tr(StrId::Exit));

    if (m_ctx.isSlideshowActive) {
        CheckMenuItem(hMenu, IDM_SLIDESHOW, MF_BYCOMMAND | MF_CHECKED);
    }

    showMenu();
}




LRESULT CALLBACK ViewerApp::StaticWndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    ViewerApp* pApp = nullptr;

    if (message == WM_NCCREATE) {
        CREATESTRUCT* pCreate = reinterpret_cast<CREATESTRUCT*>(lParam);
        pApp = reinterpret_cast<ViewerApp*>(pCreate->lpCreateParams);
        SetWindowLongPtr(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(pApp));
    }
    else {
        pApp = reinterpret_cast<ViewerApp*>(GetWindowLongPtr(hWnd, GWLP_USERDATA));
    }

    if (pApp) {
        return pApp->WndProc(hWnd, message, wParam, lParam);
    }
    return DefWindowProc(hWnd, message, wParam, lParam);
}

LRESULT ViewerApp::WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    static POINT dragStart = {};
    auto updateZoomRect = [&](POINT pt) {
        RECT client;
        GetClientRect(hWnd, &client);
        pt.x = std::clamp(pt.x, 0L, client.right);
        pt.y = std::clamp(pt.y, 0L, client.bottom);
        m_ctx.zoomRect = { std::min(dragStart.x, pt.x), std::min(dragStart.y, pt.y),
            std::max(dragStart.x, pt.x), std::max(dragStart.y, pt.y) };
        return client;
    };
    switch (message) {
    case WM_NCCALCSIZE:
        if (m_ctx.borderless && (GetWindowLongW(hWnd, GWL_STYLE) & WS_CAPTION) == WS_CAPTION) {
            RECT& client = wParam ? reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam)->rgrc[0]
                                  : *reinterpret_cast<RECT*>(lParam);
            if (IsZoomed(hWnd)) {
                // Keep the maximized client inside the work area, including on secondary monitors.
                MONITORINFO monitor{ sizeof(monitor) };
                if (GetMonitorInfoW(MonitorFromRect(&client, MONITOR_DEFAULTTONEAREST), &monitor)) {
                    IntersectRect(&client, &client, &monitor.rcWork);
                }
            }
            return 0;
        }
        return DefWindowProc(hWnd, message, wParam, lParam);
    case WM_APP_IO_READY:
        OnIoReady();
        break;
    case WM_APP_IMAGE_READY:
        OnImageReady(static_cast<AppContext::ImageLoadStatus>(wParam), static_cast<int>(lParam));
        break;
    case WM_APP_HIGH_RES_READY:
        FinishDetailDecode();
        InvalidateRect(hWnd, nullptr, FALSE);
        break;
    case WM_APP_DIR_READY:
        if (wParam) {
            if (m_ctx.directoryScanId == static_cast<int>(lParam)) {
                MessageBoxW(hWnd, L"Could not read the folder. There may not be enough memory or system resources.",
                    L"Folder Error", MB_OK | MB_ICONERROR);
            }
        } else OnDirReady((int)lParam);
        break;
    case WM_APP_IMAGE_LOADED:
        FinalizeImageLoad(true, static_cast<int>(wParam));
        break;
    case WM_APP_PNG_SAVE_FAILED:
        MessageBoxW(hWnd, L"Could not save the image. Check available memory and that the destination is writable, or choose a different filename.",
            L"Save Error", MB_OK | MB_ICONERROR);
        break;

    case WM_TIMER:
        if (wParam == IO_RECOVERY_TIMER_ID) {
            OnIoReady(true);
        }
        else if (wParam == ANIMATION_TIMER_ID) {
            using namespace std::chrono;
            if (m_ctx.animationDeadline == steady_clock::time_point{}) break;
            if (m_ctx.isLoading) {
                StopAnimationTimer();
                break;
            }

            std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
            const auto now = steady_clock::now();
            if (now < m_ctx.animationDeadline) {
                ScheduleAnimationFrame();
                break;
            }

            m_ctx.currentAnimationFrame = (m_ctx.currentAnimationFrame + 1) % m_ctx.animationFrameDelays.size();
            UpdateViewToCurrentFrame();
            if (m_ctx.animationCompositePending || m_ctx.isAnimationPaused) break;

            const auto delay = milliseconds(m_ctx.animationFrameDelays[m_ctx.currentAnimationFrame]);
            m_ctx.animationDeadline += delay;
            // Slow decoding must not create a run of overdue playback callbacks.
            const auto completed = steady_clock::now();
            if (m_ctx.animationDeadline <= completed) {
                m_ctx.animationDeadline = completed + delay;
            }
            ScheduleAnimationFrame();
        }
        else if (wParam == ANIMATION_COMPOSE_TIMER_ID) {
            KillTimer(hWnd, ANIMATION_COMPOSE_TIMER_ID);
            if (m_ctx.animationCompositePending && !m_ctx.isLoading) UpdateViewToCurrentFrame();
        }
        else if (wParam == LOADING_TIMER_ID) {
            const int failedSequence = m_ctx.failedImageLoadSequence.exchange(-1);
            if (failedSequence != -1) {
                OnImageReady(AppContext::ImageLoadStatus::JobFailed, failedSequence);
            }
            if (!m_ctx.isLoading) KillTimer(m_ctx.hWnd, LOADING_TIMER_ID);
            if (m_ctx.isLoading) {
                InvalidateRect(hWnd, nullptr, FALSE);
            }
        }
        else if (wParam == NAV_DEBOUNCE_TIMER_ID) {
            KillTimer(m_ctx.hWnd, NAV_DEBOUNCE_TIMER_ID);
            if (static_cast<size_t>(m_ctx.pendingNavIndex) < m_ctx.imageFiles.size()) {
                LoadImageAtIndex(m_ctx.pendingNavIndex, m_ctx.startAtEnd);
                m_ctx.pendingNavIndex = -1;
            }
        }
        else if (wParam == SLIDESHOW_TIMER_ID) {
            if (m_ctx.isSlideshowActive && !m_ctx.slideshowPaused && IsWindowEnabled(hWnd) &&
                !m_ctx.isLoading && !m_ctx.directoryScanPending) {
                if (m_ctx.currentImageIndex < 0 || m_ctx.imageFiles.size() < 2 ||
                    (!m_ctx.wrapAroundNavigation &&
                        m_ctx.currentImageIndex + 1 >= static_cast<int>(m_ctx.imageFiles.size())))
                    HandleCommand(IDM_SLIDESHOW);
                else NavigateImage(1, m_ctx.wrapAroundNavigation);
            }
        }
        else if (wParam == PASTE_RETRY_TIMER_ID && m_ctx.pasteRetryUntil) {
            HandlePaste();
        }
        
        else if (wParam == AUTO_REFRESH_TIMER_ID) {
            ProbeAutoRefresh();
        }
        break;
    case WM_DPICHANGED: {
        RECT* prcNewWindow = reinterpret_cast<RECT*>(lParam);
        SetWindowPos(hWnd, nullptr,
            prcNewWindow->left, prcNewWindow->top,
            prcNewWindow->right - prcNewWindow->left,
            prcNewWindow->bottom - prcNewWindow->top,
            SWP_NOZORDER | SWP_NOACTIVATE);

        // Update the DPI-dependent text format instead of dropping all device resources
        if (m_ctx.writeFactory) {
            float dpiScale = HIWORD(wParam) / 96.0f;
            m_ctx.textFormat = nullptr;
            m_ctx.osdLayout.Reset();

            wchar_t localeName[LOCALE_NAME_MAX_LENGTH] = {};
            if (!GetUserDefaultLocaleName(localeName, ARRAYSIZE(localeName))) {
                wcscpy_s(localeName, L"en-US");
            }

            if (SUCCEEDED(m_ctx.writeFactory->CreateTextFormat(
                L"Segoe UI",
                nullptr,
                DWRITE_FONT_WEIGHT_NORMAL,
                DWRITE_FONT_STYLE_NORMAL,
                DWRITE_FONT_STRETCH_NORMAL,
                14.0f * dpiScale,
                localeName,
                &m_ctx.textFormat)))
            {
                m_ctx.textFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
                m_ctx.textFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
            }
        }

        if (m_toolbar) UpdateToolbar(true);
        InvalidateRect(hWnd, nullptr, FALSE);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1; 
    case WM_PAINT:
        OnPaint(hWnd);
        break;
    case WM_COMMAND:
        HandleCommand(LOWORD(wParam));
        break;
    case WM_NOTIFY: {
        const auto* notification = reinterpret_cast<NMHDR*>(lParam);
        if (notification->hwndFrom != m_toolbar) break;
        if (notification->code == TBN_GETINFOTIPW) {
            auto* tip = reinterpret_cast<NMTBGETINFOTIPW*>(lParam);
            for (const auto& action : ToolbarActions) {
                if (action.command == tip->iItem) {
                    lstrcpynW(tip->pszText, Tr(action.label), tip->cchTextMax);
                    break;
                }
            }
        }
        if (notification->code == NM_CUSTOMDRAW) {
            auto& draw = reinterpret_cast<NMTBCUSTOMDRAW*>(lParam)->nmcd;
            if (draw.dwDrawStage == CDDS_PREPAINT) {
                FillRect(draw.hdc, &draw.rc, GetSysColorBrush(COLOR_BTNFACE));
                return CDRF_NOTIFYITEMDRAW;
            }
            if (draw.dwDrawStage == CDDS_ITEMPREPAINT) return CDRF_NOTIFYPOSTPAINT;
            if (draw.dwDrawStage == CDDS_ITEMPOSTPAINT && m_toolbarIconFont) {
                for (const auto& action : ToolbarActions) {
                    if (action.command != draw.dwItemSpec) continue;
                    HGDIOBJ font = SelectObject(draw.hdc, m_toolbarIconFont.get());
                    const int background = SetBkMode(draw.hdc, TRANSPARENT);
                    const COLORREF color = SetTextColor(draw.hdc, GetSysColor(COLOR_BTNTEXT));
                    DrawTextW(draw.hdc, &action.icon, 1, &draw.rc, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
                    SetTextColor(draw.hdc, color);
                    SetBkMode(draw.hdc, background);
                    SelectObject(draw.hdc, font);
                    break;
                }
            }
        }
        return CDRF_DODEFAULT;
    }
    case WM_XBUTTONDOWN: {
        WORD xButton = GET_XBUTTON_WPARAM(wParam);
        if (xButton != XBUTTON1 && xButton != XBUTTON2) break;
        const WORD cmd = xButton == XBUTTON1 ? m_ctx.mouse.xButton1 : m_ctx.mouse.xButton2;
        if (cmd) HandleCommand(cmd);
        return TRUE;
    }
    case WM_KEYDOWN:
        // Configured accelerators have already had first chance at F1.
        if (wParam == VK_F1 && GetKeyState(VK_CONTROL) >= 0 && GetKeyState(VK_SHIFT) >= 0) {
            if (!(lParam & (1L << 30))) ShowShortcutHelp(hWnd);
            return 0;
        }
        if (m_ctx.isSlideshowActive && (wParam == VK_UP || wParam == VK_DOWN) &&
            GetKeyState(VK_CONTROL) < 0 && GetKeyState(VK_SHIFT) >= 0) {
            auto& seconds = m_ctx.slideshowIntervalSeconds;
            seconds = std::clamp(seconds + (wParam == VK_UP ? 1 : -1), 1, MaxSlideshowSeconds);
            UpdateSlideshowTimer();
            return 0;
        }
        if (m_ctx.isSelectingZoom && wParam == VK_ESCAPE) {
            ReleaseCapture();
            return 0;
        }
        return DefWindowProc(hWnd, message, wParam, lParam);
    case WM_MOUSEWHEEL: {
        if (m_ctx.isSelectingZoom) return 0;
        const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
        if (delta == 0) break;

        const WORD keys = GET_KEYSTATE_WPARAM(wParam);
        const bool rightButtonDown = (keys & MK_RBUTTON) != 0;
        const bool plainWheel = keys == 0 && GetKeyState(VK_MENU) >= 0;
        if (rightButtonDown || (m_ctx.wheelNavigatesImages && plainWheel && !m_ctx.isCropMode)) {
            if (rightButtonDown) m_ctx.rightClickScrolled = true;
            HandleCommand(delta > 0 ? IDM_PREV_IMG : IDM_NEXT_IMG);
        }
        else {
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ScreenToClient(hWnd, &pt);
            ZoomImage(delta > 0 ? 1.1f : 0.9f, pt);
        }
        break;
    }
    case WM_MBUTTONUP:
        if (m_ctx.mouse.middleClick) HandleCommand(m_ctx.mouse.middleClick);
        break;
    case WM_RBUTTONDOWN: {
        m_ctx.rightClickScrolled = false; // Reset flag on fresh right-click
        break;
    }
    case WM_RBUTTONUP: {
        // Prevent context menu if we used right-click to cycle images
        if (m_ctx.rightClickScrolled) {
            m_ctx.rightClickScrolled = false;
            break;
        }

        if (m_ctx.isCropMode && (m_ctx.hideContextMenu || m_ctx.isSelectingCropRect)) {
            HandleCommand(IDM_CROP);
            break;
        }
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        ClientToScreen(hWnd, &pt);
        OnContextMenu(hWnd, pt, m_ctx.isCropMode);
        break;
    }
    case WM_DROPFILES:
        HandleDropFiles(reinterpret_cast<HDROP>(wParam));
        break;
    case WM_LBUTTONDBLCLK:
    case WM_LBUTTONDOWN: {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        if (!m_ctx.isCropMode && (wParam & MK_CONTROL) && (wParam & MK_SHIFT)) {
            UINT w, h;
            if (!m_ctx.isLoading && GetCurrentImageSize(&w, &h)) {
                dragStart = pt;
                updateZoomRect(pt);
                m_ctx.isSelectingZoom = true;
                SetCapture(hWnd);
                SetCursor(LoadCursor(nullptr, IDC_CROSS));
            }
            break;
        }
        if (message == WM_LBUTTONDOWN && (wParam & MK_CONTROL) && m_ctx.borderless &&
            (GetWindowLongW(hWnd, GWL_STYLE) & WS_CAPTION) == WS_CAPTION) {
            SendMessageW(hWnd, WM_NCLBUTTONDOWN, HTCAPTION, GetMessagePos());
            return 0;
        }
        if (m_ctx.isCropMode) {
            if (wParam & MK_SHIFT) {
                m_ctx.isDraggingImage = true;
                dragStart = pt;
                SetCapture(hWnd);
            }
            else {
                StartCropDrag(pt);
            }
        }
        else {
            RECT rc; GetClientRect(hWnd, &rc);
            int width = rc.right - rc.left;

            // Check for left/right 8% navigation clicks
            if (!m_ctx.imageFiles.empty() && width > 0 && pt.x < width * 0.08) {
                HandleCommand(IDM_PREV_IMG);
            }
            else if (!m_ctx.imageFiles.empty() && width > 0 && pt.x > width * 0.92) {
                HandleCommand(IDM_NEXT_IMG);
            }
            else if (message == WM_LBUTTONDBLCLK) {
                const WORD cmd = (wParam & MK_CONTROL) ? m_ctx.mouse.ctrlDoubleClick : m_ctx.mouse.doubleClick;
                if (cmd) HandleCommand(cmd);
            }
            else {
                UINT w = 0, h = 0;
                if (GetCurrentImageSize(&w, &h)) {
                    m_ctx.isDraggingImage = true;
                    dragStart = pt;
                    SetCapture(hWnd);
                    SetCursor(LoadCursor(nullptr, IDC_HAND));
                }
            }
        }
        break;
    }
    case WM_LBUTTONUP:
        if (m_ctx.isSelectingZoom) {
            const auto client = updateZoomRect({ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) });
            const auto rect = m_ctx.zoomRect;
            ReleaseCapture();
            const float width = float(rect.right - rect.left);
            const float height = float(rect.bottom - rect.top);
            if (width < GetSystemMetrics(SM_CXDRAG) || height < GetSystemMetrics(SM_CYDRAG)) break;

            // Center the selection using the actual scale, even at the zoom limit.
            const float fit = std::min(client.right / width, client.bottom / height);
            const float zoom = std::min(100.0f, m_ctx.zoomFactor * fit);
            const float scale = zoom / m_ctx.zoomFactor;
            const float x = m_ctx.offsetX + (client.right - rect.left - rect.right) * 0.5f;
            const float y = m_ctx.offsetY + (client.bottom - rect.top - rect.bottom) * 0.5f;
            SetZoomLevel(zoom);
            m_ctx.offsetX = x * scale;
            m_ctx.offsetY = y * scale;
        }
        else if (m_ctx.isSelectingCropRect) {
            UpdateCropDrag({ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) });
            m_ctx.isSelectingCropRect = false;
            ReleaseCapture();
            InvalidateRect(hWnd, nullptr, FALSE);
        }
        else if (m_ctx.isDraggingImage) {
            m_ctx.isDraggingImage = false;
            ReleaseCapture();
        }
        break;
    case WM_MOUSEMOVE: {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        if (m_ctx.isSelectingZoom) {
            updateZoomRect(pt);
            InvalidateRect(hWnd, nullptr, FALSE);
        }
        else if (m_ctx.isSelectingCropRect) {
            UpdateCropDrag(pt);
            InvalidateRect(hWnd, nullptr, FALSE);
        }
        else if (m_ctx.isDraggingImage) {
            m_ctx.offsetX += (pt.x - dragStart.x);
            m_ctx.offsetY += (pt.y - dragStart.y);
            dragStart = pt;
            InvalidateRect(hWnd, nullptr, FALSE);
        }
        break;
    }
    case WM_CAPTURECHANGED:
        if (m_ctx.isSelectingZoom || m_ctx.isSelectingCropRect || m_ctx.isDraggingImage) {
            m_ctx.isSelectingZoom = false;
            m_ctx.isSelectingCropRect = false;
            m_ctx.isDraggingImage = false;
            InvalidateRect(hWnd, nullptr, FALSE);
        }
        break;
    case WM_SETCURSOR: {
        if (LOWORD(lParam) == HTCLIENT) {
            if (m_ctx.isDraggingImage || (m_ctx.isCropMode && !m_ctx.isSelectingCropRect && GetKeyState(VK_SHIFT) < 0)) {
                SetCursor(LoadCursor(nullptr, IDC_HAND));
                return TRUE;
            }
            if (m_ctx.isCropMode) {
                POINT pt;
                if (!m_ctx.isSelectingCropRect) {
                    auto cursor = GetCursorPos(&pt) && ScreenToClient(hWnd, &pt) ? CropCursorAt(pt) : IDC_CROSS;
                    SetCursor(LoadCursor(nullptr, cursor));
                }
                return TRUE;
            }

            // Check if over 8% navigation zones
            POINT pt;
            GetCursorPos(&pt);
            ScreenToClient(hWnd, &pt);
            RECT rc;
            GetClientRect(hWnd, &rc);
            int width = rc.right - rc.left;

            if (!m_ctx.imageFiles.empty() && width > 0 && (pt.x < width * 0.08 || pt.x > width * 0.92)) {
                SetCursor(LoadCursor(nullptr, IDC_HAND));
                return TRUE;
            }
        }
        return DefWindowProc(hWnd, message, wParam, lParam);
    }
    case WM_COPYDATA: {
        const auto* data = reinterpret_cast<const COPYDATASTRUCT*>(lParam);
        // Allow the terminator and optional surrounding quotes within the loader's path limit.
        if (!data || data->dwData != 1 || !data->lpData ||
            data->cbData < 2 * sizeof(wchar_t) || data->cbData > (MAX_PATH + 2) * sizeof(wchar_t) ||
            data->cbData % sizeof(wchar_t) != 0) {
            return FALSE;
        }

        std::wstring_view path(static_cast<const wchar_t*>(data->lpData), data->cbData / sizeof(wchar_t));
        if (path.find(L'\0') != path.size() - 1) return FALSE;
        path.remove_suffix(1);
        if (path.size() >= 2 && path.front() == L'"' && path.back() == L'"') {
            path.remove_prefix(1);
            path.remove_suffix(1);
        }
        if (path.empty() || path.size() >= MAX_PATH) return FALSE;

        LoadImageFromFile(std::wstring(path));
        return TRUE;
    }
    case WM_SIZE:
        if (m_ctx.renderTarget) {
            if (wParam == SIZE_MINIMIZED) {
                StopAnimationTimer();
            }
            else {
                if (m_ctx.swapChain) {
                    m_ctx.renderTarget->SetTarget(nullptr);
                    HRESULT hr = m_ctx.swapChain->ResizeBuffers(0, LOWORD(lParam), HIWORD(lParam), DXGI_FORMAT_UNKNOWN, 0);
                    ComPtr<IDXGISurface> backBuffer;
                    if (SUCCEEDED(hr)) hr = m_ctx.swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
                    D2D1_BITMAP_PROPERTIES1 bmpProps = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
                    ComPtr<ID2D1Bitmap1> targetBmp;
                    if (SUCCEEDED(hr)) hr = m_ctx.renderTarget->CreateBitmapFromDxgiSurface(backBuffer.Get(), &bmpProps, &targetBmp);
                    if (SUCCEEDED(hr)) {
                        m_ctx.renderTarget->SetTarget(targetBmp.Get());
                    }
                    else {
                        DiscardDeviceResources();
                        InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
                    }
                }
                if (m_ctx.isAnimated) StartAnimationTimer();
            }
        }
        if (wParam != SIZE_MINIMIZED) {
            UpdateZoomOnResize();
            if (m_toolbar) UpdateToolbar();
        }
        break;
    case WM_DESTROY:
        m_ctx.isShuttingDown = true;
        {
            std::lock_guard lock(m_ctx.ioState->mutex);
            m_ctx.ioState->window = nullptr;
        }
        if (m_ctx.detailDecode) {
            std::lock_guard lock(m_ctx.detailDecode->mutex);
            m_ctx.detailDecode->notifyWindow = nullptr;
        }
        KillTimer(m_ctx.hWnd, AUTO_REFRESH_TIMER_ID);
        KillTimer(m_ctx.hWnd, IO_RECOVERY_TIMER_ID);
        if (m_ctx.hDetailsDialog) EndDialog(m_ctx.hDetailsDialog, IDCANCEL);
        if (!m_ctx.isFullScreen) {
            m_ctx.windowPlacement.length = sizeof(WINDOWPLACEMENT);
            GetWindowPlacement(m_ctx.hWnd, &m_ctx.windowPlacement);
        }
        if (!m_ctx.independentLaunch) {
            WriteSettings(m_ctx.settingsPath, m_ctx.windowPlacement, m_ctx.startFullScreen, m_ctx.alwaysOnTop);
        }
        CleanupLoadingThread();
        PostQuitMessage(0);
        break;
    default:
        return DefWindowProc(hWnd, message, wParam, lParam);
    }
    return 0;
}

