#include "peak-avx2.h"

#include <immintrin.h>

namespace {

float reduce(__m256 s) {
    __m128 h = _mm_add_ps(_mm256_castps256_ps128(s), _mm256_extractf128_ps(s, 1));
    h = _mm_add_ps(h, _mm_movehl_ps(h, h));
    return _mm_cvtss_f32(_mm_add_ss(h, _mm_shuffle_ps(h, h, 1)));
}

}  // namespace

// Spell out the twelve chains so MSVC keeps each accumulator in a register.
#define CHAINS(OP) OP(0) OP(1) OP(2) OP(3) OP(4) OP(5) OP(6) OP(7) OP(8) OP(9) OP(10) OP(11)

float fma_avx2(int64_t iters) {
    const __m256 b = _mm256_set1_ps(0.999f), c = _mm256_set1_ps(1e-7f);
    __m256 a[12];
    for (int j = 0; j < 12; j++) a[j] = _mm256_set1_ps((float) j);
    for (int64_t i = 0; i < iters; i++) {
#define STEP(j) a[j] = _mm256_fmadd_ps(a[j], b, c);
        CHAINS(STEP)
#undef STEP
    }
    for (int j = 1; j < 12; j++) a[0] = _mm256_add_ps(a[0], a[j]);
    return reduce(a[0]);
}

float vnni_avx2(int64_t iters) {
    const __m256i b = _mm256_set1_epi8(1), c = _mm256_set1_epi8(-1);
    __m256i a[12];
    for (int j = 0; j < 12; j++) a[j] = _mm256_set1_epi32(j);
    for (int64_t i = 0; i < iters; i++) {
#define STEP(j) a[j] = _mm256_dpbusd_avx_epi32(a[j], b, c);
        CHAINS(STEP)
#undef STEP
    }
    for (int j = 1; j < 12; j++) a[0] = _mm256_add_epi32(a[0], a[j]);
    return reduce(_mm256_cvtepi32_ps(a[0]));
}

#undef CHAINS

float read_sum(const float * p, int64_t n) {
    __m256 s[4]{};
    for (int64_t i = 0; i + 32 <= n; i += 32) {
        for (int j = 0; j < 4; j++) s[j] = _mm256_add_ps(s[j], _mm256_loadu_ps(p + i + 8 * j));
    }
    return reduce(_mm256_add_ps(_mm256_add_ps(s[0], s[1]), _mm256_add_ps(s[2], s[3])));
}
