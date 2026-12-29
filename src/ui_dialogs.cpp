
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

static void ApplyPreferencesTranslations(HWND hDlg) {
    SetWindowTextW(hDlg, Tr(StrId::PreferencesTitle));

    SetDlgItemTextW(hDlg, IDC_STATIC_BG_GROUP, Tr(StrId::BackgroundColor));
    SetDlgItemTextW(hDlg, IDC_RADIO_BG_GREY, Tr(StrId::GreyDefault));
    SetDlgItemTextW(hDlg, IDC_RADIO_BG_BLACK, Tr(StrId::Black));
    SetDlgItemTextW(hDlg, IDC_RADIO_BG_WHITE, Tr(StrId::White));
    SetDlgItemTextW(hDlg, IDC_RADIO_BG_TRANSPARENT, Tr(StrId::Transparent));
    SetDlgItemTextW(hDlg, IDC_RADIO_BG_TRANSPARENT_DARK, Tr(StrId::TransparentDark));

    SetDlgItemTextW(hDlg, IDC_STATIC_APP_GROUP, Tr(StrId::ApplicationSettings));
    SetDlgItemTextW(hDlg, IDC_CHECK_ALWAYS_ON_TOP, Tr(StrId::AlwaysOnTop));
    SetDlgItemTextW(hDlg, IDC_CHECK_START_FULLSCREEN, Tr(StrId::StartFullscreen));
    SetDlgItemTextW(hDlg, IDC_CHECK_SINGLE_INSTANCE, Tr(StrId::SingleInstance));
    SetDlgItemTextW(hDlg, IDC_CHECK_AUTO_REFRESH, Tr(StrId::AutoRefresh));
    SetDlgItemTextW(hDlg, IDC_CHECK_SMOOTH_SCALING, Tr(StrId::SmoothScaling));
    SetDlgItemTextW(hDlg, IDC_CHECK_FADE_ANIMATION, Tr(StrId::FadeAnimation));
    SetDlgItemTextW(hDlg, IDC_CHECK_SHOW_OSD, Tr(StrId::ShowOsd));
    SetDlgItemTextW(hDlg, IDC_CHECK_ASK_DELETE, Tr(StrId::AskBeforeDelete));
    SetDlgItemTextW(hDlg, IDC_CHECK_PRESERVE_ZOOM, Tr(StrId::PreserveZoom));
    SetDlgItemTextW(hDlg, IDC_CHECK_WRAP_AROUND, Tr(StrId::WrapAround));
    SetDlgItemTextW(hDlg, IDC_CHECK_WHEEL_NAVIGATION, Tr(StrId::WheelNavigation));
    SetDlgItemTextW(hDlg, IDC_BTN_REGISTER_ASSOC, Tr(StrId::RegisterDefaultApp));

    SetDlgItemTextW(hDlg, IDC_STATIC_LANGUAGE, Tr(StrId::Language));

    SetDlgItemTextW(hDlg, IDC_STATIC_ZOOM_GROUP, Tr(StrId::DefaultZoomMode));
    SetDlgItemTextW(hDlg, IDC_RADIO_ZOOM_FIT, Tr(StrId::FitToWindow));
    SetDlgItemTextW(hDlg, IDC_RADIO_ZOOM_ACTUAL, Tr(StrId::ActualSize));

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
        setCheck(IDC_CHECK_ASK_DELETE, ctx.askToDelete);
        setCheck(IDC_CHECK_PRESERVE_ZOOM, ctx.preserveZoomOnResize);
        setCheck(IDC_CHECK_WRAP_AROUND, ctx.wrapAroundNavigation);
        setCheck(IDC_CHECK_WHEEL_NAVIGATION, ctx.wheelNavigatesImages);

        CheckRadioButton(
            hDlg,
            IDC_RADIO_ZOOM_FIT,
            IDC_RADIO_ZOOM_ACTUAL,
            ctx.defaultZoomMode == DefaultZoomMode::Fit
            ? IDC_RADIO_ZOOM_FIT
            : IDC_RADIO_ZOOM_ACTUAL
        );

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

        return (INT_PTR)TRUE;
    }
    case WM_COMMAND:
        if (LOWORD(wParam) == IDC_COMBO_LANGUAGE &&
            HIWORD(wParam) == CBN_SELCHANGE) {
            HWND hCombo = GetDlgItem(hDlg, IDC_COMBO_LANGUAGE);
            int selIdx = static_cast<int>(
                SendMessageW(hCombo, CB_GETCURSEL, 0, 0)
                );

            extern int g_languageOverride;
            g_languageOverride = (selIdx > 0) ? (selIdx - 1) : -1;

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
            ctx.askToDelete = (IsDlgButtonChecked(hDlg, IDC_CHECK_ASK_DELETE) == BST_CHECKED);
            ctx.preserveZoomOnResize = (IsDlgButtonChecked(hDlg, IDC_CHECK_PRESERVE_ZOOM) == BST_CHECKED);
            ctx.wrapAroundNavigation = (IsDlgButtonChecked(hDlg, IDC_CHECK_WRAP_AROUND) == BST_CHECKED);
            ctx.wheelNavigatesImages = (IsDlgButtonChecked(hDlg, IDC_CHECK_WHEEL_NAVIGATION) == BST_CHECKED);

            if (IsDlgButtonChecked(hDlg, IDC_RADIO_ZOOM_FIT)) {
                ctx.defaultZoomMode = DefaultZoomMode::Fit;
            }
            else if (IsDlgButtonChecked(hDlg, IDC_RADIO_ZOOM_ACTUAL)) {
                ctx.defaultZoomMode = DefaultZoomMode::Actual;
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
    DialogBoxParam(m_ctx.hInst, MAKEINTRESOURCE(IDD_PREFERENCES_DIALOG), m_ctx.hWnd, PreferencesDialogProc, (LPARAM)this);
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
    case VK_ADD:
    case VK_OEM_PLUS: wcscpy_s(keyName, L"+"); break;
    case VK_SUBTRACT:
    case VK_OEM_MINUS: wcscpy_s(keyName, L"-"); break;
    case VK_MULTIPLY: wcscpy_s(keyName, L"*"); break;
    case VK_DIVIDE: wcscpy_s(keyName, L"/"); break;
    case VK_TAB: wcscpy_s(keyName, L"Tab"); break;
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

static const wchar_t* ActionNames[] = {
    L"Next Image", L"Previous Image", L"Zoom In", L"Zoom Out", L"Fit to Window", L"Actual Size",
    L"Fullscreen", L"Rotate Clockwise", L"Rotate Counter-Clockwise", L"Flip", L"Crop", L"Custom Zoom", L"Exit",
    L"Open File", L"Refresh", L"Copy", L"Paste", L"Save", L"Save As", L"Delete Image", L"Undo",
    L"Center Image", L"Commit Crop", L"Toggle OSD", L"Play/Pause Animation", L"Resume Animation",
    L"Next Frame", L"Previous Frame", L"First Frame", L"Open Context Menu", L"Toggle Slideshow"
};

INT_PTR CALLBACK ViewerApp::KeybindingsDialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam) {
    ViewerApp* pApp = GetAppFromDialog<ViewerApp>(hDlg, message, lParam);
    if (!pApp) return (INT_PTR)FALSE;

    auto& ctx = pApp->GetContext();

    switch (message) {
    case WM_INITDIALOG: {
        HWND hCombo = GetDlgItem(hDlg, IDC_COMBO_ACTION);
        for (int i = 0; i < Act_Count; ++i) {
            SendMessageW(hCombo, CB_ADDSTRING, 0, (LPARAM)ActionNames[i]);
        }
        SendMessageW(hCombo, CB_SETCURSEL, 0, 0);
        SendMessageW(GetDlgItem(hDlg, IDC_HOTKEY_CTRL), HKM_SETHOTKEY, ctx.hotkeys[0], 0);
        return (INT_PTR)TRUE;
    }
    case WM_COMMAND:
        if (LOWORD(wParam) == IDC_COMBO_ACTION && HIWORD(wParam) == CBN_SELCHANGE) {
            int idx = static_cast<int>(SendMessageW((HWND)lParam, CB_GETCURSEL, 0, 0));
            if (idx != CB_ERR) {
                SendMessageW(GetDlgItem(hDlg, IDC_HOTKEY_CTRL), HKM_SETHOTKEY, ctx.hotkeys[idx], 0);
            }
            return (INT_PTR)TRUE;
        }
        switch (LOWORD(wParam)) {
        case IDOK: {
            int idx = static_cast<int>(SendMessageW(GetDlgItem(hDlg, IDC_COMBO_ACTION), CB_GETCURSEL, 0, 0));
            if (idx != CB_ERR) {
                ctx.hotkeys[idx] = static_cast<WORD>(SendMessageW(GetDlgItem(hDlg, IDC_HOTKEY_CTRL), HKM_GETHOTKEY, 0, 0));
                pApp->UpdateAcceleratorTable(); 

                // Auto-save keybinding 
                if (!ctx.isFullScreen) {
                    ctx.windowPlacement.length = sizeof(WINDOWPLACEMENT);
                    GetWindowPlacement(ctx.hWnd, &ctx.windowPlacement);
                }
                pApp->WriteSettings(ctx.settingsPath, ctx.windowPlacement, ctx.startFullScreen, ctx.alwaysOnTop);

                SetDlgItemTextW(hDlg, IDOK, L"Applied!");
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
            SetDlgItemTextW(hDlg, IDOK, L"Apply");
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
