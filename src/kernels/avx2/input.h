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

// One scale per row. The packed bytes after n are zero in signed form. AVX-VNNI reads
// unsigned activations, so shift them by 128 and start the dot at -128 * sum(weight).
inline float quantize_row(const float * v, int64_t n, int8_t * q, bool vnni) {
    __m256 m = _mm256_setzero_ps();
    int64_t i = 0;
    for (; i + 8 <= n; i += 8) m = _mm256_max_ps(m, _mm256_andnot_ps(_mm256_set1_ps(-0.0f), _mm256_loadu_ps(v + i)));
    __m128 h = _mm_max_ps(_mm256_castps256_ps128(m), _mm256_extractf128_ps(m, 1));
    h = _mm_max_ps(h, _mm_movehl_ps(h, h));
    float most = _mm_cvtss_f32(_mm_max_ss(h, _mm_shuffle_ps(h, h, 1)));
    for (; i < n; i++) most = std::max(most, std::fabs(v[i]));
    const float inverse = most > 0 ? 127.0f / most : 0.0f;
    const __m256 inv = _mm256_set1_ps(inverse);
    const __m256i shift = _mm256_set1_epi8(vnni ? -128 : 0);
    for (i = 0; i + 32 <= n; i += 32) {
        __m256i a[4];
        for (int j = 0; j < 4; j++) a[j] = _mm256_cvtps_epi32(_mm256_mul_ps(_mm256_loadu_ps(v + i + j * 8), inv));
        const __m256i b = _mm256_packs_epi16(_mm256_packs_epi32(a[0], a[1]), _mm256_packs_epi32(a[2], a[3]));
        const __m256i bytes = _mm256_permutevar8x32_epi32(b, _mm256_setr_epi32(0, 4, 1, 5, 2, 6, 3, 7));
        _mm256_storeu_si256((__m256i *) (q + i), _mm256_xor_si256(bytes, shift));
    }
    if (i < n) {
        const int64_t end = i + kBlock;
        for (; i < n; i++) q[i] = (int8_t) ((int) std::nearbyint(v[i] * inverse) + (vnni ? 128 : 0));
        for (; i < end; i++) q[i] = vnni ? -128 : 0;
    }
    return most / 127.0f;
}

template <typename T> struct Scratch {
    std::unique_ptr<T[]> data;
    int64_t capacity = 0;
    T * get(int64_t n) {
        if (n > capacity) {
            data.reset(new T[n]);
            capacity = n;
        }
        return data.get();
    }
};

struct Input {
    const float * x = nullptr;
    int64_t padded = 0;
    int8_t * bytes = nullptr;
    float * scales = nullptr;
    Scratch<float> rounded, factors;
    Scratch<int8_t> quantized;

    // For BF16/int8 a pre-operation and the conversion share the same row in cache.
    // In particular, neither x nor the caller's work buffer is touched in that case.
    template <bool Vnni, bool Exact>
    void prepare(const float * src, int64_t t, const Packed & w, const Snake * pre = nullptr,
                 const RmsModulate * mod = nullptr, float * work = nullptr) {
        const bool i8 = w.format == Format::Int8, bf = w.format == Format::BF16;
        x = src;
        if (!i8 && !bf && !pre && !mod) return;
        const int64_t dim = w.in;
        padded = tiles(dim, kBlock) * kBlock;
        float * dst = nullptr;
        if (i8) {
            bytes = quantized.get(t * padded);
            scales = factors.get(t);
        } else {
            dst = !bf && work ? work : rounded.get(t * dim);
            x = dst;
        }
        constexpr int64_t chunk = 8;
        parallel_for(tiles(t, chunk), [&](int64_t job) {
            thread_local Scratch<float> tmp;
            for (int64_t r = job * chunk; r < std::min(t, (job + 1) * chunk); r++) {
                const float * row = src + r * dim;
                if (pre || mod) {
                    float * v = i8 ? tmp.get(dim) : dst + r * dim;
                    if (pre) snake_row<Exact>(row, v, dim, *pre);
                    else modulate_row(row, v, dim, *mod);
                    row = v;
                }
                if (i8) {
                    scales[r] = quantize_row(row, dim, bytes + r * padded, Vnni);
                } else if (bf) {
                    float * v = dst + r * dim;
                    int64_t i = 0;
                    for (; i + 8 <= dim; i += 8) _mm256_storeu_ps(v + i, round_bf16(_mm256_loadu_ps(row + i)));
                    for (; i < dim; i++) v[i] = bf16_value(bf16_bits(row[i]));
                }
            }
        });
    }
};

}  // namespace irodori::avx2
