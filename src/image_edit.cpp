#include "viewer.h"
#include <commctrl.h>
#include "operation_limits.h"
#include "preview_scale.h"
#include "exif_utils.h"
#include <cwchar>
#include <objidl.h>
#include <filesystem>
#include <format>
#include <string_view>
#include <appmodel.h>



#include <wrl/implements.h>

namespace {
class SaveStream final : public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IStream> {
    wil::unique_hfile file;
public:
    HRESULT Create(const std::wstring& destination) {
        GUID id;
        RETURN_IF_FAILED(CoCreateGuid(&id));
        wchar_t name[39];
        if (!StringFromGUID2(id, name, ARRAYSIZE(name))) return E_FAIL;
        auto path = std::filesystem::path(destination).replace_filename(name);
        file.reset(CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE | DELETE, 0,
            nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
        RETURN_LAST_ERROR_IF(!file);
        return S_OK;
    }

    ~SaveStream() {
        if (file) {
            FILE_DISPOSITION_INFO discard{ TRUE };
            SetFileInformationByHandle(file.get(), FileDispositionInfo, &discard, sizeof(discard));
        }
    }

    HRESULT Publish(const std::wstring& destination, bool replace, BY_HANDLE_FILE_INFORMATION* published = nullptr) {
        const auto path = std::filesystem::absolute(destination);
        const auto bytes = path.native().size() * sizeof(wchar_t);
        const auto size = sizeof(FILE_RENAME_INFO) + bytes;
        auto buffer = std::make_unique<BYTE[]>(size);
        auto info = reinterpret_cast<FILE_RENAME_INFO*>(buffer.get());
        info->ReplaceIfExists = replace;
        info->FileNameLength = static_cast<DWORD>(bytes);
        memcpy(info->FileName, path.c_str(), bytes);
        RETURN_IF_WIN32_BOOL_FALSE(SetFileInformationByHandle(file.get(), FileRenameInfo, info, static_cast<DWORD>(size)));
        if (published) {
            // Record our own file while it is still exclusive. Finalize the write time
            // explicitly so closing the last writer doesn't invalidate the snapshot.
            FILETIME now;
            GetSystemTimeAsFileTime(&now);
            if (SetFileTime(file.get(), nullptr, nullptr, &now))
                GetFileInformationByHandle(file.get(), published);
        }
        file.reset();
        return S_OK;
    }

    STDMETHOD(Read)(void* data, ULONG size, ULONG* count) override {
        DWORD n = 0;
        RETURN_IF_WIN32_BOOL_FALSE(ReadFile(file.get(), data, size, &n, nullptr));
        if (count) *count = n;
        return n == size ? S_OK : S_FALSE;
    }
    STDMETHOD(Write)(const void* data, ULONG size, ULONG* count) override {
        DWORD n = 0;
        RETURN_IF_WIN32_BOOL_FALSE(WriteFile(file.get(), data, size, &n, nullptr));
        if (count) *count = n;
        return n == size ? S_OK : STG_E_MEDIUMFULL;
    }
    STDMETHOD(Seek)(LARGE_INTEGER offset, DWORD origin, ULARGE_INTEGER* position) override {
        LARGE_INTEGER result;
        RETURN_IF_WIN32_BOOL_FALSE(SetFilePointerEx(file.get(), offset, &result, origin));
        if (position) position->QuadPart = result.QuadPart;
        return S_OK;
    }
    STDMETHOD(SetSize)(ULARGE_INTEGER size) override {
        FILE_END_OF_FILE_INFO end{};
        end.EndOfFile.QuadPart = size.QuadPart;
        RETURN_IF_WIN32_BOOL_FALSE(SetFileInformationByHandle(file.get(), FileEndOfFileInfo, &end, sizeof(end)));
        return S_OK;
    }
    STDMETHOD(Stat)(STATSTG* stat, DWORD) override {
        if (!stat) return E_POINTER;
        LARGE_INTEGER size;
        RETURN_IF_WIN32_BOOL_FALSE(GetFileSizeEx(file.get(), &size));
        *stat = {};
        stat->type = STGTY_STREAM;
        stat->grfMode = STGM_READWRITE | STGM_SHARE_EXCLUSIVE;
        stat->cbSize.QuadPart = size.QuadPart;
        return S_OK;
    }
    STDMETHOD(Commit)(DWORD) override { return S_OK; }
    STDMETHOD(Revert)() override { return E_NOTIMPL; }
    STDMETHOD(Clone)(IStream**) override { return E_NOTIMPL; }
    STDMETHOD(CopyTo)(IStream*, ULARGE_INTEGER, ULARGE_INTEGER*, ULARGE_INTEGER*) override { return E_NOTIMPL; }
    STDMETHOD(LockRegion)(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return STG_E_INVALIDFUNCTION; }
    STDMETHOD(UnlockRegion)(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return STG_E_INVALIDFUNCTION; }
};
}
HRESULT ViewerApp::EncodeImage(IWICImagingFactory* factory, ComPtr<IWICBitmapSource> source,
    IStream* stream, const GUID& containerFormat) {
    UINT width = 0, height = 0;
    RETURN_IF_FAILED(source->GetSize(&width, &height));
    if (!ImageLimits::FitsDecoded(width, height, GetBitsPerPixel(source.Get(), factory), ImageLimits::ExportPixels)) return E_OUTOFMEMORY;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> props;

    if (containerFormat == GUID_ContainerFormatJpeg) {
        WICPixelFormatGUID pixelFormat{};
        RETURN_IF_FAILED(source->GetPixelFormat(&pixelFormat));
        if (pixelFormat != GUID_WICPixelFormat24bppBGR) {
            if (auto converter = ConvertToFormat(factory, source.Get(),
                GUID_WICPixelFormat24bppBGR, WICBitmapPaletteTypeCustom)) {
                source = converter;
            }
        }
    }

    RETURN_IF_FAILED(factory->CreateEncoder(containerFormat, nullptr, &encoder));
    RETURN_IF_FAILED(encoder->Initialize(stream, WICBitmapEncoderNoCache));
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
            if (!ScalePreview(m_ctx.wicFactory.Get(), source, PreviewDimension(w, ratio),
                PreviewDimension(h, ratio))) return;
        }
    }

    if (ComPtr<IWICFormatConverter> converter = ConvertToFormat(m_ctx.wicFactory.Get(), source.Get())) {
        std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
        m_ctx.wicConverter = converter;
        m_ctx.d2dBitmap = nullptr;
    }
}

static HRESULT ApplySaveTransform(IWICImagingFactory* factory, ComPtr<IWICBitmapSource>& source,
    int rotation, bool flip) {
    ComPtr<IWICBitmapFlipRotator> rotator;
    RETURN_IF_FAILED(factory->CreateBitmapFlipRotator(&rotator));
    auto options = static_cast<WICBitmapTransformOptions>(rotation == 90 ? WICBitmapTransformRotate90 :
        rotation == 180 ? WICBitmapTransformRotate180 : rotation == 270 ? WICBitmapTransformRotate270 : WICBitmapTransformRotate0);
    // At a quarter turn, WIC's vertical source axis is horizontal in the viewer.
    if (flip) options = static_cast<WICBitmapTransformOptions>(options |
        (rotation % 180 == 0 ? WICBitmapTransformFlipHorizontal : WICBitmapTransformFlipVertical));
    RETURN_IF_FAILED(rotator->Initialize(source.Get(), options));
    source = rotator;
    return S_OK;
}

// Cached images may have no compressed bytes left. Transfer their pixels through
// a page-file-backed section so each apartment owns its own WIC interfaces.
struct ExportPixels {
    wil::unique_handle section;
    UINT width = 0, height = 0, stride = 0;
    GUID format{};
    double dpiX = 0, dpiY = 0;

    HRESULT Capture(IWICImagingFactory* factory, IWICBitmapSource* source) {
        RETURN_IF_FAILED(source->GetSize(&width, &height));
        RETURN_IF_FAILED(source->GetPixelFormat(&format));
        const UINT bits = GetBitsPerPixel(source, factory);
        if (!ImageLimits::FitsDecoded(width, height, bits, ImageLimits::ExportPixels)) return E_OUTOFMEMORY;
        stride = static_cast<UINT>((uint64_t(width) * bits + 7) / 8);
        const UINT size = stride * height;
        section.reset(CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, size, nullptr));
        if (!section) return HRESULT_FROM_WIN32(GetLastError());
        wil::unique_mapview_ptr<BYTE> pixels(static_cast<BYTE*>(MapViewOfFile(section.get(), FILE_MAP_WRITE, 0, 0, size)));
        if (!pixels) return HRESULT_FROM_WIN32(GetLastError());
        source->GetResolution(&dpiX, &dpiY);
        return source->CopyPixels(nullptr, stride, size, pixels.get());
    }

    HRESULT Open(ComPtr<IWICBitmapSource>& source) const {
        ComPtr<IWICBitmap> bitmap;
        RETURN_IF_FAILED(WICCreateBitmapFromSection(width, height, format, section.get(), stride, 0, &bitmap));
        if (dpiX > 0 && dpiY > 0) RETURN_IF_FAILED(bitmap->SetResolution(dpiX, dpiY));
        source = std::move(bitmap);
        return S_OK;
    }
};

static HRESULT DecodeSaveFrame(IWICImagingFactory* factory, const std::shared_ptr<BYTE[]>& bytes,
    DWORD byteCount, ComPtr<IWICBitmapSource>& source) {
    // Keep the save decoder's seek position independent of Deep Zoom.
    ComPtr<IStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    RETURN_IF_FAILED(CreateOwnedMemoryStream(factory, bytes, byteCount, &stream));
    RETURN_IF_FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder));
    RETURN_IF_FAILED(decoder->GetFrame(0, &frame));
    source = frame;
    return S_OK;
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
    WICRect crop{};
    if (exportCrop) {
        const auto& r = m_ctx.cropRect;
        crop = { static_cast<INT>(r.left), static_cast<INT>(r.top),
            static_cast<INT>(r.right - r.left), static_cast<INT>(r.bottom - r.top) };
    }
    auto snapshot = CaptureExportSnapshot(exportCrop ? &crop : nullptr);
    if (!snapshot.source) return;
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
        const auto& region = crop;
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

    GUID containerFormat = GUID_ContainerFormatPng;
    const wchar_t* ext = PathFindExtensionW(szFile);
    if (SavesAsPngCopy(ext)) {
        MessageBoxW(m_ctx.hWnd, L"Choose a PNG, JPEG, or BMP filename for the exported image.", L"Save As Error", MB_ICONERROR);
        return;
    }
    if (_wcsicmp(ext, L".jpg") == 0 || _wcsicmp(ext, L".jpeg") == 0) containerFormat = GUID_ContainerFormatJpeg;
    else if (_wcsicmp(ext, L".bmp") == 0) containerFormat = GUID_ContainerFormatBmp;

    StartExport(std::move(snapshot), szFile, containerFormat, !exportCrop);

}

#include <map>

namespace {
struct SaveRequest {
    std::shared_ptr<BYTE[]> fileMemory;
    ExportPixels pixels;
    DWORD byteCount;
    int rotation;
    bool flip;
    GUID format;
    bool replace;
    bool pngCopy;
    int sequence;
    BY_HANDLE_FILE_INFORMATION expected{};
    bool confirmed = false;
};

struct Destination {
    bool exporting = false;
    std::unique_ptr<SaveRequest> queued;
};

struct PathLess {
    bool operator()(const std::wstring& a, const std::wstring& b) const noexcept {
        return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_LESS_THAN;
    }
};

std::map<std::wstring, Destination, PathLess> pending;
std::mutex savesMutex;
constexpr auto DestinationBusy = L"Another save is writing to this file. Wait for it to finish or choose a different filename.";

// Normalize spelling without resolving links or probing a network folder on the UI thread.
std::wstring DestinationKey(const std::wstring& path) {
    std::error_code error;
    auto absolute = std::filesystem::absolute(path, error);
    return (error ? std::filesystem::path(path) : absolute).lexically_normal().wstring();
}

// The export closure owns the reservation, including when submission or encoding fails.
class ExportDestination {
    using Slot = decltype(pending)::iterator;
    std::optional<Slot> slot;
public:
    ExportDestination() = default;
    ExportDestination(ExportDestination&& other) noexcept : slot(std::exchange(other.slot, std::nullopt)) {}
    ~ExportDestination() {
        if (slot) {
            std::lock_guard lock(savesMutex);
            pending.erase(*slot);
        }
    }
    bool Reserve(const std::wstring& path) {
        auto key = DestinationKey(path);
        std::lock_guard lock(savesMutex);
        auto [entry, inserted] = pending.try_emplace(std::move(key));
        if (!inserted) return false;
        entry->second.exporting = true;
        slot = entry;
        return true;
    }
};
}


static bool SameFileVersion(const BY_HANDLE_FILE_INFORMATION& a, const BY_HANDLE_FILE_INFORMATION& b) {
    return a.dwFileAttributes && b.dwFileAttributes &&
        a.dwVolumeSerialNumber == b.dwVolumeSerialNumber &&
        a.nFileIndexHigh == b.nFileIndexHigh && a.nFileIndexLow == b.nFileIndexLow &&
        a.nFileSizeHigh == b.nFileSizeHigh && a.nFileSizeLow == b.nFileSizeLow &&
        CompareFileTime(&a.ftCreationTime, &b.ftCreationTime) == 0 &&
        CompareFileTime(&a.ftLastWriteTime, &b.ftLastWriteTime) == 0;
}

static bool ReadFileVersion(const std::wstring& path, BY_HANDLE_FILE_INFORMATION& info) {
    wil::unique_hfile file(CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr));
    if (!file) return GetLastError() == ERROR_FILE_NOT_FOUND; // Missing is distinct from inaccessible.
    return GetFileInformationByHandle(file.get(), &info) != FALSE;
}

void ViewerApp::SaveImage(const BY_HANDLE_FILE_INFORMATION* approved) try {
    if (m_ctx.isLoading) return;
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

    const std::wstring originalPath = m_ctx.ImagePath(m_ctx.currentImageIndex);
    if (m_ctx.rotationAngle == 0 && !m_ctx.isFlippedHorizontal) {
        MessageBoxW(m_ctx.hWnd, Tr(StrId::NoChanges), Tr(StrId::Save), MB_OK | MB_ICONINFORMATION);
        return;
    }

    if (m_ctx.isAnimated) {
        MessageBoxW(m_ctx.hWnd, L"Saving would discard the animation. Use Save As to export the current frame to a separate file.",
            Tr(StrId::Save), MB_OK | MB_ICONINFORMATION);
        return;
    }

    auto request = std::make_unique<SaveRequest>();
    ComPtr<IWICBitmapSource> cached;
    {
        std::lock_guard lock(m_ctx.wicMutex);
        if (m_ctx.wicConverterOriginal) {
            request->fileMemory = m_ctx.rawFileData.ptr;
            request->byteCount = static_cast<DWORD>(m_ctx.rawFileData.size());
            // Leave the source empty for the worker to decode at full resolution.
            if (!m_ctx.isDownscaled && !m_ctx.wicStream) cached = m_ctx.wicConverterOriginal;
            request->rotation = m_ctx.rotationAngle;
            request->flip = m_ctx.isFlippedHorizontal;
            request->sequence = m_ctx.loadSequenceId;
            request->format = m_ctx.originalContainerFormat;
        }
    }
    if (!cached && (!request->fileMemory || !request->byteCount)) {
        MessageBoxW(m_ctx.hWnd, L"Could not get image source to save.", L"Save Error", MB_ICONERROR);
        return;
    }

    auto queueSave = [this, &request, &cached, approved](std::wstring path, bool replace, bool pngCopy) {
        if (cached && FAILED(request->pixels.Capture(m_ctx.wicFactory.Get(), cached.Get()))) {
            MessageBoxW(m_ctx.hWnd, L"Could not capture image pixels.", L"Save Error", MB_ICONERROR);
            return;
        }
        request->replace = replace;
        request->pngCopy = pngCopy;
        auto key = DestinationKey(path);
        std::unique_lock lock(savesMutex);
        auto [slot, inserted] = pending.try_emplace(std::move(key));
        // A case-sensitive directory can contain two distinct names. Never pass
        // one file's pixels to a worker publishing under another spelling.
        if (!inserted && (slot->second.exporting || slot->first != key)) {
            lock.unlock();
            MessageBoxW(m_ctx.hWnd, DestinationBusy, Tr(StrId::Save), MB_OK | MB_ICONINFORMATION);
            return;
        }
        if (!pngCopy) {
            auto& state = *m_ctx.ioState;
            std::lock_guard stateLock(state.mutex);
            state.conflict.reset();
            request->confirmed = approved != nullptr;
            request->expected = approved ? *approved : state.originalFile;
        }
        slot->second.queued.swap(request);
        lock.unlock();
        if (!inserted) return;

        auto failed = [this, slot](HRESULT) noexcept {
            std::unique_lock lock(savesMutex);
            auto discarded = pending.extract(slot);
            lock.unlock();
            if (!m_ctx.isShuttingDown) PostMessageW(m_ctx.hWnd, WM_APP_PNG_SAVE_FAILED, 0, 0);
        };
        m_ctx.RunBackgroundTask([this, slot, path = std::move(path)]() mutable {
            HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            auto cleanupCOM = wil::scope_exit([&] { if (SUCCEEDED(init)) CoUninitialize(); });
            ComPtr<IWICImagingFactory> factory;
            HRESULT ready = init;
            if (SUCCEEDED(ready)) ready = CoCreateInstance(CLSID_WICImagingFactory, nullptr,
                CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
            for (;;) {
                std::unique_ptr<SaveRequest> job;
                {
                    std::lock_guard guard(savesMutex);
                    job = std::move(slot->second.queued);
                }

                auto temp = Microsoft::WRL::Make<SaveStream>();
                ComPtr<IWICBitmapSource> source;
                HRESULT hr = ready;
                if (SUCCEEDED(hr)) hr = job->pixels.section ? job->pixels.Open(source) :
                    DecodeSaveFrame(factory.Get(), job->fileMemory, job->byteCount, source);
                if (SUCCEEDED(hr)) hr = ApplySaveTransform(factory.Get(), source, job->rotation, job->flip);
                if (SUCCEEDED(hr)) hr = temp ? temp->Create(path) : E_OUTOFMEMORY;
                if (SUCCEEDED(hr)) hr = EncodeImage(factory.Get(), source, temp.Get(), job->format);

                {
                    std::lock_guard guard(savesMutex);
                    if (slot->second.queued) continue;
                }
                BY_HANDLE_FILE_INFORMATION observed{};
                bool conflict = false;
                if (SUCCEEDED(hr) && !job->pngCopy) {
                    if (!ReadFileVersion(path, observed)) hr = E_FAIL;
                    else if (!observed.dwFileAttributes) {
                        conflict = !job->confirmed || job->expected.dwFileAttributes != 0;
                        job->replace = false; // Never replace a file that appears after this check.
                    } else conflict = !SameFileVersion(job->expected, observed);
                }
                {
                    std::lock_guard guard(savesMutex);
                    if (slot->second.queued) continue;
                }
                BY_HANDLE_FILE_INFORMATION published{};
                const bool saved = SUCCEEDED(hr) && !conflict &&
                    SUCCEEDED(temp->Publish(path, job->replace, job->pngCopy ? nullptr : &published));

                std::unique_lock guard(savesMutex);
                if (!job->pngCopy && (saved || conflict)) {
                    auto& state = *m_ctx.ioState;
                    std::lock_guard stateLock(state.mutex);
                    if (saved && slot->second.queued && slot->second.queued->sequence == job->sequence &&
                        !slot->second.queued->confirmed) slot->second.queued->expected = published;
                    if (conflict && job->sequence != m_ctx.loadSequenceId && !slot->second.queued) {
                        // Navigation discarded the edits, so a retry would target the wrong image.
                        PostMessageW(m_ctx.hWnd, WM_APP_PNG_SAVE_FAILED, 0, 0);
                    } else if (job->sequence == m_ctx.loadSequenceId) {
                        if (saved) {
                            state.originalFile = published;
                            state.savedSequence = job->sequence;
                            state.savedPath = path;
                            state.savedWriteTime = published.ftLastWriteTime;
                        } else if (!slot->second.queued) {
                            state.conflict.emplace(SaveConflict{path, job->sequence, observed});
                        }
                        if (!PostMessageW(m_ctx.hWnd, WM_APP_IO_READY, 0, 0))
                            state.notificationFailed = true;
                    }
                }
                if (slot->second.queued) continue;
                pending.erase(slot);
                guard.unlock();
                if (!saved && !conflict) PostMessageW(m_ctx.hWnd, WM_APP_PNG_SAVE_FAILED, 0, 0);
                return;
            }
        }, failed);
    };

    const wchar_t* ext = PathFindExtensionW(originalPath.c_str());
    if (SavesAsPngCopy(ext)) {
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
        request->format = GUID_ContainerFormatPng;
        queueSave(finalPath, GetFileAttributesW(finalPath.c_str()) != INVALID_FILE_ATTRIBUTES, true);
        return;
    }

    if (request->format == GUID_NULL) {
        MessageBoxW(m_ctx.hWnd, L"Could not determine original file format. Use 'Save As'.", L"Save Error", MB_ICONERROR);
        return;
    }
    queueSave(originalPath, true, false);
} catch (...) {
    MessageBoxW(m_ctx.hWnd, L"Could not start saving the image. There may not be enough memory or system resources.",
        L"Save Error", MB_OK | MB_ICONERROR);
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
                BOOL success = FALSE;
                UINT val = GetDlgItemInt(hDlg, id, &success, FALSE);
                if (success) {
                    const int other = id == IDC_EDIT_WIDTH ? IDC_EDIT_HEIGHT : IDC_EDIT_WIDTH;
                    const uint64_t dimension = id == IDC_EDIT_WIDTH ?
                        ImageLimits::Aspect(val, pParams->origHeight, pParams->origWidth) :
                        ImageLimits::Aspect(val, pParams->origWidth, pParams->origHeight);
                    if (dimension && dimension <= UINT_MAX)
                        SetDlgItemInt(hDlg, other, static_cast<UINT>(dimension), FALSE);
                    else SetDlgItemTextW(hDlg, other, L"");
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
                if (successW && successH && ImageLimits::Fits(pParams->newWidth, pParams->newHeight, ImageLimits::ExportPixels)) {
                    EndDialog(hDlg, IDOK);
                }
                else {
                    MessageBoxW(hDlg, L"Enter positive dimensions totaling at most 67,108,864 pixels (256 MiB at 32 bits per pixel).", L"Invalid Input", MB_ICONERROR);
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

static std::wstring ResizeSourceTitle(UINT width, UINT height, const std::wstring& path,
    const WIN32_FILE_ATTRIBUTE_DATA& attributes) {
    std::wstring title = std::to_wstring(width) + L" \u00d7 " + std::to_wstring(height);
    if (!path.empty() && attributes.dwFileAttributes) {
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
    auto snapshot = CaptureExportSnapshot();
    if (!snapshot.source) return;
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
        params.title = ResizeSourceTitle(params.origWidth, params.origHeight, path, m_ctx.imageAttributes);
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
            const wchar_t* base = PathFindFileNameW(originalPath.c_str());
            std::wstring_view stem(base, PathFindExtensionW(base) - base);
            auto formattedName = std::format(L"{}_resized.{}", stem, defaultExt);
            if (formattedName.size() >= ARRAYSIZE(szFile)) {
                formattedName = std::format(L"resized.{}", defaultExt);
            }
            wcscpy_s(szFile, formattedName.c_str());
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
            StartExport(std::move(snapshot), ofn.lpstrFile, containerFormat, true,
                params.newWidth, params.newHeight, false, params.percentage);
        }
    }
}


ExportSnapshot ViewerApp::CaptureExportSnapshot(const WICRect* crop) {
    ExportSnapshot snapshot;
    if (m_ctx.isLoading) return snapshot;
    snapshot.source = m_ctx.isAnimated ? m_ctx.currentAnimatedConverter : m_ctx.wicConverterOriginal;
    if (!snapshot.source) return snapshot;
    // Playback writes into the displayed bitmap. Freeze only frames that leave the UI thread.
    if (m_ctx.isAnimated && snapshot.source.Get() == m_ctx.animationCanvas.Get()) {
        ComPtr<IWICBitmap> frozen;
        if (FAILED(m_ctx.wicFactory->CreateBitmapFromSource(snapshot.source.Get(), WICBitmapCacheOnLoad, &frozen)))
            return {};
        snapshot.source = std::move(frozen);
    }
    snapshot.bytes = m_ctx.rawFileData.ptr;
    snapshot.byteCount = static_cast<DWORD>(m_ctx.rawFileData.size());
    snapshot.rotation = m_ctx.rotationAngle;
    snapshot.flip = m_ctx.isFlippedHorizontal;
    snapshot.sequence = m_ctx.loadSequenceId;
    snapshot.originalPath = m_ctx.loadingFilePath;
    snapshot.protectOriginal = m_ctx.isAnimated || (m_ctx.isDownscaled && !m_ctx.wicStream);
    snapshot.independentDecode = m_ctx.wicStream && !m_ctx.isAnimated;
    if (crop) {
        snapshot.crop = *crop;
        if (m_ctx.isDownscaled && !m_ctx.wicStream) {
            UINT sourceWidth = 0, sourceHeight = 0;
            if (FAILED(snapshot.source->GetSize(&sourceWidth, &sourceHeight))) return {};
            auto& r = *snapshot.crop;
            const double sx = static_cast<double>(sourceWidth) / m_ctx.originalWidth;
            const double sy = static_cast<double>(sourceHeight) / m_ctx.originalHeight;
            r.X = static_cast<INT>(std::floor(crop->X * sx));
            r.Y = static_cast<INT>(std::floor(crop->Y * sy));
            r.Width = std::min(static_cast<INT>(sourceWidth),
                static_cast<INT>(std::ceil((crop->X + crop->Width) * sx))) - r.X;
            r.Height = std::min(static_cast<INT>(sourceHeight),
                static_cast<INT>(std::ceil((crop->Y + crop->Height) * sy))) - r.Y;
            if (m_ctx.cropRatio.cx) {
                double units = std::min(static_cast<double>(r.Width) / m_ctx.cropRatio.cx,
                    static_cast<double>(r.Height) / m_ctx.cropRatio.cy);
                if (!m_ctx.cropOriginalRatio) units = std::floor(units);
                const INT w = static_cast<INT>(std::round(units * m_ctx.cropRatio.cx));
                const INT h = static_cast<INT>(std::round(units * m_ctx.cropRatio.cy));
                if (!w || !h) { snapshot.source.Reset(); return snapshot; }
                r.X += (r.Width - w) / 2; r.Y += (r.Height - h) / 2;
                r.Width = w; r.Height = h;
            }
        }
    }
    return snapshot;
}

bool ViewerApp::StartExport(ExportSnapshot snapshot, const std::wstring& path, const GUID& format,
    bool loadExport, UINT width, UINT height, bool wallpaper, UINT percentage) {
    if (m_ctx.ioBusy[2]) {
        MessageBoxW(m_ctx.hWnd, L"An image export is still in progress.", L"Export", MB_OK | MB_ICONINFORMATION);
        return false;
    }
    if (!snapshot.source) return false;
    ExportDestination destination;
    if (!wallpaper && !destination.Reserve(path)) {
        MessageBoxW(m_ctx.hWnd, DestinationBusy, L"Export", MB_OK | MB_ICONINFORMATION);
        return false;
    }
    const auto originalPath = snapshot.originalPath;
    ExportPixels pixels;
    if (!snapshot.independentDecode && FAILED(pixels.Capture(m_ctx.wicFactory.Get(), snapshot.source.Get()))) {
        MessageBoxW(m_ctx.hWnd, L"Could not capture image pixels.", L"Export Error", MB_ICONERROR);
        return false;
    }
    snapshot.source.Reset();
    const bool started = m_ctx.RunIoTask(2, [snapshot = std::move(snapshot), pixels = std::move(pixels), path, format,
        loadExport, width, height, wallpaper, percentage, originalPath, destination = std::move(destination)]() mutable {
        ImageIoResult result;
        result.sequence = snapshot.sequence;
        result.path = path;
        result.wallpaper = wallpaper;
        result.loadExport = loadExport;
        result.percentage = percentage;
        const auto run = [&]() -> HRESULT {
            if ((width || height) && !ImageLimits::Fits(width, height, ImageLimits::ExportPixels)) return E_INVALIDARG;
            ComPtr<IWICImagingFactory> factory;
            RETURN_IF_FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)));
            uint64_t remaining = ImageLimits::ExportWork;
            const auto checkSize = [&](IWICBitmapSource* image, UINT w, UINT h) -> HRESULT {
                const unsigned cost = ImageLimits::PixelCost(GetBitsPerPixel(image, factory.Get()));
                return cost && ImageLimits::Charge(uint64_t(w) * cost, h, ImageLimits::ExportPixels, remaining) ? S_OK : E_OUTOFMEMORY;
            };
            const auto checkSource = [&](IWICBitmapSource* image) -> HRESULT {
                UINT w = 0, h = 0;
                RETURN_IF_FAILED(image->GetSize(&w, &h));
                return checkSize(image, w, h);
            };
            ComPtr<IWICBitmapSource> source;
            if (snapshot.independentDecode) {
                RETURN_IF_FAILED(DecodeSaveFrame(factory.Get(), snapshot.bytes, snapshot.byteCount, source));
            } else {
                RETURN_IF_FAILED(pixels.Open(source));
            }
            RETURN_IF_FAILED(checkSource(source.Get()));
            if (snapshot.crop || snapshot.protectOriginal) {
                // Check aliases on the worker: filesystem::equivalent may touch a remote file.
                std::error_code error;
                if (!originalPath.empty() && (_wcsicmp(originalPath.c_str(), path.c_str()) == 0 ||
                    std::filesystem::equivalent(originalPath, path, error))) return E_ACCESSDENIED;
            }
            if (snapshot.crop) {
                RETURN_IF_FAILED(checkSize(source.Get(), snapshot.crop->Width, snapshot.crop->Height));
                ComPtr<IWICBitmapClipper> clipper;
                RETURN_IF_FAILED(factory->CreateBitmapClipper(&clipper));
                RETURN_IF_FAILED(clipper->Initialize(source.Get(), &*snapshot.crop));
                source = clipper;
            }
            if (snapshot.rotation || snapshot.flip) {
                RETURN_IF_FAILED(checkSource(source.Get()));
                RETURN_IF_FAILED(ApplySaveTransform(factory.Get(), source, snapshot.rotation, snapshot.flip));
            }
            if (width && height) {
                RETURN_IF_FAILED(checkSize(source.Get(), width, height));
                ComPtr<IWICBitmapScaler> scaler;
                RETURN_IF_FAILED(factory->CreateBitmapScaler(&scaler));
                RETURN_IF_FAILED(scaler->Initialize(source.Get(), width, height, WICBitmapInterpolationModeFant));
                source = scaler;
            }
            if (wallpaper) {
                wil::unique_cotaskmem_string local;
                RETURN_IF_FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_NO_PACKAGE_REDIRECTION, nullptr, local.put()));
                std::wstring folder = local.get();
                wchar_t family[PACKAGE_FAMILY_NAME_MAX_LENGTH + 1];
                UINT32 count = ARRAYSIZE(family);
                const LONG status = GetCurrentPackageFamilyName(&count, family);
                if (status == ERROR_SUCCESS) folder += std::wstring(L"\\Packages\\") + family + L"\\LocalState";
                else if (status == APPMODEL_ERROR_NO_PACKAGE) folder += L"\\MinimalImageViewer";
                else return HRESULT_FROM_WIN32(status);
                if (!CreateDirectoryW(folder.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return HRESULT_FROM_WIN32(GetLastError());
                result.path = folder + L"\\wallpaper.bmp";
                if (!destination.Reserve(result.path)) return HRESULT_FROM_WIN32(ERROR_BUSY);
            }
            // Encode beside the destination; an unsuccessful encode leaves existing files intact.
            auto temp = Microsoft::WRL::Make<SaveStream>();
            if (!temp) return E_OUTOFMEMORY;
            RETURN_IF_FAILED(temp->Create(result.path));
            RETURN_IF_FAILED(EncodeImage(factory.Get(), source, temp.Get(), format));
            RETURN_IF_FAILED(temp->Publish(result.path, true));
            if (wallpaper && !SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, result.path.data(), SPIF_SENDCHANGE | SPIF_UPDATEINIFILE)) return E_FAIL;
            return S_OK;
        };
        result.hr = run();
        return result;
    });
    if (!started) MessageBoxW(m_ctx.hWnd, L"Could not start image export.", L"Export Error", MB_OK | MB_ICONERROR);
    return started;
}

void ViewerApp::OnIoReady(bool recovery) {
    std::optional<SaveConflict> conflict;
    std::optional<ImageIoResult> results[3];
    {
        std::lock_guard lock(m_ctx.ioState->mutex);
        auto& state = *m_ctx.ioState;
        if (recovery && !state.notificationFailed) return;
        state.notificationFailed = false;
        conflict.swap(state.conflict);
        if (!state.savedPath.empty()) {
            if (state.savedSequence == m_ctx.loadSequenceId && state.savedPath == m_ctx.loadingFilePath)
                m_ctx.lastWriteTime = state.savedWriteTime;
            state.savedPath.clear();
        }
        for (int i = 0; i < 3; ++i) results[i].swap(m_ctx.ioState->results[i]);
    }
    if (conflict) {
        auto current = [&] {
            return conflict->sequence == m_ctx.loadSequenceId && conflict->path == m_ctx.loadingFilePath &&
                m_ctx.currentImageIndex >= 0 && m_ctx.currentImageIndex < static_cast<int>(m_ctx.imageFiles.size()) &&
                conflict->path == m_ctx.ImagePath(m_ctx.currentImageIndex);
        };
        const wchar_t* message = conflict->observed.dwFileAttributes ?
            L"The original file has changed or could not be verified. Overwrite it?\n\n"
            L"Choose No to keep the file, then use Save As to save your edits separately." :
            L"The original file is missing. Recreate it with your edits?";
        if (current() && MessageBoxW(m_ctx.hWnd, message, Tr(StrId::Save),
            MB_YESNO | MB_DEFBUTTON2 | MB_ICONWARNING) == IDYES && current())
            SaveImage(&conflict->observed);
    }
    for (int i = 0; i < 3; ++i) {
        if (!results[i]) continue;
        m_ctx.ioBusy[i] = false;
        auto& result = *results[i];
        const bool current = result.sequence == m_ctx.loadSequenceId;
        if (i == 0) {
            if (current && SUCCEEDED(result.hr) && result.path == m_ctx.loadingFilePath) {
                m_ctx.imageProperties = std::move(result.properties);
            }
            m_ctx.isOsdCacheValid = false;
            // A stale query may have held up the next image's metadata request.
            InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
        } else if (i == 1) {
            if (current && m_ctx.isAutoRefresh && !m_ctx.isLoading && !m_ctx.ioBusy[2] && result.path == m_ctx.loadingFilePath && result.changed &&
                CompareFileTime(&result.writeTime, &m_ctx.lastWriteTime) > 0) {
                m_ctx.preserveView = true;
                if (m_ctx.playlistActive && m_ctx.currentImageIndex >= 0) {
                    LoadImageAtIndex(m_ctx.currentImageIndex);
                }
                else {
                    m_ctx.imageFiles.clear();
                    LoadImageFromFile(result.path);
                }
            }
        } else {
            if (FAILED(result.hr)) {
                const wchar_t* message = result.hr == HRESULT_FROM_WIN32(ERROR_BUSY) ? DestinationBusy :
                    result.hr == E_OUTOFMEMORY || result.hr == E_INVALIDARG ?
                    L"This export exceeds the image size or processing budget. Choose smaller dimensions or a smaller source image." :
                    L"Could not export the image. Check the destination and choose a different filename if necessary.";
                MessageBoxW(m_ctx.hWnd, message, L"Export Error", MB_OK | MB_ICONERROR);
            } else {
                if (result.percentage) RememberResizePercentage(m_ctx.settingsPath.c_str(), result.percentage);
                if (result.wallpaper) MessageBoxW(m_ctx.hWnd, Tr(StrId::WallpaperSuccess), Tr(StrId::SetWallpaper), MB_OK | MB_ICONINFORMATION);
                else if (current && result.loadExport) LoadImageFromFile(result.path);
            }
        }
    }
    if (!m_ctx.ioBusy[0] && !m_ctx.ioBusy[1] && !m_ctx.ioBusy[2])
        KillTimer(m_ctx.hWnd, IO_RECOVERY_TIMER_ID);
    if (m_ctx.hDetailsDialog) PostMessageW(m_ctx.hDetailsDialog, WM_APP_IO_READY, 0, 0);
}

void ViewerApp::ProbeAutoRefresh() {
    if (!m_ctx.isAutoRefresh || m_ctx.isLoading || m_ctx.ioBusy[1] || m_ctx.ioBusy[2] ||
        m_ctx.loadingFilePath.empty() || m_ctx.loadingFilePath == L"Clipboard Image") return;
    const auto path = m_ctx.loadingFilePath;
    const int sequence = m_ctx.loadSequenceId;
    const FILETIME previous = m_ctx.lastWriteTime;
    m_ctx.RunIoTask(1, [path, sequence, previous]() {
        ImageIoResult result;
        result.path = path;
        result.sequence = sequence;
        WIN32_FILE_ATTRIBUTE_DATA data{};
        if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data) &&
            CompareFileTime(&data.ftLastWriteTime, &previous) > 0) {
            wil::unique_hfile file(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr));
            result.changed = static_cast<bool>(file);
            result.writeTime = data.ftLastWriteTime;
        }
        result.hr = S_OK;
        return result;
    });
}
