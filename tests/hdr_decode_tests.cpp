// Standalone regression checks and a 40 MP HDR memory/time profile.
// Build from a VS native tools prompt:
// cl /nologo /std:c++20 /EHsc /O2 /MT tests\hdr_decode_tests.cpp /Fe:out\hdr-tests.exe
// Run separately: out\hdr-tests.exe [before|after]
#include <windows.h>
#include <wincodec.h>
#include <psapi.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "psapi.lib")

static std::unordered_map<void*, size_t> allocations;
static size_t largestAllocation;
static int failAfter = -1;
static void* imageMalloc(size_t size) {
    largestAllocation = (std::max)(largestAllocation, size);
    if (failAfter == 0) return nullptr;
    if (failAfter > 0) --failAfter;
    void* p = std::malloc(size);
    if (p) allocations[p] = size;
    return p;
}
static void imageFree(void* p) { allocations.erase(p); std::free(p); }
static void* imageRealloc(void* p, size_t size) {
    void* next = imageMalloc(size);
    if (next && p) { std::memcpy(next, p, (std::min)(allocations.at(p), size)); imageFree(p); }
    return next;
}
#define STB_IMAGE_IMPLEMENTATION
#define STBI_MALLOC imageMalloc
#define STBI_FREE imageFree
#define STBI_REALLOC imageRealloc
#include "../src/stb_decoder.h"

using Microsoft::WRL::ComPtr;
static void check(bool ok, const char* what) { if (!ok) throw std::runtime_error(what); }
static void hr(HRESULT result) { check(SUCCEEDED(result), "WIC failure"); }
static double seconds() { LARGE_INTEGER t, f; QueryPerformanceCounter(&t); QueryPerformanceFrequency(&f); return double(t.QuadPart) / f.QuadPart; }
static std::vector<stbi_uc> fixture(int w, int h, bool rle) {
    std::string header = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y " + std::to_string(h) + " +X " + std::to_string(w) + "\n";
    std::vector<stbi_uc> data(header.begin(), header.end());
    for (int y = 0; y < h; ++y) {
        if (!rle) {
            for (int x = 0; x < w; ++x) {
                data.push_back(128 + (x + y) % 128); data.push_back((x * 31 + y) % 256);
                data.push_back((x + y * 11) % 256); data.push_back((x + y) % 256);
            }
        } else {
            data.insert(data.end(), {2, 2, stbi_uc(w >> 8), stbi_uc(w)});
            for (int channel = 0; channel < 4; ++channel) {
                for (int x = 0; x < w;) {
                    int n = (std::min)(127, w - x);
                    if (channel % 2) {
                        data.push_back(stbi_uc(128 + n)); data.push_back(stbi_uc(64 + (y * 7 + channel) % 100));
                    } else {
                        data.push_back(stbi_uc(n));
                        for (int i = 0; i < n; ++i) data.push_back(stbi_uc(128 + (x + i + y) % 128));
                    }
                    x += n;
                }
            }
        }
    }
    return data;
}
struct CompareRows { const float* expected; int width, components, calls = 0, cancelAt = -1; };
static int compareRow(void* user, int y, const float* pixels) {
    auto& state = *static_cast<CompareRows*>(user);
    check(y == state.calls++, "row order");
    check(std::memcmp(state.expected + size_t(y) * state.width * state.components, pixels,
        size_t(state.width) * state.components * sizeof(float)) == 0, "float pixels differ");
    return y != state.cancelAt;
}
static float* rows(const std::vector<stbi_uc>& data, int components, int (*sink)(void*, int, const float*), void* user) {
    stbi__context ctx; stbi__start_mem(&ctx, data.data(), int(data.size()));
    stbi__result_info info{}; int w, h, c;
    return stbi__hdr_load_rows(&ctx, &w, &h, &c, components, &info, sink, user);
}
static void regression() {
    for (bool rle : {false, true}) for (int w : {1, 7, 8, 129, 1024, 32768}) {
        if (rle && (w < 8 || w >= 32768)) continue;
        auto data = fixture(w, 4, rle);
        for (int components = 1; components <= 4; ++components) {
            int a, b, c;
            float* full = stbi_loadf_from_memory(data.data(), int(data.size()), &a, &b, &c, components);
            check(full && a == w && b == 4, "reference decode");
            CompareRows state{full, w, components}; largestAllocation = 0;
            float* scratch = rows(data, components, compareRow, &state);
            check(scratch && state.calls == 4, "row decode");
            check(largestAllocation <= size_t(w) * (std::max)(4, components * 4), "full raster allocated");
            imageFree(scratch);
            state.calls = 0; state.cancelAt = 1;
            check(!rows(data, components, compareRow, &state) && state.calls == 2, "row cancellation");
            check(allocations.size() == 1, "cancellation leak");
            for (int failure = 0; failure < (rle ? 2 : 1); ++failure) {
                failAfter = failure; state.calls = 0;
                check(!rows(data, components, compareRow, &state), "allocation failure");
                failAfter = -1; check(allocations.size() == 1, "allocation failure leak");
            }
            imageFree(full); check(allocations.empty(), "decode leak");
        }
    }
    auto broken = fixture(8, 4, true);
    // Corrupt the encoded width in the second scanline, after a successful sink call.
    const size_t header = std::string("#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 4 +X 8\n").size();
    broken[header + 4 + (1 + 8) * 2 + 2 * 2 + 3] = 9;
    auto discard = [](void*, int, const float*) -> int { return 1; };
    check(!rows(broken, 3, discard, nullptr) && allocations.empty(), "bad scanline cleanup");
    broken = fixture(129, 4, true); broken.resize(broken.size() - 20);
    check(!rows(broken, 3, discard, nullptr) && allocations.empty(), "truncated RLE cleanup");
    // Upstream now zero-fills missing flat samples instead of converting
    // uninitialized stack data (GHSL-2023-147 / CVE-2023-45663).
    broken = fixture(1, 1, false); broken.resize(broken.size() - 4);
    int w, h, c;
    float* flat = stbi_loadf_from_memory(broken.data(), int(broken.size()), &w, &h, &c, 3);
    check(flat && flat[0] == 0 && flat[1] == 0 && flat[2] == 0, "missing flat samples are deterministic");
    imageFree(flat);
    check(allocations.empty(), "truncated flat cleanup");
    // Preserve upstream's legal RLE-to-flat transition, including sink offsets.
    auto first = fixture(8, 1, true);
    auto rest = fixture(8, 2, false);
    const auto firstHeader = std::string("#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 1 +X 8\n").size();
    const auto restHeader = std::string("#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 2 +X 8\n").size();
    std::string mixedHeader = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 3 +X 8\n";
    std::vector<stbi_uc> mixed(mixedHeader.begin(), mixedHeader.end());
    mixed.insert(mixed.end(), first.begin() + firstHeader, first.end());
    mixed.insert(mixed.end(), rest.begin() + restHeader, rest.end());
    flat = stbi_loadf_from_memory(mixed.data(), int(mixed.size()), &w, &h, &c, 3);
    check(flat && w == 8 && h == 3, "mixed HDR reference");
    CompareRows state{flat, 8, 3};
    float* scratch = rows(mixed, 3, compareRow, &state);
    check(scratch && state.calls == 3, "mixed HDR row sink");
    imageFree(scratch); imageFree(flat);
    check(allocations.empty(), "mixed HDR cleanup");
    std::puts("PASS: flat/RLE pixel parity, 1-4 channels, row order, bounded allocations, cancellation, allocation failures, corrupt/truncated RLE");
}
static BYTE tone(float v) {
    if (!std::isfinite(v) || v <= 0.0f) return 0;
    float mapped = v / (1.0f + v);
    float corrected = powf(mapped, 1.0f / 2.2f);
    int out = static_cast<int>(corrected * 255.0f + 0.5f);
    if (out < 0) return 0;
    if (out > 255) return 255;
    return BYTE(out);
}
struct Output { BYTE* pixels; UINT stride; int width; double toneTime = 0; };
static int storeRow(void* user, int y, const float* pixels) {
    auto& state = *static_cast<Output*>(user); double start = seconds();
    BYTE* dst = state.pixels + size_t(y) * state.stride;
    for (int x = 0; x < state.width; ++x) {
        dst[x*4] = tone(pixels[x*3+2]); dst[x*4+1] = tone(pixels[x*3+1]);
        dst[x*4+2] = tone(pixels[x*3]); dst[x*4+3] = 255;
    }
    state.toneTime += seconds() - start; return 1;
}
static void profile(bool before) {
    hr(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    auto data = fixture(8000, 5000, true);
    ComPtr<IWICImagingFactory> factory;
    hr(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)));
    int w = 8000, h = 5000, c; float* full = nullptr;
    double start = seconds();
    if (before) { full = stbi_loadf_from_memory(data.data(), int(data.size()), &w, &h, &c, 3); check(full, "full profile decode"); }
    ComPtr<IWICBitmap> bitmap;
    hr(factory->CreateBitmap(w, h, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bitmap));
    ComPtr<IWICBitmapLock> lock; WICRect rect{0,0,w,h}; hr(bitmap->Lock(&rect, WICBitmapLockWrite, &lock));
    UINT size; Output output{}; output.width = w;
    hr(lock->GetStride(&output.stride)); hr(lock->GetDataPointer(&size, &output.pixels));
    if (before) {
        for (int y = 0; y < h; ++y) storeRow(&output, y, full + size_t(y) * w * 3);
        imageFree(full);
    } else {
        float* scratch = rows(data, 3, storeRow, &output); check(scratch, "stream profile decode"); imageFree(scratch);
    }
    double elapsed = seconds() - start;
    unsigned long long hash = 14695981039346656037ull;
    for (int y = 0; y < h; ++y) for (int x = 0; x < w * 4; ++x) { hash ^= output.pixels[size_t(y)*output.stride+x]; hash *= 1099511628211ull; }
    PROCESS_MEMORY_COUNTERS stats{}; stats.cb = sizeof(stats);
    check(GetProcessMemoryInfo(GetCurrentProcess(), &stats, sizeof(stats)), "memory counters");
    std::printf("%s: 8000x5000, input %.2f MiB, peak commit %.2f MiB, peak working set %.2f MiB, decode+bitmap+tone %.3f s, tone %.3f s, hash %llx\n",
        before ? "before" : "after", data.size()/1048576., stats.PeakPagefileUsage/1048576., stats.PeakWorkingSetSize/1048576., elapsed, output.toneTime, hash);
    check(allocations.empty(), "profile leak");
}
int main(int argc, char** argv) {
    try { if (argc == 1) regression(); else { check(argc == 2 && (!std::strcmp(argv[1], "before") || !std::strcmp(argv[1], "after")), "usage: hdr-tests [before|after]"); profile(!std::strcmp(argv[1], "before")); } }
    catch (const std::exception& e) { std::fprintf(stderr, "FAIL: %s\n", e.what()); return 1; }
}
