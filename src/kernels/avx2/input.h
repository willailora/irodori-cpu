#pragma once

#include <immintrin.h>

#include <algorithm>

#include "avx2.h"
#include "numeric.h"
#include "parallel.h"

namespace irodori::avx2 {

// bf16_bits with the result left in the high half for FMA.
inline __m256 round_bf16(__m256 x) {
    const __m256i u = _mm256_castps_si256(x), one = _mm256_set1_epi32(1);
    const __m256i abs = _mm256_and_si256(u, _mm256_set1_epi32(0x7fffffff));
    const __m256i lsb = _mm256_and_si256(_mm256_srli_epi32(u, 16), one);
    __m256i v = _mm256_add_epi32(_mm256_add_epi32(u, lsb), _mm256_set1_epi32(0x7fff));
    v = _mm256_blendv_epi8(v, _mm256_andnot_si256(abs, u), _mm256_cmpgt_epi32(_mm256_set1_epi32(0x800000), abs));
    v = _mm256_blendv_epi8(v, _mm256_or_si256(u, _mm256_set1_epi32(0x400000)), _mm256_cmpgt_epi32(abs, _mm256_set1_epi32(0x7f800000)));
    return _mm256_castsi256_ps(_mm256_and_si256(v, _mm256_set1_epi32(-65536)));
}

inline float quantize(const float * v, int64_t n, int8_t * q) {
    if (n < kBlock) return quantize_block(v, n, q);
    __m256 m = _mm256_setzero_ps();
    for (int i = 0; i < 32; i += 8) m = _mm256_max_ps(m, _mm256_andnot_ps(_mm256_set1_ps(-0.0f), _mm256_loadu_ps(v + i)));
    __m128 h = _mm_max_ps(_mm256_castps256_ps128(m), _mm256_extractf128_ps(m, 1));
    h = _mm_max_ps(h, _mm_movehl_ps(h, h));
    const float most = _mm_cvtss_f32(_mm_max_ss(h, _mm_shuffle_ps(h, h, 1)));
    const __m256 inv = _mm256_set1_ps(most > 0 ? 127.0f / most : 0.0f);
    __m256i a[4];
    for (int i = 0; i < 4; i++) a[i] = _mm256_cvtps_epi32(_mm256_mul_ps(_mm256_loadu_ps(v + 8 * i), inv));
    const __m256i bytes = _mm256_packs_epi16(_mm256_packs_epi32(a[0], a[1]), _mm256_packs_epi32(a[2], a[3]));
    _mm256_storeu_si256((__m256i *) q, _mm256_permutevar8x32_epi32(bytes, _mm256_setr_epi32(0, 4, 1, 5, 2, 6, 3, 7)));
    return most / 127.0f;
}

struct Input {
    const float * x;
    std::vector<float> rounded, scales;
    std::vector<int8_t> bytes;

#ifdef _WIN32
    void prepare(const float * src, int64_t t, const Packed & w, bool vnni) {
        x = src;
#else
    Input(const float * src, int64_t t, const Packed & w, bool vnni) : x(src) {
#endif
        if (w.format == Format::BF16) {
            rounded.resize(t * w.in);
            constexpr int64_t chunk = 8192;
            parallel_for(tiles(t * w.in, chunk), [&](int64_t c) {
                const int64_t end = std::min(t * w.in, (c + 1) * chunk);
                int64_t i = c * chunk;
                for (; i + 8 <= end; i += 8) _mm256_storeu_ps(&rounded[i], round_bf16(_mm256_loadu_ps(src + i)));
                for (; i < end; i++) rounded[i] = bf16_value(bf16_bits(src[i]));
            });
            x = rounded.data();
        } else if (w.format == Format::Int8) {
            const int64_t nb = tiles(w.in, kBlock);
#ifdef _WIN32
            if ((int64_t) scales.size() < t * nb) {
                bytes.resize(t * nb * kBlock);
                scales.resize(t * nb);
            }
#else
            bytes.resize(t * nb * kBlock);
            scales.resize(t * nb);
#endif
            constexpr int64_t chunk = 256;
            parallel_for(tiles(t * nb, chunk), [&](int64_t c) {
                for (int64_t i = c * chunk; i < std::min(t * nb, (c + 1) * chunk); i++) {
                    const int64_t offset = i % nb * kBlock;
                    auto * dst = &bytes[i * kBlock];
                    scales[i] = quantize(src + i / nb * w.in + offset, std::min(kBlock, w.in - offset), dst);
                    if (vnni) {
                        const __m256i b = _mm256_loadu_si256((const __m256i *) dst);
                        _mm256_storeu_si256((__m256i *) dst, _mm256_xor_si256(b, _mm256_set1_epi8(-128)));
                    }
                }
            });
        }
    }
};

}  // namespace irodori::avx2
