#pragma once

#include <cstring>
#if defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2) || defined(__SSE2__)
#include <emmintrin.h>
#endif

// Source and canvas are separate rows of premultiplied BGRA pixels.
inline void BlendAnimationRow(unsigned char* dest, const unsigned char* src, unsigned count) {
#if defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2) || defined(__SSE2__)
    const auto zero = _mm_setzero_si128();
    const auto full = _mm_set1_epi32(255);
    for (; count >= 4; count -= 4, src += 16, dest += 16) {
        const auto input = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src));
        const auto alpha = _mm_srli_epi32(input, 24);
        auto output = input;
        if (_mm_movemask_epi8(_mm_cmpeq_epi32(alpha, full)) != 0xffff) {
            if (_mm_movemask_epi8(_mm_cmpeq_epi32(alpha, zero)) == 0xffff) continue;
            const auto canvas = _mm_loadu_si128(reinterpret_cast<const __m128i*>(dest));
            const auto inverse = _mm_sub_epi32(full, alpha);
            const auto pairs = _mm_or_si128(inverse, _mm_slli_epi32(inverse, 16));
            const auto scale = [](__m128i channels, __m128i weights) {
                // Exact floor(product / 255) for products in [0, 65025].
                const auto product = _mm_mullo_epi16(channels, weights);
                return _mm_mulhi_epu16(_mm_add_epi16(product, _mm_set1_epi16(1)), _mm_set1_epi16(257));
            };
            const auto lo = scale(_mm_unpacklo_epi8(canvas, zero), _mm_unpacklo_epi32(pairs, pairs));
            const auto hi = scale(_mm_unpackhi_epi8(canvas, zero), _mm_unpackhi_epi32(pairs, pairs));
            output = _mm_add_epi8(input, _mm_packus_epi16(lo, hi));
        }
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dest), output);
    }
#endif
    for (; count; --count, src += 4, dest += 4) {
        const unsigned alpha = src[3];
        if (alpha == 255) std::memcpy(dest, src, 4);
        else if (alpha) {
            for (unsigned c = 0; c < 4; ++c)
                dest[c] = static_cast<unsigned char>(src[c] + dest[c] * (255 - alpha) / 255);
        }
    }
}
