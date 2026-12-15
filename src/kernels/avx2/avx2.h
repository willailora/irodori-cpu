#pragma once

#include <immintrin.h>

#include "kernels.h"

namespace irodori::avx2 {

constexpr int64_t kCols = 16, kRows = 6, kChunk = 96;
inline int64_t tiles(int64_t n, int64_t width) { return (n + width - 1) / width; }

// In int8 runs the unquantized encoders must preserve plain's eight independent sums too.
// Each lane holds one sum. Reduce neighbouring pairs, then groups of four.
inline float sum8(__m256 x) {
    const __m256 a = _mm256_hadd_ps(x, x);
    const __m256 b = _mm256_hadd_ps(a, a);
    return _mm_cvtss_f32(_mm_add_ss(_mm256_castps256_ps128(b), _mm256_extractf128_ps(b, 1)));
}

template <bool Exact> void pack(const Source & w, Format format, Packed & p);
template <bool Exact> void snake_row(const float * x, float * y, int64_t dim, const Snake & s);
void modulate_row(const float * x, float * y, int64_t dim, const RmsModulate & mod);
void set_products(Kernels & k, bool vnni, bool exact);

}  // namespace irodori::avx2
