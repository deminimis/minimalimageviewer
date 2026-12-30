// cl /nologo /std:c++20 /EHsc /O2 /MT tests\stb_decoder_tests.cpp /Fe:out\stb-tests.exe
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>
#define STB_IMAGE_IMPLEMENTATION
#include "../src/stb_decoder.h"

#if !defined(STBI_NO_JPEG) || !defined(STBI_NO_PNG) || !defined(STBI_NO_BMP) || !defined(STBI_NO_GIF)
#error Standard formats must use WIC, not stb.
#endif

using Bytes = std::vector<stbi_uc>;
static void check(bool ok, const char* message) {
    if (!ok) { std::fprintf(stderr, "%s\n", message); std::exit(1); }
}
static Bytes text(const char* s) { return Bytes(s, s + std::strlen(s)); }
static void be(Bytes& b, unsigned value, int count) {
    while (count--) b.push_back(stbi_uc(value >> (count * 8)));
}
static void decode(const Bytes& b, const wchar_t* extension, int r, int g, int blue) {
    auto info = StbInfoForExtension(b.data(), int(b.size()), extension);
    check(info.type != STBI_type_unsupported && info.x == 1 && info.y == 1, "allowed metadata");
    int w, h, c;
    auto pixels = stbi_load_from_memory(b.data(), int(b.size()), &w, &h, &c, 4);
    check(pixels && w == 1 && h == 1, "allowed decode");
    check(pixels[0] == r && pixels[1] == g && pixels[2] == blue && pixels[3] == 255, "RGBA conversion");
    stbi_image_free(pixels);
    for (auto wrong : {L".jpg", L".png", L".gif", L".bmp", L".pic", L".pbm", L".dat", L""})
        check(StbInfoForExtension(b.data(), int(b.size()), wrong).type == STBI_type_unsupported, "extension bypass");
    check(StbInfoForExtension(b.data(), int(b.size()), nullptr).type == STBI_type_unsupported, "missing extension");
}
static void rejected(const Bytes& b) {
    int w, h, c;
    check(!stbi_info_from_memory(b.data(), int(b.size()), &w, &h, &c), "excluded metadata");
    auto pixels = stbi_load_from_memory(b.data(), int(b.size()), &w, &h, &c, 4);
    check(!pixels, "excluded decode");
    for (auto extension : {L".tga", L".psd", L".ppm", L".pgm", L".pnm", L".hdr"})
        check(StbInfoForExtension(b.data(), int(b.size()), extension).type == STBI_type_unsupported, "renamed excluded content");
}
int main(int argc, char** argv) {
    Bytes tga(18); tga[2] = 2; tga[12] = tga[14] = 1; tga[16] = 24; tga[17] = 32;
    tga.insert(tga.end(), {30, 20, 10});
    decode(tga, L".TgA", 10, 20, 30);
    Bytes psd = text("8BPS"); be(psd, 1, 2); psd.resize(12);
    be(psd, 3, 2); be(psd, 1, 4); be(psd, 1, 4); be(psd, 8, 2); be(psd, 3, 2);
    for (int i = 0; i < 3; ++i) be(psd, 0, 4);
    be(psd, 0, 2); psd.insert(psd.end(), {10, 20, 30});
    decode(psd, L".psd", 10, 20, 30);
    for (auto magic : {"P2\n1 1\n255\n10\n", "P3\n1 1\n255\n10 10 10\n"})
        decode(text(magic), L".pnm", 10, 10, 10);
    auto pgm = text("P5\n1 1\n255\n"); pgm.push_back(10);
    decode(pgm, L".pgm", 10, 10, 10);
    auto ppm = text("P6\n1 1\n255\n"); ppm.insert(ppm.end(), {10, 20, 30});
    decode(ppm, L".ppm", 10, 20, 30);
    auto pgm16 = text("P5\n1 1\n65535\n"); be(pgm16, 0x1234, 2);
    decode(pgm16, L".pgm", 0x12, 0x12, 0x12);
    auto hdr = text("#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 1 +X 1\n");
    hdr.insert(hdr.end(), {128, 64, 32, 129});
    check(StbInfoForExtension(hdr.data(), int(hdr.size()), L".HDR").type == STBI_type_hdr, "HDR metadata");
    check(StbInfoForExtension(hdr.data(), int(hdr.size()), L".tga").type == STBI_type_unsupported, "HDR must use tone-mapped path");
    check(StbInfoForExtension(psd.data(), int(psd.size()), L".hdr").type == STBI_type_unsupported, "PSD disguised as HDR");
    check(StbInfoForExtension(ppm.data(), int(ppm.size()), L".tga").type == STBI_type_unsupported, "PNM disguised as TGA");
    // A truncated uncompressed TGA used to return uninitialized raster bytes.
    tga.resize(18);
    int w, h, c;
    check(!stbi_load_from_memory(tga.data(), int(tga.size()), &w, &h, &c, 4), "truncated TGA");
    rejected(text("P1\n1 1\n0\n"));
    auto pbm = text("P4\n1 1\n"); pbm.push_back(0); rejected(pbm);
    rejected(text("P6\n2147483648 1\n255\n"));
    rejected(text("P5\n1 1\n0\n"));
    Bytes pic(110); pic[0] = 0x53; pic[1] = 0x80; pic[2] = 0xf6; pic[3] = 0x34;
    std::memcpy(pic.data() + 88, "PICT", 4); rejected(pic);
    check(StbInfoForExtension(nullptr, 0, L".hdr").type == STBI_type_unsupported, "empty input");
    // Optional valid JPEG/PNG/BMP/GIF fixtures must fail even when renamed.
    for (int i = 1; i < argc; ++i) {
        std::ifstream input(argv[i], std::ios::binary);
        check(bool(input), "open excluded fixture");
        Bytes b{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
        check(!b.empty(), "empty excluded fixture");
        rejected(b);
    }
    std::puts("PASS: compiled allowlist, custom formats and RGBA pixels, 16-bit PGM, extension/content matching, PIC/PBM rejection, truncated TGA");
}
