#include "viewer.h"
#include <d2d1helper.h>
#include <numbers>
#include <cwchar>



bool ViewerApp::GetCurrentImageSize(UINT* width, UINT* height) {
   std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
    if (m_ctx.isSvg && m_ctx.svgDocument) {
        D2D1_SIZE_F size = m_ctx.svgDocument->GetViewportSize();
        *width = static_cast<UINT>(size.width);
        *height = static_cast<UINT>(size.height);
        return true;
    }
    else if (m_ctx.isAnimated) {
        *width = m_ctx.originalWidth;
        *height = m_ctx.originalHeight;
        return true;
    }
    else if (m_ctx.isDownscaled) {
        *width = m_ctx.originalWidth;
        *height = m_ctx.originalHeight;
        return true;
    }
    else if (m_ctx.wicConverter) {
        return SUCCEEDED(m_ctx.wicConverter->GetSize(width, height));
    }
    return false;
}

static bool IsDeviceLost(HRESULT hr) {
    return hr == D2DERR_RECREATE_TARGET || hr == DXGI_ERROR_DEVICE_REMOVED ||
        hr == DXGI_ERROR_DEVICE_RESET || hr == DXGI_ERROR_DEVICE_HUNG ||
        hr == DXGI_ERROR_DRIVER_INTERNAL_ERROR;
}

void ViewerApp::CreateDeviceResources() {
    if (!m_ctx.renderTarget) {
        // Clear any incomplete/old resource set before creating a new swap chain.
        DiscardDeviceResources();
        const HRESULT setupHr = [&]() -> HRESULT {
            RECT rc{};
            if (!GetClientRect(m_ctx.hWnd, &rc)) return HRESULT_FROM_WIN32(GetLastError());
            UINT width = std::max(1L, rc.right - rc.left);
            UINT height = std::max(1L, rc.bottom - rc.top);
            D3D_FEATURE_LEVEL featureLevels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0, D3D_FEATURE_LEVEL_9_3 };
            ComPtr<ID3D11Device> d3dDevice;
            // Try gpu - single threaded
            HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, 0, D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_SINGLETHREADED, featureLevels, ARRAYSIZE(featureLevels), D3D11_SDK_VERSION, &d3dDevice, nullptr, nullptr);
            // Fallback to software emulation
            if (FAILED(hr)) {
                hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, 0, D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_SINGLETHREADED, featureLevels, ARRAYSIZE(featureLevels), D3D11_SDK_VERSION, &d3dDevice, nullptr, nullptr);
            }

            if (FAILED(hr)) return hr;

            ComPtr<IDXGIDevice> dxgiDevice;
            hr = d3dDevice.As(&dxgiDevice);
            if (FAILED(hr)) return hr;

            ComPtr<ID2D1Device> d2dDevice;
            hr = m_ctx.d2dFactory->CreateDevice(dxgiDevice.Get(), &d2dDevice);
            if (FAILED(hr)) return hr;
            hr = d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &m_ctx.renderTarget);
            if (FAILED(hr)) return hr;

            ComPtr<IDXGIAdapter> dxgiAdapter;
            hr = dxgiDevice->GetAdapter(&dxgiAdapter);
            if (FAILED(hr)) return hr;
            ComPtr<IDXGIFactory2> dxgiFactory;
            hr = dxgiAdapter->GetParent(IID_PPV_ARGS(&dxgiFactory));
            if (FAILED(hr)) return hr;
            DXGI_SWAP_CHAIN_DESC1 swapDesc = {};
            swapDesc.Width = width;
            swapDesc.Height = height;
            swapDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            swapDesc.SampleDesc.Count = 1;
            swapDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            swapDesc.BufferCount = 2;
            swapDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
            hr = dxgiFactory->CreateSwapChainForHwnd(d3dDevice.Get(), m_ctx.hWnd, &swapDesc, nullptr, nullptr, &m_ctx.swapChain);
            if (FAILED(hr)) return hr;

            // Leave Alt+Enter to the viewer's accelerators (Image Details by default).
            hr = dxgiFactory->MakeWindowAssociation(m_ctx.hWnd, DXGI_MWA_NO_ALT_ENTER);
            if (FAILED(hr)) return hr;

            ComPtr<IDXGISurface> backBuffer;
            hr = m_ctx.swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
            if (FAILED(hr)) return hr;
            D2D1_BITMAP_PROPERTIES1 bmpProps = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
            ComPtr<ID2D1Bitmap1> targetBmp;
            hr = m_ctx.renderTarget->CreateBitmapFromDxgiSurface(backBuffer.Get(), &bmpProps, &targetBmp);
            if (FAILED(hr)) return hr;
            m_ctx.renderTarget->SetTarget(targetBmp.Get());

            hr = m_ctx.renderTarget->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), &m_ctx.textBrush);
            if (SUCCEEDED(hr)) {
                hr = m_ctx.renderTarget->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), &m_ctx.cropRectBrush);
            }
            if (SUCCEEDED(hr)) {
                hr = m_ctx.renderTarget->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.55f), &m_ctx.fadeBrush);
            }
            if (SUCCEEDED(hr)) {
                float dpiScale = GetDpiForWindow(m_ctx.hWnd) / 96.0f;
                wchar_t localeName[LOCALE_NAME_MAX_LENGTH] = {};
                if (!GetUserDefaultLocaleName(localeName, ARRAYSIZE(localeName))) {
                    wcscpy_s(localeName, L"en-US");
                }

                hr = m_ctx.writeFactory->CreateTextFormat(
                    L"Segoe UI",
                    nullptr,
                    DWRITE_FONT_WEIGHT_NORMAL,
                    DWRITE_FONT_STYLE_NORMAL,
                    DWRITE_FONT_STRETCH_NORMAL,
                    14.0f * dpiScale,
                    localeName,
                    &m_ctx.textFormat
                );
            }
            if (SUCCEEDED(hr)) {
                hr = m_ctx.textFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            }
            if (SUCCEEDED(hr)) {
                hr = m_ctx.textFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
            }
            return hr;
        }();
        if (FAILED(setupHr)) {
            DiscardDeviceResources();
            return;
        }
    }

    if (m_ctx.renderTarget && m_ctx.isSvg && !m_ctx.svgCreationAttempted && !m_ctx.svgData.empty()) {
        // Retry only after an image change or device recreation.
        m_ctx.svgCreationAttempted = true;
        ComPtr<ID2D1DeviceContext5> dc5;
        if (SUCCEEDED(m_ctx.renderTarget->QueryInterface(IID_PPV_ARGS(&dc5)))) {
            ComPtr<IStream> stream;
            stream.Attach(SHCreateMemStream(m_ctx.svgData.data(), static_cast<UINT>(m_ctx.svgData.size())));
            if (stream) {
                const HRESULT hr = dc5->CreateSvgDocument(stream.Get(), D2D1::SizeF(1000.0f, 1000.0f), &m_ctx.svgDocument);
                if (IsDeviceLost(hr)) {
                    DiscardDeviceResources();
                    InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
                    return;
                }
            }
        }
    }

    const bool darkCheckerboard = m_ctx.bgColor == BackgroundColor::TransparentDark;
    if (m_ctx.bgColor == BackgroundColor::Transparent || darkCheckerboard) {
        if (!m_ctx.checkerboardBrush && m_ctx.renderTarget) {
            const UINT32 lightSquare = darkCheckerboard ? 0xFF2D3236 : 0xFFCCCCCC;
            const UINT32 darkSquare = darkCheckerboard ? 0xFF1D2124 : 0xFF999999;
            const int dim = 8;
            const int w = dim * 2; const int h = dim * 2;
            std::vector<UINT32> pixels(w * h);
            for (int y = 0; y < h; ++y) {
                for (int x = 0; x < w; ++x) {
                    bool isLight = ((x / dim) % 2) == ((y / dim) % 2);
                    pixels[y * w + x] = isLight ? lightSquare : darkSquare;
                }
            }
            ComPtr<ID2D1Bitmap> checkerboardBitmap;
            D2D1_SIZE_U size = D2D1::SizeU(w, h);
            D2D1_BITMAP_PROPERTIES props = D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
            HRESULT hr = m_ctx.renderTarget->CreateBitmap(size, pixels.data(), w * 4, &props, &checkerboardBitmap);
            if (SUCCEEDED(hr)) {
                D2D1_BITMAP_BRUSH_PROPERTIES brushProps = D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_WRAP, D2D1_EXTEND_MODE_WRAP, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
                hr = m_ctx.renderTarget->CreateBitmapBrush(checkerboardBitmap.Get(), brushProps, &m_ctx.checkerboardBrush);
            }
            if (IsDeviceLost(hr)) {
                DiscardDeviceResources();
                InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
            }
        }
    }
    else {
        if (m_ctx.checkerboardBrush) {
            m_ctx.checkerboardBrush = nullptr;
        }
    }
}

void ViewerApp::DiscardDeviceResources() {
   std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
    // Unbind the back buffer before releasing its swap chain and device context.
    if (m_ctx.renderTarget) m_ctx.renderTarget->SetTarget(nullptr);
    m_ctx.textBrush = nullptr;
    m_ctx.textFormat = nullptr;
    m_ctx.checkerboardBrush = nullptr;
    m_ctx.cropRectBrush = nullptr;
    m_ctx.fadeBrush = nullptr;
    m_ctx.svgDocument = nullptr;
    m_ctx.svgCreationAttempted = false;
    m_ctx.d2dBitmap = nullptr;
    m_ctx.animationD2DBitmap.Reset();
    m_ctx.detailBitmap = nullptr;
    m_ctx.detailRect = {};
    m_ctx.detailFailed = false;
    m_ctx.osdLayout.Reset();
    m_ctx.renderTarget.Reset();
    m_ctx.swapChain.Reset();
}

static constexpr float OverlayPaddingFactor = 0.55f;
static constexpr float OverlayCornerFactor = 0.4f;

void ViewerApp::DrawOsdOverlay(ID2D1DeviceContext* renderTarget, float bottomInset) {
    if (!m_ctx.textFormat || !m_ctx.textBrush || !m_ctx.fadeBrush) return;
    const auto size = renderTarget->GetSize();
    const float em = m_ctx.textFormat->GetFontSize();
    const float padding = em * OverlayPaddingFactor;
    const float corner = em * OverlayCornerFactor;
    const float textWidth = size.width - padding * 4;
    if (textWidth <= 0 || size.height <= padding * 4 + bottomInset) return;

    if (!m_ctx.isOsdCacheValid) {
        m_ctx.osdLayout.Reset();
        ImageProperties props = GetCurrentOsdProperties();
        if (props.filePath.empty()) {
            m_ctx.cachedOsdText.clear();
            return;
        }

        std::wstring osdText = props.dimensions + L"  \u00b7  " + props.imageFormat + L"\n";
        auto appendField = [&](const wchar_t* label, const std::wstring& value) {
            if (value.empty() || value == L"N/A") return;
            if (osdText.back() != L'\n') osdText += L"  ";
            osdText += label;
            osdText += value;
        };
        auto endRow = [&] {
            if (osdText.back() != L'\n') osdText += L'\n';
        };

        appendField(L"", props.fileSize);
        appendField(L"", props.bitDepth);
        endRow();
        appendField(L"", props.cameraModel.empty() || props.cameraModel == L"N/A"
            ? props.cameraMake : props.cameraModel);
        appendField(L"", props.dateTaken);
        endRow();
        appendField(L"", props.fStop);
        appendField(L"", props.exposureTime);
        appendField(L"ISO: ", props.iso);
        if (osdText.back() == L'\n') osdText.pop_back();

        m_ctx.cachedOsdText = std::move(osdText);
        m_ctx.isOsdCacheValid = true;
    }

    if (m_ctx.cachedOsdText.empty()) return;
    if (!m_ctx.osdLayout || m_ctx.osdLayout->GetMaxWidth() != textWidth) {
        m_ctx.osdLayout.Reset();
        if (FAILED(m_ctx.writeFactory->CreateTextLayout(m_ctx.cachedOsdText.c_str(),
            static_cast<UINT32>(m_ctx.cachedOsdText.size()), m_ctx.textFormat.Get(),
            textWidth, size.height, &m_ctx.osdLayout))) return;
        const auto headingLength = static_cast<UINT32>(std::min(m_ctx.cachedOsdText.find(L'\n'), m_ctx.cachedOsdText.size()));
        m_ctx.osdLayout->SetFontWeight(DWRITE_FONT_WEIGHT_SEMI_BOLD, { 0, headingLength });
        if (FAILED(m_ctx.osdLayout->GetMetrics(&m_ctx.osdMetrics))) {
            m_ctx.osdLayout.Reset();
            return;
        }
    }

    const float bottom = size.height - padding - bottomInset;
    const float top = std::max(padding, bottom - m_ctx.osdMetrics.height - padding * 2);
    const float right = std::min(size.width - padding, padding * 3 + m_ctx.osdMetrics.width);

    renderTarget->SetTransform(D2D1::Matrix3x2F::Identity());
    renderTarget->FillRoundedRectangle(D2D1::RoundedRect(
        D2D1::RectF(padding, top, right, bottom), corner, corner), m_ctx.fadeBrush.Get());
    const bool clip = top + padding * 2 + m_ctx.osdMetrics.height > bottom;
    if (clip) renderTarget->PushAxisAlignedClip(
        D2D1::RectF(padding, top, right, bottom - padding), D2D1_ANTIALIAS_MODE_ALIASED);
    m_ctx.textBrush->SetColor(D2D1::ColorF(D2D1::ColorF::White));
    renderTarget->DrawTextLayout(D2D1::Point2F(padding * 2, top + padding),
        m_ctx.osdLayout.Get(), m_ctx.textBrush.Get());
    if (clip) renderTarget->PopAxisAlignedClip();
}

static bool IsIntegerZoom(float zoom) {
    return zoom >= 1.0f && zoom == std::floor(zoom);
}

static D2D1::Matrix3x2F BitmapTransform(const AppContext& ctx, D2D1_SIZE_F bitmapSize,
    D2D1_SIZE_F viewport, float ratioX, float ratioY) {
    auto center = D2D1::Point2F(bitmapSize.width / 2, bitmapSize.height / 2);
    float scaleX = (ctx.isFlippedHorizontal ? -ctx.zoomFactor : ctx.zoomFactor) / ratioX;
    float scaleY = ctx.zoomFactor / ratioY;
    auto transform = D2D1::Matrix3x2F::Rotation(static_cast<float>(ctx.rotationAngle), center) *
        D2D1::Matrix3x2F::Scale(scaleX, scaleY, center) *
        D2D1::Matrix3x2F::Translation(viewport.width / 2 - center.x + ctx.offsetX,
            viewport.height / 2 - center.y + ctx.offsetY);
    if (!ctx.isSvg && IsIntegerZoom(ctx.zoomFactor)) {
        // Centering can put bitmap edges between device pixels, even at 100%.
        transform._31 = std::round(transform._31);
        transform._32 = std::round(transform._32);
    }
    return transform;
}

void ViewerApp::FinishDetailDecode() {
    auto result = m_ctx.detailDecode;
    if (!result) return;
    std::unique_ptr<BYTE[]> pixels;
    {
        std::lock_guard lock(result->mutex);
        if (!result->ready) return;
        pixels = std::move(result->pixels);
    }
    m_ctx.detailDecode.reset();
    if (!IsSequenceValid(result->sequence)) return;
    if (!pixels) {
        m_ctx.detailFailed = true;
        return;
    }
    if (!m_ctx.renderTarget) return;

    const auto& region = result->region;
    const auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.f, 96.f);
    ComPtr<ID2D1Bitmap1> bitmap;
    const HRESULT hr = m_ctx.renderTarget->CreateBitmap(D2D1::SizeU(region.Width, region.Height),
        pixels.get(), region.Width * 4, props, &bitmap);
    if (SUCCEEDED(hr)) {
        m_ctx.detailRect = region;
        m_ctx.detailBitmap = std::move(bitmap);
    }
    else if (IsDeviceLost(hr)) {
        DiscardDeviceResources();
        InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
    }
    else {
        m_ctx.detailFailed = true;
    }
}

void ViewerApp::UpdateDetail(const D2D1::Matrix3x2F& transform, D2D1_SIZE_F viewport) {
    if (m_ctx.detailDecode || m_ctx.detailFailed) return;
    auto inverse = transform;
    if (!inverse.Invert()) return;

    auto visibleRegion = [&](float padding) {
        // Image rotation is limited to quarter turns, so opposite corners bound the region.
        const auto first = inverse.TransformPoint(D2D1::Point2F(-padding, -padding));
        const auto last = inverse.TransformPoint(D2D1::Point2F(viewport.width + padding, viewport.height + padding));
        const float width = static_cast<float>(m_ctx.originalWidth);
        const float height = static_cast<float>(m_ctx.originalHeight);
        const auto left = static_cast<INT>(std::clamp(std::floor(std::min(first.x, last.x)), 0.f, width));
        const auto top = static_cast<INT>(std::clamp(std::floor(std::min(first.y, last.y)), 0.f, height));
        const auto right = static_cast<INT>(std::clamp(std::ceil(std::max(first.x, last.x)), 0.f, width));
        const auto bottom = static_cast<INT>(std::clamp(std::ceil(std::max(first.y, last.y)), 0.f, height));
        return WICRect{ left, top, right - left, bottom - top };
    };

    const auto visible = visibleRegion(2.f);
    if (!visible.Width || !visible.Height) return;
    const auto& cached = m_ctx.detailRect;
    if (m_ctx.detailBitmap && visible.X >= cached.X && visible.Y >= cached.Y &&
        visible.X + visible.Width <= cached.X + cached.Width &&
        visible.Y + visible.Height <= cached.Y + cached.Height) return;

    // Keep a margin around the viewport so small pans reuse the decoded pixels.
    RequestDetail(visibleRegion(128.f), visible);
}

void ViewerApp::Render() {
    CreateDeviceResources();
    FinishDetailDecode();
    if (!m_ctx.renderTarget) return;

    HRESULT bitmapHr = S_OK;
    m_ctx.renderTarget->BeginDraw();
    if (m_ctx.checkerboardBrush) {
        D2D1_SIZE_F rtSize = m_ctx.renderTarget->GetSize();
        m_ctx.renderTarget->SetTransform(D2D1::Matrix3x2F::Identity());
        m_ctx.renderTarget->FillRectangle(D2D1::RectF(0, 0, rtSize.width, rtSize.height), m_ctx.checkerboardBrush.Get());
    }
    else {
        D2D1_COLOR_F color;
        switch (m_ctx.bgColor) {
        case BackgroundColor::Black: color = D2D1::ColorF(0.0f, 0.0f, 0.0f); break;
        case BackgroundColor::White: color = D2D1::ColorF(1.0f, 1.0f, 1.0f); break;
        default:
        case BackgroundColor::Grey: color = D2D1::ColorF(0.117f, 0.117f, 0.117f);
            break;
        }
        m_ctx.renderTarget->Clear(color);
    }

    if (m_ctx.isLoading && (GetTickCount64() - m_ctx.loadStartTime >= 700)) {
        RECT rc;
        GetClientRect(m_ctx.hWnd, &rc);
        D2D1_RECT_F layoutRect = D2D1::RectF(
            static_cast<float>(rc.left),
            static_cast<float>(rc.top),
            static_cast<float>(rc.right),
            static_cast<float>(rc.bottom)
        );
        D2D1_COLOR_F textColor;
        if (m_ctx.bgColor == BackgroundColor::White || m_ctx.bgColor == BackgroundColor::Transparent) {
            textColor = D2D1::ColorF(D2D1::ColorF::Black);
        }
        else {
            textColor = D2D1::ColorF(D2D1::ColorF::White);
        }
        m_ctx.textBrush->SetColor(textColor);

        m_ctx.renderTarget->SetTransform(D2D1::Matrix3x2F::Identity());
        m_ctx.textFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        m_ctx.textFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        const wchar_t* loadTxt = Tr(StrId::Loading);
        m_ctx.renderTarget->DrawTextW(
            loadTxt,
            static_cast<UINT32>(wcslen(loadTxt)),
            m_ctx.textFormat.Get(),
            layoutRect,
            m_ctx.textBrush.Get()
        );
        m_ctx.textFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        m_ctx.textFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    }
    else {
        ComPtr<ID2D1Bitmap> bitmapToDraw;
        bool hasImage = false;

        if (m_ctx.isAnimated) {
           std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
            if (!m_ctx.animationD2DBitmap && m_ctx.currentAnimatedConverter) {
                D2D1_BITMAP_PROPERTIES props = D2D1::BitmapProperties(
                    D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                    96.0f, 96.0f
                );
                bitmapHr = m_ctx.renderTarget->CreateBitmapFromWicBitmap(
                    m_ctx.currentAnimatedConverter.Get(), &props, &m_ctx.animationD2DBitmap);
            }
            bitmapToDraw = m_ctx.animationD2DBitmap;
            hasImage = (bitmapToDraw != nullptr);
        }
        else if (!m_ctx.isSvg) {
           std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
            if (!m_ctx.d2dBitmap && m_ctx.wicConverter) {
                ComPtr<IWICBitmapSource> source = m_ctx.wicConverter;
                D2D1_BITMAP_PROPERTIES props = D2D1::BitmapProperties(
                    D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                    96.0f, 96.0f
                );
                bitmapHr = m_ctx.renderTarget->CreateBitmapFromWicBitmap(
                    source.Get(),
                    &props,
                    &m_ctx.d2dBitmap
                );
                m_ctx.animationD2DBitmap.Reset();
            }
            bitmapToDraw = m_ctx.d2dBitmap;
            hasImage = (m_ctx.wicConverter != nullptr);
        }

        bool isSvgToDraw = (m_ctx.isSvg && m_ctx.svgDocument);
        if (isSvgToDraw) hasImage = true;

        if ((bitmapToDraw || isSvgToDraw) && !IsIconic(m_ctx.hWnd)) {
            D2D1_SIZE_F bmpSize;
            if (isSvgToDraw) {
                bmpSize = m_ctx.svgDocument->GetViewportSize();
            }
            else {
                bmpSize = bitmapToDraw->GetSize();
            }

            D2D1_SIZE_F rtSize = m_ctx.renderTarget->GetSize();
            // Keep the exact width and height ratios of the preview.
            float ratioX = m_ctx.isDownscaled ? bmpSize.width / m_ctx.originalWidth : 1.0f;
            float ratioY = m_ctx.isDownscaled ? bmpSize.height / m_ctx.originalHeight : 1.0f;
            auto transform = BitmapTransform(m_ctx, bmpSize, rtSize, ratioX, ratioY);
            m_ctx.renderTarget->SetTransform(transform);
            bool drewHighRes = false;
            float opacity = 1.0f;
            if (m_ctx.isFading) {
                ULONGLONG elapsed = GetTickCount64() - m_ctx.fadeStartTime;
                const float FADE_DURATION = 120.0f;
                if (elapsed >= FADE_DURATION) {
                    m_ctx.isFading = false;
                }
                else {
                    opacity = static_cast<float>(elapsed) / FADE_DURATION;
                }
            }

            if (isSvgToDraw) {
                ComPtr<ID2D1DeviceContext5> dc5;
                if (SUCCEEDED(m_ctx.renderTarget->QueryInterface(IID_PPV_ARGS(&dc5)))) {
                    dc5->DrawSvgDocument(m_ctx.svgDocument.Get());
                }
            }
            else {
                const bool nearest = !m_ctx.smoothScaling || IsIntegerZoom(m_ctx.zoomFactor);
                const auto detailInterpolation = nearest ? D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR :
                    D2D1_INTERPOLATION_MODE_CUBIC;
                const auto bitmapInterpolation = m_ctx.isDownscaled && !nearest ?
                    D2D1_INTERPOLATION_MODE_LINEAR : detailInterpolation;

                // Draw base bitmap 
                m_ctx.renderTarget->DrawBitmap(
                    bitmapToDraw.Get(), nullptr, opacity,
                    bitmapInterpolation, nullptr, nullptr
                );

                if (m_ctx.isDownscaled && m_ctx.zoomFactor > m_ctx.downscaleRatio && m_ctx.wicStream &&
                    !m_ctx.rawFileData.empty() && !m_ctx.isFading && !m_ctx.isLoading) {
                    auto detailTransform = D2D1::Matrix3x2F::Scale(ratioX, ratioY) * transform;
                    UpdateDetail(detailTransform, rtSize);
                    if (m_ctx.detailBitmap) {
                        const auto& region = m_ctx.detailRect;
                        m_ctx.renderTarget->SetTransform(detailTransform);
                        m_ctx.renderTarget->DrawBitmap(m_ctx.detailBitmap.Get(),
                            D2D1::RectF(static_cast<float>(region.X), static_cast<float>(region.Y),
                                static_cast<float>(region.X + region.Width), static_cast<float>(region.Y + region.Height)),
                            1.f, detailInterpolation);
                        m_ctx.renderTarget->SetTransform(transform);
                        drewHighRes = true;
                    }
                }
            }

            UINT cropWidth, cropHeight;
            if (bitmapToDraw && m_ctx.isCropMode && GetCropImageSize(cropWidth, cropHeight)) {
                DrawCropOverlay(bitmapToDraw.Get(), transform,
                    bmpSize.width / cropWidth, bmpSize.height / cropHeight, drewHighRes);
            }
        }
        else if (!hasImage && !m_ctx.isLoading && m_ctx.textFormat && m_ctx.textBrush) {
            const auto size = m_ctx.renderTarget->GetSize();
            const float em = m_ctx.textFormat->GetFontSize();
            const float margin = std::min(em, size.width * 0.05f);
            std::wstring prompt = Tr(StrId::OpenImage);
            const auto headingLength = static_cast<UINT32>(prompt.size());
            prompt += L"\n\n";
            if (m_ctx.menuHotkeys[Act_Open]) {
                prompt += GetHotkeyString(m_ctx.menuHotkeys[Act_Open]);
                prompt += L"  \u00b7  ";
            }
            prompt += Tr(StrId::EmptyPrompt);

            ComPtr<IDWriteTextLayout> layout;
            if (SUCCEEDED(m_ctx.writeFactory->CreateTextLayout(prompt.c_str(),
                static_cast<UINT32>(prompt.size()), m_ctx.textFormat.Get(),
                size.width - margin * 2, size.height, &layout))) {
                layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                layout->SetFontSize(em * 1.6f, { 0, headingLength });
                layout->SetFontWeight(DWRITE_FONT_WEIGHT_SEMI_BOLD, { 0, headingLength });
                const bool light = m_ctx.bgColor == BackgroundColor::White ||
                    m_ctx.bgColor == BackgroundColor::Transparent;
                m_ctx.textBrush->SetColor(D2D1::ColorF(light ? D2D1::ColorF::Black : D2D1::ColorF::White));
                m_ctx.renderTarget->SetTransform(D2D1::Matrix3x2F::Identity());
                m_ctx.renderTarget->DrawTextLayout(D2D1::Point2F(margin, 0),
                    layout.Get(), m_ctx.textBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
        }

        float countInset = 0.0f;
        if (m_ctx.showImageCounter && hasImage && !m_ctx.isLoading && !m_ctx.isCropMode && m_ctx.textFormat &&
            m_ctx.textBrush && m_ctx.fadeBrush && m_ctx.currentImageIndex >= 0 &&
            static_cast<size_t>(m_ctx.currentImageIndex) < m_ctx.imageFiles.size()) {
            wchar_t count[48];
            const int length = swprintf_s(count, L"%d / %zu", m_ctx.currentImageIndex + 1, m_ctx.imageFiles.size());
            const float em = m_ctx.textFormat->GetFontSize();
            const float padding = em * OverlayPaddingFactor;
            const float corner = em * OverlayCornerFactor;
            const auto size = m_ctx.renderTarget->GetSize();
            const float width = length * em * 0.65f;
            const float height = em * 1.3f;
            if (length > 0 && size.width >= width + padding * 4 && size.height >= height + padding * 4) {
                const float top = size.height - height - padding * 3;
                m_ctx.renderTarget->SetTransform(D2D1::Matrix3x2F::Identity());
                m_ctx.renderTarget->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(padding, top,
                    width + padding * 3, size.height - padding), corner, corner), m_ctx.fadeBrush.Get());
                m_ctx.textBrush->SetColor(D2D1::ColorF(D2D1::ColorF::White));
                m_ctx.renderTarget->DrawTextW(count, static_cast<UINT32>(length), m_ctx.textFormat.Get(),
                    D2D1::RectF(padding * 2, top + padding, width + padding * 2, size.height - padding * 2),
                    m_ctx.textBrush.Get());
                countInset = height + padding * 3;
            }
        }

        if (m_ctx.isOsdVisible && hasImage && !m_ctx.isLoading) {
            DrawOsdOverlay(m_ctx.renderTarget.Get(), countInset);
        }
        if (m_ctx.isSelectingZoom && m_ctx.cropRectBrush && m_ctx.fadeBrush) {
            const auto& r = m_ctx.zoomRect;
            const auto box = D2D1::RectF(float(r.left), float(r.top), float(r.right), float(r.bottom));
            const float stroke = GetDpiForWindow(m_ctx.hWnd) / 96.0f;
            m_ctx.renderTarget->SetTransform(D2D1::Matrix3x2F::Identity());
            m_ctx.renderTarget->DrawRectangle(box, m_ctx.fadeBrush.Get(), 3 * stroke);
            m_ctx.renderTarget->DrawRectangle(box, m_ctx.cropRectBrush.Get(), stroke);
        }
    }

    const HRESULT drawHr = m_ctx.renderTarget->EndDraw();
    // Do not present an incomplete draw, and never overwrite its failure.
    const HRESULT presentHr = SUCCEEDED(drawHr) && SUCCEEDED(bitmapHr) && m_ctx.swapChain ?
        m_ctx.swapChain->Present(1, 0) : S_OK;
    if (IsDeviceLost(bitmapHr) || FAILED(drawHr) || FAILED(presentHr)) {
        DiscardDeviceResources();
        InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
    }
    else if (m_ctx.isFading && !m_ctx.isLoading) {
        InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
    }
}

void ViewerApp::FitImageToWindow(ZoomMode mode) {
    m_ctx.readingMode = false;
    m_ctx.readingFit = false;
    m_ctx.zoomMode = mode;

    UINT imgWidth, imgHeight;
    if (!GetCurrentImageSize(&imgWidth, &imgHeight)) return;

    RECT clientRect;
    GetClientRect(m_ctx.hWnd, &clientRect);
    if (IsRectEmpty(&clientRect)) return;

    float clientWidth = static_cast<float>(clientRect.right - clientRect.left);
    float clientHeight = static_cast<float>(clientRect.bottom - clientRect.top);
    float imageWidth = static_cast<float>(imgWidth);
    float imageHeight = static_cast<float>(imgHeight);

    if (m_ctx.rotationAngle == 90 || m_ctx.rotationAngle == 270) {
        std::swap(imageWidth, imageHeight);
    }

    if (imageWidth <= 0 || imageHeight <= 0) return;
    m_ctx.zoomFactor = std::min(clientWidth / imageWidth, clientHeight / imageHeight);
    if (mode == ZoomMode::Adaptive && !m_ctx.isDownscaled) {
        m_ctx.zoomFactor = std::min(1.0f, m_ctx.zoomFactor);
    }
    m_ctx.offsetX = 0.0f;
    m_ctx.offsetY = 0.0f;
    UpdateWindowTitleOnZoom();
    InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
}

void ViewerApp::UpdateZoomOnResize(bool fullscreenChanged) {
    // Carry the new mode through navigation, including an image still loading.
    if (fullscreenChanged && m_ctx.fullscreenZoomMode && !m_ctx.preserveZoomOnResize && !m_ctx.readingMode) {
        m_ctx.zoomMode = m_ctx.AutomaticZoomMode();
    }
    if (m_ctx.isLoading) return;

    if (m_ctx.readingFit) {
        FitReadingPage(ReadingPosition::Keep);
    }
    else if (!m_ctx.preserveZoomOnResize && !m_ctx.readingMode) {
        const ZoomMode mode = m_ctx.preserveZoomBetweenImages ? m_ctx.zoomMode : m_ctx.AutomaticZoomMode();
        if (m_ctx.fullscreenZoomMode && (fullscreenChanged || m_ctx.isFullScreen) && mode == ZoomMode::Actual) SetActualSize();
        else FitImageToWindow(mode == ZoomMode::Adaptive ? ZoomMode::Adaptive : ZoomMode::Fit);
    }
    InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
}

void ViewerApp::ApplyZoomForNewImage(bool backwards) {
    if (m_ctx.readingMode && (m_ctx.readingFit || !m_ctx.preserveZoomBetweenImages)) {
        FitReadingPage(backwards ? ReadingPosition::Bottom : ReadingPosition::Top);
    }
    else {
        const ZoomMode mode = m_ctx.preserveZoomBetweenImages && m_ctx.hasShownImage ?
            m_ctx.zoomMode : m_ctx.AutomaticZoomMode();
        switch (mode) {
        case ZoomMode::Fit:
        case ZoomMode::Adaptive: FitImageToWindow(mode); break;
        case ZoomMode::Actual: SetActualSize(); break;
        case ZoomMode::Manual: SetZoomLevel(m_ctx.zoomFactor); break;
        }
    }
    m_ctx.hasShownImage = true;
}

bool ViewerApp::GetReadingPageSize(float& fitZoom, float& viewportHeight, UINT& imageHeight) {
    UINT width, height;
    RECT client{};
    if (!GetCurrentImageSize(&width, &height) || !width || !height ||
        !GetClientRect(m_ctx.hWnd, &client) || IsRectEmpty(&client)) return false;

    if (m_ctx.rotationAngle == 90 || m_ctx.rotationAngle == 270) {
        std::swap(width, height);
    }
    fitZoom = static_cast<float>(client.right - client.left) / width;
    viewportHeight = static_cast<float>(client.bottom - client.top);
    imageHeight = height;
    return true;
}

void ViewerApp::FitReadingPage(ReadingPosition position) {
    float fitZoom, viewportHeight;
    UINT imageHeight;
    if (!GetReadingPageSize(fitZoom, viewportHeight, imageHeight)) return;

    const bool keepZoom = position == ReadingPosition::Keep && m_ctx.preserveZoomOnResize;
    const float zoom = keepZoom ? m_ctx.zoomFactor : fitZoom;
    const float top = (imageHeight * zoom - viewportHeight) / 2.0f;
    switch (position) {
    case ReadingPosition::Top: m_ctx.offsetY = top; break;
    case ReadingPosition::Bottom: m_ctx.offsetY = -top; break;
    case ReadingPosition::Keep:
        m_ctx.offsetY = std::clamp(m_ctx.offsetY * zoom / m_ctx.zoomFactor, -std::abs(top), std::abs(top));
        break;
    }
    m_ctx.zoomFactor = zoom;
    if (!keepZoom) m_ctx.offsetX = 0.0f;
    m_ctx.readingFit = true;
    UpdateWindowTitleOnZoom();
    InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
}

bool ViewerApp::StepReadingPage(int direction) {
    float fitZoom, viewportHeight;
    UINT imageHeight;
    if (!GetReadingPageSize(fitZoom, viewportHeight, imageHeight)) return false;

    const float pageHeight = imageHeight * m_ctx.zoomFactor;
    if (pageHeight <= viewportHeight) return false;
    const float top = (pageHeight - viewportHeight) / 2.0f;
    const float edge = direction > 0 ? -top : top;
    if (std::abs(m_ctx.offsetY - edge) < 0.5f) return false;

    const float step = viewportHeight * (m_ctx.readingStepPercent / 100.0f);
    m_ctx.offsetY = std::clamp(m_ctx.offsetY - direction * step, -top, top);
    InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
    return true;
}

void ViewerApp::ZoomImage(float factor, POINT pt) {
    UINT imgWidth, imgHeight;
    if (!GetCurrentImageSize(&imgWidth, &imgHeight)) return;

    RECT clientRect;
    GetClientRect(m_ctx.hWnd, &clientRect);
    float windowCenterX = (clientRect.right - clientRect.left) / 2.0f;
    float windowCenterY = (clientRect.bottom - clientRect.top) / 2.0f;

    float mouseXBeforeZoom = pt.x - (windowCenterX + m_ctx.offsetX);
    float mouseYBeforeZoom = pt.y - (windowCenterY + m_ctx.offsetY);

    float newZoomFactor = m_ctx.zoomFactor * factor;
    newZoomFactor = std::max(0.01f, std::min(100.0f, newZoomFactor));
    if (newZoomFactor != m_ctx.zoomFactor) {
        m_ctx.readingFit = false;
        m_ctx.zoomMode = ZoomMode::Manual;
    }

    float mouseXAfterZoom = mouseXBeforeZoom * (newZoomFactor / m_ctx.zoomFactor);
    float mouseYAfterZoom = mouseYBeforeZoom * (newZoomFactor / m_ctx.zoomFactor);

    m_ctx.offsetX += (mouseXBeforeZoom - mouseXAfterZoom);
    m_ctx.offsetY += (mouseYBeforeZoom - mouseYAfterZoom);
    m_ctx.zoomFactor = newZoomFactor;
    UpdateWindowTitleOnZoom();

    InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
}

void ViewerApp::RotateImage(bool clockwise) {
    UINT imgWidth, imgHeight;
    if (!GetCurrentImageSize(&imgWidth, &imgHeight)) return;
    m_ctx.rotationAngle += clockwise ? 90 : -90;
    m_ctx.rotationAngle = (m_ctx.rotationAngle % 360 + 360) % 360;
    auto& fixed = m_ctx.fixedCropSize;
    if (m_ctx.isCropMode && fixed.cx && fixed.cx != fixed.cy) {
        UINT width, height;
        // Keep the requested output size when it fits, otherwise rotate the selection with the image.
        if (GetCropImageSize(width, height) && width >= static_cast<UINT>(fixed.cy) && height >= static_cast<UINT>(fixed.cx)) {
            std::swap(fixed.cx, fixed.cy);
            m_ctx.cropRedoRect.reset();
            if (HasCrop()) {
                const auto& r = m_ctx.cropRect;
                PlaceFixedCrop((r.left + r.right - fixed.cx) / 2, (r.top + r.bottom - fixed.cy) / 2, width, height);
            }
        }
    }
    else if (m_ctx.isCropMode && !m_ctx.cropOriginalRatio && m_ctx.cropRatio.cx != m_ctx.cropRatio.cy) {
        SIZE ratio = { m_ctx.cropRatio.cy, m_ctx.cropRatio.cx };
        UINT width, height;
        if (GetCropImageSize(width, height)) {
            if (width < static_cast<UINT>(ratio.cx) || height < static_cast<UINT>(ratio.cy)) ratio = {};
            SetCropRatio(ratio, width, height, true);
        }
    }
    if (m_ctx.readingFit) FitReadingPage(ReadingPosition::Top);
    InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
}

void ViewerApp::FlipImage() {
    m_ctx.isFlippedHorizontal = !m_ctx.isFlippedHorizontal;
    InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
}

bool ViewerApp::GetCropImageSize(UINT& width, UINT& height) {
    std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
    if (m_ctx.isLoading || m_ctx.isSvg || !m_ctx.wicConverterOriginal) return false;
    if (m_ctx.isDownscaled) {
        width = m_ctx.originalWidth;
        height = m_ctx.originalHeight;
    }
    else if (FAILED(m_ctx.wicConverterOriginal->GetSize(&width, &height))) {
        return false;
    }
    return width > 0 && height > 0;
}

D2D1::Matrix3x2F ViewerApp::CropWindowTransform(UINT width, UINT height) {
    UINT bitmapWidth = width, bitmapHeight = height;
    IWICBitmapSource* source = m_ctx.isAnimated ? m_ctx.currentAnimatedConverter.Get() : m_ctx.wicConverter.Get();
    if (source) source->GetSize(&bitmapWidth, &bitmapHeight);

    RECT client;
    GetClientRect(m_ctx.hWnd, &client);
    auto viewport = D2D1::SizeF(static_cast<float>(client.right), static_cast<float>(client.bottom));
    auto bitmapSize = D2D1::SizeF(static_cast<float>(bitmapWidth), static_cast<float>(bitmapHeight));
    float ratioX = bitmapSize.width / width;
    float ratioY = bitmapSize.height / height;
    return D2D1::Matrix3x2F::Scale(ratioX, ratioY, D2D1::Point2F()) *
        BitmapTransform(m_ctx, bitmapSize, viewport,
            m_ctx.isDownscaled ? ratioX : 1.0f, m_ctx.isDownscaled ? ratioY : 1.0f);
}

bool ViewerApp::HasCrop() const {
    const auto& rect = m_ctx.cropRect;
    return rect.left < rect.right && rect.top < rect.bottom;
}

void ViewerApp::ClearCrop() {
    bool wasSelecting = m_ctx.isSelectingCropRect;
    m_ctx.isSelectingCropRect = false;
    m_ctx.cropRect = {};
    m_ctx.cropRedoRect.reset();
    if (wasSelecting && GetCapture() == m_ctx.hWnd) ReleaseCapture();
}

static D2D1_POINT_2F CropCorner(D2D1_RECT_F rect, int corner) {
    return D2D1::Point2F(corner & 1 ? rect.right : rect.left, corner & 2 ? rect.bottom : rect.top);
}

int ViewerApp::HitTestCropHandle(D2D1_POINT_2F pointer, const D2D1::Matrix3x2F& transform) const {
    if (!HasCrop()) return -1;

    float hitRadius = 9.0f * GetDpiForWindow(m_ctx.hWnd) / 96.0f;
    float closest = hitRadius * hitRadius;
    int hit = -1;
    for (int corner = 0; corner < 4; ++corner) {
        auto handle = transform.TransformPoint(CropCorner(m_ctx.cropRect, corner));
        float dx = pointer.x - handle.x;
        float dy = pointer.y - handle.y;
        float distance = dx * dx + dy * dy;
        if (distance < closest) {
            closest = distance;
            hit = corner;
        }
    }
    return hit;
}

static LPCWSTR CropHandleCursor(int corner, const D2D1_RECT_F& rect, const D2D1::Matrix3x2F& transform) {
    if (corner < 0) return IDC_CROSS;
    auto handle = transform.TransformPoint(CropCorner(rect, corner));
    auto opposite = transform.TransformPoint(CropCorner(rect, corner ^ 3));
    return (handle.x < opposite.x) == (handle.y < opposite.y) ? IDC_SIZENWSE : IDC_SIZENESW;
}

LPCWSTR ViewerApp::CropCursorAt(POINT pt) {
    if (m_ctx.fixedCropSize.cx) return IDC_SIZEALL;
    if (!HasCrop()) return IDC_CROSS;

    // Cursor feedback can wait for the next mouse move if image work holds the lock.
    std::unique_lock<std::recursive_mutex> lock(m_ctx.wicMutex, std::try_to_lock);
    UINT width, height;
    if (!lock.owns_lock() || !GetCropImageSize(width, height)) return IDC_CROSS;
    auto transform = CropWindowTransform(width, height);
    auto pointer = D2D1::Point2F(static_cast<float>(pt.x), static_cast<float>(pt.y));
    return CropHandleCursor(HitTestCropHandle(pointer, transform), m_ctx.cropRect, transform);
}

static D2D1_POINT_2F ClampCropPoint(D2D1_POINT_2F point, UINT width, UINT height) {
    return D2D1::Point2F(std::clamp(std::round(point.x), 0.0f, static_cast<float>(width)),
        std::clamp(std::round(point.y), 0.0f, static_cast<float>(height)));
}

void ViewerApp::PlaceFixedCrop(float left, float top, UINT width, UINT height) {
    const auto size = m_ctx.fixedCropSize;
    left = std::clamp(std::round(left), 0.0f, static_cast<float>(width - size.cx));
    top = std::clamp(std::round(top), 0.0f, static_cast<float>(height - size.cy));
    m_ctx.cropRect = D2D1::RectF(left, top, left + size.cx, top + size.cy);
}

void ViewerApp::StartCropDrag(POINT pt) {
    UINT width, height;
    if (!GetCropImageSize(width, height)) return;

    auto transform = CropWindowTransform(width, height);
    auto inverse = transform;
    if (!inverse.Invert()) return;

    m_ctx.cropRedoRect.reset();
    auto pointer = D2D1::Point2F(static_cast<float>(pt.x), static_cast<float>(pt.y));
    auto point = inverse.TransformPoint(pointer);
    m_ctx.cropAnchor = ClampCropPoint(point, width, height);
    m_ctx.cropDragOffset = {};

    const auto fixed = m_ctx.fixedCropSize;
    int corner = fixed.cx ? -1 : HitTestCropHandle(pointer, transform);
    if (fixed.cx) {
        const auto& r = m_ctx.cropRect;
        const bool inside = HasCrop() && point.x >= r.left && point.x <= r.right && point.y >= r.top && point.y <= r.bottom;
        m_ctx.cropDragOffset = inside ? D2D1::Point2F(r.left - point.x, r.top - point.y)
            : D2D1::Point2F(-fixed.cx / 2.0f, -fixed.cy / 2.0f);
    }
    else if (corner >= 0) {
        auto imageCorner = CropCorner(m_ctx.cropRect, corner);
        m_ctx.cropAnchor = CropCorner(m_ctx.cropRect, corner ^ 3);
        m_ctx.cropDragOffset = D2D1::Point2F(imageCorner.x - point.x, imageCorner.y - point.y);
    }
    m_ctx.isSelectingCropRect = true;
    SetCapture(m_ctx.hWnd);
    SetCursor(LoadCursor(nullptr, fixed.cx ? IDC_SIZEALL : CropHandleCursor(corner, m_ctx.cropRect, transform)));
    UpdateCropDrag(pt);
    InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
}

void ViewerApp::UpdateCropDrag(POINT pt) {
    UINT width, height;
    if (!GetCropImageSize(width, height)) return;
    auto inverse = CropWindowTransform(width, height);
    if (!inverse.Invert()) return;
    auto point = inverse.TransformPoint(D2D1::Point2F(static_cast<float>(pt.x), static_cast<float>(pt.y)));
    point.x += m_ctx.cropDragOffset.x;
    point.y += m_ctx.cropDragOffset.y;
    if (m_ctx.fixedCropSize.cx) {
        PlaceFixedCrop(point.x, point.y, width, height);
        return;
    }
    const auto& anchor = m_ctx.cropAnchor;
    if (m_ctx.cropRatio.cx) {
        const double dx = point.x - anchor.x;
        const double dy = point.y - anchor.y;
        const double ratioWidth = m_ctx.cropRatio.cx;
        const double ratioHeight = m_ctx.cropRatio.cy;
        const double availableWidth = dx < 0 ? anchor.x : static_cast<double>(width) - anchor.x;
        const double availableHeight = dy < 0 ? anchor.y : static_cast<double>(height) - anchor.y;
        const double maxUnits = std::min(availableWidth / ratioWidth, availableHeight / ratioHeight);
        // Original dimensions may be coprime, so only fixed presets snap to whole units.
        const double projected =
            (std::abs(dx) * ratioWidth + std::abs(dy) * ratioHeight) /
            (ratioWidth * ratioWidth + ratioHeight * ratioHeight);
        const double units = m_ctx.cropOriginalRatio ? std::min(maxUnits, projected)
            : std::min(std::floor(maxUnits), std::round(projected));
        point.x = static_cast<float>(anchor.x + std::copysign(std::round(units * ratioWidth), dx));
        point.y = static_cast<float>(anchor.y + std::copysign(std::round(units * ratioHeight), dy));
    }
    else {
        point = ClampCropPoint(point, width, height);
    }
    m_ctx.cropPointer = pt;
    m_ctx.cropDragPoint = point;
    m_ctx.cropRect = D2D1::RectF(std::min(anchor.x, point.x), std::min(anchor.y, point.y),
        std::max(anchor.x, point.x), std::max(anchor.y, point.y));
}

void ViewerApp::DrawCropOverlay(ID2D1Bitmap* bitmap, D2D1::Matrix3x2F transform,
    float pixelsToBitmapX, float pixelsToBitmapY, bool showHighRes) {
    auto* target = m_ctx.renderTarget.Get();
    auto* outline = m_ctx.cropRectBrush.Get();
    auto* shade = m_ctx.fadeBrush.Get();
    if (!outline || !shade) return;

    auto size = bitmap->GetSize();
    float dpiScale = GetDpiForWindow(m_ctx.hWnd) / 96.0f;
    auto toBitmap = D2D1::Matrix3x2F::Scale(pixelsToBitmapX, pixelsToBitmapY, D2D1::Point2F());
    auto toWindow = toBitmap * transform;
    if (HasCrop()) {
        const auto& crop = m_ctx.cropRect;
        auto topLeft = toBitmap.TransformPoint(CropCorner(crop, 0));
        auto bottomRight = toBitmap.TransformPoint(CropCorner(crop, 3));
        target->FillRectangle(D2D1::RectF(0, 0, size.width, topLeft.y), shade);
        target->FillRectangle(D2D1::RectF(0, bottomRight.y, size.width, size.height), shade);
        target->FillRectangle(D2D1::RectF(0, topLeft.y, topLeft.x, bottomRight.y), shade);
        target->FillRectangle(D2D1::RectF(bottomRight.x, topLeft.y, size.width, bottomRight.y), shade);

        target->SetTransform(D2D1::Matrix3x2F::Identity());
        auto first = toWindow.TransformPoint(CropCorner(crop, 0));
        auto opposite = toWindow.TransformPoint(CropCorner(crop, 3));
        target->DrawRectangle(D2D1::RectF(std::min(first.x, opposite.x), std::min(first.y, opposite.y),
            std::max(first.x, opposite.x), std::max(first.y, opposite.y)), outline, dpiScale);
        if (m_ctx.fixedCropSize.cx) return;
        float handleRadius = 3.0f * dpiScale;
        for (int corner = 0; corner < 4; ++corner) {
            auto p = toWindow.TransformPoint(CropCorner(crop, corner));
            auto handle = D2D1::RectF(p.x - handleRadius, p.y - handleRadius, p.x + handleRadius, p.y + handleRadius);
            target->FillRectangle(handle, outline);
            target->DrawRectangle(handle, shade, dpiScale);
        }
    }

    if (!m_ctx.isSelectingCropRect) return;
    auto viewport = target->GetSize();
    constexpr float sampleRadius = 20.0f;
    float scale = 2.0f * dpiScale;
    float extent = sampleRadius * scale * 2;
    if (viewport.width < extent || viewport.height < extent) return;
    float margin = 16.0f * dpiScale;
    float x = static_cast<float>(m_ctx.cropPointer.x);
    float y = static_cast<float>(m_ctx.cropPointer.y);
    x = std::clamp(x + margin + extent <= viewport.width ? x + margin : x - margin - extent, 0.0f, viewport.width - extent);
    y = std::clamp(y + margin + extent <= viewport.height ? y + margin : y - margin - extent, 0.0f, viewport.height - extent);
    auto lens = D2D1::RectF(x, y, x + extent, y + extent);

    auto point = m_ctx.cropDragPoint;
    auto sample = D2D1::RectF(point.x - sampleRadius, point.y - sampleRadius,
        point.x + sampleRadius, point.y + sampleRadius);
    auto region = D2D1::RectF(std::max(sample.left, 0.0f), std::max(sample.top, 0.0f),
        std::min(sample.right, size.width / pixelsToBitmapX), std::min(sample.bottom, size.height / pixelsToBitmapY));
    auto dest = D2D1::RectF(x + (region.left - sample.left) * scale, y + (region.top - sample.top) * scale,
        x + (region.right - sample.left) * scale, y + (region.bottom - sample.top) * scale);

    target->SetTransform(D2D1::Matrix3x2F::Identity());
    outline->SetColor(D2D1::ColorF(D2D1::ColorF::Black));
    target->FillRectangle(lens, outline);
    outline->SetColor(D2D1::ColorF(D2D1::ColorF::White));
    const auto& detail = m_ctx.detailRect;
    if (showHighRes && region.left >= detail.X && region.top >= detail.Y &&
        region.right <= detail.X + detail.Width && region.bottom <= detail.Y + detail.Height) {
        const auto sourceRect = D2D1::RectF(region.left - detail.X, region.top - detail.Y,
            region.right - detail.X, region.bottom - detail.Y);
        target->DrawBitmap(m_ctx.detailBitmap.Get(), dest, 1.0f,
            D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR, sourceRect);
    }
    else {
        auto sourceRect = D2D1::RectF(region.left * pixelsToBitmapX, region.top * pixelsToBitmapY,
            region.right * pixelsToBitmapX, region.bottom * pixelsToBitmapY);
        target->DrawBitmap(bitmap, dest, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, sourceRect);
    }
    auto center = D2D1::Point2F(x + extent / 2, y + extent / 2);
    target->DrawLine(D2D1::Point2F(center.x - margin / 2, center.y),
        D2D1::Point2F(center.x + margin / 2, center.y), outline, dpiScale);
    target->DrawLine(D2D1::Point2F(center.x, center.y - margin / 2),
        D2D1::Point2F(center.x, center.y + margin / 2), outline, dpiScale);
    target->DrawRectangle(lens, outline, dpiScale);
}
