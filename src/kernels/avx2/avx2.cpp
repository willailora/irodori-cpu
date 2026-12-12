#include <immintrin.h>

#include <algorithm>
#include <cmath>

#include "avx2.h"
#include "parallel.h"

namespace irodori {
namespace {

__m256i lanes(int64_t n) {
    return _mm256_cmpgt_epi32(_mm256_set1_epi32((int) std::min<int64_t>(8, n)), _mm256_setr_epi32(0, 1, 2, 3, 4, 5, 6, 7));
}

constexpr int64_t kChunk = 96;

// sin to within a few ulp for |x| below about 1e4: x - q pi/2 in three parts, then sin or cos of the rest by the
// minimax polynomials of Cephes's sinf and cosf, on [-pi/4, pi/4].
__m256 sin_ps(__m256 x) {
    const __m256 qf = _mm256_round_ps(_mm256_mul_ps(x, _mm256_set1_ps(0.63661977236758134f)),
                                       _MM_FROUND_TO_NEAREST_INT | _MM_FROUND_NO_EXC);
    const __m256i q = _mm256_cvtps_epi32(qf);
    __m256 r = _mm256_fnmadd_ps(qf, _mm256_set1_ps(1.5703125f), x);
    r = _mm256_fnmadd_ps(qf, _mm256_set1_ps(4.837512969970703125e-4f), r);
    r = _mm256_fnmadd_ps(qf, _mm256_set1_ps(7.54978995489188216e-8f), r);
    const __m256 r2 = _mm256_mul_ps(r, r);
    __m256 s = _mm256_fmadd_ps(r2, _mm256_set1_ps(-1.9515295891e-4f), _mm256_set1_ps(8.3321608736e-3f));
    s = _mm256_fmadd_ps(s, r2, _mm256_set1_ps(-1.6666654611e-1f));
    s = _mm256_fmadd_ps(_mm256_mul_ps(s, r2), r, r);
    __m256 c = _mm256_fmadd_ps(r2, _mm256_set1_ps(2.443315711809948e-5f), _mm256_set1_ps(-1.388731625493765e-3f));
    c = _mm256_fmadd_ps(c, r2, _mm256_set1_ps(4.166664568298827e-2f));
    c = _mm256_fmadd_ps(c, _mm256_mul_ps(r2, r2), _mm256_fnmadd_ps(_mm256_set1_ps(0.5f), r2, _mm256_set1_ps(1.0f)));
    const __m256 select = _mm256_castsi256_ps(_mm256_slli_epi32(q, 31));
    const __m256 sign = _mm256_and_ps(_mm256_castsi256_ps(_mm256_slli_epi32(q, 30)), _mm256_set1_ps(-0.0f));
    return _mm256_xor_ps(_mm256_blendv_ps(s, c, select), sign);
}

void snake(float * x, int64_t t, int64_t c, const float * alpha, const float * inv_alpha) {
    parallel_for(avx2::tiles(t, kChunk), [&](int64_t chunk) {
        for (int64_t n = chunk * kChunk; n < std::min(t, (chunk + 1) * kChunk); n++) {
            float * row = x + n * c;
            int64_t i = 0;
            for (; i + 8 <= c; i += 8) {
                const __m256 v = _mm256_loadu_ps(row + i);
                const __m256 s = sin_ps(_mm256_mul_ps(v, _mm256_loadu_ps(alpha + i)));
                _mm256_storeu_ps(row + i, _mm256_fmadd_ps(_mm256_mul_ps(s, s), _mm256_loadu_ps(inv_alpha + i), v));
            }
            for (; i < c; i++) {
                const float s = std::sin(row[i] * alpha[i]);
                row[i] += s * s * inv_alpha[i];
            }
        }
    });
}

// e^x to within a few ulp: 2^n times e^r for r = x - n ln 2 in two parts, by the polynomial of Cephes's expf.
__m256 exp_ps(__m256 x) {
    x = _mm256_min_ps(_mm256_max_ps(x, _mm256_set1_ps(-87.3f)), _mm256_set1_ps(88.7f));
    const __m256 n = _mm256_round_ps(_mm256_mul_ps(x, _mm256_set1_ps(1.44269504088896341f)),
                                      _MM_FROUND_TO_NEAREST_INT | _MM_FROUND_NO_EXC);
    __m256 r = _mm256_fnmadd_ps(n, _mm256_set1_ps(0.693359375f), x);
    r = _mm256_fnmadd_ps(n, _mm256_set1_ps(-2.12194440e-4f), r);
    __m256 p = _mm256_fmadd_ps(_mm256_set1_ps(1.9875691500e-4f), r, _mm256_set1_ps(1.3981999507e-3f));
    p = _mm256_fmadd_ps(p, r, _mm256_set1_ps(8.3334519073e-3f));
    p = _mm256_fmadd_ps(p, r, _mm256_set1_ps(4.1665795894e-2f));
    p = _mm256_fmadd_ps(p, r, _mm256_set1_ps(1.6666665459e-1f));
    p = _mm256_fmadd_ps(p, r, _mm256_set1_ps(5.0000001201e-1f));
    p = _mm256_fmadd_ps(p, _mm256_mul_ps(r, r), _mm256_add_ps(r, _mm256_set1_ps(1.0f)));
    const __m256i exponent = _mm256_add_epi32(_mm256_cvtps_epi32(n), _mm256_set1_epi32(127));
    return _mm256_mul_ps(p, _mm256_castsi256_ps(_mm256_slli_epi32(exponent, 23)));
}

template <bool Swiglu> void gate(float * a, const float * b, int64_t n) {
    constexpr int64_t chunk = 16384;
    parallel_for(avx2::tiles(n, chunk), [&](int64_t c) {
        for (int64_t i = c * chunk; i < std::min(n, (c + 1) * chunk); i += 8) {
            const __m256i m = lanes(n - i);
            const __m256 x = _mm256_maskload_ps(a + i, m), y = _mm256_maskload_ps(b + i, m);
            const __m256 e = exp_ps(_mm256_sub_ps(_mm256_setzero_ps(), Swiglu ? x : y));
            const __m256 v = _mm256_div_ps(x, _mm256_add_ps(_mm256_set1_ps(1.0f), e));
            _mm256_maskstore_ps(a + i, m, Swiglu ? _mm256_mul_ps(v, y) : v);
        }
    });
}

void attention(const float * q, int64_t n_q, const float * k, const float * v, int64_t n_kv, int64_t heads,
               int64_t dim, float scale, float * y) {
    constexpr int64_t batch = 4;
    const int64_t width = heads * dim, padded = avx2::tiles(n_kv, 8) * 8;
    if (!n_kv) {
        std::fill_n(y, n_q * width, 0.0f);
        return;
    }
#ifdef _WIN32
    // Twenty DiT heads leave workers idle on a 32-thread CPU. Share the packed keys and values between
    // query ranges and keep each group of eight keys contiguous in the inner product's read order.
    const int64_t panel = dim * padded;
    thread_local std::vector<float> scratch;
    std::vector<float> local;
    const size_t count = 2 * heads * panel;
    constexpr size_t max_floats = (16 << 20) / sizeof(float);
    auto & space = count <= max_floats ? scratch : local;
    if (space.size() < count) space.resize(count);
    float * data = space.data();
    parallel_for(heads, [&](int64_t h) {
        float * kt = data + h * 2 * panel, * values = kt + panel;
        for (int64_t j = 0; j < padded; j += 8) {
            for (int64_t l = 0; l < 8; l++) {
                const float * row = j + l < n_kv ? k + (j + l) * width + h * dim : nullptr;
                for (int64_t d = 0; d < dim; d++) kt[j * dim + d * 8 + l] = row ? row[d] : 0.0f;
            }
        }
        for (int64_t j = 0; j < n_kv; j++) std::copy_n(v + j * width + h * dim, dim, values + j * dim);
    });
    constexpr int64_t span = 16;
    static_assert(span % batch == 0);
    const int64_t chunks = avx2::tiles(n_q, span);
    parallel_for(heads * chunks, [&](int64_t job) {
        const int64_t h = job % heads, start = job / heads * span;
        const float * kt = data + h * 2 * panel, * values = kt + panel;
        thread_local std::vector<float> scores;
        if ((int64_t) scores.size() < batch * padded) scores.resize(batch * padded);
        for (int64_t r = start; r < std::min(n_q, start + span); r += batch) {
#else
    parallel_for(heads, [&](int64_t h) {
        std::vector<float> kt(dim * padded), values(n_kv * dim), scores(batch * padded);
        for (int64_t j = 0; j < n_kv; j++) {
            for (int64_t d = 0; d < dim; d++) kt[d * padded + j] = k[j * width + h * dim + d];
            std::copy_n(v + j * width + h * dim, dim, values.data() + j * dim);
        }
        for (int64_t r = 0; r < n_q; r += batch) {
#endif
            const int64_t nr = std::min(batch, n_q - r);
            const float * qr[batch];
            for (int u = 0; u < batch; u++) qr[u] = q + (r + u % nr) * width + h * dim;
            for (int64_t j = 0; j < padded; j += 8) {
                __m256 sums[batch]{};
                for (int64_t d = 0; d < dim; d++) {
#ifdef _WIN32
                    const __m256 key = _mm256_loadu_ps(&kt[j * dim + d * 8]);
#else
                    const __m256 key = _mm256_loadu_ps(&kt[d * padded + j]);
#endif
                    for (int u = 0; u < batch; u++) sums[u] = _mm256_fmadd_ps(_mm256_set1_ps(qr[u][d]), key, sums[u]);
                }
                for (int u = 0; u < nr; u++) _mm256_storeu_ps(&scores[u * padded + j], _mm256_mul_ps(sums[u], _mm256_set1_ps(scale)));
            }
            for (int u = 0; u < nr; u++) {
                float * s = &scores[u * padded];
                const __m256 most = _mm256_set1_ps(*std::max_element(s, s + n_kv));
                for (int64_t j = 0; j < padded; j += 8) _mm256_storeu_ps(s + j, exp_ps(_mm256_sub_ps(_mm256_loadu_ps(s + j), most)));
                double sum = 0;
                for (int64_t j = 0; j < n_kv; j++) sum += s[j];
                const __m256 inv = _mm256_set1_ps((float) (1.0 / sum));
                float * out = y + (r + u) * width + h * dim;
                int64_t d = 0;
#ifdef _WIN32
                for (; d + 64 <= dim; d += 64) {
                    __m256 acc[8]{};
                    for (int64_t j = 0; j < n_kv; j++) {
                        const __m256 p = _mm256_set1_ps(s[j]);
                        const float * row = values + j * dim + d;
                        for (int i = 0; i < 8; i++) acc[i] = _mm256_fmadd_ps(p, _mm256_loadu_ps(row + 8 * i), acc[i]);
                    }
                    for (int i = 0; i < 8; i++) _mm256_storeu_ps(out + d + 8 * i, _mm256_mul_ps(acc[i], inv));
                }
#endif
                for (; d + 32 <= dim; d += 32) {
                    __m256 acc[4]{};
                    for (int64_t j = 0; j < n_kv; j++) {
                        const __m256 p = _mm256_set1_ps(s[j]);
                        const float * row = &values[j * dim + d];
                        for (int i = 0; i < 4; i++) acc[i] = _mm256_fmadd_ps(p, _mm256_loadu_ps(row + 8 * i), acc[i]);
                    }
                    for (int i = 0; i < 4; i++) _mm256_storeu_ps(out + d + 8 * i, _mm256_mul_ps(acc[i], inv));
                }
                for (; d < dim; d += 8) {
                    const __m256i m = lanes(dim - d);
                    __m256 acc = _mm256_setzero_ps();
                    for (int64_t j = 0; j < n_kv; j++) {
                        acc = _mm256_fmadd_ps(_mm256_set1_ps(s[j]), _mm256_maskload_ps(&values[j * dim + d], m), acc);
                    }
                    _mm256_maskstore_ps(out + d, m, _mm256_mul_ps(acc, inv));
                }
            }
        }
    });
}

}  // namespace

Kernels avx2_kernels(bool vnni) {
    return {vnni ? "avx2+avx-vnni" : "avx2", Precision::F32, avx2::pack,
            vnni ? avx2::conv1d<true> : avx2::conv1d<false>,
            vnni ? avx2::conv_transpose<true> : avx2::conv_transpose<false>,
            snake, attention, gate<true>, gate<false>};
}

}  // namespace irodori
