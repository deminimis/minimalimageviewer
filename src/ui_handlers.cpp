#include "viewer.h"
#include "exif_utils.h"
#include <string>
#include <stdio.h>
#include <commctrl.h>

#pragma comment(lib, "comctl32.lib")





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
    case IDM_PASTE:         HandlePaste(); break;
    case IDM_NEXT_IMG:      NavigateImage(1, m_ctx.wrapAroundNavigation); break;
    case IDM_PREV_IMG:      NavigateImage(-1, m_ctx.wrapAroundNavigation); break;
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
    case IDM_FULLSCREEN:    ToggleFullScreen(); break;
    case IDM_DELETE_IMG:    DeleteCurrentImage(); break;
    case IDM_EXIT:
        if (m_ctx.isCropMode || m_ctx.isSelectingCropRect || m_ctx.isCropPending) {
            bool wasCropActive = m_ctx.isCropActive;
            m_ctx.isCropMode = false;
            m_ctx.isSelectingCropRect = false; m_ctx.isCropPending = false;
            if (wasCropActive) {
                m_ctx.isCropActive = false;
                ApplyEffectsToView(); FitImageToWindow();
            }
            else {
                InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
            }
            SetCursor(LoadCursor(nullptr, IDC_ARROW));
            if (GetCapture() == m_ctx.hWnd) ReleaseCapture();
            InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
        }
        else {
            SendMessage(m_ctx.hWnd, WM_CLOSE, 0, 0);
        }
        break;
    case IDM_ROTATE_CW:     RotateImage(true); break;
    case IDM_ROTATE_CCW:    RotateImage(false); break;
    case IDM_FLIP:          FlipImage(); break;
    case IDM_CROP: {
        bool wasCropActive = m_ctx.isCropActive;
        m_ctx.isCropMode = !m_ctx.isCropMode;
        m_ctx.isCropActive = false; m_ctx.isCropPending = false; m_ctx.isSelectingCropRect = false;
        if (wasCropActive) { ApplyEffectsToView(); FitImageToWindow(); }
        InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
        SetCursor(LoadCursor(nullptr, m_ctx.isCropMode ? IDC_CROSS : IDC_ARROW));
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

    // Hardcoded fallbacks 
    case IDM_UNDO:
        if (!m_ctx.undoStack.empty()) {
            std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
            m_ctx.wicConverterOriginal = m_ctx.undoStack.back();
            m_ctx.undoStack.pop_back(); m_ctx.isCropActive = false; m_ctx.cropRectLocal = { 0 };
            m_ctx.isOsdCacheValid = false;
            ApplyEffectsToView(); FitImageToWindow(); InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
        }
        break;
    case IDM_CENTER_IMAGE:  CenterImage(true); break;
    case IDM_COMMIT_CROP:
        if (m_ctx.isCropPending) {
            m_ctx.isCropActive = true;
            m_ctx.isCropPending = false; m_ctx.isCropMode = false;
            CommitCrop(); ApplyEffectsToView(); FitImageToWindow(); InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
        }
        break;
    case IDM_TOGGLE_OSD:
        m_ctx.isOsdVisible = !m_ctx.isOsdVisible;
        InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
        break;
    case IDM_PLAY_PAUSE:
        if (m_ctx.animationFrameDelays.size() > 1) {
            if (!m_ctx.isAnimationPaused) {
                m_ctx.isAnimationPaused = true;
                KillTimer(m_ctx.hWnd, ANIMATION_TIMER_ID);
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
            UINT delay = m_ctx.animationFrameDelays[m_ctx.currentAnimationFrame];
            SetTimer(m_ctx.hWnd, ANIMATION_TIMER_ID, delay > 0 ? delay : 100, nullptr);
        }
        break;
    case IDM_ANIM_NEXT_FRAME:
        if (m_ctx.isAnimated && !m_ctx.animationFrameDelays.empty()) {
            const UINT frameCount = static_cast<UINT>(m_ctx.animationFrameDelays.size());

            m_ctx.isAnimationPaused = true;
            KillTimer(m_ctx.hWnd, ANIMATION_TIMER_ID);
            m_ctx.currentAnimationFrame = (m_ctx.currentAnimationFrame + 1) % frameCount;
            UpdateViewToCurrentFrame();
        }
        break;
    case IDM_ANIM_PREV_FRAME:
        if (m_ctx.isAnimated && !m_ctx.animationFrameDelays.empty()) {
            const UINT frameCount = static_cast<UINT>(m_ctx.animationFrameDelays.size());

            m_ctx.isAnimationPaused = true;
            KillTimer(m_ctx.hWnd, ANIMATION_TIMER_ID);
            m_ctx.currentAnimationFrame = (m_ctx.currentAnimationFrame + frameCount - 1) % frameCount;
            UpdateViewToCurrentFrame();
        }
        break;
    case IDM_ANIM_FIRST_FRAME:
        if (m_ctx.isAnimated && !m_ctx.animationFrameDelays.empty()) {
            m_ctx.isAnimationPaused = true;
            KillTimer(m_ctx.hWnd, ANIMATION_TIMER_ID);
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



void ViewerApp::OnContextMenu(HWND hWnd, POINT pt) {
    HMENU hMenu = CreatePopupMenu();

    auto addAction = [&](HMENU menu, UINT id, ActionID act, const wchar_t* text) {
        std::wstring hk = GetHotkeyString(m_ctx.hotkeys[act]);
        std::wstring label = text;
        if (!hk.empty()) label += L"\t" + hk;
        AppendMenuW(menu, MF_STRING, id, label.c_str());
        };

    auto addRaw = [&](HMENU menu, UINT id, const wchar_t* text, const wchar_t* shortcut = nullptr) {
        std::wstring label = text;
        if (shortcut) label += std::wstring(L"\t") + shortcut;
        AppendMenuW(menu, MF_STRING, id, label.c_str());
        };

    addRaw(hMenu, IDM_OPEN, Tr(StrId::OpenImage), L"Ctrl+O");
    addRaw(hMenu, IDM_REFRESH, Tr(StrId::Refresh), L"F5");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    addRaw(hMenu, IDM_COPY, Tr(StrId::Copy), L"Ctrl+C");
    addRaw(hMenu, IDM_PASTE, Tr(StrId::Paste), L"Ctrl+V");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    addAction(hMenu, IDM_NEXT_IMG, Act_Next, Tr(StrId::NextImage));
    addAction(hMenu, IDM_PREV_IMG, Act_Prev, Tr(StrId::PrevImage));
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);

    HMENU hSortMenu = CreatePopupMenu();
    auto addSortItem = [&](UINT id, SortCriteria crit, bool asc, LPCWSTR text) {
        UINT flags = MF_STRING | ((m_ctx.currentSortCriteria == crit && m_ctx.isSortAscending == asc) ? MF_CHECKED : MF_UNCHECKED);
        AppendMenuW(hSortMenu, flags, id, text);
        };
    addSortItem(IDM_SORT_BY_NAME_ASC, SortCriteria::ByName, true, Tr(StrId::SortNameAsc));
    addSortItem(IDM_SORT_BY_NAME_DESC, SortCriteria::ByName, false, Tr(StrId::SortNameDesc));
    addSortItem(IDM_SORT_BY_DATE_ASC, SortCriteria::ByDateModified, true, Tr(StrId::SortDateAsc));
    addSortItem(IDM_SORT_BY_DATE_DESC, SortCriteria::ByDateModified, false, Tr(StrId::SortDateDesc));
    addSortItem(IDM_SORT_BY_SIZE_ASC, SortCriteria::ByFileSize, true, Tr(StrId::SortSizeAsc));
    addSortItem(IDM_SORT_BY_SIZE_DESC, SortCriteria::ByFileSize, false, Tr(StrId::SortSizeDesc));
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hSortMenu, Tr(StrId::SortBy));
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);

    HMENU hEditMenu = CreatePopupMenu();
    addAction(hEditMenu, IDM_ROTATE_CW, Act_RotateCW, Tr(StrId::RotateCW));
    addAction(hEditMenu, IDM_ROTATE_CCW, Act_RotateCCW, Tr(StrId::RotateCCW));
    addAction(hEditMenu, IDM_FLIP, Act_Flip, Tr(StrId::Flip));
    addAction(hEditMenu, IDM_CROP, Act_Crop, Tr(StrId::Crop));
    AppendMenuW(hEditMenu, MF_STRING, IDM_RESIZE, Tr(StrId::ResizeImage));
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hEditMenu, Tr(StrId::Edit));

    HMENU hViewMenu = CreatePopupMenu();
    addAction(hViewMenu, IDM_ZOOM_IN, Act_ZoomIn, Tr(StrId::ZoomIn));
    addAction(hViewMenu, IDM_ZOOM_OUT, Act_ZoomOut, Tr(StrId::ZoomOut));
    addAction(hViewMenu, IDM_ACTUAL_SIZE, Act_Actual, Tr(StrId::ActualSize));
    AppendMenuW(hViewMenu, MF_STRING, IDM_ZOOM_200, Tr(StrId::Zoom200));
    AppendMenuW(hViewMenu, MF_STRING, IDM_ZOOM_300, Tr(StrId::Zoom300));
    addAction(hViewMenu, IDM_FIT_TO_WINDOW, Act_Fit, Tr(StrId::FitToWindow));
    AppendMenuW(hViewMenu, MF_SEPARATOR, 0, nullptr);
    addAction(hViewMenu, IDM_FULLSCREEN, Act_Fullscreen, Tr(StrId::FullScreen));
    addAction(hViewMenu, IDM_SLIDESHOW, Act_Slideshow, Tr(StrId::ToggleSlideshow));
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hViewMenu, Tr(StrId::View));

    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    addRaw(hMenu, IDM_SAVE, Tr(StrId::Save), L"Ctrl+S");
    addRaw(hMenu, IDM_SAVE_AS, Tr(StrId::SaveAs), L"Ctrl+Shift+S");
    AppendMenuW(hMenu, MF_STRING, IDM_SET_WALLPAPER, Tr(StrId::SetWallpaper));

    UINT locationFlags = (m_ctx.currentImageIndex != -1) ? MF_STRING : MF_STRING | MF_GRAYED;
    AppendMenuW(hMenu, locationFlags, IDM_OPEN_WITH, Tr(StrId::OpenWith));
    AppendMenuW(hMenu, locationFlags, IDM_OPEN_LOCATION, Tr(StrId::OpenFileLocation));
    AppendMenuW(hMenu, locationFlags, IDM_PROPERTIES, Tr(StrId::Properties));

    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, IDM_PREFERENCES, Tr(StrId::Preferences));
    AppendMenuW(hMenu, MF_STRING, IDM_KEYBINDINGS, Tr(StrId::Keybindings));
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);

    AppendMenuW(hMenu, locationFlags, IDM_DELETE_IMG, (std::wstring(Tr(StrId::DeleteImage)) + L"\tDelete").c_str());
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, IDM_EXIT, (std::wstring(Tr(StrId::Exit)) + L"\tEsc").c_str());

    if (m_ctx.isSlideshowActive) {
        CheckMenuItem(hMenu, IDM_SLIDESHOW, MF_BYCOMMAND | MF_CHECKED);
    }

    int cmd = TrackPopupMenu(hMenu, TPM_RIGHTBUTTON | TPM_RETURNCMD, pt.x, pt.y, 0, hWnd, nullptr);
    DestroyMenu(hMenu);

    if (cmd > 0) {
        HandleCommand(static_cast<WORD>(cmd));
    }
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
    case WM_APP_IMAGE_READY:
        OnImageReady(wParam != 0, (int)lParam);
        break;
    case WM_APP_DIR_READY:
        OnDirReady((int)lParam);
        break;
    case WM_APP_IMAGE_LOADED:
        FinalizeImageLoad(true, static_cast<int>(wParam));
        break;
    case WM_APP_IMAGE_LOAD_FAILED:
        KillTimer(m_ctx.hWnd, ANIMATION_TIMER_ID);
        if (lParam != 0) {
            if (m_ctx.loadSequenceId == (int)lParam) {
                FinalizeImageLoad(false, -1);
            }
        }
        else {
            FinalizeImageLoad(false, -1);
        }
        break;

    case WM_TIMER:
        if (wParam == ANIMATION_TIMER_ID) {
            std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
            if (m_ctx.isAnimated && !m_ctx.animationFrameDelays.empty()) {
                const UINT frameCount = static_cast<UINT>(m_ctx.animationFrameDelays.size());

                UINT currentDelay = m_ctx.animationFrameDelays[m_ctx.currentAnimationFrame];
                m_ctx.currentAnimationFrame = (m_ctx.currentAnimationFrame + 1) % frameCount;
                UINT nextDelay = m_ctx.animationFrameDelays[m_ctx.currentAnimationFrame];

                m_ctx.currentAnimatedConverter = GetCompositedAnimationFrame(m_ctx.currentAnimationFrame);
                m_ctx.wicConverterOriginal = m_ctx.currentAnimatedConverter;
                m_ctx.wicConverter = m_ctx.currentAnimatedConverter;
                m_ctx.d2dBitmap = nullptr; // Force D2D recreation

                UpdateWindowTitle();
                InvalidateRect(hWnd, nullptr, FALSE);
                if (currentDelay != nextDelay) {
                    KillTimer(m_ctx.hWnd, ANIMATION_TIMER_ID);
                    SetTimer(m_ctx.hWnd, ANIMATION_TIMER_ID, nextDelay, nullptr);
                }
            }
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
        if (rightButtonDown || (m_ctx.wheelNavigatesImages && plainWheel)) {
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
    case WM_LBUTTONDBLCLK:
        FitImageToWindow();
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

        if (m_ctx.isCropMode || m_ctx.isSelectingCropRect || m_ctx.isCropPending) {
            bool wasCropActive = m_ctx.isCropActive;
            m_ctx.isCropMode = false;
            m_ctx.isSelectingCropRect = false;
            m_ctx.isCropPending = false;
            if (wasCropActive) {
                m_ctx.isCropActive = false;
                ApplyEffectsToView();
                FitImageToWindow();
            }
            else {
                InvalidateRect(hWnd, nullptr, FALSE);
            }
            SetCursor(LoadCursor(nullptr, IDC_ARROW));
            if (GetCapture() == hWnd) {
                ReleaseCapture();
            }
            InvalidateRect(hWnd, nullptr, FALSE);
            break;
        }
        POINT pt = { LOWORD(lParam), HIWORD(lParam) };
        ClientToScreen(hWnd, &pt);
        OnContextMenu(hWnd, pt);
        break;
    }
    case WM_DROPFILES:
        HandleDropFiles(reinterpret_cast<HDROP>(wParam));
        break;
    case WM_LBUTTONDOWN: {
        POINT pt = { LOWORD(lParam), HIWORD(lParam) };
        if (m_ctx.isCropMode) {
            m_ctx.isCropPending = false;
            m_ctx.isSelectingCropRect = true;
            m_ctx.cropStartPoint = pt;
            m_ctx.cropRectWindow = D2D1::RectF(
                static_cast<float>(pt.x), static_cast<float>(pt.y),
                static_cast<float>(pt.x), static_cast<float>(pt.y)
            );
            SetCapture(hWnd);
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
            m_ctx.isSelectingCropRect = false;
            m_ctx.isCropMode = false;
            SetCursor(LoadCursor(nullptr, IDC_ARROW));
            ReleaseCapture();

            float x1 = 0, y1 = 0, x2 = 0, y2 = 0;
            ConvertWindowToImagePoint(m_ctx.cropStartPoint, x1, y1);
            POINT endPoint = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ConvertWindowToImagePoint(endPoint, x2, y2);

            m_ctx.cropRectLocal = D2D1::RectF(std::min(x1, x2), std::min(y1, y2), std::max(x1, x2), std::max(y1, y2));

            UINT imgWidth = 0, imgHeight = 0;
            GetCurrentImageSize(&imgWidth, &imgHeight);

            m_ctx.cropRectLocal.left = std::max(0.0f, m_ctx.cropRectLocal.left);
            m_ctx.cropRectLocal.top = std::max(0.0f, m_ctx.cropRectLocal.top);
            m_ctx.cropRectLocal.right = std::min(static_cast<float>(imgWidth), m_ctx.cropRectLocal.right);
            m_ctx.cropRectLocal.bottom = std::min(static_cast<float>(imgHeight), m_ctx.cropRectLocal.bottom);

            if (m_ctx.cropRectLocal.left < m_ctx.cropRectLocal.right && m_ctx.cropRectLocal.top < m_ctx.cropRectLocal.bottom) {
                m_ctx.isCropPending = true;
            }
            else {
                m_ctx.isCropPending = false;
            }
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
            m_ctx.cropRectWindow.right = static_cast<float>(pt.x);
            m_ctx.cropRectWindow.bottom = static_cast<float>(pt.y);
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
    case WM_SETCURSOR: {
        if (LOWORD(lParam) == HTCLIENT) {
            if (m_ctx.isCropMode || m_ctx.isSelectingCropRect || m_ctx.isCropPending) {
                SetCursor(LoadCursor(nullptr, IDC_CROSS));
                return TRUE;
            }
            if (m_ctx.isDraggingImage) {
                SetCursor(LoadCursor(nullptr, IDC_HAND));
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
                KillTimer(m_ctx.hWnd, ANIMATION_TIMER_ID);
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
                if (m_ctx.isAnimated && !m_ctx.animationFrameDelays.empty()) {
                    KillTimer(m_ctx.hWnd, ANIMATION_TIMER_ID);
                    SetTimer(m_ctx.hWnd, ANIMATION_TIMER_ID, m_ctx.animationFrameDelays[m_ctx.currentAnimationFrame], nullptr);
                }
            }
        }
        if (wParam != SIZE_MINIMIZED) {
            if (!m_ctx.isLoading) {
                if (!m_ctx.preserveZoomOnResize) {
                    FitImageToWindow();
                }
                InvalidateRect(hWnd, nullptr, FALSE);
            }
        }
        break;
    case WM_DESTROY:
        KillTimer(m_ctx.hWnd, ANIMATION_TIMER_ID);
        KillTimer(m_ctx.hWnd, AUTO_REFRESH_TIMER_ID);
        if (m_ctx.hPropsWnd) {
            DestroyWindow(m_ctx.hPropsWnd);
        }
        if (!m_ctx.isFullScreen) {
            m_ctx.windowPlacement.length = sizeof(WINDOWPLACEMENT);
            GetWindowPlacement(m_ctx.hWnd, &m_ctx.windowPlacement);
        }
        WriteSettings(m_ctx.settingsPath, m_ctx.windowPlacement, m_ctx.startFullScreen, m_ctx.alwaysOnTop);
        CleanupLoadingThread();
        DiscardDeviceResources();
        PostQuitMessage(0);
        break;
    default:
        return DefWindowProc(hWnd, message, wParam, lParam);
    }
    return 0;
}

