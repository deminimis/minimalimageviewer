#include "viewer.h"
#include "exif_utils.h"
#include <memory>
#include <algorithm>
#include <cstdlib>
#include <shlwapi.h> 
#include <filesystem>
#include <new>
#include <propkey.h>
#include <xmllite.h>

#pragma comment(lib, "xmllite.lib")

// Limit individual full-size pixel buffers. WIC previews and Deep Zoom use
// their existing sizing rules.
static constexpr uint64_t MAX_FULL_RASTER_BUFFER_BYTES = 256ull * 1024 * 1024;

struct Packed32BitLayout {
    UINT stride;
    UINT bytes;
};

static Packed32BitLayout GetPacked32BitLayout(UINT width, UINT height) {
    constexpr uint64_t bytesPerPixel = 4;
    const uint64_t pixels = static_cast<uint64_t>(width) * height;
    if (pixels == 0 || pixels > MAX_FULL_RASTER_BUFFER_BYTES / bytesPerPixel) return {};

    // The byte limit fits in size_t and WIC's UINT stride and buffer arguments.
    return { static_cast<UINT>(width * bytesPerPixel), static_cast<UINT>(pixels * bytesPerPixel) };
}

static void* AllocateQoiBuffer(size_t size) {
    return size <= MAX_FULL_RASTER_BUFFER_BYTES ? std::malloc(size) : nullptr;
}

#pragma warning(push)
#pragma warning(disable : 4996) // Suppress 'fopen' unsafe error
#pragma warning(disable : 4267) // Suppress size_t to int conversion warning

#define QOI_IMPLEMENTATION
#define QOI_MALLOC AllocateQoiBuffer
#define QOI_FREE free
#include "qoi.h"
#undef QOI_MALLOC
#undef QOI_FREE

// stb_image is used only for Radiance HDR (.hdr) float decoding

#define STBI_NO_STDIO
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"


#pragma warning(pop)

static constexpr DWORD MAX_SVG_FILE_SIZE = 10 * 1024 * 1024;

static bool ShowHeifCodecHelp(HWND window, const wchar_t* extension) {
    const wchar_t* message;
    const wchar_t* storePage;
    if (extension && _wcsicmp(extension, L".avif") == 0) {
        message = L"Windows could not decode this AVIF image. Check that HEIF Image Extensions and AV1 Video Extension are installed, then reopen the image.\n\nOpen AV1 Video Extension in the Microsoft Store?";
        storePage = L"ms-windows-store://pdp/?ProductId=9MVZQVXJBQ9V";
    }
    else if (extension && _wcsicmp(extension, L".heic") == 0) {
        message = L"Windows could not decode this HEIC image. Check that HEIF Image Extensions and HEVC Video Extensions are installed, then reopen the image. The HEVC extension may be a paid download.\n\nOpen HEVC Video Extensions in the Microsoft Store?";
        storePage = L"ms-windows-store://pdp/?ProductId=9NMZLZ57R3T7";
    }
    else if (extension && _wcsicmp(extension, L".heif") == 0) {
        message = L"Windows could not decode this HEIF image. Check that HEIF Image Extensions is installed. Depending on the image, you may also need HEVC Video Extensions or AV1 Video Extension.\n\nOpen HEIF Image Extensions in the Microsoft Store?";
        storePage = L"ms-windows-store://pdp/?ProductId=9PMMSR1CGPWG";
    }
    else {
        return false;
    }

    if (MessageBoxW(window, message, L"Image Codec Help", MB_YESNO | MB_ICONINFORMATION) == IDYES) {
        ShellExecuteW(nullptr, L"open", storePage, nullptr, nullptr, SW_SHOW);
    }
    return true;
}

static bool HasOnlyLocalSvgUrls(const wchar_t* value) {
    while (const wchar_t* url = StrStrIW(value, L"url(")) {
        value = url + 4;
        value += wcsspn(value, L" \t\r\n");
        if (*value == L'\'' || *value == L'"') ++value;
        if (*value != L'#') return false;
    }
    return true;
}

static bool ValidateSvg(const FastByteBuffer& data) {
    ComPtr<IStream> stream = SHCreateMemStream(data.data(), static_cast<UINT>(data.size()));
    ComPtr<IXmlReader> reader;
    if (!stream || FAILED(CreateXmlReader(IID_PPV_ARGS(&reader), nullptr)) ||
        FAILED(reader->SetProperty(XmlReaderProperty_DtdProcessing, DtdProcessing_Prohibit)) ||
        FAILED(reader->SetInput(stream.Get()))) {
        return false;
    }

    // Check parsed names and values so XML encodings, references, and namespace
    // prefixes are handled without matching the URLs in xmlns declarations.
    bool hasRoot = false;
    XmlNodeType node;
    HRESULT hr;
    while ((hr = reader->Read(&node)) == S_OK) {
        if (node == XmlNodeType_ProcessingInstruction) return false;
        if (node != XmlNodeType_Element) continue;

        const wchar_t* name;
        if (FAILED(reader->GetLocalName(&name, nullptr))) return false;
        if (!hasRoot) {
            if (wcscmp(name, L"svg") != 0) return false;
            hasRoot = true;
        }
        if (_wcsicmp(name, L"script") == 0 || _wcsicmp(name, L"foreignObject") == 0) return false;
        const bool isImage = wcscmp(name, L"image") == 0;

        HRESULT attrHr = reader->MoveToFirstAttribute();
        for (; attrHr == S_OK; attrHr = reader->MoveToNextAttribute()) {
            const wchar_t* attr;
            const wchar_t* prefix;
            if (FAILED(reader->GetLocalName(&attr, nullptr)) ||
                FAILED(reader->GetPrefix(&prefix, nullptr))) return false;
            if (wcscmp(prefix, L"xmlns") == 0) continue;
            if (wcscmp(prefix, L"xml") == 0 && wcscmp(attr, L"base") == 0) return false;

            const bool isHref = _wcsicmp(attr, L"href") == 0;
            const bool isLink = isHref || _wcsicmp(attr, L"src") == 0;
            const bool canContainUrl = _wcsicmp(attr, L"style") == 0 || _wcsicmp(attr, L"fill") == 0 ||
                _wcsicmp(attr, L"stroke") == 0 || _wcsicmp(attr, L"clip-path") == 0;
            if (!isLink && !canContainUrl) continue;

            const wchar_t* value;
            if (FAILED(reader->GetValue(&value, nullptr))) return false;
            if (isLink) {
                value += wcsspn(value, L" \t\r\n");
                if (*value == L'\0' || *value == L'#') continue;
                // Direct2D supports embedded base64 raster images in image hrefs.
                if (isImage && isHref && _wcsnicmp(value, L"data:", 5) == 0) {
                    const wchar_t* comma = wcschr(value, L',');
                    constexpr size_t base64SuffixLength = 7; // ";base64"
                    if (comma && comma - value >= 5 + base64SuffixLength &&
                        _wcsnicmp(comma - base64SuffixLength, L";base64", base64SuffixLength) == 0) continue;
                }
                return false;
            }
            if (!HasOnlyLocalSvgUrls(value)) return false;
        }
        if (FAILED(attrHr) || FAILED(reader->MoveToElement())) return false;
    }
    return hr == S_FALSE && hasRoot;
}

static bool IsImageFile(const wchar_t* filePath) {
    return PathMatchSpecW(filePath,
        L"*.jpg;*.jpeg;*.png;*.bmp;*.gif;*.tiff;*.tif;*.ico;*.webp;*.heic;*.heif;*.avif;"
        CAMERA_RAW_FILE_PATTERNS L";"
        L"*.svg;*.qoi;*.hdr;"
        L"*.tga;*.psd;*.ppm;*.pgm;*.pbm;*.pnm;*.pic") == TRUE;
}

bool ViewerApp::IsSequenceValid(int seqId) {
    return m_ctx.loadSequenceId == seqId;
}

HRESULT ViewerApp::CreateDecoderFromStream_FullFileRead(
    IWICImagingFactory* pFactory,
    const wchar_t* filePath,
    IWICBitmapDecoder** ppDecoder,
    int seqId)
{
    if (!ppDecoder) return E_POINTER;
    *ppDecoder = nullptr;

    if (seqId != -1 && !IsSequenceValid(seqId)) return E_ABORT;
    return pFactory->CreateDecoderFromFilename(
        filePath,
        NULL,
        GENERIC_READ,
        WICDecodeMetadataCacheOnDemand,
        ppDecoder
    );
}

HRESULT ViewerApp::CreateDecoderFromFile(const wchar_t* filePath, IWICBitmapDecoder** ppDecoder) {
    return CreateDecoderFromStream_FullFileRead(m_ctx.wicFactory.Get(), filePath, ppDecoder, -1);
}


void ViewerApp::LoadImageFromFile(const std::wstring& filePath, bool startAtEnd) {
    CleanupPreloadingThreads();
    m_ctx.cancelPreloading = false;
    int mySeqId = ++m_ctx.loadSequenceId;
    ClearCrop();
    m_ctx.isCropMode = false;
    m_ctx.isLoading = true;
    m_ctx.isOsdCacheValid = false;
    m_ctx.loadStartTime = GetTickCount64();
    SetTimer(m_ctx.hWnd, LOADING_TIMER_ID, 700, nullptr);
    m_ctx.loadingFilePath = filePath;
    m_ctx.imageTitleDetails.clear();
    m_ctx.startAtEnd = startAtEnd;
    {
        std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);

        // Keep current image resources alive for flicker-free loading    
        m_ctx.stagedDownscaled = false;
        m_ctx.stagedDownscaleRatio = 1.0f;
        m_ctx.stagedFrames.clear();
        m_ctx.stagedDelays.clear();
        m_ctx.stagedWidth = 0;
        m_ctx.stagedHeight = 0;
        m_ctx.stagedBitsPerPixel = 0;
        m_ctx.stagedOrientation = 1;
        m_ctx.stagedSvgData.clear();
    }
    m_ctx.currentFilePathOverride.clear();
    // Check if directory changed
    wchar_t folder[MAX_PATH] = { 0 };
    wcscpy_s(folder, MAX_PATH, filePath.c_str());
    PathRemoveFileSpecW(folder);
    if (m_ctx.currentDirectory != folder) {
        m_ctx.imageFiles.clear();
        m_ctx.currentImageIndex = -1;
        m_ctx.currentDirectory = folder;
    }

    InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
    m_ctx.RunBackgroundTask([this, filePath, mySeqId]() {
        // Abort obsolete tasks on thread wake up
        if (!IsSequenceValid(mySeqId)) return;

        if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
            if (IsSequenceValid(mySeqId)) {
                PostMessage(m_ctx.hWnd, WM_APP_IMAGE_LOAD_FAILED, 0, (LPARAM)mySeqId);
            }
            return;
        }

        wil::unique_couninitialize_call cleanupCOM; // Automatically uninitializes COM on exit

        // Check before touching the disk
        if (!IsSequenceValid(mySeqId)) return;

        const wchar_t* ext = PathFindExtensionW(filePath.c_str());
        const bool isSvg = ext && _wcsicmp(ext, L".svg") == 0;
        const DWORD maxFileSize = isSvg ? MAX_SVG_FILE_SIZE : 1024 * 1024 * 1024;

        // Read entire file to avoid locking
        wil::unique_hfile hFile(CreateFileW(filePath.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL));
        if (!hFile) { PostMessage(m_ctx.hWnd, WM_APP_IMAGE_LOAD_FAILED, 0, (LPARAM)mySeqId); return; }

        LARGE_INTEGER size;
        if (!GetFileSizeEx(hFile.get(), &size) || size.HighPart != 0 || size.LowPart == 0 || size.LowPart > maxFileSize) {
            PostMessage(m_ctx.hWnd, WM_APP_IMAGE_LOAD_FAILED, 0, (LPARAM)mySeqId); return;
        }

        // Check before large memory allocation and blocking read
        if (!IsSequenceValid(mySeqId)) return;

        FastByteBuffer rawData;
        rawData.allocate(size.LowPart);

        DWORD bytesRead;
        if (!ReadFile(hFile.get(), rawData.data(), size.LowPart, &bytesRead, NULL) || bytesRead != size.LowPart) {
            PostMessage(m_ctx.hWnd, WM_APP_IMAGE_LOAD_FAILED, 0, (LPARAM)mySeqId);
            return;
        }
        hFile.reset();
        // instant unlock

        // Final check 
        if (!IsSequenceValid(mySeqId)) return;

        if (isSvg) {
            const bool validSvg = ValidateSvg(rawData);
            std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
            if (!IsSequenceValid(mySeqId)) return;
            if (!validSvg) {
                PostMessage(m_ctx.hWnd, WM_APP_IMAGE_LOAD_FAILED, 0, (LPARAM)mySeqId);
                return;
            }
            m_ctx.stagedSvgData = std::move(rawData);
            PostMessage(m_ctx.hWnd, WM_APP_IMAGE_READY, 1, (LPARAM)mySeqId);
            return;
        }

        ComPtr<IWICFormatConverter> preloadedConverter;
        GUID containerFormat = {};
        UINT exifOrientation = 1;
        {
            std::lock_guard<std::recursive_mutex> lock(m_ctx.preloadMutex);
            if (filePath == m_ctx.preloadedNextPath && m_ctx.preloadedNextConverter) {
                preloadedConverter = m_ctx.preloadedNextConverter;
                containerFormat = m_ctx.preloadedNextFormat;
                exifOrientation = m_ctx.preloadedNextOrientation;
            }
            else if (filePath == m_ctx.preloadedPrevPath && m_ctx.preloadedPrevConverter) {
                preloadedConverter = m_ctx.preloadedPrevConverter;
                containerFormat = m_ctx.preloadedPrevFormat;
                exifOrientation = m_ctx.preloadedPrevOrientation;
            }
        }

        if (preloadedConverter) {
            UINT width = 0, height = 0;
            if (SUCCEEDED(preloadedConverter->GetSize(&width, &height))) {
                const auto layout = GetPacked32BitLayout(width, height);
                std::vector<BYTE> pixels;
                try {
                    pixels.resize(layout.bytes);
                } catch (const std::bad_alloc&) {
                    // The regular loader handles large still images without this buffer.
                }
                if (!pixels.empty() && SUCCEEDED(preloadedConverter->CopyPixels(nullptr, layout.stride, layout.bytes, pixels.data()))) {
                    std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
                    if (!IsSequenceValid(mySeqId)) return;
                    m_ctx.stagedFrames.push_back(std::move(pixels));
                    m_ctx.stagedDelays.push_back(100);
                    m_ctx.stagedWidth = width;
                    m_ctx.stagedHeight = height;
                    m_ctx.originalContainerFormat = containerFormat;
                    m_ctx.stagedOrientation = exifOrientation;

                    PostMessage(m_ctx.hWnd, WM_APP_IMAGE_READY, 1, (LPARAM)mySeqId);
                    return;
                }
            }
        }

        // Fetch EXIF Orientation natively via IPropertyStore
        ComPtr<IPropertyStore> pStore;
        if (SUCCEEDED(SHGetPropertyStoreFromParsingName(filePath.c_str(), nullptr, GPS_DEFAULT, IID_PPV_ARGS(&pStore)))) {
            wil::unique_prop_variant propValue;
            if (SUCCEEDED(pStore->GetValue(PKEY_Photo_Orientation, &propValue))) {
                if (propValue.vt == VT_UI2) {
                    exifOrientation = propValue.uiVal;
                }
            }
        }

        ComPtr<IWICImagingFactory> localFactory;
        HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&localFactory));
        if (FAILED(hr)) {
            PostMessage(m_ctx.hWnd, WM_APP_IMAGE_LOAD_FAILED, 0, (LPARAM)mySeqId); return;
        }

        if (ext && _wcsicmp(ext, L".qoi") == 0) {
            qoi_desc desc;
            void* pixels = qoi_decode(rawData.data(), static_cast<int>(rawData.size()), &desc, 4);
            if (pixels) {
                const auto layout = GetPacked32BitLayout(desc.width, desc.height);
                ComPtr<IWICBitmap> qoiBmp;
                if (layout.bytes != 0 && SUCCEEDED(localFactory->CreateBitmapFromMemory(
                    desc.width, desc.height, GUID_WICPixelFormat32bppRGBA, layout.stride, layout.bytes,
                    static_cast<BYTE*>(pixels), &qoiBmp))) {
                    ComPtr<IWICBitmapSource> sourceToCache = qoiBmp;
                    bool downscaled = false;
                    float ratio = 1.0f;
                    UINT maxDim = 3840; // Hooking into scaling constant

                    // Route directly into existing CPU scaler 
                    if (desc.width > maxDim || desc.height > maxDim) {
                        downscaled = true;
                        ratio = std::min(static_cast<float>(maxDim) / desc.width, static_cast<float>(maxDim) / desc.height);
                        UINT newW = static_cast<UINT>(desc.width * ratio);
                        UINT newH = static_cast<UINT>(desc.height * ratio);

                        ComPtr<IWICBitmapScaler> scaler;
                        if (SUCCEEDED(localFactory->CreateBitmapScaler(&scaler))) {
                            if (SUCCEEDED(scaler->Initialize(sourceToCache.Get(), newW, newH, WICBitmapInterpolationModeFant))) {
                                sourceToCache = scaler;
                            }
                        }
                    }

                    if (ComPtr<IWICFormatConverter> finalConverter = ConvertToFormat(localFactory.Get(), sourceToCache.Get())) {
                        std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
                        m_ctx.stagedStaticConverter = finalConverter;
                        m_ctx.stagedRawFileData = std::move(rawData);
                        m_ctx.stagedWidth = desc.width;
                        m_ctx.stagedHeight = desc.height;
                        m_ctx.stagedBitsPerPixel = desc.channels * 8;
                        m_ctx.originalContainerFormat = GUID_NULL;
                        m_ctx.stagedOrientation = 1;
                        m_ctx.stagedDownscaled = downscaled;
                        m_ctx.stagedDownscaleRatio = ratio;

                        free(pixels); // Clean up QOI memory
                        PostMessage(m_ctx.hWnd, WM_APP_IMAGE_READY, 1, (LPARAM)mySeqId);
                        return;
                    }
                }
                free(pixels);
            }
            PostMessage(m_ctx.hWnd, WM_APP_IMAGE_LOAD_FAILED, 0, (LPARAM)mySeqId);
            return;
        }

        if (ext && _wcsicmp(ext, L".hdr") == 0) {
            int hdrW = 0;
            int hdrH = 0;
            int hdrComp = 0;

            if (!stbi_info_from_memory(
                rawData.data(),
                static_cast<int>(rawData.size()),
                &hdrW,
                &hdrH,
                &hdrComp))
            {
                PostMessage(m_ctx.hWnd, WM_APP_IMAGE_LOAD_FAILED, 0, (LPARAM)mySeqId);
                return;
            }

            if (hdrW <= 0 || hdrH <= 0) {
                PostMessage(m_ctx.hWnd, WM_APP_IMAGE_LOAD_FAILED, 0, (LPARAM)mySeqId);
                return;
            }

            // HDR via stb_image requires a full float decode in memory.
            // Keep this cap isolated to HDR so it does not disturb the existing WIC massive-image path.
            constexpr uint64_t HDR_MAX_PIXELS = 40ull * 1000ull * 1000ull;
            uint64_t hdrPixelsCount = static_cast<uint64_t>(hdrW) * static_cast<uint64_t>(hdrH);

            if (hdrPixelsCount > HDR_MAX_PIXELS) {
                MessageBoxW(
                    m_ctx.hWnd,
                    L"This HDR image is too large for the stb_image HDR loader safety limit.",
                    L"HDR Image Too Large",
                    MB_ICONWARNING
                );
                PostMessage(m_ctx.hWnd, WM_APP_IMAGE_LOAD_FAILED, 0, (LPARAM)mySeqId);
                return;
            }

            float* hdrPixels = stbi_loadf_from_memory(
                rawData.data(),
                static_cast<int>(rawData.size()),
                &hdrW,
                &hdrH,
                &hdrComp,
                3
            );

            if (!hdrPixels) {
                PostMessage(m_ctx.hWnd, WM_APP_IMAGE_LOAD_FAILED, 0, (LPARAM)mySeqId);
                return;
            }

            ComPtr<IWICBitmap> hdrBmp;
            HRESULT hdrHr = localFactory->CreateBitmap(
                static_cast<UINT>(hdrW),
                static_cast<UINT>(hdrH),
                GUID_WICPixelFormat32bppPBGRA,
                WICBitmapCacheOnLoad,
                &hdrBmp
            );

            if (FAILED(hdrHr)) {
                stbi_image_free(hdrPixels);
                PostMessage(m_ctx.hWnd, WM_APP_IMAGE_LOAD_FAILED, 0, (LPARAM)mySeqId);
                return;
            }

            WICRect hdrRc = { 0, 0, hdrW, hdrH };
            ComPtr<IWICBitmapLock> hdrLock;

            hdrHr = hdrBmp->Lock(&hdrRc, WICBitmapLockWrite, &hdrLock);
            if (FAILED(hdrHr)) {
                stbi_image_free(hdrPixels);
                PostMessage(m_ctx.hWnd, WM_APP_IMAGE_LOAD_FAILED, 0, (LPARAM)mySeqId);
                return;
            }

            UINT cbStride = 0;
            UINT cbBufferSize = 0;
            BYTE* pbBuffer = nullptr;

            hdrLock->GetStride(&cbStride);
            hdrLock->GetDataPointer(&cbBufferSize, &pbBuffer);

            if (!pbBuffer) {
                stbi_image_free(hdrPixels);
                PostMessage(m_ctx.hWnd, WM_APP_IMAGE_LOAD_FAILED, 0, (LPARAM)mySeqId);
                return;
            }

            auto FloatHdrToByte = [](float v) -> BYTE {
                if (!std::isfinite(v) || v <= 0.0f) {
                    return 0;
                }

            // Simple Reinhard tone map, then display gamma.
            float mapped = v / (1.0f + v);
            float gammaCorrected = powf(mapped, 1.0f / 2.2f);

            int out = static_cast<int>(gammaCorrected * 255.0f + 0.5f);
            if (out < 0) return 0;
            if (out > 255) return 255;
            return static_cast<BYTE>(out);
            };

            for (int y = 0; y < hdrH; ++y) {
                const float* srcRow = hdrPixels + (static_cast<size_t>(y) * static_cast<size_t>(hdrW) * 3u);
                BYTE* dstRow = pbBuffer + (static_cast<size_t>(y) * cbStride);

                for (int x = 0; x < hdrW; ++x) {
                    const float r = srcRow[x * 3 + 0];
                    const float g = srcRow[x * 3 + 1];
                    const float b = srcRow[x * 3 + 2];

                    BYTE* dst = dstRow + (static_cast<size_t>(x) * 4u);

                    // Alpha is opaque, so premultiplied RGB == normal RGB.
                    dst[0] = FloatHdrToByte(b);
                    dst[1] = FloatHdrToByte(g);
                    dst[2] = FloatHdrToByte(r);
                    dst[3] = 255;
                }
            }

            stbi_image_free(hdrPixels);

            ComPtr<IWICBitmapSource> sourceToCache = hdrBmp;
            bool downscaled = false;
            float ratio = 1.0f;
            UINT maxDim = 3840; 

            if (static_cast<UINT>(hdrW) > maxDim || static_cast<UINT>(hdrH) > maxDim) {
                downscaled = true;
                ratio = std::min(
                    static_cast<float>(maxDim) / static_cast<float>(hdrW),
                    static_cast<float>(maxDim) / static_cast<float>(hdrH)
                );

                UINT newW = static_cast<UINT>(hdrW * ratio);
                UINT newH = static_cast<UINT>(hdrH * ratio);

                ComPtr<IWICBitmapScaler> scaler;
                if (SUCCEEDED(localFactory->CreateBitmapScaler(&scaler))) {
                    if (SUCCEEDED(scaler->Initialize(sourceToCache.Get(), newW, newH, WICBitmapInterpolationModeFant))) {
                        sourceToCache = scaler;
                    }
                }
            }

            if (ComPtr<IWICFormatConverter> finalConverter = ConvertToFormat(localFactory.Get(), sourceToCache.Get())) {
                std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);

                m_ctx.stagedStaticConverter = finalConverter;

                // Don't add stb to high-res path
                m_ctx.stagedRawFileData.clear();
                m_ctx.stagedWicStream = nullptr;

                m_ctx.stagedWidth = static_cast<UINT>(hdrW);
                m_ctx.stagedHeight = static_cast<UINT>(hdrH);
                m_ctx.stagedBitsPerPixel = 32; // Radiance RGBE stores four bytes per pixel.
                m_ctx.originalContainerFormat = GUID_NULL;
                m_ctx.stagedOrientation = 1;
                m_ctx.stagedDownscaled = downscaled;
                m_ctx.stagedDownscaleRatio = ratio;

                PostMessage(m_ctx.hWnd, WM_APP_IMAGE_READY, 1, (LPARAM)mySeqId);
                return;
            }

            PostMessage(m_ctx.hWnd, WM_APP_IMAGE_LOAD_FAILED, 0, (LPARAM)mySeqId);
            return;
        }

        // STB fallback for non-WIC formats or corrupted metadata
        auto RunStbFallback = [&]() {
            int w = 0, h = 0, comp = 0;

            if (!stbi_info_from_memory(rawData.data(), static_cast<int>(rawData.size()), &w, &h, &comp) ||
                w <= 0 || h <= 0 || GetPacked32BitLayout(static_cast<UINT>(w), static_cast<UINT>(h)).bytes == 0) {
                PostMessage(m_ctx.hWnd, WM_APP_IMAGE_LOAD_FAILED, 0, (LPARAM)mySeqId);
                return;
            }

            unsigned char* pixels = stbi_load_from_memory(rawData.data(), static_cast<int>(rawData.size()), &w, &h, &comp, 4);
            if (!pixels) {
                PostMessage(m_ctx.hWnd, WM_APP_IMAGE_LOAD_FAILED, 0, (LPARAM)mySeqId);
                return;
            }

            const auto layout = GetPacked32BitLayout(static_cast<UINT>(w), static_cast<UINT>(h));
            ComPtr<IWICBitmap> bmp;
            if (layout.bytes != 0 && SUCCEEDED(localFactory->CreateBitmapFromMemory(
                static_cast<UINT>(w), static_cast<UINT>(h), GUID_WICPixelFormat32bppRGBA,
                layout.stride, layout.bytes, pixels, &bmp))) {
                ComPtr<IWICBitmapSource> sourceToCache = bmp;
                bool downscaled = false;
                float ratio = 1.0f;
                UINT maxDim = 3840;

                if ((UINT)w > maxDim || (UINT)h > maxDim) {
                    downscaled = true;
                    ratio = std::min((float)maxDim / w, (float)maxDim / h);
                    UINT newW = (UINT)(w * ratio);
                    UINT newH = (UINT)(h * ratio);

                    ComPtr<IWICBitmapScaler> scaler;
                    if (SUCCEEDED(localFactory->CreateBitmapScaler(&scaler)) &&
                        SUCCEEDED(scaler->Initialize(sourceToCache.Get(), newW, newH, WICBitmapInterpolationModeFant))) {
                        sourceToCache = scaler;
                    }
                }

                if (ComPtr<IWICFormatConverter> finalConverter = ConvertToFormat(localFactory.Get(), sourceToCache.Get())) {
                    std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
                    m_ctx.stagedStaticConverter = finalConverter;
                    m_ctx.stagedRawFileData = std::move(rawData);
                    m_ctx.stagedWidth = (UINT)w;
                    m_ctx.stagedHeight = (UINT)h;
                    m_ctx.stagedBitsPerPixel = comp * 8;
                    m_ctx.originalContainerFormat = GUID_NULL;
                    m_ctx.stagedOrientation = 1;
                    m_ctx.stagedDownscaled = downscaled;
                    m_ctx.stagedDownscaleRatio = ratio;

                    stbi_image_free(pixels);
                    PostMessage(m_ctx.hWnd, WM_APP_IMAGE_READY, 1, (LPARAM)mySeqId);
                    return;
                }
            }

            stbi_image_free(pixels);
            PostMessage(m_ctx.hWnd, WM_APP_IMAGE_LOAD_FAILED, 0, (LPARAM)mySeqId);
            };

        if (ext && (_wcsicmp(ext, L".tga") == 0 || _wcsicmp(ext, L".psd") == 0 || _wcsicmp(ext, L".ppm") == 0 ||
            _wcsicmp(ext, L".pgm") == 0 || _wcsicmp(ext, L".pbm") == 0 || _wcsicmp(ext, L".pnm") == 0 ||
            _wcsicmp(ext, L".pic") == 0)) {
            RunStbFallback();
            return;
        }

        ComPtr<IWICStream> stream;
        localFactory->CreateStream(&stream);
        stream->InitializeFromMemory(rawData.data(), static_cast<DWORD>(rawData.size()));

        ComPtr<IWICBitmapDecoder> decoder;
        hr = localFactory->CreateDecoderFromStream(stream.Get(), NULL, WICDecodeMetadataCacheOnDemand, &decoder);

        if (!IsSequenceValid(mySeqId)) {
            return;
        }

        if (FAILED(hr)) {
            if (ShowHeifCodecHelp(m_ctx.hWnd, ext)) {
                PostMessage(m_ctx.hWnd, WM_APP_IMAGE_LOAD_FAILED, 0, (LPARAM)mySeqId);
                return;
            }

            // Try STB fallback if WIC fails 
            RunStbFallback();
            return;
        }

        decoder->GetContainerFormat(&containerFormat);

        UINT frameCount = 0;
        decoder->GetFrameCount(&frameCount);
        if (frameCount == 0) frameCount = 1;

        // Fast static image loading
        if (containerFormat != GUID_ContainerFormatGif) {
            ComPtr<IWICBitmapFrameDecode> frame;
            if (SUCCEEDED(decoder->GetFrame(0, &frame))) {
                UINT frameWidth = 0, frameHeight = 0;
                frame->GetSize(&frameWidth, &frameHeight);

                UINT maxDim = 3840; // 4K max base 
                ComPtr<IWICBitmapSource> sourceToCache = frame;
                bool downscaled = false;
                float ratio = 1.0f;
                bool loadedPreview = false;

                // Extract the embedded preview for raw/tiff (except jpeg/png) 
                if (containerFormat != GUID_ContainerFormatJpeg && containerFormat != GUID_ContainerFormatPng) {
                    ComPtr<IWICBitmapSource> preview;
                    if (SUCCEEDED(decoder->GetPreview(&preview))) {
                        UINT previewW = 0, previewH = 0;
                        if (SUCCEEDED(preview->GetSize(&previewW, &previewH)) && previewW > 0 && previewH > 0) {
                            sourceToCache = preview;
                            loadedPreview = true;

                            if (previewW < frameWidth || previewH < frameHeight) {
                                downscaled = true;
                                // Deep zoom when past preview's resolution
                                ratio = std::min(static_cast<float>(previewW) / frameWidth, static_cast<float>(previewH) / frameHeight);
                            }

                            // Prevent memory spikes for massive previews
                            if (previewW > maxDim || previewH > maxDim) {
                                float prevRatio = std::min(static_cast<float>(maxDim) / previewW, static_cast<float>(maxDim) / previewH);
                                UINT newW = static_cast<UINT>(previewW * prevRatio);
                                UINT newH = static_cast<UINT>(previewH * prevRatio);

                                ComPtr<IWICBitmapScaler> scaler;
                                if (SUCCEEDED(localFactory->CreateBitmapScaler(&scaler))) {
                                    if (SUCCEEDED(scaler->Initialize(preview.Get(), newW, newH, WICBitmapInterpolationModeFant))) {
                                        sourceToCache = scaler;
                                        downscaled = true;
                                        ratio = std::min(static_cast<float>(newW) / frameWidth, static_cast<float>(newH) / frameHeight);
                                    }
                                }
                            }
                        }
                    }
                }

                // Standard load if no preview 
                if (!loadedPreview && (frameWidth > maxDim || frameHeight > maxDim)) {
                    downscaled = true;
                    ratio = std::min(static_cast<float>(maxDim) / frameWidth, static_cast<float>(maxDim) / frameHeight);
                    UINT newW = static_cast<UINT>(frameWidth * ratio);
                    UINT newH = static_cast<UINT>(frameHeight * ratio);
                    bool nativeScaled = false;
                    ComPtr<IWICBitmapSourceTransform> sourceTransform;

                    // Native codec rapid downscaling 
                    if (SUCCEEDED(frame.As(&sourceTransform))) {
                        UINT actualWidth = newW, actualHeight = newH;
                        if (SUCCEEDED(sourceTransform->GetClosestSize(&actualWidth, &actualHeight))) {
                            // Only proceed if codec smaller than original
                            if (actualWidth < frameWidth && actualHeight < frameHeight) {
                                WICPixelFormatGUID closestFormat = GUID_WICPixelFormat32bppPBGRA;
                                if (SUCCEEDED(sourceTransform->GetClosestPixelFormat(&closestFormat))) {
                                    ComPtr<IWICBitmap> fastBitmap;
                                    if (SUCCEEDED(localFactory->CreateBitmap(actualWidth, actualHeight, closestFormat, WICBitmapCacheOnLoad, &fastBitmap))) {
                                        WICRect rc = { 0, 0, (INT)actualWidth, (INT)actualHeight };
                                        ComPtr<IWICBitmapLock> lock;
                                        if (SUCCEEDED(fastBitmap->Lock(&rc, WICBitmapLockWrite, &lock))) {
                                            UINT cbStride = 0, cbBufferSize = 0;
                                            BYTE* pbBuffer = nullptr;
                                            lock->GetStride(&cbStride);
                                            lock->GetDataPointer(&cbBufferSize, &pbBuffer);

                                            if (SUCCEEDED(sourceTransform->CopyPixels(nullptr, actualWidth, actualHeight, &closestFormat, WICBitmapTransformRotate0, cbStride, cbBufferSize, pbBuffer))) {
                                                sourceToCache = fastBitmap;
                                                nativeScaled = true;
                                                ratio = std::min(static_cast<float>(actualWidth) / frameWidth, static_cast<float>(actualHeight) / frameHeight);
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Fallback to CPU scaler 
                    if (!nativeScaled) {
                        ComPtr<IWICBitmapScaler> scaler;
                        if (SUCCEEDED(localFactory->CreateBitmapScaler(&scaler))) {
                            // Scale directly from raw frame before conversion
                            if (SUCCEEDED(scaler->Initialize(frame.Get(), newW, newH, WICBitmapInterpolationModeFant))) {
                                sourceToCache = scaler;
                            }
                        }
                    }
                }

                if (ComPtr<IWICFormatConverter> finalConverter = ConvertToFormat(localFactory.Get(), sourceToCache.Get())) {
                    // D2D decodes straight to gpu vram
                    ComPtr<IWICFormatConverter> d2dConverter = finalConverter;
                    const UINT bitsPerPixel = GetBitsPerPixel(frame.Get(), localFactory.Get());
                    std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
                    m_ctx.stagedStaticConverter = d2dConverter;
                    m_ctx.stagedRawFileData = std::move(rawData); // Transfer memory ownership to context
                    m_ctx.stagedWicStream = stream;
                    m_ctx.stagedWidth = frameWidth;
                    m_ctx.stagedHeight = frameHeight;
                    m_ctx.stagedBitsPerPixel = bitsPerPixel;
                    m_ctx.originalContainerFormat = containerFormat;
                    m_ctx.stagedOrientation = exifOrientation;
                    m_ctx.stagedDownscaled = downscaled;
                    m_ctx.stagedDownscaleRatio = ratio;

                    PostMessage(m_ctx.hWnd, WM_APP_IMAGE_READY, 1, (LPARAM)mySeqId);
                    return;
                }
            }
        }

        std::vector<UINT> allFramesDelays;
        std::vector<AppContext::AnimationFrameMetadata> allFramesMetadata;
        UINT canvasWidth = 0, canvasHeight = 0;
        UINT bitsPerPixel = 0;

        ComPtr<IWICMetadataQueryReader> decoderMetadata;
        if (SUCCEEDED(decoder->GetMetadataQueryReader(&decoderMetadata))) {
            wil::unique_prop_variant propValue;
            if (SUCCEEDED(decoderMetadata->GetMetadataByName(L"/logscrdesc/Width", &propValue)) && propValue.vt == VT_UI2) canvasWidth = propValue.uiVal;
            propValue.reset();
            if (SUCCEEDED(decoderMetadata->GetMetadataByName(L"/logscrdesc/Height", &propValue)) && propValue.vt == VT_UI2) canvasHeight = propValue.uiVal;
        }

        for (UINT i = 0; i < frameCount; ++i) {
            ComPtr<IWICBitmapFrameDecode> frame;
            UINT frameWidth = 0, frameHeight = 0;
            const HRESULT frameResult = decoder->GetFrame(i, &frame);
            if (FAILED(frameResult) || FAILED(frame->GetSize(&frameWidth, &frameHeight)) ||
                GetPacked32BitLayout(frameWidth, frameHeight).bytes == 0) {
                if (FAILED(frameResult) && IsSequenceValid(mySeqId)) ShowHeifCodecHelp(m_ctx.hWnd, ext);
                PostMessage(m_ctx.hWnd, WM_APP_IMAGE_LOAD_FAILED, 0, (LPARAM)mySeqId);
                return;
            }
            if (canvasWidth == 0 || canvasHeight == 0) {
                canvasWidth = frameWidth; canvasHeight = frameHeight;
            }
            if (i == 0) bitsPerPixel = GetBitsPerPixel(frame.Get(), localFactory.Get());

            AppContext::AnimationFrameMetadata meta;
            meta.width = frameWidth; meta.height = frameHeight;

            ComPtr<IWICMetadataQueryReader> metadataReader;
            if (SUCCEEDED(frame->GetMetadataQueryReader(&metadataReader))) {
                wil::unique_prop_variant propValue;
                if (SUCCEEDED(metadataReader->GetMetadataByName(L"/grctlext/Delay", &propValue)) && propValue.vt == VT_UI2) meta.delay = propValue.uiVal * 10;
                propValue.reset();
                if (SUCCEEDED(metadataReader->GetMetadataByName(L"/grctlext/Disposal", &propValue)) && propValue.vt == VT_UI1) meta.disposal = propValue.bVal;
                propValue.reset();
                if (SUCCEEDED(metadataReader->GetMetadataByName(L"/imgdesc/Left", &propValue)) && propValue.vt == VT_UI2) meta.left = propValue.uiVal;
                propValue.reset();
                if (SUCCEEDED(metadataReader->GetMetadataByName(L"/imgdesc/Top", &propValue)) && propValue.vt == VT_UI2) meta.top = propValue.uiVal;
            }
            if (meta.delay <= 10) meta.delay = 100;
            allFramesDelays.push_back(meta.delay);
            allFramesMetadata.push_back(meta);

            if (!IsSequenceValid(mySeqId)) return;
        }

        if (allFramesMetadata.empty()) {
            PostMessage(m_ctx.hWnd, WM_APP_IMAGE_LOAD_FAILED, 0, (LPARAM)mySeqId);
            return;
        }

        {
            std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
            m_ctx.stagedDelays = std::move(allFramesDelays);
            m_ctx.stagedFrameMetadata = std::move(allFramesMetadata);
            m_ctx.stagedRawFileData = std::move(rawData); // Transfer file memory to context

            m_ctx.stagedWidth = canvasWidth;
            m_ctx.stagedHeight = canvasHeight;
            m_ctx.stagedBitsPerPixel = bitsPerPixel;
            m_ctx.originalContainerFormat = containerFormat;
            m_ctx.stagedOrientation = exifOrientation;
        }

        PostMessage(m_ctx.hWnd, WM_APP_IMAGE_READY, 1, (LPARAM)mySeqId);
        });
}

// directory scanner 
std::vector<std::wstring> ViewerApp::ScanDirectory(const std::wstring& directoryPath, int seqId) {
    namespace fs = std::filesystem;
    struct FileInfo {
        std::wstring path;
        fs::file_time_type writeTime{};
        uintmax_t fileSize = 0;
    };

    std::vector<FileInfo> foundFiles;
    foundFiles.reserve(100);

    std::error_code ec;

    for (const auto& entry : fs::directory_iterator(directoryPath, fs::directory_options::skip_permission_denied, ec)) {
        if (!IsSequenceValid(seqId)) {
            return {};
        }
        if (m_ctx.cancelPreloading) {
            return {};
        }

        // Skip directories/special files
        if (entry.is_regular_file(ec)) {
            std::wstring fullPath = entry.path().wstring();

            if (IsImageFile(fullPath.c_str())) {
                FileInfo info;
                info.path = std::move(fullPath);
                info.writeTime = entry.last_write_time(ec);
                info.fileSize = entry.file_size(ec);
                foundFiles.push_back(info);
            }
        }
    }

    if (!IsSequenceValid(seqId)) return {};

    std::ranges::sort(foundFiles, [&](const FileInfo& a, const FileInfo& b) {
        std::strong_ordering cmp = std::strong_ordering::equal;

        switch (m_ctx.currentSortCriteria) {
        case SortCriteria::ByDateModified:
            cmp = a.writeTime <=> b.writeTime;
            break;
        case SortCriteria::ByFileSize:
            cmp = a.fileSize <=> b.fileSize;
            break;
        case SortCriteria::ByName:
        default:
            // StrCmpLogicalW returns an int
            cmp = StrCmpLogicalW(a.path.c_str(), b.path.c_str()) <=> 0;
            break;
        }

        return m_ctx.isSortAscending ? (cmp < 0) : (cmp > 0);
        });

    std::vector<std::wstring> result;
    result.reserve(foundFiles.size());
    for (auto& info : foundFiles) {
        result.push_back(std::move(info.path));
    }
    return result;
}

void ViewerApp::OnImageReady(bool success, int seqId) {
    if (m_ctx.loadSequenceId != seqId) return;
    if (success) {
        std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
        if (!m_ctx.stagedStaticConverter && m_ctx.stagedFrames.empty() && m_ctx.stagedSvgData.empty() && m_ctx.stagedFrameMetadata.empty()) {
            m_ctx.isLoading = false;
            return;
        }

        // Clear the old image state before displaying new
        StopAnimationTimer();
        m_ctx.d2dBitmap = nullptr;
        m_ctx.highResImageSource = nullptr;
        m_ctx.animationD2DBitmaps.clear();
        m_ctx.animationFrameDelays.clear();
        m_ctx.wicConverter = nullptr;
        m_ctx.wicConverterOriginal = nullptr;
        m_ctx.svgDocument = nullptr;
        m_ctx.svgData.clear();
        m_ctx.isSvg = false;
        m_ctx.isAnimated = false;
        m_ctx.isAnimationPaused = false;
        m_ctx.rotationAngle = 0;
        m_ctx.isFlippedHorizontal = false;
        m_ctx.isDownscaled = m_ctx.stagedDownscaled;
        m_ctx.downscaleRatio = m_ctx.stagedDownscaleRatio;
        m_ctx.wicStream = nullptr;

        if (m_ctx.stagedStaticConverter) {
            m_ctx.wicConverter = m_ctx.stagedStaticConverter;
            m_ctx.wicConverterOriginal = m_ctx.stagedStaticConverter;
            m_ctx.rawFileData = std::move(m_ctx.stagedRawFileData);
            m_ctx.wicStream = m_ctx.stagedWicStream;
            m_ctx.originalWidth = m_ctx.stagedWidth;
            m_ctx.originalHeight = m_ctx.stagedHeight;
            m_ctx.stagedStaticConverter = nullptr;
            m_ctx.stagedWicStream = nullptr;
            m_ctx.isAnimated = false;
        }
        else if (!m_ctx.stagedSvgData.empty()) {
            m_ctx.svgData = std::move(m_ctx.stagedSvgData);
            m_ctx.isSvg = true;
            m_ctx.isAnimated = false;
            m_ctx.currentOrientation = 1;
            m_ctx.originalContainerFormat = GUID_NULL;
            CreateDeviceResources();
        }
        else if (!m_ctx.stagedFrameMetadata.empty()) {
            const auto canvas = GetPacked32BitLayout(m_ctx.stagedWidth, m_ctx.stagedHeight);
            if (canvas.bytes == 0) {
                FinalizeImageLoad(false, -1);
                return;
            }
            try {
                m_ctx.animationCanvas.assign(canvas.bytes, 0);
                m_ctx.animationCanvasPrev.assign(canvas.bytes, 0);
            } catch (const std::bad_alloc&) {
                std::vector<BYTE>().swap(m_ctx.animationCanvas);
                std::vector<BYTE>().swap(m_ctx.animationCanvasPrev);
                FinalizeImageLoad(false, -1);
                return;
            }

            bool animated = m_ctx.stagedFrameMetadata.size() > 1;
            if (m_ctx.originalContainerFormat == GUID_ContainerFormatTiff ||
                m_ctx.originalContainerFormat == GUID_ContainerFormatIco) {
                animated = false;
            }

            m_ctx.isAnimated = animated;
            m_ctx.animationFrameMetadata = std::move(m_ctx.stagedFrameMetadata);
            m_ctx.animationFrameDelays = std::move(m_ctx.stagedDelays);
            m_ctx.rawFileData = std::move(m_ctx.stagedRawFileData);
            m_ctx.originalWidth = m_ctx.stagedWidth;
            m_ctx.originalHeight = m_ctx.stagedHeight;

            ComPtr<IWICStream> stream;
            if (SUCCEEDED(m_ctx.wicFactory->CreateStream(&stream)) &&
                SUCCEEDED(stream->InitializeFromMemory(m_ctx.rawFileData.data(), static_cast<DWORD>(m_ctx.rawFileData.size())))) {
                m_ctx.wicFactory->CreateDecoderFromStream(stream.Get(), NULL, WICDecodeMetadataCacheOnDemand, &m_ctx.animationDecoder);
                // Keep  stream alive in the context
                m_ctx.wicStream = stream;
            }

            m_ctx.lastCompositedFrame = -1;
            m_ctx.currentAnimatedConverter = nullptr;

            m_ctx.currentAnimationFrame = 0;
            if (m_ctx.startAtEnd && !animated) {
                m_ctx.currentAnimationFrame = static_cast<UINT>(m_ctx.animationFrameMetadata.size() - 1);
            }

            if (m_ctx.animationDecoder) {
                m_ctx.currentAnimatedConverter = GetCompositedAnimationFrame(m_ctx.currentAnimationFrame);
                m_ctx.wicConverter = m_ctx.currentAnimatedConverter;
                m_ctx.wicConverterOriginal = m_ctx.currentAnimatedConverter;
            }
        }
        m_ctx.stagedFrames.clear();
        m_ctx.stagedDelays.clear();
        m_ctx.stagedSvgData.clear();

        if (!m_ctx.isSvg) {
            m_ctx.currentOrientation = m_ctx.stagedOrientation;
            // Apply EXIF auto-rotation 
            switch (m_ctx.currentOrientation) {
            case 2: m_ctx.isFlippedHorizontal = true; break;
            case 3: m_ctx.rotationAngle = 180; break;
            case 4: m_ctx.rotationAngle = 180; m_ctx.isFlippedHorizontal = true; break;
            case 5: m_ctx.rotationAngle = 270; m_ctx.isFlippedHorizontal = true; break;
            case 6: m_ctx.rotationAngle = 90; break;
            case 7: m_ctx.rotationAngle = 90; m_ctx.isFlippedHorizontal = true; break;
            case 8: m_ctx.rotationAngle = 270; break;
            }
        }

        if (m_ctx.startupSizeSequence == seqId) {
            m_ctx.startupSizeSequence = 0;
            if (!m_ctx.isFullScreen) SizeStartupWindowToImage();
        }
        m_ctx.isLoading = false;

        if (m_ctx.enableFadeAnimation) {
            m_ctx.isFading = true;
            m_ctx.fadeStartTime = GetTickCount64();
        }
        else {
            m_ctx.isFading = false;
        }

        if (m_ctx.preserveView) {
            m_ctx.preserveView = false;
        }
        else {
            ApplyZoomForNewImage(m_ctx.startAtEnd);
        }
        m_ctx.startAtEnd = false;

        LONGLONG fileSize = 0;
        WIN32_FILE_ATTRIBUTE_DATA fad = {};
        if (GetFileAttributesExW(m_ctx.loadingFilePath.c_str(), GetFileExInfoStandard, &fad)) {
            m_ctx.lastWriteTime = fad.ftLastWriteTime;
            ULARGE_INTEGER size{};
            size.HighPart = fad.nFileSizeHigh;
            size.LowPart = fad.nFileSizeLow;
            fileSize = static_cast<LONGLONG>(size.QuadPart);
        }
        SetImageTitleDetails(m_ctx.stagedBitsPerPixel, fileSize);

        // Start background folder scan ONLY AFTER image is ready to display
        bool needsScan = false;
        {
           std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
            needsScan = m_ctx.imageFiles.empty();
        }

        if (needsScan) {
            std::wstring currentFilePath = m_ctx.loadingFilePath;
            int currentSeqId = seqId;
            m_ctx.RunBackgroundTask([this, currentFilePath, currentSeqId]() {
                // Abort if user navigated away while queued 
                if (!IsSequenceValid(currentSeqId)) return;

                wchar_t folder[MAX_PATH] = { 0 };
                wcscpy_s(folder, MAX_PATH, currentFilePath.c_str());
                PathRemoveFileSpecW(folder);

                std::vector<std::wstring> newFiles = ScanDirectory(folder, currentSeqId);

                if (!IsSequenceValid(currentSeqId)) return;

                int foundIndex = -1;
                auto it = std::ranges::find_if(newFiles,
                    [&](const std::wstring& s) { return _wcsicmp(s.c_str(), currentFilePath.c_str()) == 0; }
                );
                foundIndex = (it != newFiles.end()) ? static_cast<int>(std::distance(newFiles.begin(), it)) : -1;

                {
                    std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
                    m_ctx.stagedImageFiles = std::move(newFiles);
                    m_ctx.stagedFoundIndex = foundIndex;
                }

                PostMessage(m_ctx.hWnd, WM_APP_DIR_READY, 0, (LPARAM)currentSeqId);
                });
        }
        else {
            // Directory is already cached, update currentImageIndex to dragged file
            {
                std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
                auto it = std::ranges::find_if(m_ctx.imageFiles,
                    [&](const std::wstring& s) { return _wcsicmp(s.c_str(), m_ctx.loadingFilePath.c_str()) == 0; }
                );
                if (it != m_ctx.imageFiles.end()) {
                    m_ctx.currentImageIndex = static_cast<int>(std::distance(m_ctx.imageFiles.begin(), it));
                }
                else {
                    m_ctx.imageFiles.push_back(m_ctx.loadingFilePath);
                    m_ctx.currentImageIndex = static_cast<int>(m_ctx.imageFiles.size() - 1);
                }
            }
            StartPreloading();
        }
        if (m_ctx.isAnimated) StartAnimationTimer();
    }
    else {
        m_ctx.isLoading = false;
        StopAnimationTimer();
        std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
        m_ctx.wicConverter = nullptr;
        m_ctx.wicConverterOriginal = nullptr;
        m_ctx.isDownscaled = false;
        SetWindowTextW(m_ctx.hWnd, L"Load Failed - Minimal Image Viewer v2.0.7");
    }

    InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
}

void ViewerApp::OnDirReady(int seqId) {
    if (m_ctx.loadSequenceId != seqId) return;
    {
       std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
        m_ctx.imageFiles = std::move(m_ctx.stagedImageFiles);
        m_ctx.currentImageIndex = m_ctx.stagedFoundIndex;
    }
    if (m_ctx.showImageCounter && m_ctx.currentImageIndex >= 0) InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
    StartPreloading();
}

// Fallback  handler
void ViewerApp::FinalizeImageLoad(bool success, int foundIndex) {
    m_ctx.isLoading = false;
    StopAnimationTimer();
    {
        std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
        m_ctx.d2dBitmap = nullptr;
        m_ctx.wicConverter = nullptr;
        m_ctx.wicConverterOriginal = nullptr;
        m_ctx.isDownscaled = false;
        m_ctx.stagedFrameMetadata.clear();
    }

    if (success) {
        m_ctx.currentImageIndex = foundIndex;
        UpdateWindowTitle();
        CenterImage(true);
    }
    else {
        m_ctx.currentImageIndex = -1;
        m_ctx.imageTitleDetails.clear();
        SetWindowTextW(m_ctx.hWnd, L"Minimal Image Viewer v2.0.7");
        CenterImage(true);
    }
}

void ViewerApp::CleanupLoadingThread() {
    m_ctx.cancelPreloading = true;
    CleanupPreloadingThreads();
    StopAnimationTimer();
}

void ViewerApp::CleanupPreloadingThreads() {
    m_ctx.cancelPreloading = true;
   std::lock_guard<std::recursive_mutex> lock(m_ctx.preloadMutex);
    m_ctx.preloadedNextConverter = nullptr;
    m_ctx.preloadedPrevConverter = nullptr;
    m_ctx.preloadedNextPath.clear();
    m_ctx.preloadedPrevPath.clear();
}

void ViewerApp::StartPreloading() {
    CleanupPreloadingThreads();
    m_ctx.cancelPreloading = false;
}

ComPtr<IWICBitmapSource> ViewerApp::GetCompositedAnimationFrame(UINT targetIndex) {
    if (!m_ctx.animationDecoder || targetIndex >= m_ctx.animationFrameMetadata.size()) return nullptr;

    const UINT canvasWidth = m_ctx.originalWidth;
    const UINT canvasHeight = m_ctx.originalHeight;
    const auto canvas = GetPacked32BitLayout(canvasWidth, canvasHeight);
    if (canvas.bytes == 0 || m_ctx.animationCanvas.size() != canvas.bytes ||
        m_ctx.animationCanvasPrev.size() != canvas.bytes) return nullptr;

    // GIF rendering sequence
    UINT startIndex = m_ctx.lastCompositedFrame + 1;
    if (m_ctx.lastCompositedFrame == -1 || targetIndex < startIndex) {
        std::fill(m_ctx.animationCanvas.begin(), m_ctx.animationCanvas.end(), 0);
        std::fill(m_ctx.animationCanvasPrev.begin(), m_ctx.animationCanvasPrev.end(), 0);
        startIndex = 0;
    }

    for (UINT i = startIndex; i <= targetIndex; ++i) {

        // Apply disposal of the previous frame first.
        if (i > 0) {
            const auto& prevMeta = m_ctx.animationFrameMetadata[i - 1];
            if (prevMeta.disposal == 2 && prevMeta.left < canvasWidth && prevMeta.top < canvasHeight) {
                const UINT rows = std::min(prevMeta.height, canvasHeight - prevMeta.top);
                const UINT rowBytes = std::min(prevMeta.width, canvasWidth - prevMeta.left) * 4;
                for (UINT y = 0; y < rows; ++y) {
                    BYTE* destRow = m_ctx.animationCanvas.data() + (prevMeta.top + y) * canvas.stride + prevMeta.left * 4;
                    memset(destRow, 0, rowBytes);
                }
            }
            else if (prevMeta.disposal == 3) {
                m_ctx.animationCanvas = m_ctx.animationCanvasPrev;
            }
        }

        const auto& meta = m_ctx.animationFrameMetadata[i];

        // Save previous state for disposal method before compositing
        if (meta.disposal == 3) {
            m_ctx.animationCanvasPrev = m_ctx.animationCanvas;
        }

        if (meta.left >= canvasWidth || meta.top >= canvasHeight) continue;

        // Decode the full frame, then composite only its visible area.
        const auto frameLayout = GetPacked32BitLayout(meta.width, meta.height);
        ComPtr<IWICBitmapFrameDecode> frame;
        if (frameLayout.bytes == 0 || FAILED(m_ctx.animationDecoder->GetFrame(i, &frame))) continue;
        const auto converter = ConvertToFormat(m_ctx.wicFactory.Get(), frame.Get());
        if (!converter) continue;

        const std::unique_ptr<BYTE[]> framePixels(new (std::nothrow) BYTE[frameLayout.bytes]);
        const WICRect frameRect = { 0, 0, static_cast<INT>(meta.width), static_cast<INT>(meta.height) };
        if (!framePixels || FAILED(converter->CopyPixels(&frameRect, frameLayout.stride, frameLayout.bytes, framePixels.get()))) continue;

        const UINT rows = std::min(meta.height, canvasHeight - meta.top);
        const UINT columns = std::min(meta.width, canvasWidth - meta.left);
        for (UINT y = 0; y < rows; ++y) {
            BYTE* destRow = m_ctx.animationCanvas.data() + (meta.top + y) * canvas.stride + meta.left * 4;
            const BYTE* srcRow = framePixels.get() + y * frameLayout.stride;

            for (UINT x = 0; x < columns; ++x) {
                const UINT offset = x * 4;
                const BYTE alpha = srcRow[offset + 3];

                // PBGRA SrcOver Blending
                if (alpha == 255) {
                    destRow[offset] = srcRow[offset];
                    destRow[offset + 1] = srcRow[offset + 1];
                    destRow[offset + 2] = srcRow[offset + 2];
                    destRow[offset + 3] = 255;
                }
                else if (alpha > 0) {
                    const BYTE inv = 255 - alpha;
                    destRow[offset] = srcRow[offset] + (destRow[offset] * inv) / 255;
                    destRow[offset + 1] = srcRow[offset + 1] + (destRow[offset + 1] * inv) / 255;
                    destRow[offset + 2] = srcRow[offset + 2] + (destRow[offset + 2] * inv) / 255;
                    destRow[offset + 3] = alpha + (destRow[offset + 3] * inv) / 255;
                }
            }
        }
    }

    m_ctx.lastCompositedFrame = targetIndex;

    // Copy the canvas so later frames can update it independently.
    ComPtr<IWICBitmap> finalBmp;
    if (SUCCEEDED(m_ctx.wicFactory->CreateBitmapFromMemory(
        canvasWidth, canvasHeight, GUID_WICPixelFormat32bppPBGRA, canvas.stride, canvas.bytes,
        m_ctx.animationCanvas.data(), &finalBmp))) {
        return finalBmp;
    }

    return nullptr;
}
