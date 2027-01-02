#include "viewer.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>

static const char* failStage = nullptr;
static HRESULT injectedError = E_FAIL;
static bool failDeviceCreation = false;
static unsigned presents = 0;
static bool hit = false;

template<class F> static HRESULT Inject(const char* stage, F&& call) {
    const std::string_view name(stage);
    const bool fail = (failStage && name == failStage) ||
        (failDeviceCreation && name.find("D3D11CreateDevice") != name.npos);
    if (name.find(":Present:") != name.npos) ++presents;
    // Balance BeginDraw even when simulating a failed EndDraw.
    if (name.find(":EndDraw:") != name.npos) {
        const HRESULT hr = call();
        if (fail) { hit = true; return injectedError; }
        return hr;
    }
    if (fail) { hit = true; return injectedError; }
    return call();
}
#include "image_drawing.cpp"
#include "ui_handlers.cpp"
#include "stages.h"

static void Check(bool value, const char* message) {
    if (!value) { std::fprintf(stderr, "%s (%s)\n", message, failStage ? failStage : "normal"); std::exit(1); }
}
static void Empty(const AppContext& ctx) {
    Check(!ctx.renderTarget && !ctx.swapChain && !ctx.textBrush && !ctx.textFormat &&
        !ctx.cropRectBrush && !ctx.fadeBrush && !ctx.checkerboardBrush && !ctx.svgDocument &&
        !ctx.d2dBitmap && !ctx.animationD2DBitmap && !ctx.detailBitmap && !ctx.osdLayout,
        "device resource set fully discarded");
}
static void Ready(ViewerApp& app) {
    failStage = nullptr;
    app.CreateDeviceResources();
    const auto& ctx = app.GetContext();
    Check(ctx.renderTarget && ctx.swapChain && ctx.textBrush && ctx.textFormat &&
        ctx.cropRectBrush && ctx.fadeBrush, "complete resource set recreated");
    ComPtr<ID2D1Image> target;
    ctx.renderTarget->GetTarget(&target);
    Check(target != nullptr, "swap chain target bound");
}

int wmain() {
    Check(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)), "COM");
    wil::unique_couninitialize_call com;
    ViewerApp app;
    auto& ctx = app.GetContext();
    ctx.hWnd = CreateWindowExW(0, L"STATIC", L"GPU recovery test", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
        0, 0, 640, 480, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    Check(ctx.hWnd != nullptr, "test window");
    Check(SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,
        IID_PPV_ARGS(&ctx.d2dFactory))), "D2D factory");
    Check(SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
        reinterpret_cast<IUnknown**>(ctx.writeFactory.GetAddressOf()))), "text factory");
    Ready(app);
    app.DiscardDeviceResources();
    failDeviceCreation = true;
    app.CreateDeviceResources();
    Empty(ctx);
    failDeviceCreation = false;
    Ready(app);

    unsigned tested = 0;
    // Each core creation HRESULT, including a hardware failure followed by WARP.
    for (const char* stage : stages) {
        const std::string_view name(stage);
        if (name.find("image_drawing.cpp:") != 0) continue;
        if (name.find(":CreateSvgDocument:") != name.npos) break;
        if (name.find("D3D11CreateDevice:1") != name.npos) continue; // WARP is conditional
        app.DiscardDeviceResources();
        failStage = stage; hit = false;
        app.CreateDeviceResources();
        Check(hit, "setup fault reached");
        if (name.find("D3D11CreateDevice") == name.npos) Empty(ctx);
        else Check(ctx.renderTarget != nullptr, "hardware failure falls back to WARP");
        ++tested;
        Ready(app);
    }

    // Device loss while uploading optional resources must also trigger recovery.
    Check(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&ctx.wicFactory))), "WIC factory");
    ComPtr<IWICBitmap> source;
    Check(SUCCEEDED(ctx.wicFactory->CreateBitmap(1, 1, GUID_WICPixelFormat32bppPBGRA,
        WICBitmapCacheOnLoad, &source)), "CPU bitmap");
    const char svg[] = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"10\" height=\"10\"/>";
    unsigned bitmapUpload = 0;
    unsigned bitmapCreation = 0;
    for (const char* stage : stages) {
        const std::string_view name(stage);
        const bool svgUpload = name.find(":CreateSvgDocument:") != name.npos;
        // The checkerboard and detail uploads are the two CreateBitmap calls.
        // Count just those calls so adding a setup step cannot renumber them.
        const bool createBitmap = name.find(":CreateBitmap:") != name.npos;
        const bool checkerBitmap = createBitmap && bitmapCreation++ == 0;
        const bool checkerBrush = name.find(":CreateBitmapBrush:") != name.npos;
        const bool detail = createBitmap && !checkerBitmap;
        const bool bitmap = name.find(":CreateBitmapFromWicBitmap:") != name.npos;
        if (!svgUpload && !checkerBitmap && !checkerBrush && !detail && !bitmap) continue;
        Ready(app);
        ctx.isSvg = svgUpload;
        if (svgUpload) {
            auto loadSvg = [&] {
                ctx.isSvg = true;
                ctx.svgData.allocate(sizeof(svg) - 1);
                std::memcpy(ctx.svgData.data(), svg, sizeof(svg) - 1);
            };
            loadSvg();
            failStage = stage; hit = false; injectedError = E_FAIL;
            app.CreateDeviceResources();
            Check(hit && !ctx.svgDocument, "SVG creation failed");
            hit = false;
            app.Render();
            app.Render();
            Check(!hit, "repaints skip failed SVG creation");
            app.DiscardDeviceResources();
            Ready(app);
            Check(ctx.svgDocument != nullptr, "new device retries failed SVG");
            app.ResetFileImage();
            loadSvg();
        }
        ctx.bgColor = checkerBitmap || checkerBrush ? BackgroundColor::Transparent : BackgroundColor::Grey;
        ctx.checkerboardBrush.Reset();
        ctx.isAnimated = bitmap && bitmapUpload++ == 0;
        if (bitmap) {
            ctx.wicConverter = source;
            ctx.currentAnimatedConverter = source;
        }
        if (detail) {
            ctx.detailDecode = std::make_shared<AppContext::DetailDecode>();
            ctx.detailDecode->ready = true;
            ctx.detailDecode->sequence = ctx.loadSequenceId;
            ctx.detailDecode->region = {0, 0, 1, 1};
            ctx.detailDecode->pixels = std::make_unique<BYTE[]>(4);
        }
        failStage = stage; hit = false; injectedError = DXGI_ERROR_DEVICE_REMOVED;
        app.Render();
        Check(hit, "optional resource fault reached");
        Empty(ctx);
        Check(!bitmap || ctx.wicConverter != nullptr, "CPU source survives device loss");
        ++tested;
        Ready(app);
        if (svgUpload) Check(ctx.svgDocument != nullptr, "SVG rebuilt from CPU data");
        app.Render();
        if (bitmap) Check(ctx.isAnimated ? ctx.animationD2DBitmap != nullptr : ctx.d2dBitmap != nullptr,
            "image bitmap reuploaded from CPU data");
        ctx.isSvg = false;
        ctx.svgData.clear();
        ctx.isAnimated = false;
        ctx.wicConverter.Reset();
        ctx.currentAnimatedConverter.Reset();
        app.DiscardDeviceResources();
    }

    for (const char* stage : stages) {
        const std::string_view name(stage);
        const bool draw = name.find(":EndDraw:") != name.npos;
        const bool present = name.find(":Present:") != name.npos;
        const bool resize = name.find("ui_handlers.cpp:") == 0 &&
            (name.find(":ResizeBuffers:") != name.npos || name.find(":GetBuffer:") != name.npos ||
             name.find(":CreateBitmapFromDxgiSurface:") != name.npos);
        if (!draw && !present && !resize) continue;
        for (HRESULT error : { E_FAIL, D2DERR_RECREATE_TARGET, DXGI_ERROR_DEVICE_RESET, DXGI_ERROR_DEVICE_REMOVED }) {
            Ready(app);
            failStage = stage; injectedError = error; hit = false;
            const auto before = presents;
            if (resize) app.WndProc(ctx.hWnd, WM_SIZE, SIZE_RESTORED, MAKELPARAM(640, 480));
            else app.Render();
            Check(hit, "draw/present/resize fault reached");
            if (draw) Check(presents == before, "failed EndDraw is never overwritten by Present");
            Empty(ctx);
            Check(GetUpdateRect(ctx.hWnd, nullptr, FALSE) != FALSE, "recovery requests repaint");
            ++tested;
            Ready(app);
            app.Render();
            Check(ctx.renderTarget != nullptr, "render succeeds after recovery");
        }
    }

    // Populate every bitmap/brush type, then ensure none survive a device reset.
    ctx.bgColor = BackgroundColor::Transparent;
    Ready(app);
    Check(ctx.checkerboardBrush != nullptr, "checkerboard created");
    const UINT32 pixel = 0xffffffff;
    const auto props = D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    Check(SUCCEEDED(ctx.renderTarget->CreateBitmap(D2D1::SizeU(1,1), &pixel, 4, props, &ctx.d2dBitmap)), "image bitmap");
    ctx.animationD2DBitmap = ctx.d2dBitmap;
    Check(SUCCEEDED(ctx.d2dBitmap.As(&ctx.detailBitmap)), "detail bitmap");
    ctx.detailFailed = true;
    ctx.detailRect = {1,2,3,4};
    app.DiscardDeviceResources();
    Empty(ctx);
    Check(!ctx.detailFailed && !ctx.detailRect.Width, "detail GPU cache reset");
    Ready(app);
    app.DiscardDeviceResources();
    DestroyWindow(ctx.hWnd);
    Check(tested == 42, "all expected injection sites exercised");
    std::printf("GPU recovery: %u injected setup/draw/present/resize cases passed\n", tested);
}


