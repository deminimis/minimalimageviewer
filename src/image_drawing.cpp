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

void ViewerApp::CreateDeviceResources() {
    if (!m_ctx.renderTarget) {
        RECT rc;
        GetClientRect(m_ctx.hWnd, &rc);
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

        if (FAILED(hr)) {
            return;
        }

        ComPtr<IDXGIDevice> dxgiDevice;
        if (d3dDevice) {
            d3dDevice->QueryInterface(IID_PPV_ARGS(&dxgiDevice));
        }

        ComPtr<ID2D1Device> d2dDevice;
        m_ctx.d2dFactory->CreateDevice(dxgiDevice.Get(), &d2dDevice);
        d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &m_ctx.renderTarget);

        ComPtr<IDXGIAdapter> dxgiAdapter;
        dxgiDevice->GetAdapter(&dxgiAdapter);
        ComPtr<IDXGIFactory2> dxgiFactory;
        dxgiAdapter->GetParent(IID_PPV_ARGS(&dxgiFactory));
        DXGI_SWAP_CHAIN_DESC1 swapDesc = {};
        swapDesc.Width = width;
        swapDesc.Height = height;
        swapDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        swapDesc.SampleDesc.Count = 1;
        swapDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        swapDesc.BufferCount = 2;
        swapDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        dxgiFactory->CreateSwapChainForHwnd(d3dDevice.Get(), m_ctx.hWnd, &swapDesc, nullptr, nullptr, &m_ctx.swapChain);

        ComPtr<IDXGISurface> backBuffer;
        m_ctx.swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
        D2D1_BITMAP_PROPERTIES1 bmpProps = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        ComPtr<ID2D1Bitmap1> targetBmp;
        m_ctx.renderTarget->CreateBitmapFromDxgiSurface(backBuffer.Get(), &bmpProps, &targetBmp);
        m_ctx.renderTarget->SetTarget(targetBmp.Get());

        hr = S_OK;
        if (SUCCEEDED(hr)) { hr = m_ctx.renderTarget->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), &m_ctx.textBrush); }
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
            m_ctx.textFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            m_ctx.textFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        }
    }

    if (m_ctx.renderTarget && m_ctx.isSvg && !m_ctx.svgDocument && !m_ctx.svgData.empty()) {
        ComPtr<ID2D1DeviceContext5> dc5;
        if (SUCCEEDED(m_ctx.renderTarget->QueryInterface(IID_PPV_ARGS(&dc5)))) {
            ComPtr<IStream> stream = SHCreateMemStream(m_ctx.svgData.data(), static_cast<UINT>(m_ctx.svgData.size()));
            if (stream) {
                dc5->CreateSvgDocument(stream.Get(), D2D1::SizeF(1000.0f, 1000.0f), &m_ctx.svgDocument);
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
            if (SUCCEEDED(m_ctx.renderTarget->CreateBitmap(size, pixels.data(), w * 4, &props, &checkerboardBitmap))) {
                D2D1_BITMAP_BRUSH_PROPERTIES brushProps = D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_WRAP, D2D1_EXTEND_MODE_WRAP, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
                m_ctx.renderTarget->CreateBitmapBrush(checkerboardBitmap.Get(), brushProps, &m_ctx.checkerboardBrush);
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
    m_ctx.renderTarget = nullptr;
    m_ctx.textBrush = nullptr;
    m_ctx.textFormat = nullptr;
    m_ctx.checkerboardBrush = nullptr;
    m_ctx.cropRectBrush = nullptr;
    m_ctx.fadeBrush = nullptr;
    m_ctx.svgDocument = nullptr;
    m_ctx.highResImageSource = nullptr;
}

void ViewerApp::DrawOsdOverlay(ID2D1DeviceContext* renderTarget, float bottomInset) {
    if (!m_ctx.isOsdCacheValid) {
        ImageProperties props = GetCurrentOsdProperties();
        if (props.filePath.empty()) {
            m_ctx.cachedOsdText.clear();
            return;
        }

        std::wstring osdText;
        osdText += L"Image Format: " + props.imageFormat + L"\n";
        osdText += L"Dimensions: " + props.dimensions + L"   Aspect Ratio: " + props.aspectRatio + L"   Orientation: " + props.orientation + L"\n";
        osdText += L"Bit Depth: " + props.bitDepth + L"\n";
        osdText += L"DPI: " + props.dpi + L"\n";
        osdText += L"\n";
        osdText += L"File Size: " + props.fileSize + L"\n";
        osdText += L"Attributes: " + props.attributes + L"\n";
        osdText += L"\n";
        osdText += L"F-stop: " + props.fStop + L"  Exposure: " + props.exposureTime + L"  ISO: " + props.iso + L"\n";
        osdText += L"Author: " + props.author + L"  Software: " + props.software + L"\n";

        m_ctx.cachedOsdText = osdText;
        m_ctx.isOsdCacheValid = true;
    }

    if (m_ctx.cachedOsdText.empty()) return;

    D2D1_SIZE_F rtSize = renderTarget->GetSize();
    float dpiScale = GetDpiForWindow(m_ctx.hWnd) / 96.0f;
    float padding = 10.0f * dpiScale;
    float lineHeight = 18.0f * dpiScale;
    float textHeight = lineHeight * 8 + padding * 2;

    renderTarget->SetTransform(D2D1::Matrix3x2F::Identity());

    ComPtr<IDWriteTextLayout> textLayout;
    if (FAILED(m_ctx.writeFactory->CreateTextLayout(
        m_ctx.cachedOsdText.c_str(),
        static_cast<UINT32>(m_ctx.cachedOsdText.length()),
        m_ctx.textFormat.Get(),
        rtSize.width - 2 * padding,
        rtSize.height,
        &textLayout
    ))) return;

    DWRITE_TEXT_METRICS metrics;
    textLayout->GetMetrics(&metrics);

    float bgWidth = metrics.widthIncludingTrailingWhitespace + padding * 2;
    float bgHeight = metrics.height + padding * 2;
    float bgX = padding;
    float bgY = rtSize.height - bgHeight - padding - bottomInset;
    D2D1_RECT_F bgRect = D2D1::RectF(bgX, bgY, bgX + bgWidth, bgY + bgHeight);

    ComPtr<ID2D1SolidColorBrush> bgBrush;
    renderTarget->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.6f), &bgBrush);
    renderTarget->FillRectangle(bgRect, bgBrush.Get());
    D2D1_RECT_F textRect = D2D1::RectF(bgX + padding, bgY + padding, bgX + bgWidth - padding, bgY + bgHeight - padding);

    m_ctx.textBrush->SetColor(D2D1::ColorF(D2D1::ColorF::White));
    renderTarget->DrawTextLayout(D2D1::Point2F(textRect.left, textRect.top), textLayout.Get(), m_ctx.textBrush.Get());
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

void ViewerApp::Render() {
    CreateDeviceResources();
    if (!m_ctx.renderTarget) return;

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
            if (m_ctx.animationD2DBitmaps.size() != m_ctx.animationFrameDelays.size()) {
                m_ctx.animationD2DBitmaps.assign(m_ctx.animationFrameDelays.size(), nullptr);
                m_ctx.d2dBitmap = nullptr;
                m_ctx.wicConverter = nullptr;
            }

            // Lazy load and aggressive unload
            if (m_ctx.currentAnimationFrame < m_ctx.animationFrameDelays.size()) {
                if (!m_ctx.animationD2DBitmaps[m_ctx.currentAnimationFrame]) {


                    // Vectorized clear to aggressively unload all frames except the current one
                    std::ranges::fill(m_ctx.animationD2DBitmaps, nullptr);

                    ComPtr<IWICBitmapSource> source = m_ctx.currentAnimatedConverter;
                    ComPtr<ID2D1Bitmap> d2dFrameBitmap;
                    D2D1_BITMAP_PROPERTIES props = D2D1::BitmapProperties(
                        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                        96.0f, 96.0f
                    );
                    if (SUCCEEDED(m_ctx.renderTarget->CreateBitmapFromWicBitmap(source.Get(), &props, &d2dFrameBitmap))) {
                        m_ctx.animationD2DBitmaps[m_ctx.currentAnimationFrame] = d2dFrameBitmap;
                    }
                }
                bitmapToDraw = m_ctx.animationD2DBitmaps[m_ctx.currentAnimationFrame];
            }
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
                m_ctx.renderTarget->CreateBitmapFromWicBitmap(
                    source.Get(),
                    &props,
                    &m_ctx.d2dBitmap
                );
                m_ctx.animationD2DBitmaps.clear();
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

                // Hardware-Accelerated Deep Zoom
                bool useHighRes = m_ctx.isDownscaled && m_ctx.zoomFactor > m_ctx.downscaleRatio && m_ctx.wicStream &&
                    !m_ctx.rawFileData.empty() && !m_ctx.isFading;
                if (useHighRes) {
                    ComPtr<ID2D1DeviceContext5> dc5;
                    if (SUCCEEDED(m_ctx.renderTarget->QueryInterface(IID_PPV_ARGS(&dc5)))) {

                        // Natively initialize virtualized image source on demand
                        if (!m_ctx.highResImageSource) {
                            // The preview decoder can leave its stream positioned inside the file.
                            ComPtr<IWICStream> detailStream;
                            ComPtr<IWICBitmapDecoder> decoder;
                            if (SUCCEEDED(m_ctx.wicFactory->CreateStream(&detailStream)) &&
                                SUCCEEDED(detailStream->InitializeFromMemory(
                                    m_ctx.rawFileData.data(), static_cast<DWORD>(m_ctx.rawFileData.size()))) &&
                                SUCCEEDED(m_ctx.wicFactory->CreateDecoderFromStream(
                                    detailStream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder))) {
                                ComPtr<IWICBitmapFrameDecode> frame;
                                if (SUCCEEDED(decoder->GetFrame(0, &frame))) {
                                    ComPtr<IWICFormatConverter> converter;
                                    if (SUCCEEDED(m_ctx.wicFactory->CreateFormatConverter(&converter))) {
                                        if (SUCCEEDED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.f, WICBitmapPaletteTypeCustom))) {
                                            dc5->CreateImageSourceFromWic(
                                                converter.Get(),
                                                D2D1_IMAGE_SOURCE_LOADING_OPTIONS_NONE,
                                                D2D1_ALPHA_MODE_PREMULTIPLIED,
                                                &m_ctx.highResImageSource
                                            );
                                        }
                                    }
                                }
                            }
                        }

                        // Draw natively 
                        if (m_ctx.highResImageSource) {
                            D2D1::Matrix3x2F currentTransform;
                            dc5->GetTransform(&currentTransform);

                            // Scale massive image source down to match the coordinate space of base bitmap
                            dc5->SetTransform(D2D1::Matrix3x2F::Scale(ratioX, ratioY, D2D1::Point2F(0, 0)) * currentTransform);

                            dc5->DrawImage(
                                m_ctx.highResImageSource.Get(),
                                nullptr,
                                nullptr,
                                detailInterpolation,
                                D2D1_COMPOSITE_MODE_SOURCE_OVER
                            );

                            // Restore original transform
                            dc5->SetTransform(currentTransform);
                            drewHighRes = true;
                        }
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
            const wchar_t* emptyTxt = Tr(StrId::EmptyPrompt);
            m_ctx.renderTarget->DrawTextW(
                emptyTxt,
                static_cast<UINT32>(wcslen(emptyTxt)),
                m_ctx.textFormat.Get(),
                layoutRect,
                m_ctx.textBrush.Get()
            );
            m_ctx.textFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            m_ctx.textFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        }

        float countInset = 0.0f;
        if (m_ctx.showImageCounter && hasImage && !m_ctx.isLoading && !m_ctx.isCropMode && m_ctx.textFormat &&
            m_ctx.textBrush && m_ctx.fadeBrush && m_ctx.currentImageIndex >= 0 &&
            static_cast<size_t>(m_ctx.currentImageIndex) < m_ctx.imageFiles.size()) {
            wchar_t count[48];
            const int length = swprintf_s(count, L"%d / %zu", m_ctx.currentImageIndex + 1, m_ctx.imageFiles.size());
            const float em = m_ctx.textFormat->GetFontSize();
            const float padding = em * 0.4f;
            const auto size = m_ctx.renderTarget->GetSize();
            const float width = length * em * 0.65f;
            const float height = em * 1.3f;
            if (length > 0 && size.width >= width + padding * 4 && size.height >= height + padding * 4) {
                const float top = size.height - height - padding * 3;
                m_ctx.renderTarget->SetTransform(D2D1::Matrix3x2F::Identity());
                m_ctx.renderTarget->FillRectangle(D2D1::RectF(padding, top,
                    width + padding * 3, size.height - padding), m_ctx.fadeBrush.Get());
                m_ctx.textBrush->SetColor(D2D1::ColorF(D2D1::ColorF::White));
                m_ctx.renderTarget->DrawTextW(count, static_cast<UINT32>(length), m_ctx.textFormat.Get(),
                    D2D1::RectF(padding * 2, top + padding, width + padding * 2, size.height - padding * 2),
                    m_ctx.textBrush.Get());
                countInset = height + padding * 2;
            }
        }

        if (m_ctx.isOsdVisible && hasImage && !m_ctx.isLoading) {
            DrawOsdOverlay(m_ctx.renderTarget.Get(), countInset);
        }
    }

    HRESULT hr = m_ctx.renderTarget->EndDraw();
    if (m_ctx.swapChain) {
        hr = m_ctx.swapChain->Present(1, 0);
    }
    if (hr == D2DERR_RECREATE_TARGET || hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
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
    InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
}

void ViewerApp::UpdateZoomOnResize() {
    if (m_ctx.isLoading) return;

    if (m_ctx.readingFit) {
        FitReadingPage(ReadingPosition::Keep);
    }
    else if (!m_ctx.preserveZoomOnResize && !m_ctx.readingMode) {
        const ZoomMode mode = m_ctx.preserveZoomBetweenImages ? m_ctx.zoomMode : m_ctx.defaultZoomMode;
        FitImageToWindow(mode == ZoomMode::Adaptive ? ZoomMode::Adaptive : ZoomMode::Fit);
    }
    InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
}

void ViewerApp::ApplyZoomForNewImage(bool backwards) {
    if (m_ctx.readingMode && (m_ctx.readingFit || !m_ctx.preserveZoomBetweenImages)) {
        FitReadingPage(backwards ? ReadingPosition::Bottom : ReadingPosition::Top);
    }
    else {
        const ZoomMode mode = m_ctx.preserveZoomBetweenImages && m_ctx.hasShownImage ?
            m_ctx.zoomMode : m_ctx.defaultZoomMode;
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

    InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
}

void ViewerApp::RotateImage(bool clockwise) {
    UINT imgWidth, imgHeight;
    if (!GetCurrentImageSize(&imgWidth, &imgHeight)) return;
    m_ctx.rotationAngle += clockwise ? 90 : -90;
    m_ctx.rotationAngle = (m_ctx.rotationAngle % 360 + 360) % 360;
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

static D2D1_POINT_2F ClampCropPoint(D2D1_POINT_2F point, UINT width, UINT height) {
    return D2D1::Point2F(std::clamp(std::round(point.x), 0.0f, static_cast<float>(width)),
        std::clamp(std::round(point.y), 0.0f, static_cast<float>(height)));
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

    if (HasCrop()) {
        float hitRadius = 9.0f * GetDpiForWindow(m_ctx.hWnd) / 96.0f;
        float closest = hitRadius * hitRadius;
        for (int corner = 0; corner < 4; ++corner) {
            auto imageCorner = CropCorner(m_ctx.cropRect, corner);
            auto handle = transform.TransformPoint(imageCorner);
            float dx = pointer.x - handle.x;
            float dy = pointer.y - handle.y;
            float distance = dx * dx + dy * dy;
            if (distance < closest) {
                closest = distance;
                m_ctx.cropAnchor = CropCorner(m_ctx.cropRect, corner ^ 3);
                m_ctx.cropDragOffset = D2D1::Point2F(imageCorner.x - point.x, imageCorner.y - point.y);
            }
        }
    }
    m_ctx.isSelectingCropRect = true;
    SetCapture(m_ctx.hWnd);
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
    const auto& anchor = m_ctx.cropAnchor;
    if (m_ctx.cropRatio.cx) {
        const double dx = point.x - anchor.x;
        const double dy = point.y - anchor.y;
        const double ratioWidth = m_ctx.cropRatio.cx;
        const double ratioHeight = m_ctx.cropRatio.cy;
        const double availableWidth = dx < 0 ? anchor.x : static_cast<double>(width) - anchor.x;
        const double availableHeight = dy < 0 ? anchor.y : static_cast<double>(height) - anchor.y;
        const double maxUnits = std::floor(std::min(availableWidth / ratioWidth, availableHeight / ratioHeight));
        // Project the pointer onto the ratio diagonal and snap to whole ratio units.
        const double units = std::min(maxUnits, std::round(
            (std::abs(dx) * ratioWidth + std::abs(dy) * ratioHeight) /
            (ratioWidth * ratioWidth + ratioHeight * ratioHeight)));
        point.x = static_cast<float>(anchor.x + std::copysign(units * ratioWidth, dx));
        point.y = static_cast<float>(anchor.y + std::copysign(units * ratioHeight, dy));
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
    if (showHighRes) {
        target->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale, D2D1::Point2F()) *
            D2D1::Matrix3x2F::Translation(x - sample.left * scale, y - sample.top * scale));
        target->DrawImage(m_ctx.highResImageSource.Get(), D2D1::Point2F(region.left, region.top), region,
            D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        target->SetTransform(D2D1::Matrix3x2F::Identity());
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
