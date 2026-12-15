#include <immintrin.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <stdexcept>
#include <string>

#include "avx2.h"
#include "parallel.h"

namespace irodori::avx2 {

__m256i lanes(int64_t n) {
    return _mm256_cmpgt_epi32(_mm256_set1_epi32((int) std::min<int64_t>(8, n)), _mm256_setr_epi32(0, 1, 2, 3, 4, 5, 6, 7));
}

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

// When the next operation quantizes, even a one-ulp approximation can change a byte.
// Use the CRT's float math for these lanes, keeping the surrounding arithmetic vectorized.
template <typename Fn> inline __m256 map8(__m256 x, Fn fn) {
    alignas(32) float a[8];
    _mm256_store_ps(a, x);
    for (float & v : a) v = fn(v);
    return _mm256_load_ps(a);
}

template <bool Exact> void snake_row(const float * x, float * y, int64_t dim, const Snake & s) {
    int64_t i = 0;
    for (; i + 8 <= dim; i += 8) {
        const __m256 v = _mm256_loadu_ps(x + i);
        const __m256 a = _mm256_mul_ps(v, _mm256_loadu_ps(s.alpha + i));
        const __m256 z = Exact ? map8(a, [](float t) { return std::sin(t); }) : sin_ps(a);
        const __m256 b = _mm256_mul_ps(z, z), inv = _mm256_loadu_ps(s.inv_alpha + i);
        _mm256_storeu_ps(y + i, Exact ? _mm256_add_ps(v, _mm256_mul_ps(b, inv)) : _mm256_fmadd_ps(b, inv, v));
    }
    for (; i < dim; i++) {
        const float z = std::sin(x[i] * s.alpha[i]);
        y[i] = x[i] + z * z * s.inv_alpha[i];
    }
}

template <bool Exact> void snake(const float * x, float * y, int64_t t, int64_t c, const float * alpha, const float * inv) {
    parallel_for(tiles(t, kChunk), [&](int64_t chunk) {
        for (int64_t r = chunk * kChunk; r < std::min(t, (chunk + 1) * kChunk); r++) {
            snake_row<Exact>(x + r * c, y + r * c, c, {alpha, inv});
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

template <bool Exact> __m256 exponential(__m256 x) {
    if constexpr (Exact) return map8(x, [](float t) { return std::exp(t); });
    return exp_ps(x);
}

template <bool Swiglu, bool Exact> void gate(float * a, const float * b, int64_t n) {
    constexpr int64_t chunk = 8192;
    parallel_for(tiles(n, chunk), [&](int64_t c) {
        const __m256 one = _mm256_set1_ps(1);
        for (int64_t i = c * chunk; i < std::min(n, (c + 1) * chunk); i += 8) {
            const __m256i m = lanes(n - i);
            const __m256 x = _mm256_maskload_ps(a + i, m), y = _mm256_maskload_ps(b + i, m);
            const __m256 e = exponential<Exact>(_mm256_sub_ps(_mm256_setzero_ps(), Swiglu ? x : y));
            const __m256 den = _mm256_add_ps(one, e);
            const __m256 z = Swiglu ? _mm256_mul_ps(_mm256_div_ps(x, den), y)
                                    : _mm256_mul_ps(x, _mm256_div_ps(one, den));
            _mm256_maskstore_ps(a + i, m, z);
        }
    });
}

template <bool Exact> void tanh_op(float * x, int64_t n) {
    constexpr int64_t chunk = 8192;
    parallel_for(tiles(n, chunk), [&](int64_t c) {
        for (int64_t i = c * chunk; i < std::min(n, (c + 1) * chunk); i += 8) {
            const __m256i m = lanes(n - i);
            const __m256 v = _mm256_maskload_ps(x + i, m);
            const __m256 ax = _mm256_andnot_ps(_mm256_set1_ps(-0.0f), v);
            if constexpr (Exact) {
                // tanh rounds to its argument near zero, including signed zero.
                if (!_mm256_movemask_ps(_mm256_cmp_ps(ax, _mm256_set1_ps(0.0001f), _CMP_NLT_UQ))) continue;
                _mm256_maskstore_ps(x + i, m, map8(v, [](float t) { return std::tanh(t); }));
            } else {
                const __m256 e = exp_ps(_mm256_mul_ps(ax, _mm256_set1_ps(-2.0f)));
                const __m256 one = _mm256_set1_ps(1.0f);
                const __m256 mag = _mm256_div_ps(_mm256_sub_ps(one, e), _mm256_add_ps(one, e));
                const __m256 z = _mm256_xor_ps(mag, _mm256_and_ps(v, _mm256_set1_ps(-0.0f)));
                // Avoid cancellation at the quiet end of the waveform.
                const __m256 small = _mm256_cmp_ps(ax, _mm256_set1_ps(0.125f), _CMP_LT_OQ);
                const __m256 r = _mm256_and_ps(v, small), r2 = _mm256_mul_ps(r, r);
                __m256 poly = _mm256_fmadd_ps(r2, _mm256_set1_ps(-17.0f / 315.0f), _mm256_set1_ps(2.0f / 15.0f));
                poly = _mm256_fmadd_ps(r2, poly, _mm256_set1_ps(-1.0f / 3.0f));
                const __m256 lo = _mm256_fmadd_ps(_mm256_mul_ps(r, r2), poly, r);
                const __m256 result = _mm256_blendv_ps(z, lo, small);
                _mm256_maskstore_ps(x + i, m, _mm256_blendv_ps(result, v, _mm256_cmp_ps(v, v, _CMP_UNORD_Q)));
            }
        }
    });
}

float rms(const float * x, int64_t n, float eps) {
    // Preserve the order of the double sum. Norms feed both RoPE and row quantization.
    double sum = 0;
    for (int64_t i = 0; i < n; i++) sum += (double) x[i] * x[i];
    return 1.0f / std::sqrt((float) (sum / n) + eps);
}

void modulate_row(const float * x, float * y, int64_t dim, const RmsModulate & mod) {
    const __m256 norm = _mm256_set1_ps(rms(x, dim, mod.eps));
    for (int64_t i = 0; i < dim; i += 8) {
        const __m256i m = lanes(dim - i);
        const __m256 z = _mm256_mul_ps(_mm256_maskload_ps(x + i, m), norm);
        const __m256 scale = _mm256_add_ps(_mm256_maskload_ps(mod.scale + i, m), _mm256_set1_ps(1));
        _mm256_maskstore_ps(y + i, m, _mm256_add_ps(_mm256_mul_ps(z, scale), _mm256_maskload_ps(mod.shift + i, m)));
    }
}

void modulate(const float * x, int64_t rows, int64_t dim, float eps, const float * shift, const float * scale, float * y) {
    parallel_for(rows, [&](int64_t r) { modulate_row(x + r * dim, y + r * dim, dim, {eps, shift, scale}); });
}

void rope_norm(float * q, float * k, int64_t rows, int64_t frames, int64_t heads, int64_t rotated,
               int64_t dim, float eps, const float * qw, const float * kw, const float * rope) {
    if (dim % 2) throw std::logic_error("RoPE requires pairs");
    parallel_for(rows, [&](int64_t r) {
        const float * angle = rope + (r % frames) * dim;
        auto apply = [&](float * data, const float * weight) {
            for (int64_t h = 0; h < heads; h++) {
                float * a = data + (r * heads + h) * dim;
                const float * w = weight + h * dim;
                const __m256 norm = _mm256_set1_ps(rms(a, dim, eps));
                for (int64_t d = 0; d < dim; d += 8) {
                    const __m256i m = lanes(dim - d);
                    __m256 v = _mm256_mul_ps(_mm256_mul_ps(_mm256_maskload_ps(a + d, m), norm), _mm256_maskload_ps(w + d, m));
                    if (h < rotated) {
                        const __m256 cs = _mm256_maskload_ps(angle + d, m);
                        const __m256 l = _mm256_mul_ps(v, _mm256_moveldup_ps(cs));
                        const __m256 s = _mm256_mul_ps(_mm256_permute_ps(v, 0xb1), _mm256_movehdup_ps(cs));
                        v = _mm256_addsub_ps(l, s);
                    }
                    _mm256_maskstore_ps(a + d, m, v);
                }
            }
        };
        apply(q, qw);
        if (k) apply(k, kw);
    });
}

void add_gated(float * x, const float * d, const float * g, int64_t rows, int64_t dim) {
    parallel_for(rows, [&](int64_t r) {
        for (int64_t j = 0; j < dim; j += 8) {
            const int64_t i = r * dim + j;
            const __m256i m = lanes(dim - j);
            const __m256 v = _mm256_mul_ps(_mm256_maskload_ps(d + i, m), _mm256_maskload_ps(g + j, m));
            _mm256_maskstore_ps(x + i, m, _mm256_add_ps(_mm256_maskload_ps(x + i, m), v));
        }
    });
}

// Pack each segment straight into the per-head panels. There is one softmax across all
// segments, including scaled speaker keys and values. Never normalize segments separately.
template <bool Exact>
void attention(const float * q, int64_t nq, const KvSegment * segs, int count, int64_t heads,
               int64_t dim, float scale, float * y) {
    const int64_t width = heads * dim;
    int64_t nk = 0;
    for (int i = 0; i < count; i++) nk += segs[i].len;
    if (!nk) {
        std::fill_n(y, nq * width, 0.0f);
        return;
    }
    const int64_t panel = nk * dim, padded = tiles(nk, 8) * 8;
    thread_local std::vector<float> storage;
    if ((int64_t) storage.size() < 2 * heads * panel) storage.resize(2 * heads * panel);
    float * data = storage.data();
    parallel_for(heads, [&](int64_t h) {
        float * keys = data + h * 2 * panel, * values = keys + panel;
        for (int i = 0; i < count; i++) {
            const auto & seg = segs[i];
            const __m256 factor = _mm256_set1_ps(seg.scale);
            for (int64_t j = 0; j < seg.len; j++, keys += dim, values += dim) {
                const int64_t off = j * width + h * dim;
                int64_t d = 0;
                for (; d + 8 <= dim; d += 8) {
                    _mm256_storeu_ps(keys + d, _mm256_mul_ps(_mm256_loadu_ps(seg.k + off + d), factor));
                    _mm256_storeu_ps(values + d, _mm256_mul_ps(_mm256_loadu_ps(seg.v + off + d), factor));
                }
                for (; d < dim; d++) {
                    keys[d] = seg.k[off + d] * seg.scale;
                    values[d] = seg.v[off + d] * seg.scale;
                }
            }
        }
    });
    constexpr int64_t batch = 4;
    parallel_for(heads * tiles(nq, batch), [&](int64_t job) {
        const int64_t h = job % heads, r = job / heads * batch, nr = std::min(nq - r, batch);
        const float * keys = data + h * 2 * panel, * values = keys + panel;
        thread_local std::vector<float> scores;
        if ((int64_t) scores.size() < batch * padded) scores.resize(batch * padded);
        const float * qr[batch];
        for (int u = 0; u < batch; u++) qr[u] = q + (r + u % nr) * width + h * dim;
        for (int64_t j = 0; j < nk; j++) {
            __m256 sums[batch]{};
            const float * key = keys + j * dim;
            int64_t d = 0;
            for (; d + 8 <= dim; d += 8) {
                const __m256 v = _mm256_loadu_ps(key + d);
                for (int u = 0; u < batch; u++) {
                    const __m256 a = _mm256_loadu_ps(qr[u] + d);
                    sums[u] = Exact ? _mm256_add_ps(sums[u], _mm256_mul_ps(a, v)) : _mm256_fmadd_ps(a, v, sums[u]);
                }
            }
            for (; d < dim; d++) {
                for (int u = 0; u < batch; u++) sums[u] = _mm256_add_ps(sums[u], _mm256_setr_ps(qr[u][d] * key[d], 0, 0, 0, 0, 0, 0, 0));
            }
            const __m256 a = _mm256_hadd_ps(sums[0], sums[1]), b = _mm256_hadd_ps(sums[2], sums[3]);
            const __m256 c = _mm256_hadd_ps(a, b);
            const __m128 z = _mm_add_ps(_mm256_castps256_ps128(c), _mm256_extractf128_ps(c, 1));
            float w[4];
            _mm_storeu_ps(w, _mm_mul_ps(z, _mm_set1_ps(scale)));
            for (int u = 0; u < batch; u++) scores[u * padded + j] = w[u];
        }
        for (int u = 0; u < nr; u++) {
            float * s = scores.data() + u * padded;
            const __m256 most = _mm256_set1_ps(*std::max_element(s, s + nk));
            std::fill(s + nk, s + padded, _mm_cvtss_f32(_mm256_castps256_ps128(most)));
            for (int64_t j = 0; j < nk; j += 8) _mm256_storeu_ps(s + j, exponential<Exact>(_mm256_sub_ps(_mm256_loadu_ps(s + j), most)));
            double sum = 0;
            for (int64_t j = 0; j < nk; j++) sum += s[j];
            const float inv = (float) (1.0 / sum);
            for (int64_t j = 0; j < nk; j++) s[j] *= inv;
            float * out = y + (r + u) * width + h * dim;
            int64_t d = 0;
            for (; d + 64 <= dim; d += 64) {
                __m256 acc[8]{};
                for (int64_t j = 0; j < nk; j++) {
                    const __m256 w = _mm256_set1_ps(s[j]);
                    for (int i = 0; i < 8; i++) {
                        const __m256 v = _mm256_loadu_ps(values + j * dim + d + i * 8);
                        acc[i] = Exact ? _mm256_add_ps(acc[i], _mm256_mul_ps(w, v)) : _mm256_fmadd_ps(w, v, acc[i]);
                    }
                }
                for (int i = 0; i < 8; i++) _mm256_storeu_ps(out + d + i * 8, acc[i]);
            }
            for (; d < dim; d += 8) {
                const __m256i m = lanes(dim - d);
                __m256 acc = _mm256_setzero_ps();
                for (int64_t j = 0; j < nk; j++) {
                    const __m256 v = _mm256_maskload_ps(values + j * dim + d, m);
                    acc = _mm256_add_ps(acc, _mm256_mul_ps(_mm256_set1_ps(s[j]), v));
                }
                _mm256_maskstore_ps(out + d, m, acc);
            }
        }
    });
}

}  // namespace irodori::avx2

namespace irodori {

Kernels avx2_kernels(bool vnni, Precision p) {
    // IRODORI_EXACT=1 makes int8 follow the plain kernels' float arithmetic (the C runtime's sin, exp and tanh, no FMA),
    // so that a whole synthesis gives plain's PCM; it is for checks and is slower, so the default takes the fast paths.
    const char * exact_env = std::getenv("IRODORI_EXACT");
    const bool exact = p == Precision::Int8 && exact_env && std::string(exact_env) == "1";
    Kernels k{};
    k.name = vnni ? "avx2+avx-vnni" : "avx2";
    k.precision = p;
    avx2::set_products(k, vnni, exact);
    k.snake = exact ? avx2::snake<true> : avx2::snake<false>;
    k.attention = exact ? avx2::attention<true> : avx2::attention<false>;
    k.swiglu = exact ? avx2::gate<true, true> : avx2::gate<true, false>;
    k.sigmoid_gate = exact ? avx2::gate<false, true> : avx2::gate<false, false>;
    k.tanh = exact ? avx2::tanh_op<true> : avx2::tanh_op<false>;
    k.rms_norm_modulate = avx2::modulate;
    k.qk_norm_rope = avx2::rope_norm;
    k.add_gated = avx2::add_gated;
    return k;
}

}  // namespace irodori
