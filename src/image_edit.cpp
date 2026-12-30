#include "viewer.h"
#include <commctrl.h>
#include <cwchar>
#include <objidl.h>
#include <filesystem>
#include <format>
#include <string_view>



HRESULT ViewerApp::EncodeAndSaveImage(ComPtr<IWICBitmapSource> source, const std::wstring& filePath, const GUID& containerFormat) {
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> props;

    if (containerFormat == GUID_ContainerFormatJpeg) {
        WICPixelFormatGUID pixelFormat{};
        RETURN_IF_FAILED(source->GetPixelFormat(&pixelFormat));
        if (pixelFormat != GUID_WICPixelFormat24bppBGR) {
            if (auto converter = ConvertToFormat(m_ctx.wicFactory.Get(), source.Get(),
                GUID_WICPixelFormat24bppBGR, WICBitmapPaletteTypeCustom)) {
                source = converter;
            }
        }
    }

    RETURN_IF_FAILED(m_ctx.wicFactory->CreateStream(&stream));
    RETURN_IF_FAILED(stream->InitializeFromFilename(filePath.c_str(), GENERIC_WRITE));
    RETURN_IF_FAILED(m_ctx.wicFactory->CreateEncoder(containerFormat, nullptr, &encoder));
    RETURN_IF_FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache));
    RETURN_IF_FAILED(encoder->CreateNewFrame(&frame, &props));
    RETURN_IF_FAILED(frame->Initialize(props.Get()));
    RETURN_IF_FAILED(frame->WriteSource(source.Get(), nullptr));
    RETURN_IF_FAILED(frame->Commit());
    return encoder->Commit();
}

void ViewerApp::ApplyEffectsToView() {
    ComPtr<IWICBitmapSource> source;
    {
       std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
        if (!m_ctx.wicConverterOriginal) {
            m_ctx.wicConverter = nullptr;
            return;
        }
        source = m_ctx.wicConverterOriginal;
    }

    if (m_ctx.renderTarget) {
        UINT maxDim = m_ctx.renderTarget->GetMaximumBitmapSize();
        UINT w = 0, h = 0;
        if (SUCCEEDED(source->GetSize(&w, &h)) && (w > maxDim || h > maxDim)) {
            float ratio = std::min(static_cast<float>(maxDim) / w, static_cast<float>(maxDim) / h);
            UINT newW = static_cast<UINT>(w * ratio);
            UINT newH = static_cast<UINT>(h * ratio);

            ComPtr<IWICBitmapScaler> scaler;
            if (SUCCEEDED(m_ctx.wicFactory->CreateBitmapScaler(&scaler))) {
                if (SUCCEEDED(scaler->Initialize(source.Get(), newW, newH, WICBitmapInterpolationModeFant))) {
                    source = scaler;
                }
            }
        }
    }

    if (ComPtr<IWICFormatConverter> converter = ConvertToFormat(m_ctx.wicFactory.Get(), source.Get())) {
        std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
        m_ctx.wicConverter = converter;
        m_ctx.d2dBitmap = nullptr;
    }
}

ComPtr<IWICBitmapSource> ViewerApp::ApplyTransform(ComPtr<IWICBitmapSource> source) {
    if (m_ctx.rotationAngle != 0 || m_ctx.isFlippedHorizontal) {
        ComPtr<IWICBitmapFlipRotator> rotator;
        if (SUCCEEDED(m_ctx.wicFactory->CreateBitmapFlipRotator(&rotator))) {
            WICBitmapTransformOptions options = WICBitmapTransformRotate0;
            switch (m_ctx.rotationAngle) {
            case 90:  options = WICBitmapTransformRotate90; break;
            case 180: options = WICBitmapTransformRotate180; break;
            case 270: options = WICBitmapTransformRotate270; break;
            }
            if (m_ctx.isFlippedHorizontal) {
                // WIC flips the source axes. At a quarter turn, its vertical axis is the viewer's horizontal axis.
                auto flip = m_ctx.rotationAngle % 180 == 0 ? WICBitmapTransformFlipHorizontal : WICBitmapTransformFlipVertical;
                options = static_cast<WICBitmapTransformOptions>(options | flip);
            }
            if (SUCCEEDED(rotator->Initialize(source.Get(), options))) {
                source = rotator;
            }
        }
    }
    return source;
}

ComPtr<IWICBitmapSource> ViewerApp::GetSaveSource(const WICRect* crop) {
    std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
    ComPtr<IWICBitmapSource> source = m_ctx.isAnimated ? m_ctx.currentAnimatedConverter : m_ctx.wicConverterOriginal;
    if (!source) return nullptr;

    if (crop) {
        WICRect region = *crop;
        if (m_ctx.isDownscaled && m_ctx.wicStream) {
            // Decode from the original bytes with a separate seek position from Deep Zoom.
            ComPtr<IWICStream> stream;
            ComPtr<IWICBitmapDecoder> decoder;
            ComPtr<IWICBitmapFrameDecode> frame;
            if (FAILED(m_ctx.wicFactory->CreateStream(&stream)) ||
                FAILED(stream->InitializeFromMemory(m_ctx.rawFileData.data(), static_cast<DWORD>(m_ctx.rawFileData.size()))) ||
                FAILED(m_ctx.wicFactory->CreateDecoderFromStream(stream.Get(), nullptr,
                WICDecodeMetadataCacheOnDemand, &decoder)) || FAILED(decoder->GetFrame(0, &frame))) {
                return nullptr;
            }
            source = frame;
        }
        else if (m_ctx.isDownscaled) {
            // Built-in decoders without a WIC stream can export from their existing preview.
            UINT width, height;
            if (FAILED(source->GetSize(&width, &height))) return nullptr;
            double scaleX = static_cast<double>(width) / m_ctx.originalWidth;
            double scaleY = static_cast<double>(height) / m_ctx.originalHeight;
            region.X = static_cast<INT>(std::floor(crop->X * scaleX));
            region.Y = static_cast<INT>(std::floor(crop->Y * scaleY));
            region.Width = std::min(static_cast<INT>(width),
                static_cast<INT>(std::ceil((crop->X + crop->Width) * scaleX))) - region.X;
            region.Height = std::min(static_cast<INT>(height),
                static_cast<INT>(std::ceil((crop->Y + crop->Height) * scaleY))) - region.Y;
            if (m_ctx.cropRatio.cx) {
                // Preview scaling and rounding can change the selected ratio.
                const INT units = std::min(region.Width / m_ctx.cropRatio.cx, region.Height / m_ctx.cropRatio.cy);
                if (units < 1) return nullptr;
                const INT cropWidth = units * m_ctx.cropRatio.cx;
                const INT cropHeight = units * m_ctx.cropRatio.cy;
                region.X += (region.Width - cropWidth) / 2;
                region.Y += (region.Height - cropHeight) / 2;
                region.Width = cropWidth;
                region.Height = cropHeight;
            }
        }
        ComPtr<IWICBitmapClipper> clipper;
        if (FAILED(m_ctx.wicFactory->CreateBitmapClipper(&clipper)) || FAILED(clipper->Initialize(source.Get(), &region))) {
            return nullptr;
        }
        source = clipper;
    }
    return ApplyTransform(source);
}

static constexpr wchar_t DefaultCropNamePattern[] = L"{filename}_{area}.{ext}";
static constexpr wchar_t PngSaveFilter[] = L"PNG File (*.png)\0*.png\0";

static bool SavesAsPngCopy(const wchar_t* extension) {
    return _wcsicmp(extension, L".webp") == 0 || _wcsicmp(extension, L".heic") == 0 ||
        _wcsicmp(extension, L".heif") == 0 || _wcsicmp(extension, L".avif") == 0;
}

static std::wstring FormatCropName(std::wstring_view pattern, std::wstring_view filename,
    std::wstring_view area, std::wstring_view ext) {
    std::wstring result;
    while (!pattern.empty()) {
        if (pattern.starts_with(L"{filename}")) {
            result += filename;
            pattern.remove_prefix(10);
        }
        else if (pattern.starts_with(L"{area}")) {
            result += area;
            pattern.remove_prefix(6);
        }
        else if (pattern.starts_with(L"{ext}")) {
            result += ext;
            pattern.remove_prefix(5);
        }
        else {
            result += pattern.front();
            pattern.remove_prefix(1);
        }
    }
    return result;
}

void ViewerApp::SaveImageAs() {
    UINT imgWidth, imgHeight;
    if (m_ctx.isLoading || m_ctx.isSelectingCropRect || !GetCurrentImageSize(&imgWidth, &imgHeight)) return;

    const bool exportCrop = HasCrop();
    // Keep the selected pixels and the encoded file buffer alive across the modal dialog.
    std::shared_ptr<BYTE[]> fileMemory;
    ComPtr<IWICBitmapSource> source;
    std::wstring originalPath;
    wchar_t folder[MAX_PATH] = {};
    wchar_t szFile[MAX_PATH] = L"Untitled.png";
    OPENFILENAMEW ofn = { sizeof(ofn) };
    ofn.hwndOwner = m_ctx.hWnd;
    ofn.lpstrFile = szFile;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrFilter = L"PNG File (*.png)\0*.png\0JPEG File (*.jpg;*.jpeg)\0*.jpg;*.jpeg\0BMP File (*.bmp)\0*.bmp\0All Files (*.*)\0*.*\0";
    ofn.nFilterIndex = 1;
    ofn.lpstrDefExt = L"png";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

    if (exportCrop) {
        const auto& rect = m_ctx.cropRect;
        WICRect region = { static_cast<INT>(rect.left), static_cast<INT>(rect.top),
            static_cast<INT>(rect.right - rect.left), static_cast<INT>(rect.bottom - rect.top) };
        fileMemory = m_ctx.rawFileData.ptr;
        source = GetSaveSource(&region);
        if (!source) {
            MessageBoxW(m_ctx.hWnd, L"Could not read the selected area.", L"Save As Error", MB_ICONERROR);
            return;
        }

        std::wstring filename = L"Clipboard";
        if (!m_ctx.loadingFilePath.empty() && m_ctx.loadingFilePath != L"Clipboard Image") {
            originalPath = m_ctx.loadingFilePath;
            const wchar_t* base = PathFindFileNameW(originalPath.c_str());
            const wchar_t* extension = PathFindExtensionW(base);
            filename.assign(base, extension);
            if (_wcsicmp(extension, L".jpg") == 0 || _wcsicmp(extension, L".jpeg") == 0) {
                ofn.lpstrDefExt = _wcsicmp(extension, L".jpeg") == 0 ? L"jpeg" : L"jpg";
                ofn.nFilterIndex = 2;
            }
            else if (_wcsicmp(extension, L".bmp") == 0) {
                ofn.lpstrDefExt = L"bmp";
                ofn.nFilterIndex = 3;
            }
            DWORD length = GetFullPathNameW(originalPath.c_str(), ARRAYSIZE(folder), folder, nullptr);
            if (length && length < ARRAYSIZE(folder) && PathRemoveFileSpecW(folder)) {
                ofn.lpstrInitialDir = folder;
            }
        }

        auto area = std::format(L"{}-{}-{}x{}", region.X, region.Y, region.Width, region.Height);
        wchar_t pattern[MAX_PATH];
        GetPrivateProfileStringW(L"Settings", L"CropFilenamePattern", DefaultCropNamePattern,
            pattern, ARRAYSIZE(pattern), m_ctx.settingsPath.c_str());
        auto name = FormatCropName(pattern, filename, area, ofn.lpstrDefExt);
        if (name.empty() || name.size() >= ARRAYSIZE(szFile) || name.find_first_of(L"<>:\"/\\|?*") != std::wstring::npos) {
            name = FormatCropName(DefaultCropNamePattern, filename, area, ofn.lpstrDefExt);
        }
        if (name.size() >= ARRAYSIZE(szFile)) {
            name = FormatCropName(DefaultCropNamePattern, L"Crop", area, ofn.lpstrDefExt);
        }
        wcscpy_s(szFile, name.c_str());
    }

    if (!GetSaveFileNameW(&ofn)) return;

    std::error_code error;
    if (exportCrop && !originalPath.empty() &&
        (_wcsicmp(originalPath.c_str(), szFile) == 0 || std::filesystem::equivalent(originalPath, szFile, error))) {
        MessageBoxW(m_ctx.hWnd, L"Choose a different filename to keep the original image.", L"Save As Error", MB_ICONERROR);
        return;
    }

    GUID containerFormat = GUID_ContainerFormatPng;
    const wchar_t* ext = PathFindExtensionW(szFile);
    if (SavesAsPngCopy(ext)) {
        MessageBoxW(m_ctx.hWnd, L"Choose a PNG, JPEG, or BMP filename for the exported image.", L"Save As Error", MB_ICONERROR);
        return;
    }
    if (_wcsicmp(ext, L".jpg") == 0 || _wcsicmp(ext, L".jpeg") == 0) containerFormat = GUID_ContainerFormatJpeg;
    else if (_wcsicmp(ext, L".bmp") == 0) containerFormat = GUID_ContainerFormatBmp;

    if (!exportCrop) source = GetSaveSource();
    if (!source) {
        MessageBoxW(m_ctx.hWnd, L"Could not get image source to save.", L"Save Error", MB_ICONERROR);
        return;
    }

    if (FAILED(EncodeAndSaveImage(source, szFile, containerFormat))) {
        MessageBoxW(m_ctx.hWnd, L"Failed to save image.", L"Save As Error", MB_ICONERROR);
    }
    else if (!exportCrop) {
        LoadImageFromFile(szFile);
    }
}

#include <map>

void ViewerApp::SaveImage() {
    if (HasCrop()) {
        SaveImageAs();
        return;
    }

    if (m_ctx.currentImageIndex < 0 || m_ctx.currentImageIndex >= static_cast<int>(m_ctx.imageFiles.size())) {
        UINT imgWidth, imgHeight;
        if (GetCurrentImageSize(&imgWidth, &imgHeight)) {
            SaveImageAs();
        }
        return;
    }

    const std::wstring originalPath = m_ctx.imageFiles[m_ctx.currentImageIndex];
    if (m_ctx.rotationAngle == 0 && !m_ctx.isFlippedHorizontal) {
        MessageBoxW(m_ctx.hWnd, Tr(StrId::NoChanges), Tr(StrId::Save), MB_OK | MB_ICONINFORMATION);
        return;
    }

    // Track the latest save request for each file to allow superseding rapid saves
    static std::map<std::wstring, uint64_t> s_pendingSaves;
    static std::mutex s_savesMutex;

    const wchar_t* ext = PathFindExtensionW(originalPath.c_str());
    if (SavesAsPngCopy(ext)) {
        auto fileMemory = m_ctx.rawFileData.ptr;
        auto source = GetSaveSource();
        if (!source) {
            MessageBoxW(m_ctx.hWnd, L"Could not get image source to save.", L"Save Error", MB_ICONERROR);
            return;
        }

        wchar_t folder[MAX_PATH]{};
        const DWORD length = GetFullPathNameW(originalPath.c_str(), ARRAYSIZE(folder), folder, nullptr);
        wchar_t newPath[MAX_PATH] = L"Untitled.png";
        const wchar_t* name = PathFindFileNameW(originalPath.c_str());
        const auto stemLength = static_cast<size_t>(ext - name);
        if (stemLength + 4 < ARRAYSIZE(newPath)) {
            wcsncpy_s(newPath, name, stemLength);
            wcscat_s(newPath, L".png");
        }

        OPENFILENAMEW ofn = { sizeof(ofn) };
        ofn.hwndOwner = m_ctx.hWnd;
        ofn.lpstrTitle = L"Save Edits as PNG";
        ofn.lpstrInitialDir = length && length < ARRAYSIZE(folder) && PathRemoveFileSpecW(folder) ? folder : nullptr;
        ofn.lpstrFile = newPath;
        ofn.nMaxFile = ARRAYSIZE(newPath);
        ofn.lpstrFilter = PngSaveFilter;
        ofn.nFilterIndex = 1;
        ofn.lpstrDefExt = L"png";
        ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (!GetSaveFileNameW(&ofn)) return;

        if (_wcsicmp(PathFindExtensionW(newPath), L".png") != 0) {
            MessageBoxW(m_ctx.hWnd, L"Choose a filename ending in .png.", L"Save Error", MB_ICONERROR);
            return;
        }

        const std::wstring finalPath = newPath;
        const uint64_t saveId = GetTickCount64();
        const std::wstring tempPath = finalPath + L"." + std::to_wstring(saveId) + L".tmp_save";
        const DWORD moveFlags = GetFileAttributesW(finalPath.c_str()) == INVALID_FILE_ATTRIBUTES ? 0 : MOVEFILE_REPLACE_EXISTING;
        {
            std::lock_guard<std::mutex> lock(s_savesMutex);
            s_pendingSaves[finalPath] = saveId;
        }

        m_ctx.RunBackgroundTask([this, source, fileMemory, finalPath, tempPath, moveFlags, saveId]() {
            {
                std::lock_guard<std::mutex> lock(s_savesMutex);
                const auto pending = s_pendingSaves.find(finalPath);
                if (pending == s_pendingSaves.end() || pending->second != saveId) return;
            }

            HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            if (SUCCEEDED(hr)) {
                wil::unique_couninitialize_call cleanupCOM;
                hr = EncodeAndSaveImage(source, tempPath, GUID_ContainerFormatPng);
            }

            bool saved = false;
            {
                std::lock_guard<std::mutex> lock(s_savesMutex);
                const auto pending = s_pendingSaves.find(finalPath);
                if (pending == s_pendingSaves.end() || pending->second != saveId) {
                    DeleteFileW(tempPath.c_str());
                    return;
                }
                saved = SUCCEEDED(hr) && MoveFileExW(tempPath.c_str(), finalPath.c_str(), moveFlags);
                s_pendingSaves.erase(pending);
            }

            if (saved) {
                PostMessageW(m_ctx.hWnd, WM_COMMAND, IDM_REFRESH, 0);
            }
            else {
                DeleteFileW(tempPath.c_str());
                PostMessageW(m_ctx.hWnd, WM_APP_PNG_SAVE_FAILED, 0, 0);
            }
        });
        return;
    }

    GUID containerFormat{};
    {
        std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
        containerFormat = m_ctx.originalContainerFormat;
    }

    if (containerFormat == GUID_NULL) {
        MessageBoxW(m_ctx.hWnd, L"Could not determine original file format. Use 'Save As'.", L"Save Error", MB_ICONERROR);
        return;
    }

    ComPtr<IWICBitmapSource> source = GetSaveSource();
    if (!source) {
        MessageBoxW(m_ctx.hWnd, L"Could not get image source to save.", L"Save Error", MB_ICONERROR);
        return;
    }

    uint64_t saveId = GetTickCount64();
    std::wstring tempPath = originalPath + L"." + std::to_wstring(saveId) + L".tmp_save";

    {
        std::lock_guard<std::mutex> lock(s_savesMutex);
        s_pendingSaves[originalPath] = saveId;
    }

    // Capture the shared_ptr to keep the underlying file memory alive in the background
    std::shared_ptr<BYTE[]> fileMemory = m_ctx.rawFileData.ptr;

    m_ctx.RunBackgroundTask([this, source, fileMemory, originalPath, tempPath, containerFormat, saveId]() {
        if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return;
        wil::unique_couninitialize_call cleanupCOM;

        {
            std::lock_guard<std::mutex> lock(s_savesMutex);
            if (s_pendingSaves[originalPath] != saveId) return; // Superseded before starting
        }

        HRESULT hr = EncodeAndSaveImage(source, tempPath, containerFormat);

        {
            std::lock_guard<std::mutex> lock(s_savesMutex);
            if (s_pendingSaves[originalPath] != saveId) {
                DeleteFileW(tempPath.c_str());
                return; // Superseded while encoding 
            }
        }

        if (SUCCEEDED(hr)) {
            if (MoveFileExW(tempPath.c_str(), originalPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
                WIN32_FILE_ATTRIBUTE_DATA fad;
                if (GetFileAttributesExW(originalPath.c_str(), GetFileExInfoStandard, &fad)) {
                    m_ctx.lastWriteTime = fad.ftLastWriteTime; // Prevents AutoRefresh from wiping screen
                }
            }
            else {
                DeleteFileW(tempPath.c_str());
            }
        }
        else {
            DeleteFileW(tempPath.c_str());
        }
        });
}

bool ViewerApp::SaveImageWithResize(const std::wstring& filePath, const GUID& containerFormat, UINT newWidth, UINT newHeight) {
    ComPtr<IWICBitmapSource> source;
    {
        std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
        if (m_ctx.isAnimated && m_ctx.currentAnimationFrame < m_ctx.animationFrameDelays.size()) {
            source = m_ctx.currentAnimatedConverter;
        }
        else if (m_ctx.wicConverterOriginal) {
            source = m_ctx.wicConverterOriginal;
        }
        else {
            MessageBoxW(m_ctx.hWnd, L"Could not get image source to resize.", L"Resize Error", MB_ICONERROR);
            return false;
        }
    }

    source = ApplyTransform(source);

    ComPtr<IWICBitmapScaler> scaler;
    if (SUCCEEDED(m_ctx.wicFactory->CreateBitmapScaler(&scaler))) {
        if (SUCCEEDED(scaler->Initialize(source.Get(), newWidth, newHeight, WICBitmapInterpolationModeFant))) {
            source = scaler;
        }
        else {
            MessageBoxW(m_ctx.hWnd, L"Failed to initialize image scaler.", L"Resize Error", MB_ICONERROR);
            return false;
        }
    }
    else {
        MessageBoxW(m_ctx.hWnd, L"Failed to create image scaler.", L"Resize Error", MB_ICONERROR);
        return false;
    }

    HRESULT hr = EncodeAndSaveImage(source, filePath, containerFormat);

    if (SUCCEEDED(hr)) {
        LoadImageFromFile(filePath.c_str());
        return true;
    }
    MessageBoxW(m_ctx.hWnd, L"Failed to save resized image.", L"Resize Error", MB_ICONERROR);
    return false;
}

static constexpr UINT MaxResizePercentage = 10000;

struct ResizeDialogParams {
    UINT origWidth;
    UINT origHeight;
    UINT newWidth;
    UINT newHeight;
    bool isUpdating;
    UINT percentages[5];
    UINT percentage;
    bool invalidPercentage;
    std::wstring title;
};

static void AddResizePercentage(UINT (&values)[5], UINT value) {
    if (value == 0 || value > MaxResizePercentage) return;
    for (UINT& slot : values) {
        if (slot == value) return;
        if (slot == 0) {
            slot = value;
            return;
        }
    }
}

static UINT ParseResizePercentage(const wchar_t*& text) {
    UINT value = 0;
    while (*text >= L'0' && *text <= L'9') {
        if (value <= MaxResizePercentage) value = value * 10 + (*text - L'0');
        ++text;
    }
    return value <= MaxResizePercentage ? value : 0;
}

static void ReadResizePercentages(const wchar_t* path, const wchar_t* key, UINT (&values)[5]) {
    wchar_t list[128];
    GetPrivateProfileStringW(L"Resize", key, L"", list, ARRAYSIZE(list), path);
    const wchar_t* item = list;
    while (*item && !values[4]) {
        const wchar_t* end = item + wcsspn(item, L" \t");
        const UINT value = ParseResizePercentage(end);
        end += wcsspn(end, L" \t");
        if (*end == L',' || !*end) AddResizePercentage(values, value);
        item = wcschr(item, L',');
        if (!item) break;
        ++item;
    }
}

static void RememberResizePercentage(const wchar_t* path, UINT percentage) {
    UINT values[5] = { percentage };
    ReadResizePercentages(path, L"RecentPercentages", values);
    std::wstring list = std::to_wstring(values[0]);
    for (UINT i = 1; i < ARRAYSIZE(values) && values[i]; ++i) {
        list.append(L",").append(std::to_wstring(values[i]));
    }
    WritePrivateProfileStringW(L"Resize", L"RecentPercentages", list.c_str(), path);
}

static UINT ReadResizePercentage(HWND dialog) {
    wchar_t text[16];
    const UINT length = GetDlgItemTextW(dialog, IDC_EDIT_RESIZE_PERCENT, text, ARRAYSIZE(text));
    if (length == ARRAYSIZE(text) - 1) return 0;
    const wchar_t* end = text;
    const UINT value = ParseResizePercentage(end);
    return *end ? 0 : value;
}

static void ApplyResizePercentage(HWND dialog, ResizeDialogParams& params) {
    const UINT percentage = ReadResizePercentage(dialog);
    const uint64_t width = (uint64_t(params.origWidth) * percentage + 50) / 100;
    const uint64_t height = (uint64_t(params.origHeight) * percentage + 50) / 100;
    params.invalidPercentage = !percentage || width > UINT_MAX || height > UINT_MAX;
    params.percentage = params.invalidPercentage ? 0 : percentage;
    if (params.invalidPercentage) return;

    params.isUpdating = true;
    SetDlgItemInt(dialog, IDC_EDIT_WIDTH, static_cast<UINT>(std::max<uint64_t>(1, width)), FALSE);
    SetDlgItemInt(dialog, IDC_EDIT_HEIGHT, static_cast<UINT>(std::max<uint64_t>(1, height)), FALSE);
    params.isUpdating = false;
}

static INT_PTR CALLBACK ResizeDialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_INITDIALOG: {
        ResizeDialogParams* pParams = reinterpret_cast<ResizeDialogParams*>(lParam);
        pParams->isUpdating = true;
        SetWindowLongPtr(hDlg, GWLP_USERDATA, (LONG_PTR)pParams);
        SetDlgItemInt(hDlg, IDC_EDIT_WIDTH, pParams->origWidth, FALSE);
        SetDlgItemInt(hDlg, IDC_EDIT_HEIGHT, pParams->origHeight, FALSE);
        CheckDlgButton(hDlg, IDC_CHECK_ASPECT, BST_CHECKED);
        if (pParams->percentages[0]) {
            SetWindowTextW(hDlg, pParams->title.c_str());
            SetDlgItemTextW(hDlg, IDC_STATIC_RESIZE_PERCENT, Tr(StrId::ResizePercentage));
            SendDlgItemMessageW(hDlg, IDC_SPIN_RESIZE_PERCENT, UDM_SETRANGE32, -1, 1);
            SetDlgItemInt(hDlg, IDC_EDIT_RESIZE_PERCENT, pParams->percentages[0], FALSE);
            for (UINT i = 1; i < ARRAYSIZE(pParams->percentages); ++i) {
                const auto label = std::to_wstring(pParams->percentages[i]) + L'%';
                SetDlgItemTextW(hDlg, IDC_RESIZE_PRESET_1 + i - 1, label.c_str());
            }
            ApplyResizePercentage(hDlg, *pParams);
        }
        pParams->isUpdating = false;
        return (INT_PTR)TRUE;
    }
    case WM_NOTIFY:
        if (wParam == IDC_SPIN_RESIZE_PERCENT &&
            reinterpret_cast<const NMHDR*>(lParam)->code == UDN_DELTAPOS) {
            auto* params = reinterpret_cast<ResizeDialogParams*>(GetWindowLongPtr(hDlg, GWLP_USERDATA));
            const auto* step = reinterpret_cast<const NMUPDOWN*>(lParam);
            const UINT current = ReadResizePercentage(hDlg);
            const int base = static_cast<int>(current ? current : params->percentages[0]);
            SetDlgItemInt(hDlg, IDC_EDIT_RESIZE_PERCENT,
                std::clamp(base + step->iDelta, 1, static_cast<int>(MaxResizePercentage)), FALSE);
            SetWindowLongPtr(hDlg, DWLP_MSGRESULT, TRUE);
            return (INT_PTR)TRUE;
        }
        break;
    case WM_COMMAND:
        if (HIWORD(wParam) == EN_CHANGE) {
            ResizeDialogParams* pParams = reinterpret_cast<ResizeDialogParams*>(GetWindowLongPtr(hDlg, GWLP_USERDATA));
            if (!pParams || pParams->isUpdating) return (INT_PTR)FALSE;
            const int id = LOWORD(wParam);
            if (id == IDC_EDIT_RESIZE_PERCENT) {
                ApplyResizePercentage(hDlg, *pParams);
                return (INT_PTR)TRUE;
            }
            if (id != IDC_EDIT_WIDTH && id != IDC_EDIT_HEIGHT) return (INT_PTR)FALSE;
            pParams->isUpdating = true;
            if (pParams->percentages[0]) {
                SetDlgItemTextW(hDlg, IDC_EDIT_RESIZE_PERCENT, L"");
                pParams->percentage = 0;
                pParams->invalidPercentage = false;
            }
            if (IsDlgButtonChecked(hDlg, IDC_CHECK_ASPECT) && pParams->origWidth > 0 && pParams->origHeight > 0) {
                double aspect = static_cast<double>(pParams->origHeight) / pParams->origWidth;
                BOOL success = FALSE;
                UINT val = GetDlgItemInt(hDlg, id, &success, FALSE);
                if (success) {
                    if (id == IDC_EDIT_WIDTH) {
                        UINT newHeight = static_cast<UINT>(val * aspect + 0.5);
                        SetDlgItemInt(hDlg, IDC_EDIT_HEIGHT, newHeight, FALSE);
                    }
                    else if (id == IDC_EDIT_HEIGHT) {
                        UINT newWidth = static_cast<UINT>(val / aspect + 0.5);
                        SetDlgItemInt(hDlg, IDC_EDIT_WIDTH, newWidth, FALSE);
                    }
                }
            }
            pParams->isUpdating = false;
            return (INT_PTR)TRUE;
        }

        switch (LOWORD(wParam)) {
        case IDC_RESIZE_PRESET_1:
        case IDC_RESIZE_PRESET_2:
        case IDC_RESIZE_PRESET_3:
        case IDC_RESIZE_PRESET_4: {
            auto* params = reinterpret_cast<ResizeDialogParams*>(GetWindowLongPtr(hDlg, GWLP_USERDATA));
            SetDlgItemInt(hDlg, IDC_EDIT_RESIZE_PERCENT,
                params->percentages[1 + LOWORD(wParam) - IDC_RESIZE_PRESET_1], FALSE);
            return (INT_PTR)TRUE;
        }
        case IDOK: {
            ResizeDialogParams* pParams = reinterpret_cast<ResizeDialogParams*>(GetWindowLongPtr(hDlg, GWLP_USERDATA));
            if (pParams) {
                if (pParams->invalidPercentage) {
                    MessageBoxW(hDlg, L"Enter a percentage from 1 to 10000 that fits the image dimensions.",
                        L"Invalid Input", MB_ICONERROR);
                    SetFocus(GetDlgItem(hDlg, IDC_EDIT_RESIZE_PERCENT));
                    return (INT_PTR)TRUE;
                }
                BOOL successW, successH;
                pParams->newWidth = GetDlgItemInt(hDlg, IDC_EDIT_WIDTH, &successW, FALSE);
                pParams->newHeight = GetDlgItemInt(hDlg, IDC_EDIT_HEIGHT, &successH, FALSE);
                if (successW && successH && pParams->newWidth > 0 && pParams->newHeight > 0) {
                    EndDialog(hDlg, IDOK);
                }
                else {
                    MessageBoxW(hDlg, L"Please enter valid (non-zero) positive numbers for width and height.", L"Invalid Input", MB_ICONERROR);
                }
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

static std::wstring ResizeSourceTitle(UINT width, UINT height, const std::wstring& path) {
    std::wstring title = std::to_wstring(width) + L" \u00d7 " + std::to_wstring(height);
    WIN32_FILE_ATTRIBUTE_DATA attributes{};
    if (!path.empty() && GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &attributes)) {
        LARGE_INTEGER bytes;
        bytes.HighPart = attributes.nFileSizeHigh;
        bytes.LowPart = attributes.nFileSizeLow;
        wchar_t size[32];
        if (StrFormatByteSizeW(bytes.QuadPart, size, ARRAYSIZE(size))) title.append(L" | ").append(size);
    }
    const wchar_t* extension = PathFindExtensionW(path.c_str());
    if (*extension && extension[1]) title.append(L" | ").append(extension + 1);
    return title;
}

void ViewerApp::ResizeImageAction() {
    ResizeDialogParams params = {};
    if (!GetCurrentImageSize(&params.origWidth, &params.origHeight)) {
        MessageBoxW(m_ctx.hWnd, L"No image loaded to resize.", L"Resize Error", MB_ICONERROR);
        return;
    }
    params.newWidth = params.origWidth;
    params.newHeight = params.origHeight;

    int dialogId = IDD_RESIZE_DIALOG;
    const INITCOMMONCONTROLSEX controls{ sizeof(controls), ICC_UPDOWN_CLASS };
    if (m_ctx.showResizePercentage && InitCommonControlsEx(&controls)) {
        dialogId = IDD_RESIZE_PERCENT_DIALOG;
        const wchar_t* settings = m_ctx.settingsPath.c_str();
        ReadResizePercentages(settings, L"RecentPercentages", params.percentages);
        if (!params.percentages[0]) params.percentages[0] = 100;
        ReadResizePercentages(settings, L"Presets", params.percentages);
        for (UINT preset : { 25u, 50u, 75u, 150u, 100u }) AddResizePercentage(params.percentages, preset);
        const auto& path = m_ctx.currentImageIndex >= 0 &&
            m_ctx.currentImageIndex < static_cast<int>(m_ctx.imageFiles.size())
            ? m_ctx.imageFiles[m_ctx.currentImageIndex] : m_ctx.currentFilePathOverride;
        params.title = ResizeSourceTitle(params.origWidth, params.origHeight, path);
    }

    if (DialogBoxParam(m_ctx.hInst, MAKEINTRESOURCE(dialogId), m_ctx.hWnd, ResizeDialogProc, (LPARAM)&params) == IDOK) {

        wchar_t szFile[MAX_PATH] = L"Untitled.png";
        const wchar_t* filter = L"PNG File (*.png)\0*.png\0JPEG File (*.jpg)\0*.jpg\0BMP File (*.bmp)\0*.bmp\0All Files (*.*)\0*.*\0";
        UINT filterIndex = 1;
        const wchar_t* defaultExt = L"png";

        GUID originalFormat = GUID_NULL;
        {
            std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
            originalFormat = m_ctx.originalContainerFormat;
        }

        if (originalFormat == GUID_ContainerFormatJpeg) {
            filterIndex = 2;
            defaultExt = L"jpg";
            wcscpy_s(szFile, L"Untitled.jpg");
        }
        else if (originalFormat == GUID_ContainerFormatBmp) {
            filterIndex = 3;
            defaultExt = L"bmp";
            wcscpy_s(szFile, L"Untitled.bmp");
        }

        if (m_ctx.currentImageIndex >= 0 && m_ctx.currentImageIndex < static_cast<int>(m_ctx.imageFiles.size())) {
            const std::wstring& originalPath = m_ctx.imageFiles[m_ctx.currentImageIndex];
            wchar_t originalFileName[MAX_PATH];
            wcscpy_s(originalFileName, MAX_PATH, originalPath.c_str());
            PathRemoveExtensionW(originalFileName);
            PathStripPathW(originalFileName);

            std::wstring formattedName = std::format(L"{}_resized.{}", originalFileName, defaultExt);
            wcscpy_s(szFile, MAX_PATH, formattedName.c_str());
        }

        OPENFILENAMEW ofn = { sizeof(ofn) };
        ofn.hwndOwner = m_ctx.hWnd;
        ofn.lpstrFile = szFile;
        ofn.nMaxFile = MAX_PATH;
        ofn.lpstrFilter = filter;
        ofn.nFilterIndex = filterIndex;
        ofn.lpstrDefExt = defaultExt;
        ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;

        if (GetSaveFileNameW(&ofn)) {
            GUID containerFormat = GUID_ContainerFormatPng;
            const wchar_t* ext = PathFindExtensionW(ofn.lpstrFile);
            if (ext) {
                if (_wcsicmp(ext, L".jpg") == 0 || _wcsicmp(ext, L".jpeg") == 0) containerFormat = GUID_ContainerFormatJpeg;
                else if (_wcsicmp(ext, L".bmp") == 0) containerFormat = GUID_ContainerFormatBmp;
            }
            if (SaveImageWithResize(ofn.lpstrFile, containerFormat, params.newWidth, params.newHeight) && params.percentage) {
                RememberResizePercentage(m_ctx.settingsPath.c_str(), params.percentage);
            }
        }
    }
}
