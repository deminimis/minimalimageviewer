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
    {
        DecodedPixels pixels(static_cast<BYTE*>(std::malloc(18)), std::free);
        Check(pixels != nullptr, "RGB allocation");
        for (BYTE i = 0; i < 18; ++i) pixels.get()[i] = i;
        auto source = Microsoft::WRL::Make<DecodedBitmapSource>(std::move(pixels), 3u, 2u, 3u);
        BYTE dest[10]{};
        const WICRect crop{1, 0, 1, 2};
        const BYTE expected[] = {3, 4, 5, 0, 0, 0, 0, 12, 13, 14};
        Check(source && SUCCEEDED(source->CopyPixels(&crop, 7, sizeof(dest), dest)) &&
            !memcmp(dest, expected, sizeof(dest)), "RGB crop respects padded destination stride");
        const WICRect outside{INT_MAX, 0, 1, 1};
        Check(FAILED(source->CopyPixels(&outside, 7, sizeof(dest), dest)) &&
            FAILED(source->CopyPixels(&crop, 7, sizeof(dest) - 1, dest)) &&
            FAILED(source->CopyPixels(&crop, 2, sizeof(dest), dest)) &&
            FAILED(source->CopyPixels(&crop, UINT_MAX, sizeof(dest), dest)), "invalid pixel layouts rejected");
    }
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
    snapshot.source = bitmap;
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

    auto load = [&](const std::filesystem::path& path, bool accepted) {
        app.LoadImageFromFile(path.wstring());
        const auto deadline = GetTickCount64() + 10000;
        MSG message{};
        while (!PeekMessageW(&message, ctx.hWnd, WM_APP_IMAGE_READY, WM_APP_IMAGE_READY, PM_REMOVE)) {
            Check(GetTickCount64() < deadline, "image load timed out"); Sleep(1);
        }
        Check((message.wParam == static_cast<WPARAM>(AppContext::ImageLoadStatus::Ready)) == accepted, "image load result");
        while (ctx.activeBackgroundThreads) Sleep(1);
    };
    {
        auto custom = [&](const wchar_t* name, const std::vector<BYTE>& bytes) {
            const auto path = folder / name;
            { std::ofstream output(path, std::ios::binary); output.write(reinterpret_cast<const char*>(bytes.data()), bytes.size()); }
            load(path, true);
            const auto& result = ctx.completedImageLoad.value();
            Check(result.converter && result.rawData.empty() && std::filesystem::remove(path), "custom source owns pixels");
            return result.converter;
        };
        auto rgb = custom(L"tiny.pnm", {'P','6','\n','1',' ','1','\n','2','5','5','\n',10,20,30});
        auto rgba = custom(L"tiny.qoi", {'q','o','i','f',0,0,0,1,0,0,0,1,4,0,0xff,255,0,0,128,0,0,0,0,0,0,0,1});
        load(png, true);
        BYTE out[4]{};
        Check(SUCCEEDED(rgb->CopyPixels(nullptr, 4, 4, out)) && out[0] == 30 && out[1] == 20 &&
            out[2] == 10 && out[3] == 255, "RGB survives navigation");
        Check(SUCCEEDED(rgba->CopyPixels(nullptr, 4, 4, out)) && !out[0] && !out[1] &&
            out[2] == 128 && out[3] == 128, "QOI premultiplied alpha survives navigation");
    }
    {
        const auto& still = ctx.completedImageLoad.value();
        Check(still.converter && !still.stream && still.rawData.empty(), "cached PNG releases compressed data");
        Check(std::filesystem::remove(png), "cached PNG is unlocked");
        BYTE actual[4]{};
        Check(SUCCEEDED(still.converter->CopyPixels(nullptr, 4, 4, actual)) &&
            std::equal(std::begin(pixel), std::end(pixel), actual), "cached pixels survive file removal");
    }
    const auto gif = folder / L"animation.gif";
    auto loadGif = [&](UINT width, UINT height, unsigned frames, bool accepted) {
        std::vector<BYTE> data = {'G','I','F','8','9','a', BYTE(width),BYTE(width>>8),BYTE(height),BYTE(height>>8),0x80,0,0,0,0,0,255,255,255};
        const BYTE frame[] = {0x21,0xf9,4,0,10,0,0,0,0x2c,0,0,0,0,1,0,1,0,0,2,2,0x44,1,0};
        for (unsigned i = 0; i < frames; ++i) data.insert(data.end(), std::begin(frame), std::end(frame));
        data.push_back(0x3b);
        { std::ofstream output(gif, std::ios::binary); output.write(reinterpret_cast<const char*>(data.data()), data.size()); }
        load(gif, accepted);
        if (accepted) Check(!ctx.completedImageLoad.value().rawData.empty(), "animation retains compressed data");
    };
    loadGif(1, 1, 2, true);
    loadGif(1, 1, ImageLimits::GifFrames, true);
    loadGif(1, 1, ImageLimits::GifFrames + 1, false);
    loadGif(8192, 8192, 3, true);
    loadGif(8192, 8192, 5, false);
    // A white pixel, two overlapping restore-previous frames, then clear-to-background.
    {
        std::vector<BYTE> data = {'G','I','F','8','9','a',5,0,4,0,0x80,0,0,0,0,0,255,255,255};
        auto frame = [&](BYTE x, BYTE y, BYTE disposal, bool square = false) {
            const BYTE side = square ? 2 : 1;
            data.insert(data.end(), {0x21,0xf9,4,BYTE(disposal << 2),10,0,0,0,
                0x2c,x,0,y,0,side,0,side,0,0,2});
            if (square) data.insert(data.end(), {4,0x04,0x41,0x10,0x05,0});
            else data.insert(data.end(), {2,0x4c,1,0});
        };
        frame(1,1,1); frame(1,1,3,true); frame(2,2,3); frame(4,3,2);
        frame(0,0,1); frame(1,0,1); frame(2,0,1); frame(3,0,1);
        data.push_back(0x3b);
        { std::ofstream output(gif, std::ios::binary); output.write(reinterpret_cast<const char*>(data.data()), data.size()); }
        load(gif, true);
        auto& result = ctx.completedImageLoad.value();
        ctx.originalWidth = result.width;
        ctx.originalHeight = result.height;
        ctx.animationFrameMetadata = result.frames;
        ctx.isAnimated = true;
        ctx.isLoading = false;
        Check(SUCCEEDED(CreateOwnedMemoryStream(ctx.wicFactory.Get(), result.rawData.ptr,
            static_cast<DWORD>(result.rawData.size()), &ctx.wicStream)) &&
            SUCCEEDED(ctx.wicFactory->CreateDecoderFromStream(ctx.wicStream.Get(), nullptr,
                WICDecodeMetadataCacheOnDemand, &ctx.animationDecoder)), "GIF playback decoder");
        auto show = [&](UINT index) {
            auto source = app.GetCompositedAnimationFrame(index);
            Check(source != nullptr, "composited GIF frame");
            ctx.currentAnimatedConverter = source;
        };
        auto checkPixels = [&](IWICBitmapSource* source, const char* expected) {
            UINT pixels[20]{};
            Check(source && SUCCEEDED(source->CopyPixels(nullptr, 20, sizeof(pixels),
                reinterpret_cast<BYTE*>(pixels))), "read GIF pixels");
            for (int i = 0; i < 20; ++i)
                Check(pixels[i] == (expected[i] == 'W' ? 0xffffffffu : expected[i] == 'B' ? 0xff000000u : 0u),
                    "GIF disposal pixels");
        };
        show(0);
        // Render into WIC so the test can inspect the retained Direct2D bitmap.
        ComPtr<ID2D1Factory> factory;
        ComPtr<IWICBitmap> output;
        ComPtr<ID2D1RenderTarget> target;
        Check(SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf())) &&
            SUCCEEDED(ctx.wicFactory->CreateBitmap(5, 4, GUID_WICPixelFormat32bppPBGRA,
                WICBitmapCacheOnLoad, &output)) &&
            SUCCEEDED(factory->CreateWicBitmapRenderTarget(output.Get(),
                D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                    D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                    96, 96), &target)), "GIF render target");
        auto props = D2D1::BitmapProperties(target->GetPixelFormat(), 96, 96);
        Check(SUCCEEDED(target->CreateBitmapFromWicBitmap(ctx.currentAnimatedConverter.Get(),
            &props, &ctx.animationD2DBitmap)), "initial GIF bitmap");
        auto retained = ctx.animationD2DBitmap;
        auto checkRendered = [&](const char* expected) {
            Check(ctx.animationD2DBitmap.Get() == retained.Get(), "reuse GIF bitmap");
            target->BeginDraw();
            target->Clear(D2D1::ColorF(0.f, 0.f, 0.f, 0.f));
            target->DrawBitmap(retained.Get());
            Check(SUCCEEDED(target->EndDraw()), "draw GIF bitmap");
            checkPixels(output.Get(), expected);
        };
        auto frozen = app.CaptureExportSnapshot();
        auto* canvas = ctx.animationCanvas.Get();
        show(1);
        Check(canvas == ctx.animationCanvas.Get() && ctx.animationCanvasPrev.size() == 16, "reuse canvas and save 2x2");
        checkPixels(canvas, "....." ".BB.." ".BB.." ".....");
        checkRendered("....." ".BB.." ".BB.." ".....");
        checkPixels(frozen.source.Get(), "....." ".W..." "....." ".....");
        show(2);
        checkPixels(canvas, "....." ".W..." "..W.." ".....");
        checkRendered("....." ".W..." "..W.." ".....");
        show(3);
        checkPixels(canvas, "....." ".W..." "....." "....W");
        for (UINT i = 4; i <= 7; ++i) show(i);
        Check(!app.GetCompositedAnimationFrame(6) && ctx.animationCompositePending, "yield on backward seek");
        checkPixels(ctx.currentAnimatedConverter.Get(), "WWWW." ".W..." "....." ".....");
        checkRendered("WWWW." ".W..." "....." ".....");
        while (ctx.animationCompositePending) {
            auto source = app.GetCompositedAnimationFrame(6);
            if (source) ctx.currentAnimatedConverter = source;
        }
        checkPixels(ctx.currentAnimatedConverter.Get(), "WWW.." ".W..." "....." ".....");
        checkRendered("WWW.." ".W..." "....." ".....");
        show(0);
        checkPixels(ctx.currentAnimatedConverter.Get(), "....." ".W..." "....." ".....");
        checkRendered("....." ".W..." "....." ".....");
        app.ResetFileImage();
        Check(!ctx.animationD2DBitmap, "release GIF bitmap on reset");
    }
    app.InvalidateImageLoad();
    ctx.wicConverterOriginal.Reset(); ctx.completedImageLoad.reset();
    std::filesystem::remove_all(folder);
    DestroyWindow(ctx.hWnd); ctx.hWnd = nullptr;
    std::puts("Operation budget regressions passed.");
}
