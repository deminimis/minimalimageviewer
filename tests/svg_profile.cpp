// Optional offline benchmark. See svg_profile.md for the build and measurement protocol.
#include "../src/image_io.cpp"
#include <chrono>
#include <cstdio>
#include <psapi.h>
#include <string_view>

using Clock = std::chrono::steady_clock;
static double Milliseconds(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

static void Require(HRESULT hr) {
    if (FAILED(hr)) {
        std::fprintf(stderr, "HRESULT %08lx\n", hr);
        std::exit(1);
    }
}

static SIZE_T Peak() {
    PROCESS_MEMORY_COUNTERS counters{};
    if (!GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters))) std::exit(1);
    return counters.PeakWorkingSetSize;
}

// A sampled trace, a polyline, and strokes spanning the viewport. Keep input sizes bounded.
static std::string Fixture(std::string_view kind, int n) {
    std::string svg = "<svg xmlns='http://www.w3.org/2000/svg' width='1000' height='1000'>";
    if (kind == "id") svg += "<g id='" + std::string(n, 'a') + "'/>";
    svg += kind == "points" ? "<polyline" : "<path";
    svg += " fill='none' stroke='black'";
    if (kind == "dash" || kind == "shortdash") svg += " stroke-dasharray='4 4'";
    svg += kind == "points" ? " points='10 500 " : " d='M10 500 ";
    if (kind == "id") svg += "L990 500";
    for (int i = 1; i <= n && kind != "id"; ++i) {
        if (kind == "trace" || kind == "points" || kind == "shortdash") {
            svg += std::to_string(10 + 980 * i / n) + " " + std::to_string(500 + (i * 7 % 17)) + " ";
        } else {
            if (kind == "curve") svg += i % 2 ? "C250 100 750 900 " : "C750 900 250 100 ";
            svg += i % 2 ? "990 " : "10 ";
            svg += std::to_string(100 + (i * 37 % 800)) + " ";
        }
    }
    return svg + "'/></svg>";
}

int main(int argc, char** argv) {
    if (argc != 4 || (std::string_view(argv[3]) != "hardware" && std::string_view(argv[3]) != "warp")) return 2;
    const std::string_view kind = argv[1];
    int n = std::atoi(argv[2]);
    if (n < 1 || !(((kind == "trace" || kind == "points") && n <= 32000) ||
        (kind == "id" && n <= 260000) || ((kind == "line" || kind == "curve" || kind == "dash" || kind == "shortdash") && n <= 4096))) return 2;
    Require(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
    wil::unique_couninitialize_call cleanup;
    const bool warp = std::string_view(argv[3]) == "warp";
    ComPtr<ID3D11Device> gpu;
    Require(D3D11CreateDevice(nullptr, warp ? D3D_DRIVER_TYPE_WARP : D3D_DRIVER_TYPE_HARDWARE,
        nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_SINGLETHREADED,
        nullptr, 0, D3D11_SDK_VERSION, &gpu, nullptr, nullptr));
    ComPtr<IDXGIDevice> dxgi;
    Require(gpu.As(&dxgi));
    ComPtr<ID2D1DeviceContext> base;
    ComPtr<ID2D1Device> device;
    Require(D2D1CreateDevice(dxgi.Get(), nullptr, &device));
    Require(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &base));
    ComPtr<ID2D1DeviceContext5> dc;
    Require(base.As(&dc));
    const auto format = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
    const auto size = D2D1::SizeU(1000, 1000);
    ComPtr<ID2D1Bitmap1> target, readback;
    Require(dc->CreateBitmap(size, nullptr, 0, D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, format), &target));
    Require(dc->CreateBitmap(size, nullptr, 0, D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, format), &readback));
    dc->SetTarget(target.Get());
    auto measure = [&](const std::string& svg, bool report) {
        FastByteBuffer bytes;
        bytes.allocate(svg.size());
        memcpy(bytes.data(), svg.data(), svg.size());
        auto start = Clock::now();
        if (!ValidateSvg(bytes)) { std::fprintf(stderr, "Validation failed\n"); std::exit(1); }
        const double validation = Milliseconds(start);
        start = Clock::now();
        ComPtr<IStream> stream;
        stream.Attach(SHCreateMemStream(bytes.data(), static_cast<UINT>(bytes.size())));
        ComPtr<ID2D1SvgDocument> doc;
        Require(dc->CreateSvgDocument(stream.Get(), D2D1::SizeF(1000, 1000), &doc));
        const double create = Milliseconds(start);
        auto draw = [&](float zoom) {
            auto begin = Clock::now();
            dc->BeginDraw();
            dc->Clear(D2D1::ColorF(0, 0.0f));
            dc->SetTransform(D2D1::Matrix3x2F::Scale(zoom, zoom, D2D1::Point2F(500, 500)));
            dc->DrawSvgDocument(doc.Get());
            Require(dc->EndDraw());
            const double submit = Milliseconds(begin);
            // Force completion instead of measuring only queued GPU work.
            Require(readback->CopyFromBitmap(nullptr, target.Get(), nullptr));
            D2D1_MAPPED_RECT map{};
            Require(readback->Map(D2D1_MAP_OPTIONS_READ, &map));
            const double complete = Milliseconds(begin);
            bool visible = false;
            for (UINT y = 0; y < size.height && !visible; ++y)
                for (UINT x = 0; x < size.width; ++x)
                    if (map.bits[y * map.pitch + x * 4 + 3]) { visible = true; break; }
            Require(readback->Unmap());
            if (!visible) { std::fprintf(stderr, "Empty frame\n"); std::exit(1); }
            return std::pair{submit, complete};
        };
        auto first = draw(1);
        double zooms[5];
        for (int i = 0; i < 5; ++i) zooms[i] = draw(1.2f + i * 0.2f).second;
        std::sort(zooms, zooms + 5);
        if (report) std::printf("%s,%s,%d,%zu,%.3f,%.3f,%.3f,%.3f,%.3f,%.1f\n",
            argv[3], argv[1], n, svg.size(), validation, create, first.first, first.second,
            zooms[2], Peak() / 1048576.0);
    };
    measure(Fixture("trace", 64), false);
    measure(Fixture(kind, n), true);
}
