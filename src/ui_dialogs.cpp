
#include "viewer.h"
#include <commctrl.h>
#include <stdio.h>

template<typename T>
T* GetAppFromDialog(HWND hDlg, UINT message, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        SetWindowLongPtr(hDlg, GWLP_USERDATA, lParam);
        return reinterpret_cast<T*>(lParam);
    }
    return reinterpret_cast<T*>(GetWindowLongPtr(hDlg, GWLP_USERDATA));
}

// In BackgroundColor order.
static constexpr int backgroundRadioIds[] = {
    IDC_RADIO_BG_GREY, IDC_RADIO_BG_BLACK, IDC_RADIO_BG_WHITE,
    IDC_RADIO_BG_TRANSPARENT, IDC_RADIO_BG_TRANSPARENT_DARK
};

static constexpr UINT WM_FIT_PREFERENCES = WM_APP;

static bool HasPreferenceScrollBar(HWND dialog, int bar) {
    return (GetWindowLongPtr(dialog, GWL_STYLE) & (bar == SB_HORZ ? WS_HSCROLL : WS_VSCROLL)) != 0;
}

static void SetPreferenceScrollPosition(HWND dialog, int bar, int previous, int position) {
    SCROLLINFO info{ sizeof(info), SIF_POS };
    info.nPos = position;
    const int offset = previous - SetScrollInfo(dialog, bar, &info, TRUE);
    if (offset) {
        // A null scroll rectangle moves all child controls, including clipped ones.
        ScrollWindow(dialog, bar == SB_HORZ ? offset : 0, bar == SB_VERT ? offset : 0, nullptr, nullptr);
    }
}

static void ScrollPreferences(HWND hDlg, int bar, UINT action) {
    SCROLLINFO info{ sizeof(info), SIF_ALL };
    if (!HasPreferenceScrollBar(hDlg, bar) || !GetScrollInfo(hDlg, bar, &info)) return;

    const int line = MulDiv(16, GetDpiForWindow(hDlg), 96);
    int position = info.nPos;
    switch (action) {
    case SB_LINEUP: position -= line; break;
    case SB_LINEDOWN: position += line; break;
    case SB_PAGEUP: position -= static_cast<int>(info.nPage); break;
    case SB_PAGEDOWN: position += static_cast<int>(info.nPage); break;
    case SB_TOP: position = info.nMin; break;
    case SB_BOTTOM: position = info.nMax; break;
    case SB_THUMBTRACK:
    case SB_THUMBPOSITION: position = info.nTrackPos; break;
    default: return;
    }
    SetPreferenceScrollPosition(hDlg, bar, info.nPos, position);
}

static LRESULT CALLBACK RevealPreferenceOnFocus(HWND control, UINT message, WPARAM wParam,
    LPARAM lParam, UINT_PTR subclassId, DWORD_PTR) {
    if (message == WM_SETFOCUS) {
        HWND dialog = GetParent(control);
        RECT bounds{}, client{};
        GetWindowRect(control, &bounds);
        MapWindowPoints(HWND_DESKTOP, dialog, reinterpret_cast<POINT*>(&bounds), 2);
        GetClientRect(dialog, &client);
        for (int bar : { SB_HORZ, SB_VERT }) {
            const int start = bar == SB_HORZ ? bounds.left : bounds.top;
            const int end = bar == SB_HORZ ? bounds.right : bounds.bottom;
            const int page = bar == SB_HORZ ? client.right : client.bottom;
            const int shift = (start < 0 || end - start > page) ? start : std::max(0, end - page);
            if (shift && HasPreferenceScrollBar(dialog, bar)) {
                const int previous = GetScrollPos(dialog, bar);
                SetPreferenceScrollPosition(dialog, bar, previous, previous + shift);
            }
        }
    }
    if (message == WM_NCDESTROY) RemoveWindowSubclass(control, RevealPreferenceOnFocus, subclassId);
    return DefSubclassProc(control, message, wParam, lParam);
}

static void FitPreferencesToMonitor(HWND dialog, HWND monitorWindow) {
    MONITORINFO monitor{ sizeof(monitor) };
    if (!GetMonitorInfo(MonitorFromWindow(monitorWindow, MONITOR_DEFAULTTONEAREST), &monitor)) return;

    const RECT& work = monitor.rcWork;
    const int workWidth = work.right - work.left;
    const int workHeight = work.bottom - work.top;
    const UINT dpi = GetDpiForWindow(dialog);
    const auto style = static_cast<DWORD>(GetWindowLongPtr(dialog, GWL_STYLE));
    const auto exStyle = static_cast<DWORD>(GetWindowLongPtr(dialog, GWL_EXSTYLE));

    // Match the client dimensions of IDD_PREFERENCES_DIALOG in Resource.rc.
    RECT content{ 0, 0, 280, 468 };
    MapDialogRect(dialog, &content);
    RECT frame = content;
    AdjustWindowRectExForDpi(&frame, style & ~(WS_VSCROLL | WS_HSCROLL), FALSE, exStyle, dpi);
    const int width = frame.right - frame.left;
    const int height = frame.bottom - frame.top;
    const int barWidth = GetSystemMetricsForDpi(SM_CXVSCROLL, dpi);
    const int barHeight = GetSystemMetricsForDpi(SM_CYHSCROLL, dpi);
    const bool horizontal = width + (height > workHeight ? barWidth : 0) > workWidth;
    const bool vertical = height + (horizontal ? barHeight : 0) > workHeight;
    const int fitWidth = std::min(width + (vertical ? barWidth : 0), workWidth);
    const int fitHeight = std::min(height + (horizontal ? barHeight : 0), workHeight);

    ScrollPreferences(dialog, SB_HORZ, SB_TOP);
    ScrollPreferences(dialog, SB_VERT, SB_TOP);
    ShowScrollBar(dialog, SB_HORZ, horizontal);
    ShowScrollBar(dialog, SB_VERT, vertical);

    RECT window{};
    GetWindowRect(dialog, &window);
    SetWindowPos(dialog, nullptr, std::clamp<int>(window.left, work.left, work.right - fitWidth),
        std::clamp<int>(window.top, work.top, work.bottom - fitHeight),
        fitWidth, fitHeight, SWP_NOZORDER | SWP_NOACTIVATE);

    RECT client{};
    GetClientRect(dialog, &client);
    SCROLLINFO info{ sizeof(info), SIF_RANGE | SIF_PAGE };
    if (horizontal) {
        info.nMax = content.right - 1;
        info.nPage = client.right;
        SetScrollInfo(dialog, SB_HORZ, &info, TRUE);
    }
    if (vertical) {
        info.nMax = content.bottom - 1;
        info.nPage = client.bottom;
        SetScrollInfo(dialog, SB_VERT, &info, TRUE);
    }
    if (horizontal || vertical) {
        for (HWND child = GetWindow(dialog, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
            SetWindowSubclass(child, RevealPreferenceOnFocus, 0, 0);
        }
    }
}

static void ApplyPreferencesTranslations(HWND hDlg) {
    SetWindowTextW(hDlg, Tr(StrId::PreferencesTitle));

    SetDlgItemTextW(hDlg, IDC_STATIC_APPEARANCE_GROUP, Tr(StrId::Appearance));
    SetDlgItemTextW(hDlg, IDC_STATIC_BG_LABEL, Tr(StrId::BackgroundColor));
    SetDlgItemTextW(hDlg, IDC_RADIO_BG_GREY, Tr(StrId::GreyDefault));
    SetDlgItemTextW(hDlg, IDC_RADIO_BG_BLACK, Tr(StrId::Black));
    SetDlgItemTextW(hDlg, IDC_RADIO_BG_WHITE, Tr(StrId::White));
    SetDlgItemTextW(hDlg, IDC_RADIO_BG_TRANSPARENT, Tr(StrId::Transparent));
    SetDlgItemTextW(hDlg, IDC_RADIO_BG_TRANSPARENT_DARK, Tr(StrId::TransparentDark));

    SetDlgItemTextW(hDlg, IDC_STATIC_NAVIGATION_GROUP, Tr(StrId::Navigation));
    SetDlgItemTextW(hDlg, IDC_STATIC_BEHAVIOR_GROUP, Tr(StrId::Behavior));
    SetDlgItemTextW(hDlg, IDC_CHECK_ALWAYS_ON_TOP, Tr(StrId::AlwaysOnTop));
    SetDlgItemTextW(hDlg, IDC_CHECK_START_FULLSCREEN, Tr(StrId::StartFullscreen));
    SetDlgItemTextW(hDlg, IDC_CHECK_SINGLE_INSTANCE, Tr(StrId::SingleInstance));
    SetDlgItemTextW(hDlg, IDC_CHECK_AUTO_REFRESH, Tr(StrId::AutoRefresh));
    SetDlgItemTextW(hDlg, IDC_CHECK_SMOOTH_SCALING, Tr(StrId::SmoothScaling));
    SetDlgItemTextW(hDlg, IDC_CHECK_FADE_ANIMATION, Tr(StrId::FadeAnimation));
    SetDlgItemTextW(hDlg, IDC_CHECK_SHOW_OSD, Tr(StrId::ShowOsd));
    SetDlgItemTextW(hDlg, IDC_CHECK_SHOW_IMAGE_COUNTER, Tr(StrId::ShowImageCounter));
    SetDlgItemTextW(hDlg, IDC_CHECK_ASK_DELETE, Tr(StrId::AskBeforeDelete));
    SetDlgItemTextW(hDlg, IDC_CHECK_PRESERVE_ZOOM, Tr(StrId::PreserveZoom));
    SetDlgItemTextW(hDlg, IDC_CHECK_PRESERVE_ZOOM_BETWEEN_IMAGES, Tr(StrId::PreserveZoomBetweenImages));
    SetDlgItemTextW(hDlg, IDC_CHECK_PRESERVE_PAN_BETWEEN_IMAGES, Tr(StrId::PreservePanBetweenImages));
    SetDlgItemTextW(hDlg, IDC_CHECK_WRAP_AROUND, Tr(StrId::WrapAround));
    SetDlgItemTextW(hDlg, IDC_CHECK_WHEEL_NAVIGATION, Tr(StrId::WheelNavigation));
    SetDlgItemTextW(hDlg, IDC_CHECK_RESIZE_PERCENTAGE, Tr(StrId::ShowResizePercentage));
    SetDlgItemTextW(hDlg, IDC_BTN_REGISTER_ASSOC, Tr(StrId::RegisterDefaultApp));

    SetDlgItemTextW(hDlg, IDC_STATIC_LANGUAGE, Tr(StrId::Language));

    SetDlgItemTextW(hDlg, IDC_STATIC_ZOOM_GROUP, Tr(StrId::DefaultZoomMode));
    SetDlgItemTextW(hDlg, IDC_RADIO_ZOOM_FIT, Tr(StrId::FitToWindow));
    SetDlgItemTextW(hDlg, IDC_RADIO_ZOOM_ACTUAL, Tr(StrId::ActualSize));
    SetDlgItemTextW(hDlg, IDC_RADIO_ZOOM_ADAPTIVE, Tr(StrId::AdaptiveZoom));

    SetDlgItemTextW(hDlg, IDOK, Tr(StrId::Ok));
    SetDlgItemTextW(hDlg, IDCANCEL, Tr(StrId::Cancel));
}

INT_PTR CALLBACK ViewerApp::PreferencesDialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam) {
    ViewerApp* pApp = nullptr;
    if (message == WM_INITDIALOG) {
        pApp = reinterpret_cast<ViewerApp*>(lParam);
        SetWindowLongPtr(hDlg, GWLP_USERDATA, (LONG_PTR)pApp);
    }
    else {
        pApp = reinterpret_cast<ViewerApp*>(GetWindowLongPtr(hDlg, GWLP_USERDATA));
    }

    if (!pApp) return (INT_PTR)FALSE;

    auto& ctx = pApp->GetContext();
    switch (message) {
    case WM_INITDIALOG: {
        pApp->UpdateTitleBarTheme(hDlg, ctx.bgColor);
        if (ctx.bgColor == BackgroundColor::Black || ctx.bgColor == BackgroundColor::Grey ||
            ctx.bgColor == BackgroundColor::TransparentDark) {
            if (!ctx.darkBrush) ctx.darkBrush.reset(CreateSolidBrush(RGB(32, 32, 32)));
        }
        else {
            ctx.darkBrush.reset();
        }

        CheckDlgButton(hDlg, backgroundRadioIds[static_cast<int>(ctx.bgColor)], BST_CHECKED);

        auto setCheck = [&](int id, bool on) {
            CheckDlgButton(hDlg, id, on ? BST_CHECKED : BST_UNCHECKED);
        };
        setCheck(IDC_CHECK_ALWAYS_ON_TOP, ctx.alwaysOnTop);
        setCheck(IDC_CHECK_START_FULLSCREEN, ctx.startFullScreen);
        setCheck(IDC_CHECK_AUTO_REFRESH, ctx.isAutoRefresh);
        setCheck(IDC_CHECK_SMOOTH_SCALING, ctx.smoothScaling);
        setCheck(IDC_CHECK_FADE_ANIMATION, ctx.enableFadeAnimation);
        setCheck(IDC_CHECK_SHOW_OSD, ctx.isOsdVisible);
        setCheck(IDC_CHECK_SHOW_IMAGE_COUNTER, ctx.showImageCounter);
        setCheck(IDC_CHECK_ASK_DELETE, ctx.askToDelete);
        setCheck(IDC_CHECK_PRESERVE_ZOOM, ctx.preserveZoomOnResize);
        setCheck(IDC_CHECK_PRESERVE_ZOOM_BETWEEN_IMAGES, ctx.preserveZoomBetweenImages);
        setCheck(IDC_CHECK_PRESERVE_PAN_BETWEEN_IMAGES, ctx.preservePanBetweenImages);
        EnableWindow(GetDlgItem(hDlg, IDC_CHECK_PRESERVE_PAN_BETWEEN_IMAGES), ctx.preserveZoomBetweenImages);
        setCheck(IDC_CHECK_WRAP_AROUND, ctx.wrapAroundNavigation);
        setCheck(IDC_CHECK_WHEEL_NAVIGATION, ctx.wheelNavigatesImages);
        setCheck(IDC_CHECK_RESIZE_PERCENTAGE, ctx.showResizePercentage);

        setCheck(IDC_RADIO_ZOOM_FIT, ctx.defaultZoomMode == ZoomMode::Fit);
        setCheck(IDC_RADIO_ZOOM_ACTUAL, ctx.defaultZoomMode == ZoomMode::Actual);
        setCheck(IDC_RADIO_ZOOM_ADAPTIVE, ctx.defaultZoomMode == ZoomMode::Adaptive);

        ApplyPreferencesTranslations(hDlg);

        const bool singleInstance = pApp->ReadSingleInstanceSetting();
        CheckDlgButton(hDlg, IDC_CHECK_SINGLE_INSTANCE, singleInstance ? BST_CHECKED : BST_UNCHECKED);
        SetWindowLongPtr(hDlg, DWLP_USER, singleInstance);

        HWND hCombo = GetDlgItem(hDlg, IDC_COMBO_LANGUAGE);
        SendMessageW(hCombo, CB_ADDSTRING, 0, (LPARAM)Tr(StrId::SystemDefault));
        const wchar_t* langs[] = {
    L"English",
    L"Español",
    L"简体中文",
    L"Français",
    L"Deutsch",
    L"Português",
    L"日本語",
    L"Русский",
    L"Italiano",
    L"한국어",
    L"Українська",
    L"Tiếng Việt",
    L"العربية",
    L"हिन्दी",
    L"Polski"
};
        for (const auto& lang : langs) {
            SendMessageW(hCombo, CB_ADDSTRING, 0, (LPARAM)lang);
        }

        extern int g_languageOverride;
        int selIdx = (g_languageOverride >= 0 && g_languageOverride <= 14) ? (g_languageOverride + 1) : 0;
        SendMessageW(hCombo, CB_SETCURSEL, selIdx, 0);

        FitPreferencesToMonitor(hDlg, GetWindow(hDlg, GW_OWNER));
        return (INT_PTR)TRUE;
    }
    case WM_HSCROLL:
    case WM_VSCROLL:
        if (lParam) break;
        ScrollPreferences(hDlg, message == WM_HSCROLL ? SB_HORZ : SB_VERT, LOWORD(wParam));
        return TRUE;
    case WM_MOUSEWHEEL: {
        if (!HasPreferenceScrollBar(hDlg, SB_VERT)) break;
        UINT lines = 3;
        SystemParametersInfo(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
        if (lines == WHEEL_PAGESCROLL) {
            ScrollPreferences(hDlg, SB_VERT, GET_WHEEL_DELTA_WPARAM(wParam) > 0 ? SB_PAGEUP : SB_PAGEDOWN);
        } else {
            const int previous = GetScrollPos(hDlg, SB_VERT);
            const int distance = MulDiv(GET_WHEEL_DELTA_WPARAM(wParam),
                lines * MulDiv(16, GetDpiForWindow(hDlg), 96), WHEEL_DELTA);
            SetPreferenceScrollPosition(hDlg, SB_VERT, previous, previous - distance);
        }
        return TRUE;
    }
    case WM_DPICHANGED:
        // Restore the template positions before Windows scales the controls.
        ScrollPreferences(hDlg, SB_HORZ, SB_TOP);
        ScrollPreferences(hDlg, SB_VERT, SB_TOP);
        [[fallthrough]];
    case WM_DISPLAYCHANGE:
    case WM_EXITSIZEMOVE:
        PostMessage(hDlg, WM_FIT_PREFERENCES, 0, 0);
        break;
    case WM_SETTINGCHANGE:
        if (wParam == SPI_SETWORKAREA) PostMessage(hDlg, WM_FIT_PREFERENCES, 0, 0);
        break;
    case WM_FIT_PREFERENCES:
        FitPreferencesToMonitor(hDlg, hDlg);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wParam) == IDC_CHECK_PRESERVE_ZOOM_BETWEEN_IMAGES) {
            EnableWindow(GetDlgItem(hDlg, IDC_CHECK_PRESERVE_PAN_BETWEEN_IMAGES),
                IsDlgButtonChecked(hDlg, IDC_CHECK_PRESERVE_ZOOM_BETWEEN_IMAGES) == BST_CHECKED);
            return TRUE;
        }
        if (LOWORD(wParam) == IDC_COMBO_LANGUAGE &&
            HIWORD(wParam) == CBN_SELCHANGE) {
            HWND hCombo = GetDlgItem(hDlg, IDC_COMBO_LANGUAGE);
            int selIdx = static_cast<int>(
                SendMessageW(hCombo, CB_GETCURSEL, 0, 0)
                );

            extern int g_languageOverride;
            g_languageOverride = (selIdx > 0) ? (selIdx - 1) : -1;

            const LRESULT topIdx = SendMessageW(hCombo, CB_GETTOPINDEX, 0, 0);
            // Insert first so a failed allocation leaves the language indices intact.
            if (SendMessageW(hCombo, CB_INSERTSTRING, 0, (LPARAM)Tr(StrId::SystemDefault)) == 0) {
                SendMessageW(hCombo, CB_DELETESTRING, 1, 0);
                SendMessageW(hCombo, CB_SETCURSEL, selIdx, 0);
                SendMessageW(hCombo, CB_SETTOPINDEX, topIdx, 0);
            }

            ApplyPreferencesTranslations(hDlg);
            return (INT_PTR)TRUE;
        }

        if (LOWORD(wParam) == IDC_BTN_REGISTER_ASSOC) {
            pApp->RegisterFileAssociations();
            MessageBoxW(hDlg, L"File associations successfully registered! You can now find Minimal Image Viewer in the Windows 'Default Apps' settings menu.", L"Success", MB_OK | MB_ICONINFORMATION);
            return (INT_PTR)TRUE;
        }

        switch (LOWORD(wParam)) {
        case IDOK: {
            for (size_t i = 0; i < ARRAYSIZE(backgroundRadioIds); ++i) {
                if (IsDlgButtonChecked(hDlg, backgroundRadioIds[i]) == BST_CHECKED) {
                    auto bgColor = static_cast<BackgroundColor>(i);
                    if (bgColor != ctx.bgColor) {
                        ctx.bgColor = bgColor;
                        ctx.checkerboardBrush.Reset();
                    }
                    break;
                }
            }

            ctx.alwaysOnTop = (IsDlgButtonChecked(hDlg, IDC_CHECK_ALWAYS_ON_TOP) == BST_CHECKED);
            const bool newStartFullScreen = (IsDlgButtonChecked(hDlg, IDC_CHECK_START_FULLSCREEN) == BST_CHECKED);
            ctx.startFullScreen = newStartFullScreen;

            bool newAutoRefresh = (IsDlgButtonChecked(hDlg, IDC_CHECK_AUTO_REFRESH) == BST_CHECKED);
            if (newAutoRefresh != ctx.isAutoRefresh) {
                ctx.isAutoRefresh = newAutoRefresh;
                if (ctx.isAutoRefresh) {
                    SetTimer(ctx.hWnd, AUTO_REFRESH_TIMER_ID, 1000, nullptr);
                }
                else {
                    KillTimer(ctx.hWnd, AUTO_REFRESH_TIMER_ID);
                }
            }

            bool newSmoothScaling = (IsDlgButtonChecked(hDlg, IDC_CHECK_SMOOTH_SCALING) == BST_CHECKED);
            if (newSmoothScaling != ctx.smoothScaling) {
                ctx.smoothScaling = newSmoothScaling;
            }

            ctx.enableFadeAnimation = (IsDlgButtonChecked(hDlg, IDC_CHECK_FADE_ANIMATION) == BST_CHECKED);
            ctx.isOsdVisible = (IsDlgButtonChecked(hDlg, IDC_CHECK_SHOW_OSD) == BST_CHECKED);
            ctx.showImageCounter = (IsDlgButtonChecked(hDlg, IDC_CHECK_SHOW_IMAGE_COUNTER) == BST_CHECKED);
            ctx.askToDelete = (IsDlgButtonChecked(hDlg, IDC_CHECK_ASK_DELETE) == BST_CHECKED);
            ctx.preserveZoomOnResize = (IsDlgButtonChecked(hDlg, IDC_CHECK_PRESERVE_ZOOM) == BST_CHECKED);
            ctx.preserveZoomBetweenImages = (IsDlgButtonChecked(hDlg, IDC_CHECK_PRESERVE_ZOOM_BETWEEN_IMAGES) == BST_CHECKED);
            ctx.preservePanBetweenImages = (IsDlgButtonChecked(hDlg, IDC_CHECK_PRESERVE_PAN_BETWEEN_IMAGES) == BST_CHECKED);
            ctx.wrapAroundNavigation = (IsDlgButtonChecked(hDlg, IDC_CHECK_WRAP_AROUND) == BST_CHECKED);
            ctx.wheelNavigatesImages = (IsDlgButtonChecked(hDlg, IDC_CHECK_WHEEL_NAVIGATION) == BST_CHECKED);
            ctx.showResizePercentage = (IsDlgButtonChecked(hDlg, IDC_CHECK_RESIZE_PERCENTAGE) == BST_CHECKED);

            if (IsDlgButtonChecked(hDlg, IDC_RADIO_ZOOM_FIT)) {
                ctx.defaultZoomMode = ZoomMode::Fit;
            }
            else if (IsDlgButtonChecked(hDlg, IDC_RADIO_ZOOM_ACTUAL)) {
                ctx.defaultZoomMode = ZoomMode::Actual;
            }
            else if (IsDlgButtonChecked(hDlg, IDC_RADIO_ZOOM_ADAPTIVE)) {
                ctx.defaultZoomMode = ZoomMode::Adaptive;
            }

            HWND hCombo = GetDlgItem(hDlg, IDC_COMBO_LANGUAGE);
            int selIdx = static_cast<int>(SendMessageW(hCombo, CB_GETCURSEL, 0, 0));
            extern int g_languageOverride;
            g_languageOverride = (selIdx > 0) ? (selIdx - 1) : -1;

            ctx.isOsdCacheValid = false; // Force OSD text to regenerate in the new language

            // Immediate update from fullscreen setting
            if (!ctx.startFullScreen && ctx.isFullScreen) {
                pApp->ToggleFullScreen();
            }

            // Fullscreen not topmost
            if (!ctx.isFullScreen) {
                SetWindowPos(
                    ctx.hWnd,
                    ctx.alwaysOnTop ? HWND_TOPMOST : HWND_NOTOPMOST,
                    0, 0, 0, 0,
                    SWP_NOMOVE | SWP_NOSIZE
                );
            }

            pApp->UpdateTitleBarTheme(ctx.hWnd, ctx.bgColor);
            InvalidateRect(ctx.hWnd, NULL, FALSE);

            // Auto-save 
            if (!ctx.isFullScreen) {
                ctx.windowPlacement.length = sizeof(WINDOWPLACEMENT);
                GetWindowPlacement(ctx.hWnd, &ctx.windowPlacement);
            }

            // Only save an explicit change; another window may have updated this setting.
            const bool singleInstance = IsDlgButtonChecked(hDlg, IDC_CHECK_SINGLE_INSTANCE) == BST_CHECKED;
            if (singleInstance != (GetWindowLongPtr(hDlg, DWLP_USER) != 0)) {
                pApp->WriteSingleInstanceSetting(singleInstance);
            }

            pApp->WriteSettings(
                ctx.settingsPath,
                ctx.windowPlacement,
                ctx.startFullScreen,
                ctx.alwaysOnTop
            );

            EndDialog(hDlg, IDOK);
            return (INT_PTR)TRUE;
        }
        case IDCANCEL:
            EndDialog(hDlg, IDCANCEL);
            return (INT_PTR)TRUE;
        }
        break;
    case WM_DESTROY:
        break;
    }
    return (INT_PTR)FALSE;
}

void ViewerApp::OpenPreferencesDialog() {
    const int originalLanguage = g_languageOverride;
    if (DialogBoxParam(m_ctx.hInst, MAKEINTRESOURCE(IDD_PREFERENCES_DIALOG), m_ctx.hWnd,
        PreferencesDialogProc, (LPARAM)this) != IDOK) {
        g_languageOverride = originalLanguage;
    }
}

std::wstring ViewerApp::GetHotkeyString(WORD hk) {
    if (!hk) return L"";
    std::wstring str;
    BYTE mods = HIBYTE(hk);
    BYTE vk = LOBYTE(hk);

    if (mods & HOTKEYF_CONTROL) str += L"Ctrl+";
    if (mods & HOTKEYF_SHIFT) str += L"Shift+";
    if (mods & HOTKEYF_ALT) str += L"Alt+";

    wchar_t keyName[64] = { 0 };
    switch (vk) {
    case VK_LEFT: wcscpy_s(keyName, L"Left Arrow"); break;
    case VK_RIGHT: wcscpy_s(keyName, L"Right Arrow"); break;
    case VK_UP: wcscpy_s(keyName, L"Up Arrow"); break;
    case VK_DOWN: wcscpy_s(keyName, L"Down Arrow"); break;
    case VK_ESCAPE: wcscpy_s(keyName, L"Esc"); break;
    case VK_RETURN: wcscpy_s(keyName, L"Enter"); break;
    case VK_SPACE: wcscpy_s(keyName, L"Spacebar"); break;
    case VK_DELETE: wcscpy_s(keyName, L"Delete"); break;
    case VK_INSERT: wcscpy_s(keyName, L"Insert"); break;
    case VK_HOME: wcscpy_s(keyName, L"Home"); break;
    case VK_END: wcscpy_s(keyName, L"End"); break;
    case VK_PRIOR: wcscpy_s(keyName, L"Page Up"); break;
    case VK_NEXT: wcscpy_s(keyName, L"Page Down"); break;
    case VK_ADD: wcscpy_s(keyName, L"Numpad +"); break;
    case VK_OEM_PLUS: wcscpy_s(keyName, L"+"); break;
    case VK_SUBTRACT: wcscpy_s(keyName, L"Numpad -"); break;
    case VK_OEM_MINUS: wcscpy_s(keyName, L"-"); break;
    case VK_MULTIPLY: wcscpy_s(keyName, L"Numpad *"); break;
    case VK_DIVIDE: wcscpy_s(keyName, L"Numpad /"); break;
    case VK_TAB: wcscpy_s(keyName, L"Tab"); break;
    case VK_APPS: wcscpy_s(keyName, L"AppsKey"); break;
    case VK_NUMPAD0: wcscpy_s(keyName, L"Numpad 0"); break;
    case VK_NUMPAD1: wcscpy_s(keyName, L"Numpad 1"); break;
    case VK_NUMPAD2: wcscpy_s(keyName, L"Numpad 2"); break;
    case VK_NUMPAD3: wcscpy_s(keyName, L"Numpad 3"); break;
    case VK_NUMPAD4: wcscpy_s(keyName, L"Numpad 4"); break;
    case VK_NUMPAD5: wcscpy_s(keyName, L"Numpad 5"); break;
    case VK_NUMPAD6: wcscpy_s(keyName, L"Numpad 6"); break;
    case VK_NUMPAD7: wcscpy_s(keyName, L"Numpad 7"); break;
    case VK_NUMPAD8: wcscpy_s(keyName, L"Numpad 8"); break;
    case VK_NUMPAD9: wcscpy_s(keyName, L"Numpad 9"); break;
    default: {
        UINT scanCode = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
        LONG lParam = (scanCode << 16);
        // Ensure GetKeyNameTextW doesn't fall back to numpad equivalents
        if (mods & HOTKEYF_EXT) lParam |= (1 << 24);
        GetKeyNameTextW(lParam, keyName, 64);
        break;
    }
    }
    str += keyName;
    return str;
}

// Keep the order of ActionID. Resolve the language when each dialog opens.
static constexpr StrId ActionNames[] = {
    StrId::NextImage, StrId::PrevImage, StrId::ZoomIn, StrId::ZoomOut, StrId::FitToWindow, StrId::ActualSize,
    StrId::FullScreen, StrId::RotateCW, StrId::RotateCCW, StrId::Flip, StrId::Crop, StrId::CustomZoom, StrId::Exit,
    StrId::OpenImage, StrId::Refresh, StrId::ShortcutCopyFile, StrId::Paste, StrId::Save, StrId::SaveAs, StrId::DeleteImage,
    StrId::ClearCrop, StrId::RestoreCrop, StrId::CenterImage, StrId::ToggleOsd, StrId::PlayPause, StrId::ResumeAnimation,
    StrId::NextFrame, StrId::PreviousFrame, StrId::FirstFrame, StrId::ContextMenu, StrId::ToggleSlideshow,
    StrId::ResizeImage, StrId::PreferencesTitle, StrId::SortNameAsc, StrId::SortNameDesc, StrId::SortDateAsc,
    StrId::SortDateDesc, StrId::SortSizeAsc, StrId::SortSizeDesc, StrId::ShortcutToggleZoom, StrId::ImageDetails,
    StrId::FirstImage, StrId::LastImage, StrId::Prev10Images, StrId::Next10Images, StrId::RenameImage,
    StrId::ShortcutCopyPath, StrId::CopyFilename, StrId::CopyFolder, StrId::ExternalEditor,
    StrId::SortCreatedAsc, StrId::SortCreatedDesc, StrId::SortExtensionAsc, StrId::SortExtensionDesc, StrId::SortRandom
};
static_assert(ARRAYSIZE(ActionNames) == Act_Count);

static void SetShortcutLabels(HWND dlg) {
    SetDlgItemTextW(dlg, IDC_SHORTCUT_ACTION_LABEL, Tr(StrId::ShortcutAction));
    SetDlgItemTextW(dlg, IDC_SHORTCUT_KEY_LABEL, Tr(StrId::ShortcutKey));
}

void ViewerApp::ShowShortcutHelp(HWND owner) {
    DialogBoxParamW(m_ctx.hInst, MAKEINTRESOURCEW(IDD_SHORTCUT_HELP), owner, ShortcutHelpProc, (LPARAM)this);
}

INT_PTR CALLBACK ViewerApp::ShortcutHelpProc(HWND dlg, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        auto* app = reinterpret_cast<ViewerApp*>(lParam);
        SetWindowTextW(dlg, Tr(StrId::ShortcutHelpTitle));
        SetShortcutLabels(dlg);
        SetDlgItemTextW(dlg, IDOK, Tr(StrId::Close));
        std::wstring labels[Act_Count];
        app->GetShortcutLabels(labels);
        HWND list = GetDlgItem(dlg, IDC_SHORTCUT_LIST);
        int tab = 140;
        SendMessageW(list, LB_SETTABSTOPS, 1, (LPARAM)&tab);
        HDC dc = GetDC(list);
        auto oldFont = SelectObject(dc, (HFONT)SendMessageW(list, WM_GETFONT, 0, 0));
        LONG width = 0;
        for (int i = 0; i < Act_Count; ++i) {
            if (labels[i].empty()) continue;
            std::wstring row = Tr(ActionNames[i]);
            row += L"\t";
            row += labels[i];
            SendMessageW(list, LB_ADDSTRING, 0, (LPARAM)row.c_str());
            SIZE size{};
            GetTextExtentPoint32W(dc, labels[i].c_str(), static_cast<int>(labels[i].size()), &size);
            width = (std::max)(width, size.cx);
        }
        SelectObject(dc, oldFont);
        ReleaseDC(list, dc);
        RECT offset{ 0, 0, tab + 6, 0 };
        MapDialogRect(dlg, &offset);
        SendMessageW(list, LB_SETHORIZONTALEXTENT, offset.right + width, 0);
        SendMessageW(list, LB_SETCURSEL, 0, 0);
        return TRUE;
    }
    if (message == WM_COMMAND && (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL)) {
        EndDialog(dlg, LOWORD(wParam));
        return TRUE;
    }
    return FALSE;
}

INT_PTR CALLBACK ViewerApp::KeybindingsDialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam) {
    ViewerApp* pApp = GetAppFromDialog<ViewerApp>(hDlg, message, lParam);
    if (!pApp) return (INT_PTR)FALSE;

    auto& ctx = pApp->GetContext();

    const auto showShortcut = [&](int index) {
        const auto& overrides = ctx.bindingOverrides[index];
        const bool editable = overrides.empty();
        HWND hotkey = GetDlgItem(hDlg, IDC_HOTKEY_CTRL);
        SendMessageW(hotkey, HKM_SETHOTKEY, editable ? ctx.hotkeys[index] : overrides.front(), 0);
        EnableWindow(hotkey, editable);
        EnableWindow(GetDlgItem(hDlg, IDOK), editable);
        ShowWindow(GetDlgItem(hDlg, IDC_BINDING_OVERRIDE), editable ? SW_HIDE : SW_SHOW);
    };

    switch (message) {
    case WM_INITDIALOG: {
        SetWindowTextW(hDlg, Tr(StrId::KeybindingsTitle));
        SetShortcutLabels(hDlg);
        SetDlgItemTextW(hDlg, IDC_BINDING_OVERRIDE, Tr(StrId::BindingOverride));
        SetDlgItemTextW(hDlg, IDC_SHORTCUT_HELP, Tr(StrId::ShortcutHelp));
        SetDlgItemTextW(hDlg, IDOK, Tr(StrId::Apply));
        SetDlgItemTextW(hDlg, IDCANCEL, Tr(StrId::Close));
        HWND hCombo = GetDlgItem(hDlg, IDC_COMBO_ACTION);
        for (int i = 0; i < Act_Count; ++i) {
            SendMessageW(hCombo, CB_ADDSTRING, 0, (LPARAM)Tr(ActionNames[i]));
        }
        SendMessageW(hCombo, CB_SETCURSEL, 0, 0);
        showShortcut(0);
        return (INT_PTR)TRUE;
    }
    case WM_COMMAND:
        if (LOWORD(wParam) == IDC_COMBO_ACTION && HIWORD(wParam) == CBN_SELCHANGE) {
            int idx = static_cast<int>(SendMessageW((HWND)lParam, CB_GETCURSEL, 0, 0));
            if (idx != CB_ERR) {
                showShortcut(idx);
            }
            return (INT_PTR)TRUE;
        }
        switch (LOWORD(wParam)) {
        case IDC_SHORTCUT_HELP:
            pApp->ShowShortcutHelp(hDlg);
            return TRUE;
        case IDOK: {
            int idx = static_cast<int>(SendMessageW(GetDlgItem(hDlg, IDC_COMBO_ACTION), CB_GETCURSEL, 0, 0));
            if (idx != CB_ERR && ctx.bindingOverrides[idx].empty()) {
                ctx.hotkeys[idx] = static_cast<WORD>(SendMessageW(GetDlgItem(hDlg, IDC_HOTKEY_CTRL), HKM_GETHOTKEY, 0, 0));
                pApp->UpdateAcceleratorTable(); 

                // Auto-save keybinding 
                if (!ctx.isFullScreen) {
                    ctx.windowPlacement.length = sizeof(WINDOWPLACEMENT);
                    GetWindowPlacement(ctx.hWnd, &ctx.windowPlacement);
                }
                pApp->WriteSettings(ctx.settingsPath, ctx.windowPlacement, ctx.startFullScreen, ctx.alwaysOnTop);

                SetDlgItemTextW(hDlg, IDOK, Tr(StrId::Applied));
                SetTimer(hDlg, KEYBINDING_TIMER_ID, 1500, nullptr);
            }
            return (INT_PTR)TRUE;
        }
        case IDCANCEL:
            EndDialog(hDlg, IDCANCEL);
            return (INT_PTR)TRUE;
        }
        break;
    case WM_TIMER:
        if (wParam == KEYBINDING_TIMER_ID) {
            KillTimer(hDlg, KEYBINDING_TIMER_ID);
            SetDlgItemTextW(hDlg, IDOK, Tr(StrId::Apply));
        }
        return (INT_PTR)TRUE;
    }
    return (INT_PTR)FALSE;
}

void ViewerApp::OpenKeybindingsDialog() {
    DialogBoxParam(m_ctx.hInst, MAKEINTRESOURCE(IDD_KEYBINDINGS_DIALOG), m_ctx.hWnd, KeybindingsDialogProc, (LPARAM)this);
}

INT_PTR CALLBACK ViewerApp::ZoomDialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam) {
    ViewerApp* pApp = GetAppFromDialog<ViewerApp>(hDlg, message, lParam);
    if (!pApp) return (INT_PTR)FALSE;

    if (message == WM_INITDIALOG) {
        // Default the text box to the current zoom level
        SetDlgItemInt(hDlg, IDC_EDIT_ZOOM, static_cast<UINT>(pApp->GetContext().zoomFactor * 100.0f + 0.5f), FALSE);
        return (INT_PTR)TRUE;
    }

    switch (message) {
    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IDOK: {
            BOOL success = FALSE;
            UINT val = GetDlgItemInt(hDlg, IDC_EDIT_ZOOM, &success, FALSE);
            if (success && val > 0) {
                pApp->SetZoomLevel(val / 100.0f);
                EndDialog(hDlg, IDOK);
            }
            else {
                MessageBoxW(hDlg, L"Please enter a valid positive percentage.", L"Invalid Input", MB_ICONERROR);
            }
            return (INT_PTR)TRUE;
        }
        case IDCANCEL:
            EndDialog(hDlg, IDCANCEL);
            return (INT_PTR)TRUE;
        }
        break;
    }
    return (INT_PTR)FALSE;
}

void ViewerApp::OpenZoomDialog() {
    DialogBoxParam(m_ctx.hInst, MAKEINTRESOURCE(IDD_ZOOM_DIALOG), m_ctx.hWnd, ZoomDialogProc, (LPARAM)this);
}
