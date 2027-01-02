#pragma once

#include <cwchar>

// WIC handles standard formats. Compile only the viewer's custom stb formats;
// content autodetection must never enable additional decoders implicitly.
#define STBI_ONLY_TGA
#define STBI_ONLY_PSD
#define STBI_ONLY_PNM
#define STBI_ONLY_HDR
#define STBI_NO_STDIO
#include "stb_image.h"

static int StbTypeForExtension(const wchar_t* extension) {
    if (!extension) return STBI_type_unsupported;
    if (_wcsicmp(extension, L".tga") == 0) return STBI_type_tga;
    if (_wcsicmp(extension, L".psd") == 0) return STBI_type_psd;
    if (_wcsicmp(extension, L".hdr") == 0) return STBI_type_hdr;
    if (_wcsicmp(extension, L".ppm") == 0 || _wcsicmp(extension, L".pgm") == 0 ||
        _wcsicmp(extension, L".pnm") == 0) return STBI_type_pnm;
    return STBI_type_unsupported;
}

static stbi_info_res StbInfoForExtension(const stbi_uc* data, int size, const wchar_t* extension) {
    const int expected = StbTypeForExtension(extension);
    if (!data || size <= 0 || expected == STBI_type_unsupported) return {};
    const auto info = stbi_info2_from_memory(data, size);
    if (info.type != expected || info.x <= 0 || info.y <= 0) return {};
    return info;
}
