#pragma once

#include <cstring>

#include "input.h"

namespace irodori::avx2 {

inline __m256i four(const int8_t * p) {
    int32_t v;
    std::memcpy(&v, p, 4);
    return _mm256_set1_epi32(v);
}

template <bool Vnni> inline __m256i dot(__m256i sum, __m256i x, __m256i w) {
#ifdef IRODORI_AVX_VNNI
    if constexpr (Vnni) return _mm256_dpbusd_avx_epi32(sum, x, w);
    else
#endif
    {
        // Neither signed operand reaches -128, so the signed pairs cannot saturate.
        const __m256i pairs = _mm256_maddubs_epi16(_mm256_abs_epi8(w), _mm256_sign_epi8(x, w));
        return _mm256_add_epi32(sum, _mm256_madd_epi16(pairs, _mm256_set1_epi16(1)));
    }
}

// Six rows by sixteen channels: twelve independent integer accumulators. Keep the two
// weights and one broadcast live, then convert only after the entire row of this tap.
template <bool Vnni>
inline void accumulate(const Input & in, const Packed & w, int64_t panel, int64_t base, int64_t t,
                       int64_t nr, __m256 * a, __m256 * b) {
    const int64_t at = panel * kCols;
    const int8_t * wp = static_cast<const int8_t *>(w.values) + at * in.padded;
    const __m256i lo0 = Vnni ? _mm256_loadu_si256((const __m256i *) (w.sums.data() + at)) : _mm256_setzero_si256();
    const __m256i hi0 = Vnni ? _mm256_loadu_si256((const __m256i *) (w.sums.data() + at + 8)) : _mm256_setzero_si256();
    __m256i lo[kRows], hi[kRows];
    const int8_t * x[kRows];
    for (int r = 0; r < kRows; r++) {
        lo[r] = lo0;
        hi[r] = hi0;
        const int64_t src = base + r;
        x[r] = in.bytes + (src >= 0 && src < t ? src * in.padded : 0);
    }
    for (int64_t i = 0; i < in.padded; i += 4, wp += 4 * kCols) {
        const __m256i l = _mm256_loadu_si256((const __m256i *) wp);
        const __m256i h = _mm256_loadu_si256((const __m256i *) (wp + 32));
#define DOT_ROW(r) { const __m256i v = four(x[r] + i); \
    lo[r] = dot<Vnni>(lo[r], v, l); hi[r] = dot<Vnni>(hi[r], v, h); }
        DOT_ROW(0) DOT_ROW(1) DOT_ROW(2) DOT_ROW(3) DOT_ROW(4) DOT_ROW(5)
#undef DOT_ROW
    }
    const __m256 wl = _mm256_loadu_ps(w.scales.data() + at), wh = _mm256_loadu_ps(w.scales.data() + at + 8);
    for (int r = 0; r < nr; r++) {
        const int64_t src = base + r;
        if (src < 0 || src >= t) continue;
        const __m256 s = _mm256_set1_ps(in.scales[src]);
        a[r] = _mm256_fmadd_ps(_mm256_cvtepi32_ps(lo[r]), _mm256_mul_ps(wl, s), a[r]);
        b[r] = _mm256_fmadd_ps(_mm256_cvtepi32_ps(hi[r]), _mm256_mul_ps(wh, s), b[r]);
    }
}

}  // namespace irodori::avx2
