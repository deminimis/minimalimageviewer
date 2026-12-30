#pragma once
#include <cstdint>
#include <climits>
#include <cstring>

// Operation budgets, independent of file-viewing previews and Deep Zoom.
namespace ImageLimits {
constexpr uint64_t ClipboardBytes = 16ull * 1024 * 1024;
constexpr uint64_t ClipboardPixels = 16ull * 1024 * 1024;
constexpr uint64_t SvgRasterPixels = 16ull * 1024 * 1024;
constexpr uint64_t ExportPixels = 64ull * 1024 * 1024; // 256 MiB at 32 bpp
constexpr uint64_t ExportWork = 256ull * 1024 * 1024;
constexpr unsigned GifFrames = 4096;
constexpr uint64_t GifPixels = 256ull * 1024 * 1024;

constexpr bool Fits(uint64_t width, uint64_t height, uint64_t pixels) {
    // Division avoids overflow even for inputs wider than UINT.
    return width && height && width <= INT_MAX && height <= INT_MAX && width <= pixels / height;
}

// Account for high-bit-depth WIC buffers as well as the 32-bit display copy.
constexpr unsigned PixelCost(unsigned bitsPerPixel) {
    return bitsPerPixel && bitsPerPixel <= 128 ? (bitsPerPixel + 31) / 32 : 0;
}

constexpr bool FitsDecoded(uint64_t width, uint64_t height, unsigned bitsPerPixel, uint64_t pixels) {
    const unsigned cost = PixelCost(bitsPerPixel);
    return cost && Fits(width, height, pixels / cost);
}

constexpr bool Charge(uint64_t width, uint64_t height, uint64_t limit, uint64_t& remaining) {
    if (!Fits(width, height, limit) || width * height > remaining) return false;
    remaining -= width * height;
    return true;
}

constexpr uint64_t Aspect(unsigned value, unsigned numerator, unsigned denominator) {
    return denominator ? (uint64_t(value) * numerator + denominator / 2) / denominator : 0;
}

inline bool ClipboardPng(const unsigned char* data, uint64_t size) {
    if (size < 33 || size > ClipboardBytes) return false;
    static constexpr unsigned char header[] = {137,80,78,71,13,10,26,10,0,0,0,13,'I','H','D','R'};
    if (std::memcmp(data, header, sizeof(header)) != 0) return false;
    const auto read32 = [](const unsigned char* v) {
        return (uint32_t(v[0]) << 24) | (uint32_t(v[1]) << 16) | (uint32_t(v[2]) << 8) | v[3];
    };
    return Fits(read32(data + 16), read32(data + 20), ClipboardPixels);
}
}
