#include "viewer.h"
#include <string_view>

namespace {

constexpr WORD Ctrl = HOTKEYF_CONTROL;
constexpr WORD Shift = HOTKEYF_SHIFT;

constexpr struct BindingAction {
    const wchar_t* name;
    WORD command;
    WORD defaultKey;
} actions[] = {
    { L"Next", IDM_NEXT_IMG, MAKEWORD(VK_RIGHT, HOTKEYF_EXT) },
    { L"Prev", IDM_PREV_IMG, MAKEWORD(VK_LEFT, HOTKEYF_EXT) },
    { L"ZoomIn", IDM_ZOOM_IN, MAKEWORD(VK_ADD, Ctrl) },
    { L"ZoomOut", IDM_ZOOM_OUT, MAKEWORD(VK_SUBTRACT, Ctrl) },
    { L"Fit", IDM_FIT_TO_WINDOW, MAKEWORD('0', Ctrl) },
    { L"Actual", IDM_ACTUAL_SIZE, MAKEWORD(VK_MULTIPLY, Ctrl) },
    { L"Fullscreen", IDM_FULLSCREEN, VK_F11 },
    { L"RotateCW", IDM_ROTATE_CW, MAKEWORD(VK_UP, HOTKEYF_EXT) },
    { L"RotateCCW", IDM_ROTATE_CCW, MAKEWORD(VK_DOWN, HOTKEYF_EXT) },
    { L"Flip", IDM_FLIP, 'F' },
    { L"Crop", IDM_CROP, 'C' },
    { L"CustomZoom", IDM_CUSTOM_ZOOM, MAKEWORD('Z', Ctrl | HOTKEYF_ALT) },
    { L"Exit", IDM_EXIT, VK_ESCAPE },
    { L"Open", IDM_OPEN, MAKEWORD('O', Ctrl) },
    { L"Refresh", IDM_REFRESH, VK_F5 },
    { L"Copy", IDM_COPY, MAKEWORD('C', Ctrl) },
    { L"Paste", IDM_PASTE, MAKEWORD('V', Ctrl) },
    { L"Save", IDM_SAVE, MAKEWORD('S', Ctrl) },
    { L"SaveAs", IDM_SAVE_AS, MAKEWORD('S', Ctrl | Shift) },
    { L"Delete", IDM_DELETE_IMG, MAKEWORD(VK_DELETE, HOTKEYF_EXT) },
    { L"Undo", IDM_UNDO, MAKEWORD('Z', Ctrl) },
    { L"Redo", IDM_REDO, MAKEWORD('Z', Ctrl | Shift) },
    { L"CenterImage", IDM_CENTER_IMAGE, 0 },
    { L"ToggleOSD", IDM_TOGGLE_OSD, 'I' },
    { L"PlayPause", IDM_PLAY_PAUSE, VK_SPACE },
    { L"ResumeAnim", IDM_RESUME_ANIM, MAKEWORD(VK_SPACE, Shift) },
    { L"AnimNext", IDM_ANIM_NEXT_FRAME, MAKEWORD(VK_RIGHT, Shift | HOTKEYF_EXT) },
    { L"AnimPrev", IDM_ANIM_PREV_FRAME, MAKEWORD(VK_LEFT, Shift | HOTKEYF_EXT) },
    { L"AnimFirst", IDM_ANIM_FIRST_FRAME, MAKEWORD(VK_UP, Shift | HOTKEYF_EXT) },
    { L"ContextMenu", IDM_CONTEXT_MENU, MAKEWORD(VK_F10, Shift) },
    { L"Slideshow", IDM_SLIDESHOW, 'P' },
    { L"Resize", IDM_RESIZE, 0 },
    { L"Preferences", IDM_PREFERENCES, 0 },
    { L"SortNameAsc", IDM_SORT_BY_NAME_ASC, 0 },
    { L"SortNameDesc", IDM_SORT_BY_NAME_DESC, 0 },
    { L"SortDateAsc", IDM_SORT_BY_DATE_ASC, 0 },
    { L"SortDateDesc", IDM_SORT_BY_DATE_DESC, 0 },
    { L"SortSizeAsc", IDM_SORT_BY_SIZE_ASC, 0 },
    { L"SortSizeDesc", IDM_SORT_BY_SIZE_DESC, 0 },
    { L"ToggleZoom", IDM_TOGGLE_ZOOM, 'Z' },
    { L"ImageDetails", IDM_IMAGE_DETAILS, MAKEWORD(VK_RETURN, HOTKEYF_ALT) },
    { L"First", IDM_FIRST_IMG, MAKEWORD(VK_HOME, HOTKEYF_EXT) },
    { L"Last", IDM_LAST_IMG, MAKEWORD(VK_END, HOTKEYF_EXT) },
    { L"Prev10", IDM_PREV_10_IMG, MAKEWORD(VK_PRIOR, HOTKEYF_EXT) },
    { L"Next10", IDM_NEXT_10_IMG, MAKEWORD(VK_NEXT, HOTKEYF_EXT) },
    { L"Rename", IDM_RENAME_IMG, VK_F2 },
    { L"CopyPath", IDM_COPY_PATH, MAKEWORD('C', Ctrl | Shift) },
    { L"CopyFilename", IDM_COPY_FILENAME, 0 },
    { L"CopyFolder", IDM_COPY_FOLDER, 0 },
    { L"ExternalEditor", IDM_EXTERNAL_EDITOR, 'E' },
    { L"SortCreatedAsc", IDM_SORT_BY_CREATED_ASC, 0 },
    { L"SortCreatedDesc", IDM_SORT_BY_CREATED_DESC, 0 },
    { L"SortExtensionAsc", IDM_SORT_BY_EXTENSION_ASC, 0 },
    { L"SortExtensionDesc", IDM_SORT_BY_EXTENSION_DESC, 0 },
    { L"SortRandom", IDM_SORT_BY_RANDOM, 0 },
};
static_assert(ARRAYSIZE(actions) == Act_Count);

WORD WithExtendedKey(WORD key) {
    switch (LOBYTE(key)) {
    case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN:
    case VK_DELETE: case VK_INSERT: case VK_HOME: case VK_END:
    case VK_PRIOR: case VK_NEXT: case VK_DIVIDE: case VK_APPS:
        return key | MAKEWORD(0, HOTKEYF_EXT);
    default:
        return key;
    }
}

std::wstring_view Trim(std::wstring_view text) {
    const auto first = text.find_first_not_of(L" \t");
    if (first == text.npos) return {};
    return text.substr(first, text.find_last_not_of(L" \t") - first + 1);
}

bool Equal(std::wstring_view a, std::wstring_view b) {
    return a.size() == b.size() &&
        CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
}

WORD SymbolKey(wchar_t symbol) {
    const SHORT key = VkKeyScanW(symbol);
    return key == -1 || HIBYTE(key) & ~(HOTKEYF_SHIFT | HOTKEYF_CONTROL | HOTKEYF_ALT) ? 0 : key;
}

WORD ParseKey(std::wstring_view text) {
    WORD modifiers = 0;
    for (;;) {
        text = Trim(text);
        const auto plus = text.find(L'+');
        if (plus == text.npos || plus == 0) break;
        const auto modifier = Trim(text.substr(0, plus));
        WORD bit;
        if (Equal(modifier, L"Ctrl")) bit = Ctrl;
        else if (Equal(modifier, L"Shift")) bit = Shift;
        else if (Equal(modifier, L"Alt")) bit = HOTKEYF_ALT;
        else return 0;
        if (modifiers & bit) return 0;
        modifiers |= bit;
        text.remove_prefix(plus + 1);
    }

    constexpr struct NamedKey {
        const wchar_t* name;
        WORD key;
    } names[] = {
        { L"Esc", VK_ESCAPE }, { L"Enter", VK_RETURN }, { L"Space", VK_SPACE },
        { L"Tab", VK_TAB }, { L"Backspace", VK_BACK }, { L"Delete", VK_DELETE },
        { L"Insert", VK_INSERT }, { L"Home", VK_HOME }, { L"End", VK_END },
        { L"PageUp", VK_PRIOR }, { L"PageDown", VK_NEXT }, { L"Left", VK_LEFT },
        { L"Right", VK_RIGHT }, { L"Up", VK_UP }, { L"Down", VK_DOWN },
        { L"AppsKey", VK_APPS }, { L"NumpadAdd", VK_ADD }, { L"NumpadSubtract", VK_SUBTRACT },
        { L"NumpadMultiply", VK_MULTIPLY }, { L"NumpadDivide", VK_DIVIDE },
        { L"NumpadDecimal", VK_DECIMAL },
    };
    WORD key = 0;
    if (text.size() == 1) {
        const wchar_t c = text.front();
        if (c >= L'a' && c <= L'z') key = c - L'a' + 'A';
        else if ((c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9')) key = c;
        else key = SymbolKey(c);
    } else if (text.size() == 7 && Equal(text.substr(0, 6), L"Numpad") &&
               text.back() >= L'0' && text.back() <= L'9') {
        key = VK_NUMPAD0 + text.back() - L'0';
    } else if ((text.size() == 2 || text.size() == 3) && Equal(text.substr(0, 1), L"F") &&
               text[1] >= L'1' && text[1] <= L'9' && (text.size() == 2 || (text[2] >= L'0' && text[2] <= L'9'))) {
        const int number = text.size() == 2 ? text[1] - L'0' : (text[1] - L'0') * 10 + text[2] - L'0';
        if (number <= 24) key = VK_F1 + number - 1;
    } else {
        for (const auto& name : names) {
            if (Equal(text, name.name)) {
                key = name.key;
                break;
            }
        }
    }
    return key ? WithExtendedKey(key | MAKEWORD(0, modifiers)) : 0;
}

std::vector<WORD> ParseBindings(std::wstring_view text) {
    if (Equal(Trim(text), L"None")) return { 0 };

    std::vector<WORD> keys;
    for (;;) {
        const auto separator = text.find(L'|');
        const WORD key = ParseKey(text.substr(0, separator));
        if (!key) return {};
        keys.push_back(key);
        if (separator == text.npos) return keys;
        text.remove_prefix(separator + 1);
    }
}

} // namespace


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
    m_ctx.borderless = getInt(L"Settings", L"Borderless", 0) == 1;
    m_ctx.showToolbar = getInt(L"Settings", L"ShowToolbar", 0) == 1;
    m_ctx.alwaysOnTop = getInt(L"Settings", L"AlwaysOnTop", 0) == 1;
    m_ctx.smoothScaling = getInt(L"Settings", L"SmoothScaling", 1) == 1;
    m_ctx.enableFadeAnimation = getInt(L"Settings", L"EnableFadeAnimation", 1) == 1;
    m_ctx.isOsdVisible = getInt(L"Settings", L"ShowOSD", 0) == 1;
    m_ctx.showImageCounter = getInt(L"Settings", L"ShowImageCounter", 1) == 1;
    m_ctx.askToDelete = getInt(L"Settings", L"AskToDelete", 1) == 1;
    m_ctx.preserveZoomOnResize = getInt(L"Settings", L"PreserveZoomOnResize", 0) == 1;
    m_ctx.preserveZoomBetweenImages = getInt(L"Settings", L"PreserveZoomBetweenImages", 0) == 1;
    m_ctx.preservePanBetweenImages = getInt(L"Settings", L"PreservePanBetweenImages", 0) == 1;
    m_ctx.wrapAroundNavigation = getInt(L"Settings", L"WrapAround", 1) == 1;
    m_ctx.wheelNavigatesImages = getInt(L"Settings", L"WheelNavigatesImages", 0) == 1;
    m_ctx.showResizePercentage = getInt(L"Settings", L"ShowResizePercentage", 0) == 1;
    m_ctx.isAutoRefresh = getInt(L"Settings", L"AutoRefresh", 0) == 1;
    m_ctx.slideshowIntervalSeconds = getInt(L"Settings", L"SlideshowInterval", 3);

    extern int g_languageOverride;
    g_languageOverride = getInt(L"Settings", L"LanguageOverride", -1);

    int bgChoice = getInt(L"Settings", L"BackgroundColor", 0);
    m_ctx.bgColor = (bgChoice < 0 || bgChoice > static_cast<int>(BackgroundColor::TransparentDark))
        ? BackgroundColor::Grey : static_cast<BackgroundColor>(bgChoice);

    auto readZoomMode = [&](LPCWSTR key) -> std::optional<ZoomMode> {
        wchar_t value[32];
        GetPrivateProfileStringW(L"Settings", key, L"", value, ARRAYSIZE(value), path.c_str());
        const auto mode = Trim(value);
        if (mode == L"0" || Equal(mode, L"Fit")) return ZoomMode::Fit;
        if (mode == L"1" || Equal(mode, L"Actual")) return ZoomMode::Actual;
        if (mode == L"2" || Equal(mode, L"FitNoUpscale")) return ZoomMode::Adaptive;
        return std::nullopt;
    };
    m_ctx.defaultZoomMode = readZoomMode(L"DefaultZoomMode").value_or(ZoomMode::Fit);
    m_ctx.fullscreenZoomMode = readZoomMode(L"FullscreenZoomMode");

    int sortChoice = getInt(L"Settings", L"SortCriteria", 0);
    m_ctx.currentSortCriteria = sortChoice >= 0 && sortChoice <= static_cast<int>(SortCriteria::Random)
        ? static_cast<SortCriteria>(sortChoice) : SortCriteria::ByName;

    m_ctx.isSortAscending = getInt(L"Settings", L"SortAscending", 1) == 1;
    wp.length = sizeof(WINDOWPLACEMENT);
    wp.rcNormalPosition.left = CW_USEDEFAULT;
    wp.showCmd = SW_SHOWNORMAL;

    // Setup default before attempting read
    GetPrivateProfileStructW(L"Window", L"Placement", &wp, sizeof(WINDOWPLACEMENT), path.c_str());
    for (int i = 0; i < Act_Count; ++i) {
        const auto& action = actions[i];
        m_ctx.hotkeys[i] = WithExtendedKey(static_cast<WORD>(getInt(L"Keys", action.name, action.defaultKey)));
    }
    // Older versions persisted the default Custom Zoom shortcut under [Keys].
    if (m_ctx.hotkeys[Act_CustomZoom] == actions[Act_Redo].defaultKey &&
        getInt(L"Keys", L"Redo", -1) == static_cast<UINT>(-1)) {
        m_ctx.hotkeys[Act_CustomZoom] = actions[Act_CustomZoom].defaultKey;
    }

    const auto mouseCommand = [&](LPCWSTR key, WORD fallback) -> WORD {
        wchar_t value[64];
        GetPrivateProfileStringW(L"Mouse", key, L"", value, ARRAYSIZE(value), path.c_str());
        const auto name = Trim(value);
        if (name.empty()) return fallback;
        if (Equal(name, L"None")) return 0;
        for (const auto& action : actions) {
            if (Equal(name, action.name)) return action.command;
        }
        return fallback;
    };
    auto& mouse = m_ctx.mouse;
    mouse = {};
    mouse.middleClick = mouseCommand(L"MiddleClick", mouse.middleClick);
    mouse.xButton1 = mouseCommand(L"XButton1", mouse.xButton1);
    mouse.xButton2 = mouseCommand(L"XButton2", mouse.xButton2);
    mouse.doubleClick = mouseCommand(L"DoubleClick", mouse.doubleClick);
    mouse.ctrlDoubleClick = mouseCommand(L"CtrlDoubleClick", mouse.doubleClick);

    wchar_t bindings[8192];
    const DWORD length = GetPrivateProfileSectionW(L"Bindings", bindings, ARRAYSIZE(bindings), path.c_str());
    if (length == ARRAYSIZE(bindings) - 2) return; // The section was truncated.

    for (const wchar_t* entry = bindings; *entry; entry += wcslen(entry) + 1) {
        std::wstring_view line(entry);
        const auto equals = line.find(L'=');
        if (equals == line.npos) continue;
        const auto name = Trim(line.substr(0, equals));
        for (int i = 0; i < Act_Count; ++i) {
            if (Equal(name, actions[i].name)) {
                m_ctx.bindingOverrides[i] = ParseBindings(line.substr(equals + 1));
                break;
            }
        }
    }
}

void ViewerApp::WriteSettings(const std::wstring& path, const WINDOWPLACEMENT& wp, bool fullscreen, bool alwaysOnTop) {
    auto writeInt = [&](LPCWSTR section, LPCWSTR key, int val) {
        WritePrivateProfileStringW(section, key, std::to_wstring(val).c_str(), path.c_str());
        };

    writeInt(L"Settings", L"StartFullScreen", fullscreen ? 1 : 0);
    writeInt(L"Settings", L"ShowToolbar", m_ctx.showToolbar ? 1 : 0);
    writeInt(L"Settings", L"AlwaysOnTop", alwaysOnTop ? 1 : 0);
    writeInt(L"Settings", L"SmoothScaling", m_ctx.smoothScaling ? 1 : 0);
    writeInt(L"Settings", L"EnableFadeAnimation", m_ctx.enableFadeAnimation ? 1 : 0);
    writeInt(L"Settings", L"ShowOSD", m_ctx.isOsdVisible ? 1 : 0);
    writeInt(L"Settings", L"ShowImageCounter", m_ctx.showImageCounter ? 1 : 0);
    writeInt(L"Settings", L"AskToDelete", m_ctx.askToDelete ? 1 : 0);
    writeInt(L"Settings", L"PreserveZoomOnResize", m_ctx.preserveZoomOnResize ? 1 : 0);
    writeInt(L"Settings", L"PreserveZoomBetweenImages", m_ctx.preserveZoomBetweenImages ? 1 : 0);
    writeInt(L"Settings", L"PreservePanBetweenImages", m_ctx.preservePanBetweenImages ? 1 : 0);
    writeInt(L"Settings", L"WrapAround", m_ctx.wrapAroundNavigation ? 1 : 0);
    writeInt(L"Settings", L"WheelNavigatesImages", m_ctx.wheelNavigatesImages ? 1 : 0);
    writeInt(L"Settings", L"ShowResizePercentage", m_ctx.showResizePercentage ? 1 : 0);
    writeInt(L"Settings", L"AutoRefresh", m_ctx.isAutoRefresh ? 1 : 0);
    writeInt(L"Settings", L"SlideshowInterval", m_ctx.slideshowIntervalSeconds);

    extern int g_languageOverride;
    writeInt(L"Settings", L"LanguageOverride", g_languageOverride);
    writeInt(L"Settings", L"BackgroundColor", static_cast<int>(m_ctx.bgColor));
    writeInt(L"Settings", L"DefaultZoomMode", static_cast<int>(m_ctx.defaultZoomMode));
    writeInt(L"Settings", L"SortCriteria", static_cast<int>(m_ctx.currentSortCriteria));
    writeInt(L"Settings", L"SortAscending", m_ctx.isSortAscending ? 1 : 0);

    for (int i = 0; i < Act_Count; ++i) {
        writeInt(L"Keys", actions[i].name, m_ctx.hotkeys[i]);
    }

    if (!m_ctx.independentLaunch && !IsIconic(m_ctx.hWnd) && wp.rcNormalPosition.left != CW_USEDEFAULT) {
        WritePrivateProfileStructW(L"Window", L"Placement", const_cast<WINDOWPLACEMENT*>(&wp), sizeof(WINDOWPLACEMENT), path.c_str());
    }

    // Force flush INI cache 
    WritePrivateProfileStringW(NULL, NULL, NULL, path.c_str());
}

void ViewerApp::GetShortcutLabels(std::wstring (&labels)[Act_Count]) {
    const auto table = m_ctx.hAccelTable.get();
    if (!table) return;
    const int count = CopyAcceleratorTableW(table, nullptr, 0);
    std::vector<ACCEL> entries(count);
    CopyAcceleratorTableW(table, entries.data(), count);
    for (const auto& entry : entries) {
        BYTE mods = 0;
        if (entry.fVirt & FCONTROL) mods |= Ctrl;
        if (entry.fVirt & FSHIFT) mods |= Shift;
        if (entry.fVirt & FALT) mods |= HOTKEYF_ALT;
        for (int i = 0; i < Act_Count; ++i) {
            if (actions[i].command != entry.cmd) continue;
            if (!labels[i].empty()) labels[i] += L", ";
            labels[i] += GetHotkeyString(WithExtendedKey(MAKEWORD(entry.key, mods)));
            break;
        }
    }
}

void ViewerApp::UpdateAcceleratorTable() {
    m_ctx.hAccelTable.reset();
    std::fill_n(m_ctx.menuHotkeys, Act_Count, 0);

    std::vector<ACCEL> accels;
    auto add = [&](int action, WORD key) {
        if (!key) return;
        BYTE flags = FVIRTKEY;
        const BYTE modifiers = HIBYTE(key);
        if (modifiers & HOTKEYF_CONTROL) flags |= FCONTROL;
        if (modifiers & HOTKEYF_SHIFT) flags |= FSHIFT;
        if (modifiers & HOTKEYF_ALT) flags |= FALT;
        const WORD vk = LOBYTE(key);
        for (const ACCEL& existing : accels) {
            if (existing.key == vk && existing.fVirt == flags) return;
        }
        accels.push_back({ flags, vk, actions[action].command });
        if (!m_ctx.menuHotkeys[action]) m_ctx.menuHotkeys[action] = key;
    };

    for (int i = 0; i < Act_Count; ++i) {
        for (WORD key : m_ctx.bindingOverrides[i]) add(i, key);
    }
    for (int i = 0; i < Act_Count; ++i) {
        if (m_ctx.bindingOverrides[i].empty()) add(i, m_ctx.hotkeys[i]);
    }

    const auto addDefault = [&](ActionID action, WORD key) {
        if (m_ctx.bindingOverrides[action].empty() && m_ctx.hotkeys[action] == actions[action].defaultKey) {
            add(action, key);
        }
    };
    const WORD plus = SymbolKey(L'+');
    if (plus) {
        addDefault(Act_ZoomIn, plus | MAKEWORD(0, Ctrl));
        addDefault(Act_ZoomIn, MAKEWORD(LOBYTE(plus), Ctrl));
    }
    if (const WORD minus = SymbolKey(L'-')) addDefault(Act_ZoomOut, minus | MAKEWORD(0, Ctrl));
    addDefault(Act_Fit, MAKEWORD(VK_NUMPAD0, Ctrl));
    addDefault(Act_Actual, MAKEWORD('8', Ctrl));
    addDefault(Act_Actual, MAKEWORD('8', Ctrl | Shift));
    if (const WORD times = SymbolKey(L'*')) addDefault(Act_Actual, times | MAKEWORD(0, Ctrl));
    addDefault(Act_ContextMenu, WithExtendedKey(VK_APPS));

    if (!accels.empty()) {
        m_ctx.hAccelTable.reset(CreateAcceleratorTableW(accels.data(), static_cast<int>(accels.size())));
    }
}
