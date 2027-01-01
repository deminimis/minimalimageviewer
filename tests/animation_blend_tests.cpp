#include "animation_blend.h"
#include <cstdio>
#include <random>
#include <vector>

using Byte = unsigned char;

static void Reference(Byte* dest, const Byte* src, unsigned count) {
    for (unsigned x = 0; x < count * 4; x += 4) {
        const Byte alpha = src[x + 3];
        if (alpha == 255) std::memcpy(dest + x, src + x, 4);
        else if (alpha) {
            const Byte inv = 255 - alpha;
            dest[x] = src[x] + dest[x] * inv / 255;
            dest[x + 1] = src[x + 1] + dest[x + 1] * inv / 255;
            dest[x + 2] = src[x + 2] + dest[x + 2] * inv / 255;
            dest[x + 3] = alpha + dest[x + 3] * inv / 255;
        }
    }
}

int main() {
    // Every alpha and destination channel combination, including exact multiples of 255.
    for (unsigned a = 0; a < 256; ++a) {
        Byte src[1024], dest[1024], expected[1024];
        for (unsigned i = 0; i < 256; ++i) {
            std::memset(src + i * 4, a, 4);
            std::memset(dest + i * 4, i, 4);
        }
        std::memcpy(expected, dest, sizeof dest);
        Reference(expected, src, 256);
        BlendAnimationRow(dest, src, 256);
        if (std::memcmp(dest, expected, sizeof dest)) return 1;
    }

    std::mt19937 rng(42);
    for (unsigned width = 0; width <= 257; ++width) {
        for (unsigned offset = 0; offset < 16; ++offset) {
            std::vector<Byte> src(4 * width + 32), dest(src.size());
            for (auto& b : dest) b = static_cast<Byte>(rng());
            const unsigned start = 16 - offset;
            for (unsigned i = start; i < start + width * 4; i += 4) {
                const unsigned alpha = offset % 2 ? rng() % 256 : (rng() % 2) * 255;
                src[i + 3] = static_cast<Byte>(alpha);
                for (unsigned c = 0; c < 3; ++c)
                    src[i + c] = static_cast<Byte>(rng() % (alpha + 1));
            }
            auto expected = dest;
            Reference(expected.data() + offset, src.data() + start, width);
            BlendAnimationRow(dest.data() + offset, src.data() + start, width);
            if (dest != expected) return 2;
        }
    }
    std::puts("Animation blend passed");
    return 0;
}
