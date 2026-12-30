#include "viewer.h"
#include "exif_utils.h"
#include <string>
#include <stdio.h>
#include <commctrl.h>

#pragma comment(lib, "comctl32.lib")

static constexpr struct {
    const wchar_t* label;
    SIZE ratio;
} CropRatios[] = {
    { nullptr, { 0, 0 } },
    { L"1:1", { 1, 1 } },
    { L"4:3", { 4, 3 } },
    { L"3:4", { 3, 4 } },
    { L"4:5", { 4, 5 } },
    { L"5:4", { 5, 4 } },
    { L"16:9", { 16, 9 } },
    { L"9:16", { 9, 16 } },
};

static SIZE CropRatioInSource(SIZE ratio, int rotation) {
    if (rotation % 180 != 0) std::swap(ratio.cx, ratio.cy);
    return ratio;
}

void ViewerApp::StartAnimationTimer() {
    if (!m_ctx.isAnimated || m_ctx.isAnimationPaused || m_ctx.animationFrameDelays.empty() ||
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

void ViewerApp::NavigateImage(int direction, bool allowWrap) {
    if (m_ctx.imageFiles.empty() || m_ctx.currentImageIndex == -1) {
        return;
    }

    int size = static_cast<int>(m_ctx.imageFiles.size());
    int targetIndex = m_ctx.currentImageIndex + direction;
    if (targetIndex < 0 || targetIndex >= size) {
        if (!allowWrap) {
            return;
        }
        targetIndex = (targetIndex + size) % size;
    }

    m_ctx.currentImageIndex = targetIndex;
    std::wstring title = PathFindFileNameW(m_ctx.imageFiles[targetIndex].c_str());
    title += L"  [Loading...] - Minimal Image Viewer v2.0.7";
    SetWindowTextW(m_ctx.hWnd, title.c_str());
    LoadImageFromFile(m_ctx.imageFiles[targetIndex], direction < 0);
}

void ViewerApp::HandleCommand(WORD cmd) {
    if (cmd >= IDM_CROP_RATIO_FIRST && cmd < IDM_CROP_RATIO_FIRST + ARRAYSIZE(CropRatios)) {
        UINT width, height;
        if (m_ctx.isLoading || m_ctx.isSelectingCropRect || !GetCropImageSize(width, height)) return;
        const auto ratio = CropRatioInSource(CropRatios[cmd - IDM_CROP_RATIO_FIRST].ratio, m_ctx.rotationAngle);
        if (width < static_cast<UINT>(ratio.cx) || height < static_cast<UINT>(ratio.cy)) return;
        if (m_ctx.isCropMode && ratio.cx == m_ctx.cropRatio.cx && ratio.cy == m_ctx.cropRatio.cy) return;

        auto& rect = m_ctx.cropRect;
        if (ratio.cx && HasCrop()) {
            const float ratioWidth = static_cast<float>(ratio.cx);
            const float ratioHeight = static_cast<float>(ratio.cy);
            const float units = std::max(1.0f, std::floor(std::min(
                (rect.right - rect.left) / ratioWidth, (rect.bottom - rect.top) / ratioHeight)));
            const float cropWidth = units * ratioWidth;
            const float cropHeight = units * ratioHeight;
            const float left = std::clamp(std::round((rect.left + rect.right - cropWidth) / 2), 0.0f, width - cropWidth);
            const float top = std::clamp(std::round((rect.top + rect.bottom - cropHeight) / 2), 0.0f, height - cropHeight);
            rect = D2D1::RectF(left, top, left + cropWidth, top + cropHeight);
        }
        m_ctx.cropRatio = ratio;
        m_ctx.cropRedoRect.reset();
        m_ctx.isCropMode = true;
        SetCursor(LoadCursor(nullptr, IDC_CROSS));
        InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
        return;
    }

    switch (cmd) {
    case IDM_OPEN:          OpenFileAction(); break;
    case IDM_REFRESH:
        if (!m_ctx.imageFiles.empty() && m_ctx.currentImageIndex != -1) {
            std::wstring currentFile = m_ctx.imageFiles[m_ctx.currentImageIndex];
            m_ctx.imageFiles.clear(); // force rescan 
            LoadImageFromFile(currentFile);
        }
        break;
    case IDM_COPY:          HandleCopy(); break;
    case IDM_PASTE:
        m_ctx.pasteRetryUntil = GetTickCount64() + 300;
        HandlePaste();
        break;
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
        if (m_ctx.currentImageIndex == -1) break;
        const std::wstring filePath = m_ctx.loadingFilePath;
        const OPENASINFO openWith = { filePath.c_str(), nullptr, OAIF_EXEC };
        SHOpenWithDialog(m_ctx.hWnd, &openWith);
        break;
    }
    case IDM_OPEN_LOCATION: OpenFileLocationAction(); break;
    case IDM_PROPERTIES:    ShowImageProperties(); break;
    case IDM_SLIDESHOW:
        m_ctx.isSlideshowActive = !m_ctx.isSlideshowActive;
        if (m_ctx.isSlideshowActive) {
            SetTimer(m_ctx.hWnd, SLIDESHOW_TIMER_ID, std::max(1, m_ctx.slideshowIntervalSeconds) * 1000, nullptr);
        }
        else {
            KillTimer(m_ctx.hWnd, SLIDESHOW_TIMER_ID);
        }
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
    {
        std::wstring currentFile;
        if (m_ctx.currentImageIndex >= 0 && m_ctx.currentImageIndex < static_cast<int>(m_ctx.imageFiles.size())) {
            currentFile = m_ctx.imageFiles[m_ctx.currentImageIndex];
        }

        m_ctx.isSortAscending = (cmd == IDM_SORT_BY_NAME_ASC || cmd == IDM_SORT_BY_DATE_ASC || cmd == IDM_SORT_BY_SIZE_ASC);
        if (cmd == IDM_SORT_BY_NAME_ASC || cmd == IDM_SORT_BY_NAME_DESC) m_ctx.currentSortCriteria = SortCriteria::ByName;
        else if (cmd == IDM_SORT_BY_DATE_ASC || cmd == IDM_SORT_BY_DATE_DESC) m_ctx.currentSortCriteria = SortCriteria::ByDateModified;
        else m_ctx.currentSortCriteria = SortCriteria::ByFileSize;

        if (!m_ctx.currentDirectory.empty()) {
            m_ctx.imageFiles.clear();
            LoadImageFromFile(currentFile);
        }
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

    auto addCropRatios = [&](HMENU menu) {
        UINT width, height;
        const bool canCrop = !m_ctx.isLoading && !m_ctx.isSelectingCropRect && GetCropImageSize(width, height);
        for (UINT i = 0; i < ARRAYSIZE(CropRatios); ++i) {
            const auto& preset = CropRatios[i];
            const auto ratio = CropRatioInSource(preset.ratio, m_ctx.rotationAngle);
            const bool enabled = canCrop && width >= static_cast<UINT>(ratio.cx) && height >= static_cast<UINT>(ratio.cy);
            const bool selected = m_ctx.isCropMode
                ? ratio.cx == m_ctx.cropRatio.cx && ratio.cy == m_ctx.cropRatio.cy
                : i == 0;
            AppendMenuW(menu, MF_STRING | (enabled ? MF_ENABLED : MF_GRAYED) | (selected ? MF_CHECKED : MF_UNCHECKED),
                IDM_CROP_RATIO_FIRST + i, preset.label ? preset.label : Tr(StrId::CropFreeform));
        }
    };

    auto showMenu = [&] {
        const int cmd = TrackPopupMenu(hMenu, TPM_RIGHTBUTTON | TPM_RETURNCMD, pt.x, pt.y, 0, hWnd, nullptr);
        DestroyMenu(hMenu);
        if (cmd > 0) HandleCommand(static_cast<WORD>(cmd));
    };

    if (cropMenu) {
        addCropRatios(hMenu);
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
    addAction(hMenu, IDM_COPY, Act_Copy, Tr(StrId::Copy));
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
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hSortMenu, Tr(StrId::SortBy));
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);

    HMENU hEditMenu = CreatePopupMenu();
    addAction(hEditMenu, IDM_ROTATE_CW, Act_RotateCW, Tr(StrId::RotateCW));
    addAction(hEditMenu, IDM_ROTATE_CCW, Act_RotateCCW, Tr(StrId::RotateCCW));
    addAction(hEditMenu, IDM_FLIP, Act_Flip, Tr(StrId::Flip));
    addAction(hEditMenu, IDM_CROP, Act_Crop, Tr(StrId::Crop));
    HMENU hCropRatioMenu = CreatePopupMenu();
    addCropRatios(hCropRatioMenu);
    AppendMenuW(hEditMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hCropRatioMenu), Tr(StrId::CropAspectRatio));
    addAction(hEditMenu, IDM_RESIZE, Act_Resize, Tr(StrId::ResizeImage));
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hEditMenu, Tr(StrId::Edit));

    HMENU hViewMenu = CreatePopupMenu();
    addAction(hViewMenu, IDM_ZOOM_IN, Act_ZoomIn, Tr(StrId::ZoomIn));
    addAction(hViewMenu, IDM_ZOOM_OUT, Act_ZoomOut, Tr(StrId::ZoomOut));
    addAction(hViewMenu, IDM_ACTUAL_SIZE, Act_Actual, Tr(StrId::ActualSize));
    AppendMenuW(hViewMenu, MF_STRING, IDM_ZOOM_200, Tr(StrId::Zoom200));
    AppendMenuW(hViewMenu, MF_STRING, IDM_ZOOM_300, Tr(StrId::Zoom300));
    addAction(hViewMenu, IDM_FIT_TO_WINDOW, Act_Fit, Tr(StrId::FitToWindow));
    addAction(hViewMenu, IDM_TOGGLE_ZOOM, Act_ToggleZoom, L"Toggle Fit / Actual Size");
    AppendMenuW(hViewMenu, MF_STRING | (m_ctx.readingMode ? MF_CHECKED : MF_UNCHECKED),
        IDM_READING_MODE, L"Reading Mode");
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
        AppendMenuW(hViewMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hReadingStep), L"Reading Scroll Step");
    }
    AppendMenuW(hViewMenu, MF_SEPARATOR, 0, nullptr);
    addAction(hViewMenu, IDM_FULLSCREEN, Act_Fullscreen, Tr(StrId::FullScreen));
    const bool hasWindowFrame = (GetWindowLongW(hWnd, GWL_STYLE) & WS_CAPTION) == WS_CAPTION;
    AppendMenuW(hViewMenu, MF_STRING | (hasWindowFrame ? MF_ENABLED : MF_GRAYED) |
        (m_ctx.borderless ? MF_CHECKED : MF_UNCHECKED), IDM_BORDERLESS, Tr(StrId::Borderless));
    addAction(hViewMenu, IDM_SLIDESHOW, Act_Slideshow, Tr(StrId::ToggleSlideshow));
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hViewMenu, Tr(StrId::View));

    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    addAction(hMenu, IDM_SAVE, Act_Save, Tr(StrId::Save));
    addAction(hMenu, IDM_SAVE_AS, Act_SaveAs, Tr(StrId::SaveAs));
    AppendMenuW(hMenu, MF_STRING, IDM_SET_WALLPAPER, Tr(StrId::SetWallpaper));

    UINT locationFlags = (m_ctx.currentImageIndex != -1) ? MF_STRING : MF_STRING | MF_GRAYED;
    AppendMenuW(hMenu, locationFlags, IDM_OPEN_WITH, Tr(StrId::OpenWith));
    AppendMenuW(hMenu, locationFlags, IDM_OPEN_LOCATION, Tr(StrId::OpenFileLocation));
    AppendMenuW(hMenu, locationFlags, IDM_PROPERTIES, Tr(StrId::Properties));

    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    addAction(hMenu, IDM_PREFERENCES, Act_Preferences, Tr(StrId::Preferences));
    AppendMenuW(hMenu, MF_STRING, IDM_KEYBINDINGS, Tr(StrId::Keybindings));
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);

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
    case WM_APP_IMAGE_READY:
        OnImageReady(wParam != 0, (int)lParam);
        break;
    case WM_APP_DIR_READY:
        OnDirReady((int)lParam);
        break;
    case WM_APP_IMAGE_LOADED:
        FinalizeImageLoad(true, static_cast<int>(wParam));
        break;
    case WM_APP_PNG_SAVE_FAILED:
        MessageBoxW(hWnd, L"Could not save the PNG copy. Check that the destination is writable or choose a different filename.",
            L"Save Error", MB_OK | MB_ICONERROR);
        break;
    case WM_APP_IMAGE_LOAD_FAILED:
        if (lParam != 0 && m_ctx.loadSequenceId != static_cast<int>(lParam)) break;
        FinalizeImageLoad(false, -1);
        if (lParam != 0 && PathMatchSpecW(m_ctx.loadingFilePath.c_str(), CAMERA_RAW_FILE_PATTERNS)) {
            if (MessageBoxW(hWnd,
                L"Could not open this camera RAW file. Try installing or updating Microsoft's Raw Image Extension. "
                L"Support depends on the camera model and RAW settings.\n\nOpen Raw Image Extension in the Microsoft Store?",
                L"RAW Image Codec Help", MB_YESNO | MB_ICONINFORMATION) == IDYES) {
                ShellExecuteW(nullptr, L"open", L"ms-windows-store://pdp/?ProductId=9NCTDW2W1BH8", nullptr, nullptr, SW_SHOW);
            }
        }
        break;

    case WM_TIMER:
        if (wParam == ANIMATION_TIMER_ID) {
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
            const auto delay = milliseconds(m_ctx.animationFrameDelays[m_ctx.currentAnimationFrame]);
            // Keep deadlines aligned through timer jitter. Reset after a long stall.
            constexpr auto maxLateness = milliseconds(100);
            if (now - m_ctx.animationDeadline >= maxLateness) {
                m_ctx.animationDeadline = now;
            }
            m_ctx.animationDeadline += delay;
            ScheduleAnimationFrame();

            m_ctx.currentAnimatedConverter = GetCompositedAnimationFrame(m_ctx.currentAnimationFrame);
            m_ctx.wicConverterOriginal = m_ctx.currentAnimatedConverter;
            m_ctx.wicConverter = m_ctx.currentAnimatedConverter;
            m_ctx.d2dBitmap = nullptr; // Force D2D recreation

            UpdateWindowTitle();
            InvalidateRect(hWnd, nullptr, FALSE);
        }
        else if (wParam == LOADING_TIMER_ID) {
            KillTimer(m_ctx.hWnd, LOADING_TIMER_ID);
            if (m_ctx.isLoading) {
                InvalidateRect(hWnd, nullptr, FALSE);
            }
        }
        else if (wParam == NAV_DEBOUNCE_TIMER_ID) {
            KillTimer(m_ctx.hWnd, NAV_DEBOUNCE_TIMER_ID);
            if (m_ctx.pendingNavIndex != -1 && m_ctx.pendingNavIndex < m_ctx.imageFiles.size()) {
                LoadImageFromFile(m_ctx.imageFiles[m_ctx.pendingNavIndex].c_str(), m_ctx.startAtEnd);
                m_ctx.pendingNavIndex = -1;
            }
        }
        else if (wParam == SLIDESHOW_TIMER_ID) {
            if (m_ctx.isSlideshowActive) {
                NavigateImage(1, true);
            }
        }
        else if (wParam == PASTE_RETRY_TIMER_ID && m_ctx.pasteRetryUntil) {
            HandlePaste();
        }
        
        else if (wParam == AUTO_REFRESH_TIMER_ID) {
            if (m_ctx.isAutoRefresh && !m_ctx.isLoading && !m_ctx.imageFiles.empty() && m_ctx.currentImageIndex >= 0) {
                const std::wstring& currentFile = m_ctx.imageFiles[m_ctx.currentImageIndex];
                WIN32_FILE_ATTRIBUTE_DATA fad;
                if (GetFileAttributesExW(currentFile.c_str(), GetFileExInfoStandard, &fad)) {
                    if (CompareFileTime(&fad.ftLastWriteTime, &m_ctx.lastWriteTime) > 0) {
                        // verify file is not locked
                        HANDLE hFile = CreateFileW(currentFile.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
                        if (hFile != INVALID_HANDLE_VALUE) {
                            CloseHandle(hFile);
                            m_ctx.preserveView = true;
                            m_ctx.imageFiles.clear(); // force directory rescan
                            LoadImageFromFile(currentFile);
                        }
                    }
                }
            }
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
    case WM_XBUTTONDOWN: {
        WORD xButton = GET_XBUTTON_WPARAM(wParam);
        if (xButton == XBUTTON1) { // Standard Back button
            HandleCommand(IDM_PREV_IMG);
            return TRUE;
        }
        else if (xButton == XBUTTON2) { // Standard Forward button
            HandleCommand(IDM_NEXT_IMG);
            return TRUE;
        }
        break;
    }
    case WM_MOUSEWHEEL: {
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
    case WM_MBUTTONUP: {
        // Toggle between fit window and actual size on middle click
        if (std::abs(m_ctx.zoomFactor - 1.0f) < 0.001f) {
            HandleCommand(IDM_FIT_TO_WINDOW);
        }
        else {
            HandleCommand(IDM_ACTUAL_SIZE);
        }
        break;
    }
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
        if (message == WM_LBUTTONDOWN && (wParam & MK_CONTROL) && m_ctx.borderless &&
            (GetWindowLongW(hWnd, GWL_STYLE) & WS_CAPTION) == WS_CAPTION) {
            SendMessageW(hWnd, WM_NCLBUTTONDOWN, HTCAPTION, GetMessagePos());
            return 0;
        }
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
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
                FitImageToWindow();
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
        if (m_ctx.isSelectingCropRect) {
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
        if (m_ctx.isSelectingCropRect) {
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
        if (m_ctx.isSelectingCropRect || m_ctx.isDraggingImage) {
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
                SetCursor(LoadCursor(nullptr, IDC_CROSS));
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
        PCOPYDATASTRUCT pcds = reinterpret_cast<PCOPYDATASTRUCT>(lParam);
        if (pcds && pcds->dwData == 1) {
            std::wstring filePath(static_cast<wchar_t*>(pcds->lpData));
            if (filePath.length() >= 2 && filePath.front() == L'"' && filePath.back() == L'"') {
                filePath = filePath.substr(1, filePath.length() - 2);
            }
            LoadImageFromFile(filePath);
        }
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
                    m_ctx.swapChain->ResizeBuffers(0, LOWORD(lParam), HIWORD(lParam), DXGI_FORMAT_UNKNOWN, 0);
                    ComPtr<IDXGISurface> backBuffer;
                    m_ctx.swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
                    D2D1_BITMAP_PROPERTIES1 bmpProps = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
                    ComPtr<ID2D1Bitmap1> targetBmp;
                    m_ctx.renderTarget->CreateBitmapFromDxgiSurface(backBuffer.Get(), &bmpProps, &targetBmp);
                    m_ctx.renderTarget->SetTarget(targetBmp.Get());
                }
                if (m_ctx.isAnimated) StartAnimationTimer();
            }
        }
        if (wParam != SIZE_MINIMIZED) UpdateZoomOnResize();
        break;
    case WM_DESTROY:
        KillTimer(m_ctx.hWnd, AUTO_REFRESH_TIMER_ID);
        if (m_ctx.hPropsWnd) {
            DestroyWindow(m_ctx.hPropsWnd);
        }
        if (!m_ctx.isFullScreen) {
            m_ctx.windowPlacement.length = sizeof(WINDOWPLACEMENT);
            GetWindowPlacement(m_ctx.hWnd, &m_ctx.windowPlacement);
        }
        if (!m_ctx.independentLaunch) {
            WriteSettings(m_ctx.settingsPath, m_ctx.windowPlacement, m_ctx.startFullScreen, m_ctx.alwaysOnTop);
        }
        CleanupLoadingThread();
        DiscardDeviceResources();
        PostQuitMessage(0);
        break;
    default:
        return DefWindowProc(hWnd, message, wParam, lParam);
    }
    return 0;
}

