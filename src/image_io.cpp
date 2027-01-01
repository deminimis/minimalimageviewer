#include "viewer.h"
#include "exif_utils.h"
#include "operation_limits.h"
#include "preview_scale.h"
#include <wincrypt.h>
#include <memory>
#include <format>
#include <algorithm>
#include <random>
#include <cstdlib>
#include <shlwapi.h> 
#include <filesystem>
#include <new>
#include <propkey.h>
#include <xmllite.h>
#include <wrl/implements.h>

#pragma comment(lib, "xmllite.lib")
#pragma comment(lib, "crypt32.lib")

namespace {
// WIC's InitializeFromMemory borrows its input. Keep it alive through every
// decoder/frame/converter reference, even after the displayed image changes.
class OwnedMemoryStream final : public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IStream> {
    std::shared_ptr<BYTE[]> m_bytes;
    ComPtr<IStream> m_stream;
public:
    OwnedMemoryStream(std::shared_ptr<BYTE[]> bytes, ComPtr<IStream> stream) noexcept
        : m_bytes(std::move(bytes)), m_stream(std::move(stream)) {}

    STDMETHOD(Read)(void* buffer, ULONG count, ULONG* read) override {
        return m_stream->Read(buffer, count, read);
    }
    STDMETHOD(Write)(const void*, ULONG, ULONG*) override { return STG_E_ACCESSDENIED; }
    STDMETHOD(Seek)(LARGE_INTEGER offset, DWORD origin, ULARGE_INTEGER* position) override {
        return m_stream->Seek(offset, origin, position);
    }
    STDMETHOD(SetSize)(ULARGE_INTEGER) override { return STG_E_ACCESSDENIED; }
    STDMETHOD(CopyTo)(IStream* target, ULARGE_INTEGER count, ULARGE_INTEGER* read, ULARGE_INTEGER* written) override {
        return m_stream->CopyTo(target, count, read, written);
    }
    STDMETHOD(Commit)(DWORD flags) override { return m_stream->Commit(flags); }
    STDMETHOD(Revert)() override { return m_stream->Revert(); }
    STDMETHOD(LockRegion)(ULARGE_INTEGER offset, ULARGE_INTEGER count, DWORD type) override {
        return m_stream->LockRegion(offset, count, type);
    }
    STDMETHOD(UnlockRegion)(ULARGE_INTEGER offset, ULARGE_INTEGER count, DWORD type) override {
        return m_stream->UnlockRegion(offset, count, type);
    }
    STDMETHOD(Stat)(STATSTG* stat, DWORD flags) override { return m_stream->Stat(stat, flags); }
    STDMETHOD(Clone)(IStream** stream) override {
        if (!stream) return E_POINTER;
        *stream = nullptr;
        ComPtr<IStream> clone;
        HRESULT hr = m_stream->Clone(&clone);
        if (FAILED(hr)) return hr;
        auto owned = Microsoft::WRL::Make<OwnedMemoryStream>(m_bytes, std::move(clone));
        return owned ? owned.CopyTo(stream) : E_OUTOFMEMORY;
    }
};
}

HRESULT CreateOwnedMemoryStream(IWICImagingFactory* factory, std::shared_ptr<BYTE[]> bytes,
    DWORD size, IStream** stream) {
    if (!stream) return E_POINTER;
    *stream = nullptr;
    if (!factory || !bytes || !size) return E_INVALIDARG;
    ComPtr<IWICStream> memory;
    HRESULT hr = factory->CreateStream(&memory);
    if (FAILED(hr)) return hr;
    hr = memory->InitializeFromMemory(bytes.get(), size);
    if (FAILED(hr)) return hr;
    auto owned = Microsoft::WRL::Make<OwnedMemoryStream>(std::move(bytes), ComPtr<IStream>(memory));
    return owned ? owned.CopyTo(stream) : E_OUTOFMEMORY;
}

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

void ViewerApp::CancelDetail() {
    if (auto result = std::move(m_ctx.detailDecode)) {
        std::lock_guard lock(result->mutex);
        result->notifyWindow = nullptr;
    }
}

void ViewerApp::RequestDetail(WICRect region, const WICRect& visible) {
    const auto maxDimension = static_cast<INT>(m_ctx.renderTarget->GetMaximumBitmapSize());
    if (region.Width > maxDimension || region.Height > maxDimension ||
        !GetPacked32BitLayout(region.Width, region.Height).bytes) {
        region = visible;
    }
    if (region.Width > maxDimension || region.Height > maxDimension) return;
    const auto layout = GetPacked32BitLayout(region.Width, region.Height);
    if (!layout.bytes) return;

    // One previous CopyPixels may still be running. At capacity, repaint when
    // a slot opens so we request the latest viewport without queuing inputs.
    auto state = m_ctx.ioState;
    {
        std::lock_guard lock(state->mutex);
        if (state->detailJobs >= 2) {
            state->window = m_ctx.hWnd;
            state->retryDetail = true;
            return;
        }
    }

    // Keep the compressed bytes alive even if another image replaces this one.
    // The callback owns its inputs and never accesses ViewerApp.
    struct Work {
        std::shared_ptr<AppContext::DetailDecode> result;
        std::shared_ptr<BYTE[]> file;
        DWORD fileSize;
        Packed32BitLayout layout;
        std::shared_ptr<ImageIoState> state;
    };
    try {
        auto result = std::make_shared<AppContext::DetailDecode>();
        result->notifyWindow = m_ctx.hWnd;
        result->sequence = m_ctx.loadSequenceId;
        result->region = region;
        auto work = std::make_unique<Work>(Work{ result, m_ctx.rawFileData.ptr,
            static_cast<DWORD>(m_ctx.rawFileData.size()), layout, state });
        auto callback = [](PTP_CALLBACK_INSTANCE, void* context) {
            std::unique_ptr<Work> work(static_cast<Work*>(context));
            auto& result = *work->result;
            auto cancelled = [&] {
                std::lock_guard lock(result.mutex);
                return !result.notifyWindow;
            };
            std::unique_ptr<BYTE[]> pixels;
            try {
                if (!cancelled() && SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
                    wil::unique_couninitialize_call uninitialize;
                    ComPtr<IWICImagingFactory> factory;
                    ComPtr<IStream> stream;
                    ComPtr<IWICBitmapDecoder> decoder;
                    ComPtr<IWICBitmapFrameDecode> frame;
                    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
                        SUCCEEDED(CreateOwnedMemoryStream(factory.Get(), work->file, work->fileSize, &stream)) &&
                        !cancelled() &&
                        SUCCEEDED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) &&
                        !cancelled() && SUCCEEDED(decoder->GetFrame(0, &frame)) && !cancelled()) {
                        if (auto converter = ConvertToFormat(factory.Get(), frame.Get())) {
                            if (!cancelled()) pixels.reset(new (std::nothrow) BYTE[work->layout.bytes]);
                            if (pixels && !cancelled() && FAILED(converter->CopyPixels(&result.region, work->layout.stride,
                                work->layout.bytes, pixels.get()))) {
                                pixels.reset();
                            }
                        }
                    }
                }
            } catch (...) { pixels.reset(); }
            {
                std::lock_guard lock(result.mutex);
                if (result.notifyWindow) {
                    result.pixels = std::move(pixels);
                    result.ready = true;
                    PostMessageW(result.notifyWindow, WM_APP_HIGH_RES_READY, 0, 0);
                }
            }
            pixels.reset();
            work->file.reset();
            std::lock_guard lock(work->state->mutex);
            --work->state->detailJobs;
            if (work->state->retryDetail && work->state->window)
                PostMessageW(work->state->window, WM_APP_HIGH_RES_READY, 0, 0);
            work->state->retryDetail = false;
        };
        // Transfer ownership before submitting. The callback can run before the API returns.
        Work* pending = work.release();
        // Only the UI thread submits jobs. Workers only decrement this count.
        std::lock_guard lock(state->mutex);
        ++state->detailJobs;
        if (!TrySubmitThreadpoolCallback(callback, pending, nullptr)) {
            --state->detailJobs;
            delete pending;
            m_ctx.detailFailed = true;
            return;
        }
        m_ctx.detailDecode = std::move(result);
    } catch (const std::bad_alloc&) {
        m_ctx.detailFailed = true;
    }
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

// Custom TGA, PSD, PNM and Radiance HDR decoding (standard formats use WIC).
#define STB_IMAGE_IMPLEMENTATION
#include "stb_decoder.h"


#pragma warning(pop)

namespace {
// The scaler and converter read lazily, possibly after navigation. Give WIC
// ownership of the decoder allocation without copying it into an IWICBitmap.
using DecodedPixels = std::unique_ptr<BYTE, void(*)(void*)>;
class DecodedBitmapSource final : public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IWICBitmapSource> {
    DecodedPixels pixels;
    UINT width, height, channels;
public:
    DecodedBitmapSource(DecodedPixels data, UINT w, UINT h, UINT c) noexcept
        : pixels(std::move(data)), width(w), height(h), channels(c) {}

    STDMETHOD(GetSize)(UINT* w, UINT* h) override {
        if (!w || !h) return E_POINTER;
        *w = width;
        *h = height;
        return S_OK;
    }
    STDMETHOD(GetPixelFormat)(WICPixelFormatGUID* format) override {
        if (!format) return E_POINTER;
        *format = channels == 3 ? GUID_WICPixelFormat24bppRGB : GUID_WICPixelFormat32bppRGBA;
        return S_OK;
    }
    STDMETHOD(GetResolution)(double* x, double* y) override {
        if (!x || !y) return E_POINTER;
        *x = *y = 96.0;
        return S_OK;
    }
    STDMETHOD(CopyPalette)(IWICPalette*) override { return WINCODEC_ERR_PALETTEUNAVAILABLE; }
    STDMETHOD(CopyPixels)(const WICRect* rect, UINT stride, UINT size, BYTE* dest) override {
        if (!dest) return E_POINTER;
        const WICRect r = rect ? *rect : WICRect{0, 0, static_cast<INT>(width), static_cast<INT>(height)};
        if (r.X < 0 || r.Y < 0 || r.Width <= 0 || r.Height <= 0 ||
            UINT(r.X) + UINT(r.Width) > width || UINT(r.Y) + UINT(r.Height) > height) return E_INVALIDARG;
        // The source fits the checked 32-bit raster layout. The caller supplies the destination pitch.
        const UINT row = r.Width * channels;
        if (stride < row || uint64_t(r.Height - 1) * stride + row > size) return WINCODEC_ERR_INSUFFICIENTBUFFER;
        const BYTE* src = pixels.get() + (r.Y * width + r.X) * channels;
        for (int y = 0; y < r.Height; ++y)
            memcpy(dest + y * stride, src + y * width * channels, row);
        return S_OK;
    }
};
}

static constexpr DWORD MAX_SVG_FILE_SIZE = 10 * 1024 * 1024;

static bool ValidateGifBudget(const FastByteBuffer& data) {
    // Preflight before WIC builds its frame index in GetFrameCount. Skip LZW
    // subblocks without decoding them; both input bytes and frame work are bounded.
    if (data.size() < 13 || data.size() > 64ull * 1024 * 1024) return false;
    const BYTE* p = data.data();
    const auto word = [](const BYTE* v) { return UINT(v[0]) | (UINT(v[1]) << 8); };
    const UINT width = word(p + 6), height = word(p + 8);
    size_t position = 13;
    if (p[10] & 0x80) position += size_t(3) << ((p[10] & 7) + 1);
    const auto skipBlocks = [&]() {
        while (position < data.size()) {
            const size_t length = p[position++];
            if (!length) return true;
            if (length > data.size() - position) return false;
            position += length;
        }
        return false;
    };
    UINT frames = 0;
    uint64_t work = ImageLimits::GifPixels;
    while (position < data.size()) {
        const BYTE block = p[position++];
        if (block == 0x3b) return frames != 0;
        if (block == 0x21) {
            if (position == data.size()) return false;
            ++position; // extension label
            if (!skipBlocks()) return false;
        } else if (block == 0x2c) {
            if (data.size() - position < 9 || ++frames > ImageLimits::GifFrames) return false;
            const BYTE* frame = p + position;
            const UINT left = word(frame), top = word(frame + 2);
            const UINT w = word(frame + 4), h = word(frame + 6);
            if (!ImageLimits::Charge(width, height, MAX_FULL_RASTER_BUFFER_BYTES / 4, work) ||
                !ImageLimits::Charge(w, h, MAX_FULL_RASTER_BUFFER_BYTES / 4, work) ||
                left > width || top > height || w > width - left || h > height - top) return false;
            position += 9;
            if (frame[8] & 0x80) position += size_t(3) << ((frame[8] & 7) + 1);
            if (position >= data.size()) return false;
            ++position; // LZW minimum code size
            if (!skipBlocks()) return false;
        } else return false;
    }
    return false;
}

static bool IsHeifExtension(const wchar_t* extension) {
    return extension && (_wcsicmp(extension, L".avif") == 0 ||
        _wcsicmp(extension, L".heic") == 0 || _wcsicmp(extension, L".heif") == 0);
}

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

static bool ValidateSvgRaster(const wchar_t* value, IWICImagingFactory* factory, uint64_t& pixels) {
    // Restrict embedded content to single-frame PNG/JPEG; never recursively parse SVG.
    const wchar_t* encoded = nullptr;
    for (const auto* prefix : { L"data:image/png;base64,", L"data:image/jpeg;base64," }) {
        const size_t length = wcslen(prefix);
        if (_wcsnicmp(value, prefix, length) == 0) encoded = value + length;
    }
    if (!encoded) return false;
    const size_t length = wcslen(encoded);
    if (!length || length > 4 * 1024 * 1024) return false;
    DWORD size = 0;
    if (!CryptStringToBinaryW(encoded, static_cast<DWORD>(length), CRYPT_STRING_BASE64 | CRYPT_STRING_STRICT,
        nullptr, &size, nullptr, nullptr) || !size || size > 3 * 1024 * 1024) return false;
    FastByteBuffer bytes;
    bytes.ptr.reset(new (std::nothrow) BYTE[size]);
    bytes.len = size;
    if (!bytes.ptr || !CryptStringToBinaryW(encoded, static_cast<DWORD>(length),
        CRYPT_STRING_BASE64 | CRYPT_STRING_STRICT, bytes.data(), &size, nullptr, nullptr)) return false;
    ComPtr<IStream> stream;
    stream.Attach(SHCreateMemStream(bytes.data(), size));
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    GUID format{};
    UINT frames = 0, width = 0, height = 0;
    const bool valid = stream && SUCCEEDED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) &&
        SUCCEEDED(decoder->GetContainerFormat(&format)) &&
        (format == GUID_ContainerFormatPng || format == GUID_ContainerFormatJpeg) &&
        SUCCEEDED(decoder->GetFrameCount(&frames)) && frames == 1 &&
        SUCCEEDED(decoder->GetFrame(0, &frame)) && SUCCEEDED(frame->GetSize(&width, &height));
    if (!valid) return false;
    const unsigned cost = ImageLimits::PixelCost(GetBitsPerPixel(frame.Get(), factory));
    return cost && ImageLimits::Charge(uint64_t(width) * cost, height, ImageLimits::SvgRasterPixels, pixels);
}

static bool ValidateSvg(const FastByteBuffer& data) {
    if (data.empty() || data.size() > MAX_SVG_FILE_SIZE) return false;
    ComPtr<IStream> stream;
    stream.Attach(SHCreateMemStream(data.data(), static_cast<UINT>(data.size())));
    ComPtr<IXmlReader> reader;
    if (!stream || FAILED(CreateXmlReader(IID_PPV_ARGS(&reader), nullptr)) ||
        FAILED(reader->SetProperty(XmlReaderProperty_DtdProcessing, DtdProcessing_Prohibit)) ||
        FAILED(reader->SetProperty(XmlReaderProperty_MaxElementDepth, 32)) ||
        FAILED(reader->SetInput(stream.Get()))) {
        return false;
    }

    // Check parsed names and values so XML encodings, references, and namespace
    // prefixes are handled without matching the URLs in xmlns declarations.
    bool hasRoot = false;
    UINT elements = 0, attributes = 0, images = 0;
    uint64_t rasterPixels = ImageLimits::SvgRasterPixels;
    uint64_t textBudget = 256 * 1024;
    ComPtr<IWICImagingFactory> factory;
    XmlNodeType node;
    HRESULT hr;
    while ((hr = reader->Read(&node)) == S_OK) {
        if (node == XmlNodeType_ProcessingInstruction) return false;
        if (node == XmlNodeType_Text || node == XmlNodeType_CDATA) {
            const wchar_t* value;
            UINT length = 0;
            if (FAILED(reader->GetValue(&value, &length)) || length > textBudget) return false;
            textBudget -= length;
        }
        if (node != XmlNodeType_Element) continue;
        if (++elements > 4096) return false;

        const wchar_t* name;
        if (FAILED(reader->GetLocalName(&name, nullptr))) return false;
        if (!hasRoot) {
            if (wcscmp(name, L"svg") != 0) return false;
            hasRoot = true;
        }
        if (_wcsicmp(name, L"script") == 0 || _wcsicmp(name, L"foreignObject") == 0) return false;
        // Instancing and clipping references can expand a small document into
        // unbounded render work (including cyclic references).
        if (wcscmp(name, L"use") == 0 || wcscmp(name, L"clipPath") == 0) return false;
        const bool isImage = wcscmp(name, L"image") == 0;
        if (isImage && ++images > 64) return false;

        HRESULT attrHr = reader->MoveToFirstAttribute();
        for (; attrHr == S_OK; attrHr = reader->MoveToNextAttribute()) {
            if (++attributes > 32768) return false;
            const wchar_t* attr;
            const wchar_t* prefix;
            if (FAILED(reader->GetLocalName(&attr, nullptr)) ||
                FAILED(reader->GetPrefix(&prefix, nullptr))) return false;
            if (wcscmp(prefix, L"xmlns") == 0) continue;
            if (wcscmp(prefix, L"xml") == 0 && wcscmp(attr, L"base") == 0) return false;

            const wchar_t* value;
            UINT valueLength = 0;
            if (FAILED(reader->GetValue(&value, &valueLength))) return false;

            const bool isHref = _wcsicmp(attr, L"href") == 0;
            const bool isLink = isHref || _wcsicmp(attr, L"src") == 0;
            const bool canContainUrl = _wcsicmp(attr, L"style") == 0 || _wcsicmp(attr, L"fill") == 0 ||
                _wcsicmp(attr, L"stroke") == 0 || _wcsicmp(attr, L"clip-path") == 0;
            // Raster data has a separate byte/pixel budget; count all other
            // attribute text, including path commands and point coordinates.
            if (!(isImage && isHref)) {
                if (valueLength > textBudget) return false;
                textBudget -= valueLength;
            }
            if (!isLink && !canContainUrl) continue;
            if (isLink) {
                value += wcsspn(value, L" \t\r\n");
                if (*value == L'\0') continue;
                // Gradient inheritance can form arbitrarily long reference chains.
                if (*value == L'#') return false;
                if (isImage && isHref && _wcsnicmp(value, L"data:", 5) == 0) {
                    if (!factory && FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr,
                        CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) return false;
                    if (ValidateSvgRaster(value, factory.Get(), rasterPixels)) continue;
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
        L"*.tga;*.psd;*.ppm;*.pgm;*.pnm") == TRUE;
}

bool ViewerApp::ReadPlaylist(const std::wstring& path) {
    wil::unique_file input(_wfsopen(path.c_str(), L"rt, ccs=UTF-8", _SH_DENYWR));
    if (!input) return false;
    wchar_t folder[MAX_PATH];
    wcscpy_s(folder, path.c_str());
    PathRemoveFileSpecW(folder);
    wchar_t line[MAX_PATH + 4];
    while (fgetws(line, ARRAYSIZE(line), input.get())) {
        std::wstring_view entry(line);
        const auto first = entry.find_first_not_of(L" \t\r\n");
        if (first == entry.npos || entry[first] == L'#') continue;
        entry = entry.substr(first, entry.find_last_not_of(L" \t\r\n") - first + 1);
        if (entry.size() >= 2 && entry.front() == L'"' && entry.back() == L'"')
            entry = entry.substr(1, entry.size() - 2);
        if (entry.empty() || entry.size() >= MAX_PATH) return false;
        wchar_t absolute[MAX_PATH];
        line[entry.data() - line + entry.size()] = 0;
        if (!PathCombineW(absolute, folder, entry.data()) || !IsImageFile(absolute)) return false;
        const DWORD attributes = GetFileAttributesW(absolute);
        if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY)) return false;
        m_ctx.imageFiles.emplace_back(absolute);
    }
    return feof(input.get()) && !ferror(input.get()) && !m_ctx.imageFiles.empty();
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


void ViewerApp::LoadImageFromFile(const std::wstring& filePath, bool startAtEnd, int navigationIndex) {
    // Shell helpers and folder extraction below require a MAX_PATH-sized path.
    // Reject before cancelling an active load or changing the displayed image.
    if (filePath.empty() || filePath.size() >= MAX_PATH || filePath.find(L'\0') != std::wstring::npos) {
        MessageBoxW(m_ctx.hWnd, L"The image path is invalid or too long. Paths must be shorter than 260 characters.",
            L"Image Path Error", MB_OK | MB_ICONERROR);
        return;
    }
    InvalidateImageLoad();
    try {
        ClearCrop();
        m_ctx.isCropMode = false;
        m_ctx.isLoading = true;
        m_ctx.isOsdCacheValid = false;
        m_ctx.imageProperties = {};
        m_ctx.imageAttributes = {};
        m_ctx.loadStartTime = GetTickCount64();
        SetTimer(m_ctx.hWnd, LOADING_TIMER_ID, 700, nullptr);
        m_ctx.loadingFilePath = filePath;
        m_ctx.pendingNavigationIndex = navigationIndex;
        if (navigationIndex >= 0) {
            std::wstring title = PathFindFileNameW(filePath.c_str());
            title += L"  [Loading...] - Minimal Image Viewer v" MIV_VERSION;
            SetWindowTextW(m_ctx.hWnd, title.c_str());
        }
        m_ctx.imageTitleDetails.clear();
        m_ctx.startAtEnd = startAtEnd;
        m_ctx.currentFilePathOverride.clear();
        // Check if directory changed
        wchar_t folder[MAX_PATH] = { 0 };
        wcscpy_s(folder, MAX_PATH, filePath.c_str());
        PathRemoveFileSpecW(folder);
        if (m_ctx.playlistActive && navigationIndex >= 0) {
            m_ctx.currentDirectory = folder;
        }
        else if (m_ctx.playlistActive || m_ctx.currentDirectory != folder) {
            m_ctx.playlistActive = false;
            m_ctx.imageFiles.clear();
            m_ctx.currentImageIndex = -1;
            m_ctx.currentDirectory = folder;
        }

        InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
        std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
        const int sequence = m_ctx.loadSequenceId;
        m_ctx.pendingImageLoad.emplace(AppContext::ImageLoadRequest{ sequence, m_ctx.loadingFilePath });
        if (m_ctx.imageLoadWorkerActive) return;
        m_ctx.imageLoadWorkerActive = m_ctx.RunBackgroundTask(
            [this]() { RunImageLoadWorker(); },
            [this](HRESULT) noexcept { FailImageLoadWorker(); });
        return;
    } catch (...) {
        std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
        m_ctx.pendingImageLoad.reset();
    }
    OnImageReady(AppContext::ImageLoadStatus::JobFailed, m_ctx.loadSequenceId);
}

void ViewerApp::FailImageLoadWorker() noexcept {
    std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
    m_ctx.imageLoadWorkerActive = false;
    m_ctx.pendingImageLoad.reset();
    m_ctx.completedImageLoad.reset();
    if (m_ctx.isShuttingDown) return;
    const int sequence = m_ctx.loadSequenceId;
    if (!PostMessageW(m_ctx.hWnd, WM_APP_IMAGE_READY,
        static_cast<WPARAM>(AppContext::ImageLoadStatus::JobFailed), sequence)) {
        m_ctx.failedImageLoadSequence = sequence;
    }
}

void ViewerApp::InvalidateImageLoad() {
    CancelDetail();
    std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
    ++m_ctx.loadSequenceId;
    m_ctx.failedImageLoadSequence = -1;
    m_ctx.pendingImageLoad.reset();
    m_ctx.completedImageLoad.reset();
    m_ctx.stagedImageFiles.clear();
    ++m_ctx.directoryScanId;
    m_ctx.pendingDirectoryScan.reset();
    m_ctx.stagedDirectoryScanId = -1;
}

void ViewerApp::RunImageLoadWorker() {
    using Status = AppContext::ImageLoadStatus;
    for (;;) {
        std::optional<AppContext::ImageLoadRequest> request;
        {
            std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
            if (!m_ctx.pendingImageLoad || m_ctx.isShuttingDown) {
                m_ctx.imageLoadWorkerActive = false;
                return;
            }
            request.swap(m_ctx.pendingImageLoad);
        }

        const int sequence = request->sequence;
        if (!IsSequenceValid(sequence)) continue;

        const HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        wil::unique_couninitialize_call cleanupCOM;
        if (FAILED(comResult)) cleanupCOM.release();

        AppContext::ImageLoadResult result;
        result.sequence = sequence;
        auto status = Status::Failed;
        if (SUCCEEDED(comResult)) {
            try {
                status = DecodeImage(*request, result);
            } catch (const std::bad_alloc&) {
                status = Status::JobFailed;
            } catch (...) {
                status = Status::JobFailed;
            }
        }

        // Keep compressed data for stream-backed sources, previews and animations.
        if (!result.stream && result.frames.empty()) result.rawData.clear();

        std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
        if (!IsSequenceValid(sequence) || m_ctx.isShuttingDown) continue;
        if (status == Status::Ready) m_ctx.completedImageLoad.emplace(std::move(result));
        if (!PostMessage(m_ctx.hWnd, WM_APP_IMAGE_READY, static_cast<WPARAM>(status), sequence)) {
            m_ctx.completedImageLoad.reset();
            m_ctx.failedImageLoadSequence = sequence;
        }
    }
}

static UINT ReadImageOrientation(IWICBitmapFrameDecode* frame, const GUID& container, const wchar_t* path) {
    // Read the primary IFD, never the thumbnail's orientation.
    if (container == GUID_ContainerFormatJpeg || container == GUID_ContainerFormatTiff) {
        const wchar_t* query = container == GUID_ContainerFormatJpeg
            ? L"/app1/ifd/{ushort=274}" : L"/ifd/{ushort=274}";
        ComPtr<IWICMetadataQueryReader> reader;
        wil::unique_prop_variant value;
        if (SUCCEEDED(frame->GetMetadataQueryReader(&reader)) &&
            SUCCEEDED(reader->GetMetadataByName(query, &value)) &&
            value.vt == VT_UI2 && value.uiVal >= 1 && value.uiVal <= 8) {
            return value.uiVal;
        }
    }

    // Other codecs and files without usable EXIF may rely on a Shell handler.
    ComPtr<IPropertyStore> store;
    wil::unique_prop_variant value;
    if (SUCCEEDED(SHGetPropertyStoreFromParsingName(path, nullptr, GPS_DEFAULT, IID_PPV_ARGS(&store))) &&
        SUCCEEDED(store->GetValue(PKEY_Photo_Orientation, &value)) && value.vt == VT_UI2) {
        return value.uiVal;
    }
    return 1;
}

AppContext::ImageLoadStatus ViewerApp::DecodeImage(
    const AppContext::ImageLoadRequest& request, AppContext::ImageLoadResult& result) {
    using Status = AppContext::ImageLoadStatus;
    const auto& filePath = request.path;
    const int sequence = request.sequence;
    if (!IsSequenceValid(sequence)) return Status::Failed;

    const wchar_t* ext = PathFindExtensionW(filePath.c_str());
    const bool isSvg = ext && _wcsicmp(ext, L".svg") == 0;
    constexpr DWORD maxRasterFileSize = 1024 * 1024 * 1024;
    const DWORD maxFileSize = isSvg ? MAX_SVG_FILE_SIZE : maxRasterFileSize;

    // Read the file into memory so the viewer can release the file handle.
    wil::unique_hfile hFile(CreateFileW(filePath.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL));
    if (!hFile) return Status::Failed;

    BY_HANDLE_FILE_INFORMATION info{};
    if (GetFileInformationByHandle(hFile.get(), &info)) {
        result.originalFile = info;
        auto& a = result.attributes;
        a.dwFileAttributes = info.dwFileAttributes;
        a.ftCreationTime = info.ftCreationTime;
        a.ftLastAccessTime = info.ftLastAccessTime;
        a.ftLastWriteTime = info.ftLastWriteTime;
        a.nFileSizeHigh = info.nFileSizeHigh;
        a.nFileSizeLow = info.nFileSizeLow;
    }
    LARGE_INTEGER size;
    if (!GetFileSizeEx(hFile.get(), &size) || size.HighPart != 0 || size.LowPart == 0 || size.LowPart > maxFileSize) {
        return Status::Failed;
    }

    // Check before large memory allocation and blocking read
    if (!IsSequenceValid(sequence)) return Status::Failed;

    auto& rawData = result.rawData;
    rawData.allocate(size.LowPart);

    // Let newer requests take over between reads, even on slow local drives.
    constexpr DWORD readChunk = 1024 * 1024;
    for (DWORD offset = 0; offset < size.LowPart; ) {
        if (!IsSequenceValid(sequence) || m_ctx.isShuttingDown) return Status::Failed;
        const DWORD count = std::min(readChunk, size.LowPart - offset);
        DWORD bytesRead;
        if (!ReadFile(hFile.get(), rawData.data() + offset, count, &bytesRead, nullptr) || bytesRead != count) {
            return Status::Failed;
        }
        offset += count;
    }
    hFile.reset();

    if (!IsSequenceValid(sequence)) return Status::Failed;

    if (isSvg) {
        if (!ValidateSvg(rawData)) return Status::Failed;
        result.svgData = std::move(rawData);
        return Status::Ready;
    }

    if (rawData.size() >= 6 && (memcmp(rawData.data(), "GIF87a", 6) == 0 ||
        memcmp(rawData.data(), "GIF89a", 6) == 0) && !ValidateGifBudget(rawData)) return Status::Failed;

    GUID containerFormat = {};
    ComPtr<IWICImagingFactory> localFactory;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&localFactory));
    if (FAILED(hr) || !IsSequenceValid(sequence)) return Status::Failed;

    if (ext && _wcsicmp(ext, L".hdr") == 0) {
        int hdrW = 0;
        int hdrH = 0;
        int hdrComp = 0;

        const auto info = StbInfoForExtension(rawData.data(), static_cast<int>(rawData.size()), ext);
        if (info.type != STBI_type_hdr) return Status::Failed;
        hdrW = info.x;
        hdrH = info.y;
        hdrComp = info.comp;

        // Keep the existing HDR pixel limit even though decoding now uses a scratch row.
        // Keep this cap isolated to HDR so it does not disturb the existing WIC massive-image path.
        constexpr uint64_t HDR_MAX_PIXELS = 40ull * 1000ull * 1000ull;
        uint64_t hdrPixelsCount = static_cast<uint64_t>(hdrW) * static_cast<uint64_t>(hdrH);

        if (hdrPixelsCount > HDR_MAX_PIXELS) {
            return Status::HdrTooLarge;
        }

        if (!IsSequenceValid(sequence)) return Status::Failed;
        ComPtr<IWICBitmap> hdrBmp;
        HRESULT hdrHr = localFactory->CreateBitmap(
            static_cast<UINT>(hdrW),
            static_cast<UINT>(hdrH),
            GUID_WICPixelFormat32bppPBGRA,
            WICBitmapCacheOnLoad,
            &hdrBmp
        );

        if (FAILED(hdrHr)) {
            return Status::Failed;
        }

        WICRect hdrRc = { 0, 0, hdrW, hdrH };
        ComPtr<IWICBitmapLock> hdrLock;

        hdrHr = hdrBmp->Lock(&hdrRc, WICBitmapLockWrite, &hdrLock);
        if (FAILED(hdrHr)) {
            return Status::Failed;
        }

        UINT cbStride = 0;
        UINT cbBufferSize = 0;
        BYTE* pbBuffer = nullptr;

        if (FAILED(hdrLock->GetStride(&cbStride)) ||
            FAILED(hdrLock->GetDataPointer(&cbBufferSize, &pbBuffer)) || !pbBuffer) {
            return Status::Failed;
        }

        struct HdrRows {
            ViewerApp* app;
            int sequence;
            int width;
            UINT stride;
            BYTE* pixels;
        } rows{ this, sequence, hdrW, cbStride, pbBuffer };

        // Decode one float scanline at a time directly into the WIC bitmap.
        // This keeps the full float raster from overlapping the output bitmap.
        stbi__context hdrContext;
        stbi__start_mem(&hdrContext, rawData.data(), static_cast<int>(rawData.size()));
        stbi__result_info hdrInfo{};
        auto storeRow = [](void* user, int y, const float* srcRow) -> int {
            auto& rows = *static_cast<HdrRows*>(user);
            if (!rows.app->IsSequenceValid(rows.sequence)) return 0;

            auto FloatHdrToByte = [](float v) -> BYTE {
                if (!std::isfinite(v) || v <= 0.0f) return 0;

                // Simple Reinhard tone map, then display gamma.
                float mapped = v / (1.0f + v);
                float gammaCorrected = powf(mapped, 1.0f / 2.2f);
                int out = static_cast<int>(gammaCorrected * 255.0f + 0.5f);
                if (out < 0) return 0;
                if (out > 255) return 255;
                return static_cast<BYTE>(out);
            };

            BYTE* dstRow = rows.pixels + static_cast<size_t>(y) * rows.stride;
            for (int x = 0; x < rows.width; ++x) {
                // Alpha is opaque, so premultiplied RGB == normal RGB.
                dstRow[x * 4 + 0] = FloatHdrToByte(srcRow[x * 3 + 2]);
                dstRow[x * 4 + 1] = FloatHdrToByte(srcRow[x * 3 + 1]);
                dstRow[x * 4 + 2] = FloatHdrToByte(srcRow[x * 3 + 0]);
                dstRow[x * 4 + 3] = 255;
            }
            return 1;
        };
        float* scratch = stbi__hdr_load_rows(&hdrContext, &hdrW, &hdrH, &hdrComp,
            3, &hdrInfo, storeRow, &rows);
        if (!scratch) return Status::Failed;
        stbi_image_free(scratch);
        hdrLock.Reset();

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

            if (!ScalePreview(localFactory.Get(), sourceToCache, PreviewDimension(hdrW, ratio),
                PreviewDimension(hdrH, ratio))) return Status::Failed;
        }

        if (ComPtr<IWICFormatConverter> finalConverter = ConvertToFormat(localFactory.Get(), sourceToCache.Get())) {
            result.converter = std::move(finalConverter);
            result.width = static_cast<UINT>(hdrW);
            result.height = static_cast<UINT>(hdrH);
            result.bitsPerPixel = 32; // Radiance RGBE stores four bytes per pixel.
            result.downscaled = downscaled;
            result.downscaleRatio = ratio;

            return Status::Ready;
        }

        return Status::Failed;
    }

    const bool qoi = ext && _wcsicmp(ext, L".qoi") == 0;
    if (qoi || StbTypeForExtension(ext) != STBI_type_unsupported) {
        UINT width, height, bitsPerPixel;
        UINT channels = 4;
        DecodedPixels pixels(nullptr, qoi ? std::free : stbi_image_free);
        if (qoi) {
            qoi_desc desc{};
            pixels.reset(static_cast<BYTE*>(qoi_decode(rawData.data(), static_cast<int>(rawData.size()), &desc, 4)));
            if (!pixels) return Status::Failed;
            width = desc.width;
            height = desc.height;
            bitsPerPixel = desc.channels * 8;
        }
        else {
            // Decode only an explicitly selected custom format with matching content.
            if (!IsSequenceValid(sequence)) return Status::Failed;
            const auto info = StbInfoForExtension(rawData.data(), static_cast<int>(rawData.size()), ext);
            if (info.type == STBI_type_unsupported || info.is_hdr ||
                !GetPacked32BitLayout(info.x, info.y).bytes || !IsSequenceValid(sequence)) return Status::Failed;

            int w, h, comp;
            if (info.comp == 3) channels = 3;
            pixels.reset(stbi_load_from_memory(rawData.data(), static_cast<int>(rawData.size()), &w, &h, &comp, channels));
            if (!pixels) return Status::Failed;
            width = w;
            height = h;
            bitsPerPixel = comp * 8;
        }

        rawData.clear();
        if (!GetPacked32BitLayout(width, height).bytes || !IsSequenceValid(sequence)) return Status::Failed;
        ComPtr<IWICBitmapSource> source = Microsoft::WRL::Make<DecodedBitmapSource>(
            std::move(pixels), width, height, channels);
        if (!source) return Status::Failed;

        constexpr UINT maxDim = 3840;
        if (width > maxDim || height > maxDim) {
            result.downscaled = true;
            result.downscaleRatio = std::min(float(maxDim) / width, float(maxDim) / height);
            if (!ScalePreview(localFactory.Get(), source, PreviewDimension(width, result.downscaleRatio),
                PreviewDimension(height, result.downscaleRatio))) return Status::Failed;
        }

        result.converter = ConvertToFormat(localFactory.Get(), source.Get());
        if (!result.converter) return Status::Failed;
        result.width = width;
        result.height = height;
        result.bitsPerPixel = bitsPerPixel;
        return Status::Ready;
    }

    ComPtr<IStream> stream;
    if (FAILED(CreateOwnedMemoryStream(localFactory.Get(), rawData.ptr,
        static_cast<DWORD>(rawData.size()), &stream))) {
        return Status::Failed;
    }

    ComPtr<IWICBitmapDecoder> decoder;
    hr = localFactory->CreateDecoderFromStream(stream.Get(), NULL, WICDecodeMetadataCacheOnDemand, &decoder);

    if (!IsSequenceValid(sequence)) return Status::Failed;

    if (FAILED(hr)) {
        if (IsHeifExtension(ext)) return Status::CodecHelp;

        return Status::Failed;
    }

    decoder->GetContainerFormat(&containerFormat);

    UINT frameCount = 0;
    if (FAILED(decoder->GetFrameCount(&frameCount))) return Status::Failed;
    if (frameCount == 0) frameCount = 1;
    if (containerFormat == GUID_ContainerFormatGif && frameCount > ImageLimits::GifFrames) return Status::Failed;

    // Fast static image loading
    if (containerFormat != GUID_ContainerFormatGif) {
        ComPtr<IWICBitmapFrameDecode> frame;
        if (SUCCEEDED(decoder->GetFrame(0, &frame))) {
            UINT frameWidth = 0, frameHeight = 0;
            frame->GetSize(&frameWidth, &frameHeight);
            frame->GetResolution(&result.dpiX, &result.dpiY);

            UINT maxDim = 3840; // 4K max base
            ComPtr<IWICBitmapSource> sourceToCache = frame;
            bool downscaled = false;
            float ratio = 1.0f;
            bool loadedPreview = false;
            bool nativeScaled = false;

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
                            const UINT newW = PreviewDimension(previewW, prevRatio);
                            const UINT newH = PreviewDimension(previewH, prevRatio);
                            if (!ScalePreview(localFactory.Get(), sourceToCache, newW, newH)) return Status::Failed;
                            downscaled = true;
                            ratio = std::min(static_cast<float>(newW) / frameWidth, static_cast<float>(newH) / frameHeight);
                        }
                    }
                }
            }

            // Standard load if no preview
            if (!loadedPreview && (frameWidth > maxDim || frameHeight > maxDim)) {
                downscaled = true;
                ratio = std::min(static_cast<float>(maxDim) / frameWidth, static_cast<float>(maxDim) / frameHeight);
                const UINT newW = PreviewDimension(frameWidth, ratio);
                const UINT newH = PreviewDimension(frameHeight, ratio);
                ComPtr<IWICBitmapSourceTransform> sourceTransform;

                // Native codec rapid downscaling
                if (SUCCEEDED(frame.As(&sourceTransform))) {
                    UINT actualWidth = newW, actualHeight = newH;
                    if (SUCCEEDED(sourceTransform->GetClosestSize(&actualWidth, &actualHeight))) {
                        // Only proceed if codec smaller than original
                        if (actualWidth && actualHeight && actualWidth < frameWidth && actualHeight < frameHeight) {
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

                                        if (!IsSequenceValid(sequence)) return Status::Failed;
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
                    if (!ScalePreview(localFactory.Get(), sourceToCache, newW, newH)) return Status::Failed;
                }
            }

            WICPixelFormatGUID pixelFormat{};
            ComPtr<IWICBitmapSource> displaySource;
            if (nativeScaled && SUCCEEDED(sourceToCache->GetPixelFormat(&pixelFormat)) &&
                pixelFormat == GUID_WICPixelFormat32bppPBGRA) {
                displaySource = sourceToCache;
            }
            else {
                displaySource = ConvertToFormat(localFactory.Get(), sourceToCache.Get());
            }
            if (displaySource) {
                const UINT bitsPerPixel = GetBitsPerPixel(frame.Get(), localFactory.Get());
                UINT width = 0, height = 0;
                // Native scaling already decoded its pixels. Keep that path and its
                // memory usage, including previews larger than the raster cache limit.
                if (!nativeScaled) {
                    // Never pass a lazy decoder to the renderer if we cannot cache it here.
                    if (FAILED(displaySource->GetSize(&width, &height)) ||
                        !GetPacked32BitLayout(width, height).bytes) return Status::Failed;
                    if (!IsSequenceValid(sequence)) return Status::Failed;
                    ComPtr<IWICBitmap> cached;
                    if (FAILED(localFactory->CreateBitmapFromSource(displaySource.Get(), WICBitmapCacheOnLoad, &cached))) {
                        return Status::Failed;
                    }
                    displaySource = std::move(cached);
                    // Only a full-resolution pixel cache can stand alone. Previews
                    // still need the original bytes for detail and export.
                    if (!downscaled && !loadedPreview && width == frameWidth && height == frameHeight)
                        stream.Reset();
                }
                result.converter = std::move(displaySource);
                result.stream = stream;
                result.width = frameWidth;
                result.height = frameHeight;
                result.bitsPerPixel = bitsPerPixel;
                result.containerFormat = containerFormat;
                result.orientation = ReadImageOrientation(frame.Get(), containerFormat, filePath.c_str());
                result.downscaled = downscaled;
                result.downscaleRatio = ratio;

                return Status::Ready;
            }
        }
    }

    if (containerFormat != GUID_ContainerFormatGif) return Status::Failed;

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

    uint64_t gifWork = ImageLimits::GifPixels;
    allFramesDelays.reserve(frameCount);
    allFramesMetadata.reserve(frameCount);
    for (UINT i = 0; i < frameCount; ++i) {
        if (!IsSequenceValid(sequence)) return Status::Failed;
        ComPtr<IWICBitmapFrameDecode> frame;
        UINT frameWidth = 0, frameHeight = 0;
        const HRESULT frameResult = decoder->GetFrame(i, &frame);
        if (FAILED(frameResult) || FAILED(frame->GetSize(&frameWidth, &frameHeight)) ||
            GetPacked32BitLayout(frameWidth, frameHeight).bytes == 0) {
            return FAILED(frameResult) && IsHeifExtension(ext) ? Status::CodecHelp : Status::Failed;
        }
        if (canvasWidth == 0 || canvasHeight == 0) {
            canvasWidth = frameWidth; canvasHeight = frameHeight;
        }
        // Playback clears/copies the canvas as well as decoding each subframe.
        if (!ImageLimits::Charge(canvasWidth, canvasHeight, MAX_FULL_RASTER_BUFFER_BYTES / 4, gifWork) ||
            !ImageLimits::Charge(frameWidth, frameHeight, MAX_FULL_RASTER_BUFFER_BYTES / 4, gifWork)) return Status::Failed;
        if (i == 0) {
            bitsPerPixel = GetBitsPerPixel(frame.Get(), localFactory.Get());
            frame->GetResolution(&result.dpiX, &result.dpiY);
        }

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
        if (meta.left > canvasWidth || meta.top > canvasHeight ||
            meta.width > canvasWidth - meta.left || meta.height > canvasHeight - meta.top) return Status::Failed;
        allFramesDelays.push_back(meta.delay);
        allFramesMetadata.push_back(meta);
    }

    if (allFramesMetadata.empty()) return Status::Failed;

    result.delays = std::move(allFramesDelays);
    result.frames = std::move(allFramesMetadata);
    result.width = canvasWidth;
    result.height = canvasHeight;
    result.bitsPerPixel = bitsPerPixel;
    result.containerFormat = containerFormat;
    return Status::Ready;
}

// Sort settings are captured on the UI thread before this worker starts.
std::vector<std::wstring> ViewerApp::ScanDirectory(const std::wstring& directoryPath,
    int scanId, SortCriteria criteria, bool ascending, std::wstring* sharedPrefix) {
    if (sharedPrefix) sharedPrefix->clear();
    struct FileInfo {
        std::wstring path;
        ULONGLONG sortKey = 0;
    };

    std::vector<FileInfo> foundFiles;
    foundFiles.reserve(100);
    std::wstring prefix = directoryPath;
    if (!prefix.empty() && prefix.back() != L'\\' && prefix.back() != L'/') prefix += L'\\';
    // Keep ordinary lists unchanged. Switch once repeated prefixes cost 4 MiB.
    constexpr size_t prefixBudget = 4 * 1024 * 1024;
    const size_t fullPathLimit = sharedPrefix && !prefix.empty()
        ? prefixBudget / sizeof(wchar_t) / prefix.size() : SIZE_MAX;
    size_t nameOffset = prefix.size();
    WIN32_FIND_DATAW data{};
    wil::unique_hfind search(FindFirstFileExW((prefix + L"*").c_str(),
        FindExInfoBasic, &data, FindExSearchNameMatch, nullptr, 0));
    if (!search) return {};

    do {
        if (m_ctx.directoryScanId != scanId || m_ctx.isShuttingDown) return {};
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !IsImageFile(data.cFileName)) continue;

        ULONGLONG key = 0;
        if (criteria == SortCriteria::ByDateModified || criteria == SortCriteria::ByDateCreated) {
            const auto& time = criteria == SortCriteria::ByDateCreated ? data.ftCreationTime : data.ftLastWriteTime;
            key = (static_cast<ULONGLONG>(time.dwHighDateTime) << 32) | time.dwLowDateTime;
        }
        else if (criteria == SortCriteria::ByExtension) {
            // Store the offset within the filename so removing a shared prefix is safe.
            key = PathFindExtensionW(data.cFileName) - data.cFileName;
        }
        else if (criteria == SortCriteria::ByFileSize) {
            key = (static_cast<ULONGLONG>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
        }
        if (foundFiles.size() == fullPathLimit) {
            for (auto& file : foundFiles) {
                if (m_ctx.directoryScanId != scanId || m_ctx.isShuttingDown) return {};
                // Rebuild the string so the old prefix capacity is released.
                file.path = file.path.substr(nameOffset);
            }
            nameOffset = 0;
        }
        foundFiles.push_back({ nameOffset ? prefix + data.cFileName : std::wstring(data.cFileName), key });
    } while (FindNextFileW(search.get(), &data));

    if (m_ctx.directoryScanId != scanId || m_ctx.isShuttingDown) return {};
    if (criteria == SortCriteria::Random) {
        LARGE_INTEGER seed{};
        QueryPerformanceCounter(&seed);
        std::minstd_rand rng(seed.LowPart);
        for (size_t n = foundFiles.size(); n > 1; --n) {
            if (m_ctx.directoryScanId != scanId || m_ctx.isShuttingDown) return {};
            std::swap(foundFiles[n - 1], foundFiles[std::uniform_int_distribution<size_t>(0, n - 1)(rng)]);
        }
    }
    else {
        // Abort the sequential sort without changing its ordering mid-comparison.
        struct Cancelled {};
        unsigned comparisons = 0;
        try {
            std::ranges::sort(foundFiles, [&](const FileInfo& a, const FileInfo& b) {
                if (++comparisons % 256 == 0 &&
                    (m_ctx.directoryScanId != scanId || m_ctx.isShuttingDown)) throw Cancelled{};
                int cmp = 0;
                if (criteria == SortCriteria::ByExtension) {
                    cmp = _wcsicmp(a.path.c_str() + nameOffset + a.sortKey, b.path.c_str() + nameOffset + b.sortKey);
                }
                else if (criteria != SortCriteria::ByName) {
                    cmp = (a.sortKey > b.sortKey) - (a.sortKey < b.sortKey);
                }
                // Break ties using natural filename order.
                if (cmp == 0) cmp = StrCmpLogicalW(a.path.c_str() + nameOffset, b.path.c_str() + nameOffset);
                return ascending ? cmp < 0 : cmp > 0;
            });
        } catch (const Cancelled&) { return {}; }
    }

    if (m_ctx.directoryScanId != scanId || m_ctx.isShuttingDown) return {};
    std::vector<std::wstring> result;
    result.reserve(foundFiles.size());
    for (auto& info : foundFiles) result.push_back(std::move(info.path));
    if (!nameOffset && sharedPrefix) *sharedPrefix = std::move(prefix);
    return result;
}

void ViewerApp::StartDirectoryScan() {
    if (m_ctx.currentDirectory.empty()) return;
    // A sort request invalidates only folder work, leaving the displayed image intact.
    std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
    const int scanId = ++m_ctx.directoryScanId;
    m_ctx.directoryScanPending = true;
    m_ctx.stagedImageFiles.clear();
    m_ctx.stagedDirectoryScanId = -1;
    auto failed = [this, scanId](HRESULT) noexcept {
        std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
        if (m_ctx.directoryScanId != scanId) return;
        m_ctx.directoryScanPending = false;
        if (!m_ctx.isShuttingDown) PostMessageW(m_ctx.hWnd, WM_APP_DIR_READY, 1, scanId);
    };
    try {
        m_ctx.pendingDirectoryScan = AppContext::DirectoryRequest{
            m_ctx.currentDirectory, scanId, m_ctx.currentSortCriteria, m_ctx.isSortAscending };
    } catch (...) { failed(E_OUTOFMEMORY); return; }
    if (m_ctx.directoryWorkerActive) return;
    m_ctx.directoryWorkerActive = true;
    m_ctx.RunBackgroundTask([this] {
        std::unique_lock guard(m_ctx.wicMutex);
        while (m_ctx.pendingDirectoryScan && !m_ctx.isShuttingDown) {
            auto request = std::move(*m_ctx.pendingDirectoryScan);
            m_ctx.pendingDirectoryScan.reset();
            guard.unlock();
            std::vector<std::wstring> files;
            std::wstring sharedPrefix;
            bool error = false;
            try {
                files = ScanDirectory(request.directory, request.id, request.criteria, request.ascending, &sharedPrefix);
            } catch (...) { error = true; }
            guard.lock();
            if (m_ctx.directoryScanId != request.id || m_ctx.isShuttingDown) continue;
            if (!error) {
                m_ctx.stagedImageFiles = std::move(files);
                m_ctx.stagedFilePrefix = std::move(sharedPrefix);
                m_ctx.stagedDirectoryScanId = request.id;
            }
            if (!PostMessageW(m_ctx.hWnd, WM_APP_DIR_READY, error, request.id) || error)
                m_ctx.directoryScanPending = false;
        }
        m_ctx.directoryWorkerActive = false;
    }, [this, failed](HRESULT hr) noexcept {
        std::lock_guard guard(m_ctx.wicMutex);
        m_ctx.directoryWorkerActive = false;
        m_ctx.pendingDirectoryScan.reset();
        failed(hr);
    });
}

void ViewerApp::OnImageReady(AppContext::ImageLoadStatus status, int seqId) {
    using Status = AppContext::ImageLoadStatus;
    if (!IsSequenceValid(seqId)) return;
    KillTimer(m_ctx.hWnd, LOADING_TIMER_ID);
    m_ctx.failedImageLoadSequence = -1;
    if (status != Status::Ready) {
        FinalizeImageLoad(false, -1);
        if (!IsSequenceValid(seqId)) return;
        if (status == Status::JobFailed) {
            MessageBoxW(m_ctx.hWnd, L"Could not load the image. There may not be enough memory or system resources.",
                L"Image Load Error", MB_OK | MB_ICONERROR);
        }
        else if (status == Status::HdrTooLarge) {
            MessageBoxW(m_ctx.hWnd,
                L"This HDR image is too large for the stb_image HDR loader safety limit.",
                L"HDR Image Too Large", MB_ICONWARNING);
        }
        else if (status == Status::CodecHelp) {
            ShowHeifCodecHelp(m_ctx.hWnd, PathFindExtensionW(m_ctx.loadingFilePath.c_str()));
        }
        else if (PathMatchSpecW(m_ctx.loadingFilePath.c_str(), CAMERA_RAW_FILE_PATTERNS)) {
            if (MessageBoxW(m_ctx.hWnd,
                L"Could not open this camera RAW file. Try installing or updating Microsoft's Raw Image Extension. "
                L"Support depends on the camera model and RAW settings.\n\nOpen Raw Image Extension in the Microsoft Store?",
                L"RAW Image Codec Help", MB_YESNO | MB_ICONINFORMATION) == IDYES) {
                ShellExecuteW(nullptr, L"open", L"ms-windows-store://pdp/?ProductId=9NCTDW2W1BH8", nullptr, nullptr, SW_SHOW);
            }
        }
        return;
    }

    std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
    if (!IsSequenceValid(seqId) || !m_ctx.completedImageLoad || m_ctx.completedImageLoad->sequence != seqId) return;
    auto result = std::move(*m_ctx.completedImageLoad);
    m_ctx.completedImageLoad.reset();

    // Offsets are measured from the center of the oriented, zoomed image.
    auto displayedSize = [this]() -> D2D1_SIZE_F {
        UINT width, height;
        if (!GetCurrentImageSize(&width, &height) || !width || !height) return {};
        if (m_ctx.rotationAngle == 90 || m_ctx.rotationAngle == 270) std::swap(width, height);
        return { width * m_ctx.zoomFactor, height * m_ctx.zoomFactor };
    };
    std::optional<D2D1_POINT_2F> center;
    if (m_ctx.preservePanBetweenImages && m_ctx.preserveZoomBetweenImages &&
        m_ctx.hasShownImage && !m_ctx.preserveView && !m_ctx.readingMode) {
        const auto size = displayedSize();
        if (size.width > 0 && size.height > 0) {
            center = D2D1_POINT_2F{
                std::clamp(0.5f - m_ctx.offsetX / size.width, 0.0f, 1.0f),
                std::clamp(0.5f - m_ctx.offsetY / size.height, 0.0f, 1.0f)
            };
        }
    }

    StopAnimationTimer();
    ResetFileImage();
    m_ctx.isAnimationPaused = false;
    m_ctx.rotationAngle = 0;
    m_ctx.isFlippedHorizontal = false;
    m_ctx.isDownscaled = result.downscaled;
    m_ctx.downscaleRatio = result.downscaleRatio;
    m_ctx.originalContainerFormat = result.containerFormat;

    if (result.converter) {
        m_ctx.wicConverter = result.converter;
        m_ctx.wicConverterOriginal = std::move(result.converter);
        m_ctx.rawFileData = std::move(result.rawData);
        m_ctx.wicStream = std::move(result.stream);
        m_ctx.originalWidth = result.width;
        m_ctx.originalHeight = result.height;
    }
    else if (!result.svgData.empty()) {
        m_ctx.svgData = std::move(result.svgData);
        m_ctx.isSvg = true;
        m_ctx.currentOrientation = 1;
        CreateDeviceResources();
    }
    else if (!result.frames.empty()) {
        const auto canvas = GetPacked32BitLayout(result.width, result.height);
        if (canvas.bytes == 0) {
            FinalizeImageLoad(false, -1);
            return;
        }

        bool animated = result.frames.size() > 1;
        if (m_ctx.originalContainerFormat == GUID_ContainerFormatTiff ||
            m_ctx.originalContainerFormat == GUID_ContainerFormatIco) {
            animated = false;
        }

        m_ctx.isAnimated = animated;
        m_ctx.animationFrameMetadata = std::move(result.frames);
        m_ctx.animationFrameDelays = std::move(result.delays);
        m_ctx.rawFileData = std::move(result.rawData);
        m_ctx.originalWidth = result.width;
        m_ctx.originalHeight = result.height;

        if (FAILED(CreateOwnedMemoryStream(m_ctx.wicFactory.Get(), m_ctx.rawFileData.ptr,
            static_cast<DWORD>(m_ctx.rawFileData.size()), &m_ctx.wicStream)) ||
            FAILED(m_ctx.wicFactory->CreateDecoderFromStream(m_ctx.wicStream.Get(), nullptr,
                WICDecodeMetadataCacheOnDemand, &m_ctx.animationDecoder))) {
            FinalizeImageLoad(false, -1);
            return;
        }

        m_ctx.lastCompositedFrame = -1;

        m_ctx.currentAnimationFrame = 0;
        if (m_ctx.startAtEnd && !animated) {
            m_ctx.currentAnimationFrame = static_cast<UINT>(m_ctx.animationFrameMetadata.size() - 1);
        }

        if (m_ctx.animationDecoder) {
            m_ctx.currentAnimatedConverter = GetCompositedAnimationFrame(m_ctx.currentAnimationFrame);
            m_ctx.wicConverter = m_ctx.currentAnimatedConverter;
            m_ctx.wicConverterOriginal = m_ctx.currentAnimatedConverter;
            if (!m_ctx.wicConverter && !m_ctx.animationCompositePending) {
                FinalizeImageLoad(false, -1);
                return;
            }
        }
    }

    if (!m_ctx.isSvg) {
        m_ctx.currentOrientation = result.orientation;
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
    if (m_ctx.pendingNavigationIndex >= 0)
        m_ctx.currentImageIndex = m_ctx.pendingNavigationIndex;
    else if (m_ctx.imageFiles.empty() || m_ctx.directoryScanPending)
        m_ctx.currentImageIndex = -1;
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
        if (center) {
            const auto size = displayedSize();
            m_ctx.offsetX = (0.5f - center->x) * size.width;
            m_ctx.offsetY = (0.5f - center->y) * size.height;
        }
    }
    m_ctx.startAtEnd = false;

    {
        std::lock_guard lock(m_ctx.ioState->mutex);
        m_ctx.ioState->originalFile = result.originalFile;
    }
    m_ctx.imageAttributes = result.attributes;
    m_ctx.lastWriteTime = result.attributes.ftLastWriteTime;
    m_ctx.imageProperties = {};
    m_ctx.isOsdCacheValid = false;
    if (result.bitsPerPixel) m_ctx.imageProperties.bitDepth = std::format(L"{}-bit", result.bitsPerPixel);
    if (result.dpiX > 0 && result.dpiY > 0) {
        m_ctx.imageProperties.dpi = std::format(L"{} x {} DPI", static_cast<int>(result.dpiX + .5), static_cast<int>(result.dpiY + .5));
    }
    ULARGE_INTEGER fileSize{};
    fileSize.HighPart = result.attributes.nFileSizeHigh;
    fileSize.LowPart = result.attributes.nFileSizeLow;
    SetImageTitleDetails(result.bitsPerPixel, static_cast<LONGLONG>(fileSize.QuadPart));

    // Scan the folder after the image is ready to display.
    if (m_ctx.imageFiles.empty() || m_ctx.directoryScanPending) {
        StartDirectoryScan();
    }
    else if (m_ctx.pendingNavigationIndex < 0) {
        // Directory is already cached, update currentImageIndex to dragged file
        const auto* entry = m_ctx.LoadingEntry();
        auto it = std::ranges::find_if(m_ctx.imageFiles,
            [&](const std::wstring& s) { return _wcsicmp(s.c_str(), entry) == 0; }
        );
        if (it != m_ctx.imageFiles.end()) {
            m_ctx.currentImageIndex = static_cast<int>(std::distance(m_ctx.imageFiles.begin(), it));
        }
        else {
            m_ctx.imageFiles.emplace_back(entry);
            m_ctx.currentImageIndex = static_cast<int>(m_ctx.imageFiles.size() - 1);
        }
    }
    if (m_ctx.isAnimated) StartAnimationTimer();
    InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
}

void ViewerApp::OnDirReady(int scanId) {
    {
        std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
        if (m_ctx.directoryScanId != scanId || m_ctx.stagedDirectoryScanId != scanId) return;
        m_ctx.imageFiles = std::move(m_ctx.stagedImageFiles);
        m_ctx.imageFilePrefix = std::move(m_ctx.stagedFilePrefix);
        const auto* entry = m_ctx.LoadingEntry();
        m_ctx.stagedDirectoryScanId = -1;
        m_ctx.directoryScanPending = false;
        const auto it = std::ranges::find_if(m_ctx.imageFiles, [&](const std::wstring& path) {
            return _wcsicmp(path.c_str(), entry) == 0;
        });
        m_ctx.currentImageIndex = it == m_ctx.imageFiles.end() ? -1 :
            static_cast<int>(std::distance(m_ctx.imageFiles.begin(), it));
        StartRandomOrderAtCurrentImage();
    }
    if (m_ctx.showImageCounter) InvalidateRect(m_ctx.hWnd, nullptr, FALSE);
}

void ViewerApp::ResetFileImage() {
    StopAnimationTimer();
    m_ctx.d2dBitmap = nullptr;
    m_ctx.detailBitmap = nullptr;
    CancelDetail();
    m_ctx.detailRect = {};
    m_ctx.detailFailed = false;
    KillTimer(m_ctx.hWnd, ANIMATION_COMPOSE_TIMER_ID);
    m_ctx.animationCompositePending = false;
    m_ctx.lastCompositedFrame = -1;
    m_ctx.animationD2DBitmap.Reset();
    m_ctx.currentAnimatedConverter = nullptr;
    m_ctx.wicConverter = nullptr;
    m_ctx.wicConverterOriginal = nullptr;
    m_ctx.animationDecoder = nullptr;
    m_ctx.wicStream = nullptr;
    m_ctx.rawFileData.clear();
    m_ctx.animationCanvas.Reset();
    std::vector<BYTE>().swap(m_ctx.animationCanvasPrev);
    std::vector<BYTE>().swap(m_ctx.animationScratch);
    std::vector<AppContext::AnimationFrameMetadata>().swap(m_ctx.animationFrameMetadata);
    std::vector<UINT>().swap(m_ctx.animationFrameDelays);
    m_ctx.svgDocument = nullptr;
    m_ctx.svgCreationAttempted = false;
    m_ctx.svgData.clear();
    m_ctx.isSvg = false;
    m_ctx.isAnimated = false;
    m_ctx.isAnimationPaused = false;
    m_ctx.currentAnimationFrame = 0;
    m_ctx.isDownscaled = false;
    m_ctx.downscaleRatio = 1.0f;
    m_ctx.originalWidth = 0;
    m_ctx.originalHeight = 0;
}

void ViewerApp::FinalizeImageLoad(bool success, int foundIndex) {
    m_ctx.isLoading = false;
    StopAnimationTimer();
    {
        std::lock_guard<std::recursive_mutex> lock(m_ctx.wicMutex);
        ResetFileImage();
    }

    if (success) {
        m_ctx.currentImageIndex = foundIndex;
        UpdateWindowTitle();
        CenterImage(true);
    }
    else {
        m_ctx.currentImageIndex = -1;
        m_ctx.imageTitleDetails.clear();
        SetWindowTextW(m_ctx.hWnd, L"Minimal Image Viewer v" MIV_VERSION);
        CenterImage(true);
    }
}

void ViewerApp::CleanupLoadingThread() {
    InvalidateImageLoad();
    StopAnimationTimer();
}

ComPtr<IWICBitmapSource> ViewerApp::GetCompositedAnimationFrame(UINT targetIndex) {
    const bool wasPending = m_ctx.animationCompositePending;
    m_ctx.animationCompositePending = false;
    if (!m_ctx.animationDecoder || targetIndex >= m_ctx.animationFrameMetadata.size()) return nullptr;
    if (!wasPending && m_ctx.lastCompositedFrame == static_cast<int>(targetIndex)) {
        return m_ctx.currentAnimatedConverter;
    }

    const UINT canvasWidth = m_ctx.originalWidth;
    const UINT canvasHeight = m_ctx.originalHeight;
    const auto canvas = GetPacked32BitLayout(canvasWidth, canvasHeight);
    if (!canvas.bytes) return nullptr;

    const bool restart = m_ctx.lastCompositedFrame < 0 || targetIndex < static_cast<UINT>(m_ctx.lastCompositedFrame);
    const UINT startIndex = restart ? 0 : m_ctx.lastCompositedFrame + 1;
    // A multi-frame seek can yield. Keep the displayed bitmap intact until replay finishes.
    auto& bitmap = m_ctx.animationCanvas;
    if (!bitmap || (targetIndex > startIndex && bitmap.Get() == m_ctx.currentAnimatedConverter.Get())) {
        ComPtr<IWICBitmap> next;
        const HRESULT hr = restart ?
            m_ctx.wicFactory->CreateBitmap(canvasWidth, canvasHeight, GUID_WICPixelFormat32bppPBGRA,
                WICBitmapCacheOnLoad, &next) :
            m_ctx.wicFactory->CreateBitmapFromSource(bitmap.Get(), WICBitmapCacheOnLoad, &next);
        if (FAILED(hr)) return nullptr;
        bitmap = std::move(next);
    }

    // Yield between batches during backward seeks. Never replay an entire
    // animation in one UI callback. A single WIC decode is not preemptible.
    constexpr UINT maxFramesPerBatch = 4;
    constexpr UINT scratchBudget = 128 * 1024;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(8);
    auto fail = [&]() -> ComPtr<IWICBitmapSource> {
        // Disposal or blending may already have changed the canvas.
        m_ctx.lastCompositedFrame = -1;
        return nullptr;
    };
    ComPtr<IWICBitmapLock> lock;
    UINT pitch = 0, bytes = 0;
    BYTE* pixels = nullptr;
    if (FAILED(bitmap->Lock(nullptr, WICBitmapLockRead | WICBitmapLockWrite, &lock)) ||
        FAILED(lock->GetStride(&pitch)) || pitch != canvas.stride ||
        FAILED(lock->GetDataPointer(&bytes, &pixels)) || bytes < canvas.bytes) return fail();
    if (restart) memset(pixels, 0, canvas.bytes);

    // GIF frame bounds are validated against the canvas at load time.
    auto transferPrevious = [&](const AppContext::AnimationFrameMetadata& frame, bool save) {
        const UINT rowBytes = frame.width * 4;
        const size_t size = static_cast<size_t>(rowBytes) * frame.height;
        auto& previous = m_ctx.animationCanvasPrev;
        if (save) {
            // Discard the old backup before growing, without vector growth beyond the rectangle.
            if (size > previous.capacity()) std::vector<BYTE>().swap(previous);
            previous.resize(size);
        }
        else if (previous.size() != size) return false;
        for (UINT y = 0; y < frame.height; ++y) {
            BYTE* row = pixels + (frame.top + y) * pitch + frame.left * 4;
            BYTE* stored = previous.data() + y * rowBytes;
            if (save) memcpy(stored, row, rowBytes);
            else memcpy(row, stored, rowBytes);
        }
        return true;
    };
    try {
        for (UINT i = startIndex; i <= targetIndex; ++i) {
            if (i > 0) {
                const auto& prevMeta = m_ctx.animationFrameMetadata[i - 1];
                if (prevMeta.disposal == 2 && prevMeta.left < canvasWidth && prevMeta.top < canvasHeight) {
                    const UINT rows = std::min(prevMeta.height, canvasHeight - prevMeta.top);
                    const UINT rowBytes = std::min(prevMeta.width, canvasWidth - prevMeta.left) * 4;
                    for (UINT y = 0; y < rows; ++y) {
                        BYTE* dest = pixels + (prevMeta.top + y) * pitch + prevMeta.left * 4;
                        memset(dest, 0, rowBytes);
                    }
                }
                else if (prevMeta.disposal == 3 && !transferPrevious(prevMeta, false)) return fail();
            }

            const auto& meta = m_ctx.animationFrameMetadata[i];
            // Looping clears the canvas, so the last frame is never restored.
            if (meta.disposal == 3 && i + 1 < m_ctx.animationFrameMetadata.size())
                transferPrevious(meta, true);

            if (meta.left < canvasWidth && meta.top < canvasHeight) {
                ComPtr<IWICBitmapFrameDecode> frame;
                if (FAILED(m_ctx.animationDecoder->GetFrame(i, &frame))) return fail();
                const auto converter = ConvertToFormat(m_ctx.wicFactory.Get(), frame.Get());
                if (!converter) return fail();

                const UINT rows = std::min(meta.height, canvasHeight - meta.top);
                const UINT columns = std::min(meta.width, canvasWidth - meta.left);
                if (!GetPacked32BitLayout(meta.width, meta.height).bytes) return fail();
                const UINT stride = columns * 4;
                // Reuse a small strip instead of allocating a full decoded frame.
                const UINT stripRows = std::min(rows, std::max(1u, std::min(64u, scratchBudget / stride)));
                m_ctx.animationScratch.resize(static_cast<size_t>(stride) * stripRows);
                for (UINT top = 0; top < rows; top += stripRows) {
                    const UINT count = std::min(stripRows, rows - top);
                    const WICRect rect = { 0, static_cast<INT>(top), static_cast<INT>(columns), static_cast<INT>(count) };
                    if (FAILED(converter->CopyPixels(&rect, stride, stride * count, m_ctx.animationScratch.data()))) return fail();
                    for (UINT y = 0; y < count; ++y) {
                        BYTE* dest = pixels + (meta.top + top + y) * pitch + meta.left * 4;
                        const BYTE* src = m_ctx.animationScratch.data() + y * stride;
                        for (UINT x = 0; x < stride; x += 4) {
                            const BYTE alpha = src[x + 3];
                            if (alpha == 255) {
                                memcpy(dest + x, src + x, 4);
                            }
                            else if (alpha > 0) {
                                const BYTE inv = 255 - alpha;
                                dest[x] = src[x] + (dest[x] * inv) / 255;
                                dest[x + 1] = src[x + 1] + (dest[x + 1] * inv) / 255;
                                dest[x + 2] = src[x + 2] + (dest[x + 2] * inv) / 255;
                                dest[x + 3] = alpha + (dest[x + 3] * inv) / 255;
                            }
                        }
                    }
                }
            }
            m_ctx.lastCompositedFrame = static_cast<int>(i);
            if (i < targetIndex && (i - startIndex + 1 >= maxFramesPerBatch || std::chrono::steady_clock::now() >= deadline)) {
                m_ctx.animationCompositePending = true;
                return nullptr;
            }
        }
    }
    catch (const std::bad_alloc&) {
        return fail();
    }

    // A seek can change any pixel. Ordinary playback changes only the disposed
    // rectangle and the incoming frame. Render recreates the bitmap if upload fails.
    if (m_ctx.animationD2DBitmap) {
        D2D1_RECT_U dirty{0, 0, canvasWidth, canvasHeight};
        if (!restart && !wasPending && startIndex == targetIndex) {
            const auto& frame = m_ctx.animationFrameMetadata[targetIndex];
            dirty = {frame.left, frame.top, frame.left + frame.width, frame.top + frame.height};
            const auto& prev = m_ctx.animationFrameMetadata[targetIndex - 1];
            if (prev.disposal == 2 || prev.disposal == 3) {
                dirty.left = std::min(dirty.left, prev.left);
                dirty.top = std::min(dirty.top, prev.top);
                dirty.right = std::max(dirty.right, prev.left + prev.width);
                dirty.bottom = std::max(dirty.bottom, prev.top + prev.height);
            }
        }
        if (FAILED(m_ctx.animationD2DBitmap->CopyFromMemory(&dirty,
            pixels + dirty.top * pitch + dirty.left * 4, pitch))) m_ctx.animationD2DBitmap.Reset();
    }
    return bitmap;
}
