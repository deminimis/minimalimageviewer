#include "viewer.h"
#include <string>



bool ViewerApp::ReadSingleInstanceSetting() const {
    return GetPrivateProfileIntW(L"Settings", L"EnforceSingleInstance", 1, m_ctx.settingsPath.c_str()) == 1;
}

void ViewerApp::WriteSingleInstanceSetting(bool enabled) {
    WritePrivateProfileStringW(L"Settings", L"EnforceSingleInstance", enabled ? L"1" : L"0", m_ctx.settingsPath.c_str());
}

void ViewerApp::ReadSettings(const std::wstring& path, WINDOWPLACEMENT& wp, bool& fullscreen, bool& alwaysOnTop) {
    auto getInt = [&](LPCWSTR sec, LPCWSTR key, int def) { return GetPrivateProfileIntW(sec, key, def, path.c_str());
        };

    fullscreen = getInt(L"Settings", L"StartFullScreen", 0) == 1;
    m_ctx.alwaysOnTop = getInt(L"Settings", L"AlwaysOnTop", 0) == 1;
    m_ctx.smoothScaling = getInt(L"Settings", L"SmoothScaling", 1) == 1;
    m_ctx.enableFadeAnimation = getInt(L"Settings", L"EnableFadeAnimation", 1) == 1;
    m_ctx.isOsdVisible = getInt(L"Settings", L"ShowOSD", 0) == 1;
    m_ctx.askToDelete = getInt(L"Settings", L"AskToDelete", 1) == 1;
    m_ctx.preserveZoomOnResize = getInt(L"Settings", L"PreserveZoomOnResize", 0) == 1;
    m_ctx.preserveZoomBetweenImages = getInt(L"Settings", L"PreserveZoomBetweenImages", 0) == 1;
    m_ctx.wrapAroundNavigation = getInt(L"Settings", L"WrapAround", 1) == 1;
    m_ctx.wheelNavigatesImages = getInt(L"Settings", L"WheelNavigatesImages", 0) == 1;
    m_ctx.isAutoRefresh = getInt(L"Settings", L"AutoRefresh", 0) == 1;
    m_ctx.slideshowIntervalSeconds = getInt(L"Settings", L"SlideshowInterval", 3);

    extern int g_languageOverride;
    g_languageOverride = getInt(L"Settings", L"LanguageOverride", -1);

    int bgChoice = getInt(L"Settings", L"BackgroundColor", 0);
    m_ctx.bgColor = (bgChoice < 0 || bgChoice > static_cast<int>(BackgroundColor::TransparentDark))
        ? BackgroundColor::Grey : static_cast<BackgroundColor>(bgChoice);

    int zoomChoice = getInt(L"Settings", L"DefaultZoomMode", 0);
    m_ctx.defaultZoomMode = (zoomChoice < 0 || zoomChoice > static_cast<int>(ZoomMode::Adaptive)) ?
        ZoomMode::Fit : static_cast<ZoomMode>(zoomChoice);

    int sortChoice = getInt(L"Settings", L"SortCriteria", 0);
    m_ctx.currentSortCriteria = static_cast<SortCriteria>((sortChoice < 0 || sortChoice > 2) ? 0 : sortChoice);

    m_ctx.isSortAscending = getInt(L"Settings", L"SortAscending", 1) == 1;
    wp.length = sizeof(WINDOWPLACEMENT);
    wp.rcNormalPosition.left = CW_USEDEFAULT;
    wp.showCmd = SW_SHOWNORMAL;

    // Setup default before attempting read
    GetPrivateProfileStructW(L"Window", L"Placement", &wp, sizeof(WINDOWPLACEMENT), path.c_str());
    const wchar_t* keyNames[Act_Count] = {
        L"Next", L"Prev", L"ZoomIn", L"ZoomOut", L"Fit", L"Actual", L"Fullscreen", L"RotateCW", L"RotateCCW", L"Flip", L"Crop", L"CustomZoom", L"Exit",
        L"Open", L"Refresh", L"Copy", L"Paste", L"Save", L"SaveAs", L"Delete", L"Undo", L"CenterImage", L"ToggleOSD", L"PlayPause", L"ResumeAnim",
        L"AnimNext", L"AnimPrev", L"AnimFirst", L"ContextMenu", L"Slideshow"
    };
    const WORD defaultKeys[Act_Count] = {
        MAKEWORD(VK_RIGHT, HOTKEYF_EXT), MAKEWORD(VK_LEFT, HOTKEYF_EXT), MAKEWORD(VK_ADD, HOTKEYF_CONTROL), MAKEWORD(VK_SUBTRACT, HOTKEYF_CONTROL), MAKEWORD('0', HOTKEYF_CONTROL), MAKEWORD(VK_MULTIPLY, HOTKEYF_CONTROL), VK_F11, MAKEWORD(VK_UP, HOTKEYF_EXT), MAKEWORD(VK_DOWN, HOTKEYF_EXT), 'F', 'C', MAKEWORD('Z', HOTKEYF_CONTROL | HOTKEYF_SHIFT), VK_ESCAPE,
        MAKEWORD('O', HOTKEYF_CONTROL), VK_F5, MAKEWORD('C', HOTKEYF_CONTROL), MAKEWORD('V', HOTKEYF_CONTROL), MAKEWORD('S', HOTKEYF_CONTROL), MAKEWORD('S', HOTKEYF_CONTROL | HOTKEYF_SHIFT), MAKEWORD(VK_DELETE, HOTKEYF_EXT), MAKEWORD('Z', HOTKEYF_CONTROL), 0, 'I', VK_SPACE, MAKEWORD(VK_SPACE, HOTKEYF_SHIFT),
        MAKEWORD(VK_RIGHT, HOTKEYF_SHIFT | HOTKEYF_EXT), MAKEWORD(VK_LEFT, HOTKEYF_SHIFT | HOTKEYF_EXT), MAKEWORD(VK_UP, HOTKEYF_SHIFT | HOTKEYF_EXT), MAKEWORD(VK_F10, HOTKEYF_SHIFT), 'P'
    };
    for (int i = 0; i < Act_Count; ++i) {
        m_ctx.hotkeys[i] = (WORD)getInt(L"Keys", keyNames[i], defaultKeys[i]);
        BYTE vk = LOBYTE(m_ctx.hotkeys[i]);
        if (vk == VK_LEFT || vk == VK_RIGHT || vk == VK_UP || vk == VK_DOWN ||
            vk == VK_DELETE || vk == VK_INSERT || vk == VK_HOME || vk == VK_END ||
            vk == VK_PRIOR || vk == VK_NEXT || vk == VK_DIVIDE) {
            BYTE mods = HIBYTE(m_ctx.hotkeys[i]);
            if (!(mods & HOTKEYF_EXT)) {
                m_ctx.hotkeys[i] = MAKEWORD(vk, mods | HOTKEYF_EXT);
            }
        }
    }
}

void ViewerApp::WriteSettings(const std::wstring& path, const WINDOWPLACEMENT& wp, bool fullscreen, bool alwaysOnTop) {
    auto writeInt = [&](LPCWSTR section, LPCWSTR key, int val) {
        WritePrivateProfileStringW(section, key, std::to_wstring(val).c_str(), path.c_str());
        };

    writeInt(L"Settings", L"StartFullScreen", fullscreen ? 1 : 0);
    writeInt(L"Settings", L"AlwaysOnTop", alwaysOnTop ? 1 : 0);
    writeInt(L"Settings", L"SmoothScaling", m_ctx.smoothScaling ? 1 : 0);
    writeInt(L"Settings", L"EnableFadeAnimation", m_ctx.enableFadeAnimation ? 1 : 0);
    writeInt(L"Settings", L"ShowOSD", m_ctx.isOsdVisible ? 1 : 0);
    writeInt(L"Settings", L"AskToDelete", m_ctx.askToDelete ? 1 : 0);
    writeInt(L"Settings", L"PreserveZoomOnResize", m_ctx.preserveZoomOnResize ? 1 : 0);
    writeInt(L"Settings", L"PreserveZoomBetweenImages", m_ctx.preserveZoomBetweenImages ? 1 : 0);
    writeInt(L"Settings", L"WrapAround", m_ctx.wrapAroundNavigation ? 1 : 0);
    writeInt(L"Settings", L"WheelNavigatesImages", m_ctx.wheelNavigatesImages ? 1 : 0);
    writeInt(L"Settings", L"AutoRefresh", m_ctx.isAutoRefresh ? 1 : 0);
    writeInt(L"Settings", L"SlideshowInterval", m_ctx.slideshowIntervalSeconds);

    extern int g_languageOverride;
    writeInt(L"Settings", L"LanguageOverride", g_languageOverride);
    writeInt(L"Settings", L"BackgroundColor", static_cast<int>(m_ctx.bgColor));
    writeInt(L"Settings", L"DefaultZoomMode", static_cast<int>(m_ctx.defaultZoomMode));
    writeInt(L"Settings", L"SortCriteria", static_cast<int>(m_ctx.currentSortCriteria));
    writeInt(L"Settings", L"SortAscending", m_ctx.isSortAscending ? 1 : 0);

    const wchar_t* keyNames[Act_Count] = {
        L"Next", L"Prev", L"ZoomIn", L"ZoomOut", L"Fit", L"Actual", L"Fullscreen", L"RotateCW", L"RotateCCW", L"Flip", L"Crop", L"CustomZoom", L"Exit",
        L"Open", L"Refresh", L"Copy", L"Paste", L"Save", L"SaveAs", L"Delete", L"Undo", L"CenterImage", L"ToggleOSD", L"PlayPause", L"ResumeAnim",
        L"AnimNext", L"AnimPrev", L"AnimFirst", L"ContextMenu", L"Slideshow"
    };
    for (int i = 0; i < Act_Count; ++i) {
        writeInt(L"Keys", keyNames[i], m_ctx.hotkeys[i]);
    }

    if (!IsIconic(m_ctx.hWnd) && wp.rcNormalPosition.left != CW_USEDEFAULT) {
        WritePrivateProfileStructW(L"Window", L"Placement", const_cast<WINDOWPLACEMENT*>(&wp), sizeof(WINDOWPLACEMENT), path.c_str());
    }

    // Force flush INI cache 
    WritePrivateProfileStringW(NULL, NULL, NULL, path.c_str());
}

void ViewerApp::UpdateAcceleratorTable() {
    m_ctx.hAccelTable.reset();

    std::vector<ACCEL> accels;
    auto addAccel = [&](WORD virtKey, BYTE modifiers, WORD cmd) {
        ACCEL a = {};
        a.cmd = cmd;
        a.key = virtKey;
        a.fVirt = FVIRTKEY;
        if (modifiers & HOTKEYF_CONTROL) a.fVirt |= FCONTROL;
        if (modifiers & HOTKEYF_SHIFT) a.fVirt |= FSHIFT;
        if (modifiers & HOTKEYF_ALT) a.fVirt |= FALT;
        accels.push_back(a);
        };

    // Map all configurable actions dynamically
    WORD actionCmds[Act_Count] = {
        IDM_NEXT_IMG, IDM_PREV_IMG, IDM_ZOOM_IN, IDM_ZOOM_OUT, IDM_FIT_TO_WINDOW,
        IDM_ACTUAL_SIZE, IDM_FULLSCREEN, IDM_ROTATE_CW, IDM_ROTATE_CCW, IDM_FLIP,
        IDM_CROP, IDM_CUSTOM_ZOOM, IDM_EXIT,
        IDM_OPEN, IDM_REFRESH, IDM_COPY, IDM_PASTE, IDM_SAVE, IDM_SAVE_AS, IDM_DELETE_IMG, IDM_UNDO,
        IDM_CENTER_IMAGE, IDM_TOGGLE_OSD, IDM_PLAY_PAUSE, IDM_RESUME_ANIM,
        IDM_ANIM_NEXT_FRAME, IDM_ANIM_PREV_FRAME, IDM_ANIM_FIRST_FRAME, IDM_CONTEXT_MENU, IDM_SLIDESHOW
    };

    for (int i = 0; i < Act_Count; ++i) {
        if (m_ctx.hotkeys[i]) {
            addAccel(LOBYTE(m_ctx.hotkeys[i]), HIBYTE(m_ctx.hotkeys[i]), actionCmds[i]);
        }
    }

    if (!accels.empty()) {
        m_ctx.hAccelTable.reset(CreateAcceleratorTableW(accels.data(), static_cast<int>(accels.size())));
    }
}
