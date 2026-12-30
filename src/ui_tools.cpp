#include "viewer.h"
#include <stdio.h>
#include <format>
#include <iterator>
#include <numeric>

void ViewerApp::SetImageTitleDetails(UINT bitsPerPixel, LONGLONG fileSize) {
    m_ctx.imageTitleDetails = m_ctx.loadingFilePath;
    UINT width = 0, height = 0;
    if (GetCurrentImageSize(&width, &height) && width && height) {
        std::format_to(std::back_inserter(m_ctx.imageTitleDetails), L" {}x{}", width, height);
        if (bitsPerPixel) {
            std::format_to(std::back_inserter(m_ctx.imageTitleDetails), L"x{}", bitsPerPixel);
        }
        const UINT divisor = std::gcd(width, height);
        std::format_to(std::back_inserter(m_ctx.imageTitleDetails), L" {}/{}({:.3f}:1)",
            width / divisor, height / divisor, static_cast<double>(width) / height);
    }
    wchar_t sizeText[64];
    if (fileSize > 0 && StrFormatByteSizeW(fileSize, sizeText, ARRAYSIZE(sizeText))) {
        m_ctx.imageTitleDetails += L' ';
        m_ctx.imageTitleDetails += sizeText;
    }
    UpdateWindowTitle();
}

void ViewerApp::UpdateWindowTitleOnZoom() {
    if (!m_ctx.imageTitleDetails.empty() && !m_ctx.isLoading &&
        m_ctx.titleZoomPercent != static_cast<int>(m_ctx.zoomFactor * 100.0f + 0.5f)) {
        UpdateWindowTitle();
    }
}

void ViewerApp::UpdateWindowTitle() {
    if (m_ctx.imageTitleDetails.empty() || m_ctx.isLoading) return;

    m_ctx.titleZoomPercent = static_cast<int>(m_ctx.zoomFactor * 100.0f + 0.5f);
    std::wstring title = std::format(L"{} {}%", m_ctx.imageTitleDetails, m_ctx.titleZoomPercent);
    if (m_ctx.animationFrameDelays.size() > 1) {
        std::format_to(std::back_inserter(title), L" (Frame {}/{})",
            m_ctx.currentAnimationFrame + 1, m_ctx.animationFrameDelays.size());
    }
    SetWindowTextW(m_ctx.hWnd, title.c_str());
}

void ViewerApp::UpdateViewToCurrentFrame() {
    const bool wasPending = m_ctx.animationCompositePending;
    {
        std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
        if (!m_ctx.animationFrameDelays.empty()) {
            auto source = GetCompositedAnimationFrame(m_ctx.currentAnimationFrame);
            if (m_ctx.animationCompositePending) {
                StopAnimationTimer();
                if (!SetTimer(m_ctx.hWnd, ANIMATION_COMPOSE_TIMER_ID, USER_TIMER_MINIMUM, nullptr)) {
                    m_ctx.animationCompositePending = false;
                    m_ctx.lastCompositedFrame = -1;
                    m_ctx.isAnimationPaused = true;
                }
                return;
            }
            KillTimer(m_ctx.hWnd, ANIMATION_COMPOSE_TIMER_ID);
            if (!source) {
                StopAnimationTimer();
                m_ctx.isAnimationPaused = true;
                return;
            }
            m_ctx.currentAnimatedConverter = source;
            m_ctx.wicConverterOriginal = source;
            m_ctx.wicConverter = source;
            m_ctx.d2dBitmap = nullptr;
            m_ctx.animationD2DBitmap.Reset();
        }
    }
    if (!m_ctx.isAnimated) ApplyEffectsToView();
    UpdateWindowTitle();
    InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
    if (wasPending) StartAnimationTimer();
}

void ViewerApp::SizeStartupWindowToImage() {
    UINT width, height;
    if (!GetCurrentImageSize(&width, &height) || !width || !height) return;
    if (m_ctx.rotationAngle == 90 || m_ctx.rotationAngle == 270) std::swap(width, height);

    const POINT position = m_ctx.startupImagePosition;
    MONITORINFO monitor{ sizeof(monitor) };
    if (!GetMonitorInfoW(MonitorFromPoint(position, MONITOR_DEFAULTTONEAREST), &monitor)) return;
    const RECT& work = monitor.rcWork;
    const double scale = std::min({ 1.0, double(work.right - work.left) / width,
                                   double(work.bottom - work.top) / height });
    const int windowWidth = std::max(1, static_cast<int>(width * scale));
    const int windowHeight = std::max(1, static_cast<int>(height * scale));
    const int x = std::clamp<int>(position.x, work.left, work.right - windowWidth);
    const int y = std::clamp<int>(position.y, work.top, work.bottom - windowHeight);
    SetWindowPos(m_ctx.hWnd, nullptr, x, y, windowWidth, windowHeight, SWP_NOZORDER | SWP_NOACTIVATE);
}

void ViewerApp::ToggleFullScreen() {
    if (!m_ctx.isFullScreen) {
        m_ctx.savedStyle = GetWindowLong(m_ctx.hWnd, GWL_STYLE);

        m_ctx.windowPlacement.length = sizeof(WINDOWPLACEMENT);
        GetWindowPlacement(m_ctx.hWnd, &m_ctx.windowPlacement);

        HMONITOR hMonitor = MonitorFromWindow(m_ctx.hWnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi = { sizeof(mi) };
        GetMonitorInfo(hMonitor, &mi);

        SetWindowLong(m_ctx.hWnd, GWL_STYLE, WS_POPUP | WS_VISIBLE);

        // Do not make fullscreen topmost
        SetWindowPos(
            m_ctx.hWnd,
            HWND_TOP,
            mi.rcMonitor.left,
            mi.rcMonitor.top,
            mi.rcMonitor.right - mi.rcMonitor.left,
            mi.rcMonitor.bottom - mi.rcMonitor.top,
            SWP_FRAMECHANGED | SWP_SHOWWINDOW
        );

        m_ctx.isFullScreen = true;
    }
    else {
        SetWindowLong(m_ctx.hWnd, GWL_STYLE, m_ctx.savedStyle | WS_VISIBLE);
        SetWindowPlacement(m_ctx.hWnd, &m_ctx.windowPlacement);

        SetWindowPos(
            m_ctx.hWnd,
            m_ctx.alwaysOnTop ? HWND_TOPMOST : HWND_NOTOPMOST,
            0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED | SWP_SHOWWINDOW
        );

        m_ctx.isFullScreen = false;
    }

    UpdateZoomOnResize();
}
