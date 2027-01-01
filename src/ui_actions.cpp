#include "viewer.h"
#include "exif_utils.h"
#include "operation_limits.h"
#include <appmodel.h>
#include <wrl/implements.h>

namespace {
class RecycleProgressSink final : public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IFileOperationProgressSink> {
public:
    HRESULT result = E_ABORT;
    bool recycled = false;

    STDMETHOD(PreDeleteItem)(DWORD flags, IShellItem*) override {
        // The Shell may offer permanent deletion when recycling is unavailable.
        return (flags & TSF_DELETE_RECYCLE_IF_POSSIBLE) ? S_OK : E_ABORT;
    }
    STDMETHOD(PostDeleteItem)(DWORD, IShellItem*, HRESULT hr, IShellItem* newItem) override {
        result = hr;
        recycled = SUCCEEDED(hr) && newItem != nullptr;
        return S_OK;
    }
    STDMETHOD(StartOperations)() override { return S_OK; }
    STDMETHOD(FinishOperations)(HRESULT) override { return S_OK; }
    STDMETHOD(PreRenameItem)(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
    STDMETHOD(PostRenameItem)(DWORD, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    STDMETHOD(PreMoveItem)(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
    STDMETHOD(PostMoveItem)(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    STDMETHOD(PreCopyItem)(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
    STDMETHOD(PostCopyItem)(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    STDMETHOD(PreNewItem)(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
    STDMETHOD(PostNewItem)(DWORD, IShellItem*, LPCWSTR, LPCWSTR, DWORD, HRESULT, IShellItem*) override { return S_OK; }
    STDMETHOD(UpdateProgress)(UINT, UINT) override { return S_OK; }
    STDMETHOD(ResetTimer)() override { return S_OK; }
    STDMETHOD(PauseTimer)() override { return S_OK; }
    STDMETHOD(ResumeTimer)() override { return S_OK; }
};
}

void ViewerApp::OpenFileAction() {
    std::wstring initialDir;
    if (!m_ctx.currentDirectory.empty() && PathIsDirectoryW(m_ctx.currentDirectory.c_str())) {
        initialDir = m_ctx.currentDirectory;
    }
    else {
        wchar_t fallback[MAX_PATH] = {};
        const DWORD length = GetPrivateProfileStringW(L"Settings", L"OpenFallbackDirectory", L"",
            fallback, ARRAYSIZE(fallback), m_ctx.settingsPath.c_str());
        if (length == 2 && PathGetDriveNumberW(fallback) >= 0) {
            fallback[2] = L'\\';
        }
        if (length && length < ARRAYSIZE(fallback) - 1 && !PathIsRelativeW(fallback) && PathIsDirectoryW(fallback)) {
            initialDir = fallback;
        }
        else {
            initialDir = L"C:\\";
        }
    }

    wchar_t szFile[MAX_PATH] = { 0 };
    OPENFILENAMEW ofn = { sizeof(OPENFILENAMEW) };
    ofn.hwndOwner = m_ctx.hWnd;
    ofn.lpstrFilter = L"All Image Files\0*.jpg;*.jpeg;*.png;*.bmp;*.gif;*.tiff;*.tif;*.ico;*.webp;*.heic;*.heif;*.avif;"
        CAMERA_RAW_FILE_PATTERNS L";*.svg;*.qoi;*.hdr;*.tga;*.psd;*.ppm;*.pgm;*.pnm\0HDR Files (*.hdr)\0*.hdr\0SVG Files (*.svg)\0*.svg\0QOI Files (*.qoi)\0*.qoi\0PNG Files (*.png)\0*.png\0JPEG Files (*.jpg;*.jpeg)\0*.jpg;*.jpeg\0WebP Files (*.webp)\0*.webp\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = szFile;
    ofn.nMaxFile = MAX_PATH;
    if (!initialDir.empty()) {
        ofn.lpstrInitialDir = initialDir.c_str();
    }
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_EXPLORER;
    if (GetOpenFileNameW(&ofn)) {
        LoadImageFromFile(szFile);
    }
}

void ViewerApp::DeleteCurrentImage() {
    if (!CanUseCurrentFile()) return;

    if (m_ctx.askToDelete) {
        if (MessageBoxW(m_ctx.hWnd, Tr(StrId::ConfirmDelete), Tr(StrId::ConfirmDeleteTitle), MB_YESNO | MB_ICONWARNING) != IDYES) {
            return;
        }
    }

    std::wstring filePath = m_ctx.ImagePath(m_ctx.currentImageIndex);

    ComPtr<IFileOperation> fileOp;
    HRESULT hr = CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&fileOp));

    auto progress = Microsoft::WRL::Make<RecycleProgressSink>();
    if (!progress) hr = E_OUTOFMEMORY;
    if (SUCCEEDED(hr)) hr = fileOp->SetOwnerWindow(m_ctx.hWnd);
    if (SUCCEEDED(hr)) {
        hr = fileOp->SetOperationFlags(FOFX_RECYCLEONDELETE | FOFX_ADDUNDORECORD |
            FOF_NOCONFIRMATION | FOF_NOERRORUI | FOFX_EARLYFAILURE | FOF_SILENT);
    }
    ComPtr<IShellItem> itemToDelete;
    if (SUCCEEDED(hr)) hr = SHCreateItemFromParsingName(filePath.c_str(), nullptr, IID_PPV_ARGS(&itemToDelete));
    if (SUCCEEDED(hr)) hr = fileOp->DeleteItem(itemToDelete.Get(), progress.Get());
    if (SUCCEEDED(hr)) hr = fileOp->PerformOperations();
    BOOL aborted = TRUE;
    if (SUCCEEDED(hr)) hr = fileOp->GetAnyOperationsAborted(&aborted);
    if (FAILED(hr) || aborted || !progress || FAILED(progress->result) || !progress->recycled) {
        MessageBoxW(m_ctx.hWnd,
            L"Could not move the image to the Recycle Bin. The file may be in use, or recycling may be unavailable at this location.\n\nThe image has been kept in the viewer.",
            L"Recycle Bin Error", MB_OK | MB_ICONERROR);
        return;
    }
    m_ctx.imageFiles.erase(m_ctx.imageFiles.begin() + m_ctx.currentImageIndex);

    if (m_ctx.imageFiles.empty()) {
        // No replacement load will invalidate outstanding image and folder results.
        InvalidateImageLoad();
        m_ctx.directoryScanPending = false;
        m_ctx.pendingNavigationIndex = -1;
        KillTimer(m_ctx.hWnd, LOADING_TIMER_ID);
        ClearCrop();
        m_ctx.isCropMode = false;
        m_ctx.isFading = false;
        m_ctx.loadingFilePath.clear();
        m_ctx.currentFilePathOverride.clear();
        m_ctx.imageProperties = {};
        m_ctx.imageAttributes = {};
        m_ctx.isOsdCacheValid = false;
        FinalizeImageLoad(false, -1);
    }
    else {
        if (m_ctx.currentImageIndex >= static_cast<int>(m_ctx.imageFiles.size())) {
            m_ctx.currentImageIndex = m_ctx.wrapAroundNavigation
                ? 0
                : static_cast<int>(m_ctx.imageFiles.size()) - 1;
        }
        LoadImageAtIndex(m_ctx.currentImageIndex);
    }
}

void ViewerApp::HandleDropFiles(HDROP hDrop) {
    UINT charsRequired = DragQueryFileW(hDrop, 0, nullptr, 0);

    if (charsRequired > 0) {
        std::wstring filePath(charsRequired + 1, L'\0');
        if (DragQueryFileW(hDrop, 0, filePath.data(), charsRequired + 1)) {
            filePath.resize(charsRequired); 
            LoadImageFromFile(filePath);
        }
    }
    DragFinish(hDrop);
}

void ViewerApp::HandleCopy() {
    if (OpenClipboard(m_ctx.hWnd)) {
        EmptyClipboard();
        // Copy as CF_HDROP (File Path Only)
        if (!m_ctx.loadingFilePath.empty() && m_ctx.loadingFilePath != L"Clipboard Image") {
            size_t size = (m_ctx.loadingFilePath.length() + 1) * sizeof(wchar_t);
            HGLOBAL hMemDrop = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(DROPFILES) + size + sizeof(wchar_t));
            if (hMemDrop) {
                BYTE* pData = static_cast<BYTE*>(GlobalLock(hMemDrop));
                if (pData) {
                    DROPFILES* pDrop = reinterpret_cast<DROPFILES*>(pData);
                    pDrop->pFiles = sizeof(DROPFILES);
                    pDrop->pt = { 0, 0 };
                    pDrop->fNC = FALSE;
                    pDrop->fWide = TRUE;
                    wchar_t* pPath = reinterpret_cast<wchar_t*>(pData + sizeof(DROPFILES));
                    wcscpy_s(pPath, m_ctx.loadingFilePath.length() + 1, m_ctx.loadingFilePath.c_str());

                    GlobalUnlock(hMemDrop);
                    if (!SetClipboardData(CF_HDROP, hMemDrop)) {
                        GlobalFree(hMemDrop);
                    }
                }
                else {
                    GlobalFree(hMemDrop);
                }
            }
        }
        CloseClipboard();
    }
}

void ViewerApp::HandlePaste() {
    const bool withinRetryWindow = GetTickCount64() < m_ctx.pasteRetryUntil;
    if (withinRetryWindow && !OpenClipboard(m_ctx.hWnd)) {
        SetTimer(m_ctx.hWnd, PASTE_RETRY_TIMER_ID, 25, nullptr);
        return;
    }
    KillTimer(m_ctx.hWnd, PASTE_RETRY_TIMER_ID);
    m_ctx.pasteRetryUntil = 0;
    if (!withinRetryWindow) return;

    if (auto drop = static_cast<HDROP>(GetClipboardData(CF_HDROP))) {
        const UINT length = DragQueryFileW(drop, 0, nullptr, 0);
        if (length) {
            std::wstring path(length + 1, L'\0');
            if (DragQueryFileW(drop, 0, path.data(), length + 1)) {
                path.resize(length);
                CloseClipboard();
                LoadImageFromFile(path);
                return;
            }
        }
    }

    auto* factory = m_ctx.wicFactory.Get();
    ComPtr<IWICBitmapSource> source;
    if (auto bitmap = static_cast<HBITMAP>(GetClipboardData(CF_BITMAP))) {
        BITMAP info{};
        ComPtr<IWICBitmap> wicBitmap;
        if (GetObjectW(bitmap, sizeof(info), &info) == sizeof(info) &&
            ImageLimits::Fits(info.bmWidth, info.bmHeight, ImageLimits::ClipboardPixels) &&
            ImageLimits::FitsDecoded(info.bmWidth, info.bmHeight, UINT(info.bmPlanes) * info.bmBitsPixel, ImageLimits::ClipboardPixels) &&
            SUCCEEDED(factory->CreateBitmapFromHBITMAP(bitmap, nullptr, WICBitmapUseAlpha, &wicBitmap))) {
            source = wicBitmap;
        }
    }

    ComPtr<IStream> png;
    if (!source) {
        static const UINT formats[] = { RegisterClipboardFormatW(L"PNG"), RegisterClipboardFormatW(L"image/png") };
        for (UINT format : formats) {
            if (auto data = GetClipboardData(format)) {
                const SIZE_T size = GlobalSize(data);
                if (size < 33 || size > ImageLimits::ClipboardBytes) continue;
                if (wil::unique_hglobal_locked bytes{ data }) {
                    // Check IHDR before SHCreateMemStream copies clipboard bytes.
                    const auto* p = static_cast<const BYTE*>(bytes.get());
                    if (!ImageLimits::ClipboardPng(p, size)) continue;
                    png.Attach(SHCreateMemStream(static_cast<const BYTE*>(bytes.get()), static_cast<UINT>(size)));
                    if (png) break;
                }
            }
        }
    }
    CloseClipboard();

    if (png) {
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> frame;
        if (SUCCEEDED(factory->CreateDecoderFromStream(png.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) &&
            SUCCEEDED(decoder->GetFrame(0, &frame))) {
            source = frame;
        }
    }
    if (!source) return;
    UINT width = 0, height = 0;
    if (FAILED(source->GetSize(&width, &height)) ||
        !ImageLimits::Fits(width, height, ImageLimits::ClipboardPixels)) return;
    const UINT bitsPerPixel = GetBitsPerPixel(source.Get(), factory);
    if (!ImageLimits::FitsDecoded(width, height, bitsPerPixel, ImageLimits::ClipboardPixels)) return;
    WICPixelFormatGUID format{};
    if (FAILED(source->GetPixelFormat(&format)) || format != GUID_WICPixelFormat32bppPBGRA) {
        source = ConvertToFormat(factory, source.Get());
        if (!source) return;
    }

    std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
    InvalidateImageLoad();
    ResetFileImage();
    m_ctx.isLoading = false;
    m_ctx.rotationAngle = 0;
    m_ctx.isFlippedHorizontal = false;
    ClearCrop();
    m_ctx.isCropMode = false;
    m_ctx.wicConverter = source;
    m_ctx.wicConverterOriginal = std::move(source);
    m_ctx.imageFiles.clear();
    m_ctx.currentImageIndex = -1;
    m_ctx.currentDirectory.clear();
    m_ctx.loadingFilePath = L"Clipboard Image";
    m_ctx.imageTitleDetails.clear();
    m_ctx.originalContainerFormat = GUID_ContainerFormatPng;
    m_ctx.isOsdCacheValid = false;

    if (m_ctx.preserveZoomBetweenImages) ApplyZoomForNewImage(false);
    else {
        SetActualSize();
        m_ctx.hasShownImage = true;
    }

    StopAnimationTimer();
    SetImageTitleDetails(bitsPerPixel);
    InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
}

void ViewerApp::OpenFileLocationAction() {
    if (!CanUseCurrentFile()) return;
    PIDLIST_ABSOLUTE pidl = ILCreateFromPathW(m_ctx.loadingFilePath.c_str());
    if (pidl) {
        SHOpenFolderAndSelectItems(pidl, 0, nullptr, 0);
        ILFree(pidl);
    }
}

void ViewerApp::SetWallpaper() {
    if (m_ctx.loadingFilePath.empty() || m_ctx.loadingFilePath == L"Clipboard Image") {
        MessageBoxW(m_ctx.hWnd, L"No image loaded.", L"Set Wallpaper", MB_ICONINFORMATION);
        return;
    }

    StartExport(CaptureExportSnapshot(), L"", GUID_ContainerFormatBmp, false, 0, 0, true);

}

void ViewerApp::RegisterFileAssociations() {
    wchar_t exePath[MAX_PATH];
    const DWORD pathLength = GetModuleFileNameW(nullptr, exePath, ARRAYSIZE(exePath));
    if (pathLength == 0 || pathLength == ARRAYSIZE(exePath)) return;

    const auto setString = [](const std::wstring& key, const wchar_t* name, const std::wstring& value) {
        RegSetKeyValueW(HKEY_CURRENT_USER, key.c_str(), name, REG_SZ, value.c_str(),
            static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
    };
    const auto isMissing = [](const std::wstring& key, const wchar_t* name) {
        DWORD size = 0;
        return RegGetValueW(HKEY_CLASSES_ROOT, key.c_str(), name, RRF_RT_ANY, nullptr, nullptr, &size) == ERROR_FILE_NOT_FOUND;
    };
    const std::wstring command = std::wstring(L"\"") + exePath + L"\" \"%1\"";
    const std::wstring classesPath = L"Software\\Classes\\";
    const std::wstring capabilitiesPath = L"Software\\MinimalImageViewer\\Capabilities";
    const wchar_t* imageProgId = L"MinimalImageViewer.Image";
    const wchar_t* iconProgId = L"MinimalImageViewer.Icon";
    const wchar_t* appName = L"Minimal Image Viewer";

    for (const auto* progId : {imageProgId, iconProgId}) {
        const std::wstring progIdPath = classesPath + progId;
        setString(progIdPath, nullptr, appName);
        setString(progIdPath + L"\\shell\\open\\command", nullptr, command);
        // Explorer can show the image thumbnail without the viewer's badge.
        setString(progIdPath, L"TypeOverlay", L"");
    }
    // Like Windows' icofile association, take the icon from the file itself.
    setString(classesPath + iconProgId + L"\\DefaultIcon", nullptr, L"%1");

    setString(capabilitiesPath, L"ApplicationName", appName);
    setString(capabilitiesPath, L"ApplicationDescription", appName);
    const std::wstring fileAssociationsPath = capabilitiesPath + L"\\FileAssociations";
    const wchar_t* thumbnailHandler = L"\\ShellEx\\{E357FCCD-A995-4576-B01F-234630154E96}";
    const wchar_t* photoThumbnailProvider = L"{C7657C4A-9F68-40FA-A4DF-96BC08EB3551}";
    const struct {
        const wchar_t* extension;
        bool usesWic;
    } formats[] = {
        {L".jpg", true}, {L".jpeg", true}, {L".png", true}, {L".bmp", true},
        {L".gif", true}, {L".tiff", true}, {L".tif", true}, {L".ico", true},
        {L".webp", true}, {L".heic", true}, {L".heif", true}, {L".avif", true},
        {L".cr2", true}, {L".cr3", true}, {L".crw", true}, {L".nef", true},
        {L".nrw", true}, {L".dng", true}, {L".arw", true}, {L".sr2", true},
        {L".srf", true}, {L".orf", true}, {L".rw2", true}, {L".raf", true},
        {L".pef", true}, {L".srw", true}, {L".rwl", true},
        {L".svg", false}, {L".qoi", false}, {L".hdr", false},
        {L".tga", false}, {L".psd", false}, {L".ppm", false}, {L".pgm", false}, {L".pnm", false}
    };

    for (const auto& [ext, usesWic] : formats) {
        const auto* progId = wcscmp(ext, L".ico") == 0 ? iconProgId : imageProgId;
        setString(fileAssociationsPath, ext, progId);
        const std::wstring extensionPath = classesPath + ext;
        setString(extensionPath + L"\\OpenWithProgids", progId, L"");

        if (isMissing(ext, L"PerceivedType")) {
            setString(extensionPath, L"PerceivedType", L"image");
        }
        // Register the Windows WIC provider as an extension fallback. Keeping it
        // off the viewer's ProgIDs lets installed format-specific handlers take precedence.
        const std::wstring systemHandler = std::wstring(L"SystemFileAssociations\\") + ext + thumbnailHandler;
        if (usesWic && isMissing(systemHandler, nullptr) && isMissing(std::wstring(ext) + thumbnailHandler, nullptr)) {
            setString(classesPath + systemHandler, nullptr, photoThumbnailProvider);
        }
    }

    setString(L"Software\\RegisteredApplications", L"MinimalImageViewer", capabilitiesPath);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}
