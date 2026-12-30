#include "../src/image_io.cpp"
#include <cstdio>
#include <cstdlib>
#include <fstream>

static void Check(bool ok, const char* message) {
    if (!ok) { std::fprintf(stderr, "%s\n", message); std::exit(1); }
}
static bool Svg(const std::string& text) {
    FastByteBuffer bytes;
    bytes.allocate(text.size());
    memcpy(bytes.data(), text.data(), text.size());
    return ValidateSvg(bytes);
}
static std::string Data(const std::vector<BYTE>& bytes) {
    DWORD size = 0;
    Check(CryptBinaryToStringA(bytes.data(), static_cast<DWORD>(bytes.size()), CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF,
        nullptr, &size), "base64 size");
    std::string result(size, '\0');
    Check(CryptBinaryToStringA(bytes.data(), static_cast<DWORD>(bytes.size()), CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF,
        result.data(), &size), "base64");
    result.resize(size);
    return result;
}
static ImageIoResult WaitExport(ViewerApp& app) {
    auto& ctx = app.GetContext();
    const auto deadline = GetTickCount64() + 10000;
    for (;;) {
        { std::lock_guard lock(ctx.ioState->mutex);
          if (ctx.ioState->results[2]) {
              auto result = std::move(*ctx.ioState->results[2]);
              ctx.ioState->results[2].reset(); ctx.ioBusy[2] = false;
              return result;
          } }
        Check(GetTickCount64() < deadline, "export timed out"); Sleep(1);
    }
}
int wmain() {
    Check(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)), "COM");
    wil::unique_couninitialize_call cleanup;
    Check(!ImageLimits::Fits(UINT_MAX, UINT_MAX, UINT64_MAX), "WIC signed dimension bound");
    Check(!ImageLimits::Fits(0, 1, 100), "zero size");
    Check(ImageLimits::Fits(8192, 8192, ImageLimits::ExportPixels), "export boundary");
    Check(!ImageLimits::Fits(8193, 8192, ImageLimits::ExportPixels), "export over boundary");
    Check(ImageLimits::FitsDecoded(4096, 4096, 128, ImageLimits::ExportPixels), "128-bit memory boundary");
    Check(!ImageLimits::FitsDecoded(4097, 4096, 128, ImageLimits::ExportPixels), "128-bit memory excess");
    Check(!ImageLimits::FitsDecoded(1, 1, 0, ImageLimits::ExportPixels), "unknown format budget");
    Check(ImageLimits::Aspect(UINT_MAX, UINT_MAX, 1) > UINT_MAX, "aspect must not narrow");
    uint64_t budget = 12;
    Check(ImageLimits::Charge(3, 4, 12, budget) && budget == 0 &&
        !ImageLimits::Charge(1, 1, 12, budget), "aggregate exact boundary");

    const std::string root = "<svg xmlns='http://www.w3.org/2000/svg'>";
    Check(Svg(root + "<defs><linearGradient id='g'><stop offset='0' stop-color='red'/></linearGradient></defs><path fill='url(#g)' d='M0 0L10 10Z'/></svg>"), "ordinary vector/gradient");
    Check(!Svg(root + "<use href='#x'/></svg>"), "instancing expansion");
    Check(!Svg(root + "<clipPath id='x'><rect clip-path='url(#x)'/></clipPath></svg>"), "cyclic clipping");
    Check(!Svg(root + "<linearGradient href='#g'/></svg>"), "inheritance chain");
    std::string shapes;
    for (int i = 0; i < 4095; ++i) shapes += "<rect/>";
    Check(Svg(root + shapes + "</svg>"), "element boundary");
    Check(!Svg(root + shapes + "<rect/></svg>"), "element excess");
    std::string nested;
    for (int i = 0; i < 40; ++i) nested += "<g>";
    Check(!Svg(root + nested + "</svg>"), "depth bound");
    Check(!Svg(root + "<path d='" + std::string(262145, '0') + "'/></svg>"), "geometry work bound");
    Check(!Svg(root + "<text>" + std::string(262145, 'a') + "</text></svg>"), "text work bound");
    Check(!Svg(root + "<image href='file:///C:/huge.png'/></svg>"), "external image");
    Check(!Svg(root + "<image href='data:image/svg+xml;base64,PHN2Zy8+'/></svg>"), "nested SVG");

    ViewerApp app;
    auto& ctx = app.GetContext();
    ctx.hWnd = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);
    Check(ctx.hWnd != nullptr, "message window");
    Check(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&ctx.wicFactory))), "WIC");
    const auto folder = std::filesystem::temp_directory_path() / (L"miv-budgets-" + std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directory(folder);
    const BYTE pixel[] = {0,0,255,255};
    ComPtr<IWICBitmap> bitmap;
    Check(SUCCEEDED(ctx.wicFactory->CreateBitmapFromMemory(1, 1, GUID_WICPixelFormat32bppPBGRA, 4, 4, const_cast<BYTE*>(pixel), &bitmap)), "bitmap");
    const auto png = folder / L"small.png";
    ExportSnapshot snapshot;
    snapshot.source = bitmap; snapshot.sourceWidth = 1; snapshot.sourceHeight = 1;
    Check(app.StartExport(snapshot, png.wstring(), GUID_ContainerFormatPng, false), "PNG fixture submit");
    Check(SUCCEEDED(WaitExport(app).hr), "PNG fixture");
    std::ifstream input(png, std::ios::binary);
    std::vector<BYTE> bytes((std::istreambuf_iterator<char>(input)), {});
    input.close();
    Check(ImageLimits::ClipboardPng(bytes.data(), bytes.size()), "clipboard PNG");
    Check(!ImageLimits::ClipboardPng(bytes.data(), 32), "truncated clipboard PNG");
    Check(!ImageLimits::ClipboardPng(bytes.data(), ImageLimits::ClipboardBytes + 1), "clipboard byte bound before access");
    const auto embedded = "<image href='data:image/png;base64," + Data(bytes) + "'/>";
    Check(Svg(root + embedded + "</svg>"), "embedded PNG");
    uint64_t rasterBudget = 1;
    const auto base64 = Data(bytes);
    const auto uri = L"data:image/png;base64," + std::wstring(base64.begin(), base64.end());
    Check(ValidateSvgRaster(uri.c_str(), ctx.wicFactory.Get(), rasterBudget) && rasterBudget == 0 &&
        !ValidateSvgRaster(uri.c_str(), ctx.wicFactory.Get(), rasterBudget), "aggregate raster budget");
    std::string images;
    for (int i = 0; i < 65; ++i) images += embedded;
    Check(!Svg(root + images + "</svg>"), "embedded count bound");
    bytes[16] = 0; bytes[17] = 1; bytes[18] = 0; bytes[19] = 0;
    bytes[20] = 0; bytes[21] = 1; bytes[22] = 0; bytes[23] = 0;
    Check(!Svg(root + "<image href='data:image/png;base64," + Data(bytes) + "'/></svg>"), "embedded huge dimensions");
    Check(!ImageLimits::ClipboardPng(bytes.data(), bytes.size()), "clipboard decompression bomb");
    bytes[0] = 0;
    Check(!ImageLimits::ClipboardPng(bytes.data(), bytes.size()), "clipboard signature");

    const auto destination = folder / L"existing.png";
    std::filesystem::copy_file(png, destination);
    for (const auto size : { std::pair{UINT_MAX, 1u}, std::pair{8193u, 8192u}, std::pair{1u, 0u} }) {
        Check(app.StartExport(snapshot, destination.wstring(), GUID_ContainerFormatPng, false, size.first, size.second), "export submit");
        Check(FAILED(WaitExport(app).hr), "oversized export rejected");
        Check(std::filesystem::file_size(destination) == std::filesystem::file_size(png), "existing output preserved");
    }
    Check(app.StartExport(snapshot, destination.wstring(), GUID_ContainerFormatPng, false, 2, 3), "normal export submit");
    Check(SUCCEEDED(WaitExport(app).hr), "normal export");
    float widePixel[4] = {1, 0, 0, 1};
    ComPtr<IWICBitmap> wideBitmap;
    Check(SUCCEEDED(ctx.wicFactory->CreateBitmapFromMemory(1, 1, GUID_WICPixelFormat128bppRGBAFloat,
        sizeof(widePixel), sizeof(widePixel), reinterpret_cast<BYTE*>(widePixel), &wideBitmap)), "wide-pixel fixture");
    auto wideSnapshot = snapshot;
    wideSnapshot.source = wideBitmap;
    Check(app.StartExport(wideSnapshot, destination.wstring(), GUID_ContainerFormatPng, false, 8192, 8192), "wide resize submit");
    Check(WaitExport(app).hr == E_OUTOFMEMORY, "wide resize memory budget before scaling");

    const auto gif = folder / L"animation.gif";
    auto loadGif = [&](UINT width, UINT height, unsigned frames, bool accepted) {
        std::vector<BYTE> data = {'G','I','F','8','9','a', BYTE(width),BYTE(width>>8),BYTE(height),BYTE(height>>8),0x80,0,0,0,0,0,255,255,255};
        const BYTE frame[] = {0x21,0xf9,4,0,10,0,0,0,0x2c,0,0,0,0,1,0,1,0,0,2,2,0x44,1,0};
        for (unsigned i = 0; i < frames; ++i) data.insert(data.end(), std::begin(frame), std::end(frame));
        data.push_back(0x3b);
        { std::ofstream output(gif, std::ios::binary); output.write(reinterpret_cast<const char*>(data.data()), data.size()); }
        app.LoadImageFromFile(gif.wstring());
        const auto deadline = GetTickCount64() + 10000;
        MSG message{};
        while (!PeekMessageW(&message, ctx.hWnd, WM_APP_IMAGE_READY, WM_APP_IMAGE_READY, PM_REMOVE)) {
            Check(GetTickCount64() < deadline, "GIF load timed out"); Sleep(1);
        }
        Check((message.wParam == static_cast<WPARAM>(AppContext::ImageLoadStatus::Ready)) == accepted, "GIF budget result");
        while (ctx.activeBackgroundThreads) Sleep(1);
    };
    loadGif(1, 1, 2, true);
    loadGif(1, 1, ImageLimits::GifFrames, true);
    loadGif(1, 1, ImageLimits::GifFrames + 1, false);
    loadGif(8192, 8192, 3, true);
    loadGif(8192, 8192, 5, false);
    app.InvalidateImageLoad();
    ctx.wicConverterOriginal.Reset(); ctx.completedImageLoad.reset();
    std::filesystem::remove_all(folder);
    DestroyWindow(ctx.hWnd); ctx.hWnd = nullptr;
    std::puts("Operation budget regressions passed.");
}
