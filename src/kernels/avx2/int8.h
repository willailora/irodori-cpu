#pragma once

#include <immintrin.h>
#include <cstring>
#include <stdexcept>

#include "avx2.h"
#include "numeric.h"

namespace irodori::avx2 {

struct Blocks {
    const int8_t * x[kRows];
    const float * scales[kRows];
    const int8_t * w;
    const int32_t * sums;
    const float * weights;
    int64_t count;
};

inline __m256i four(const int8_t * p) {
    int32_t value;
    std::memcpy(&value, p, 4);
    return _mm256_set1_epi32(value);
}

// Put the sign on the activation, which never reaches -128. Even -128 weights give pair sums <= 2*128*127.
inline __m256i dot(__m256i sum, __m256i x, __m256i w) {
    const __m256i pairs = _mm256_maddubs_epi16(_mm256_abs_epi8(w), _mm256_sign_epi8(x, w));
    return _mm256_add_epi32(sum, _mm256_madd_epi16(pairs, _mm256_set1_epi16(1)));
}

template <bool Vnni> void accumulate(const Blocks & b, __m256 * acc);

#define IRODORI_ROWS(OP) OP(0) OP(1) OP(2) OP(3) OP(4) OP(5)

template <> inline void accumulate<false>(const Blocks & b, __m256 * acc) {
    for (int64_t j = 0; j < b.count; j++) {
        __m256i sum[kRows]{};
        for (int64_t i = j * kBlock; i < (j + 1) * kBlock; i += 4) {
            const __m256i w = _mm256_loadu_si256((const __m256i *) (b.w + i * kIntCols));
#define ADD_ROW(r) sum[r] = dot(sum[r], four(b.x[r] + i), w);
            IRODORI_ROWS(ADD_ROW)
#undef ADD_ROW
        }
        const __m256 ws = _mm256_loadu_ps(b.weights + j * kIntCols);
        for (int r = 0; r < kRows; r++) {
            const __m256 scale = _mm256_mul_ps(ws, _mm256_set1_ps(b.scales[r][j]));
            acc[r] = _mm256_fmadd_ps(_mm256_cvtepi32_ps(sum[r]), scale, acc[r]);
        }
    }
}

template <>
#if !defined(_MSC_VER) && defined(IRODORI_AVX_VNNI)
__attribute__((target("avxvnni")))
#endif
inline void accumulate<true>(const Blocks & b, __m256 * acc) {
#ifdef IRODORI_AVX_VNNI
    for (int64_t j = 0; j < b.count; j++) {
        const __m256i correction = _mm256_sub_epi32(_mm256_setzero_si256(), _mm256_loadu_si256((const __m256i *) (b.sums + j * kIntCols)));
        __m256i sum[kRows];
        for (auto & s : sum) s = correction;
        for (int64_t i = j * kBlock; i < (j + 1) * kBlock; i += 4) {
            const __m256i w = _mm256_loadu_si256((const __m256i *) (b.w + i * kIntCols));
#define ADD_ROW(r) sum[r] = _mm256_dpbusd_avx_epi32(sum[r], four(b.x[r] + i), w);
            IRODORI_ROWS(ADD_ROW)
#undef ADD_ROW
        }
        const __m256 ws = _mm256_loadu_ps(b.weights + j * kIntCols);
        for (int r = 0; r < kRows; r++) {
            const __m256 scale = _mm256_mul_ps(ws, _mm256_set1_ps(b.scales[r][j]));
            acc[r] = _mm256_fmadd_ps(_mm256_cvtepi32_ps(sum[r]), scale, acc[r]);
        }
    }
#else
    (void) b;
    (void) acc;
    throw std::logic_error("AVX-VNNI was not built");
#endif
}

#undef IRODORI_ROWS

}  // namespace irodori::avx2
