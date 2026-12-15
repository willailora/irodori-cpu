#include <algorithm>
#include <stdexcept>
#include <type_traits>
#include <utility>

#include "input.h"
#include "int8.h"

namespace irodori::avx2 {
namespace {

struct Term {
    int64_t tap, offset;
};

struct Product {
    const Packed & w;
    const Input & in;
    const float * bias;
    float * y;
    int64_t t, stride;
    std::vector<Term> terms;
    const float * zeros;
    int64_t from = 0;
};

template <Format F, typename W> inline __m256 load(const W * p) {
    if constexpr (F == Format::F32) {
        return _mm256_loadu_ps(p);
    } else {
        const __m128i h = _mm_loadu_si128((const __m128i *) p);
        if constexpr (F == Format::F16) return _mm256_cvtph_ps(h);
        return _mm256_castsi256_ps(_mm256_slli_epi32(_mm256_cvtepu16_epi32(h), 16));
    }
}

template <Format F, bool Vnni = false> void tile(const Product & p, int64_t row, int64_t col) {
    const Packed & w = p.w;
    constexpr int64_t cols = kCols;
    static_assert(kRows == 6 && kCols == 16 && kChunk % kRows == 0);
    const int64_t nr = std::min(kRows, p.t - row), nc = std::min(cols, w.out - col);
    alignas(32) float tail[cols]{};
    const float * bias = p.bias + col;
    if (nc < cols) {
        std::copy_n(bias, nc, tail);
        bias = tail;
    }
    __m256 a[kRows], b[kRows];
    for (int r = 0; r < kRows; r++) {
        a[r] = _mm256_loadu_ps(bias);
        b[r] = _mm256_loadu_ps(bias + 8);
    }
    for (const auto & term : p.terms) {
        const int64_t panel = term.tap * tiles(w.out, cols) + col / cols;
        const int64_t base = row + term.offset;
        if (base >= p.t || base + nr <= 0) continue;
        if constexpr (F == Format::Int8) {
            accumulate<Vnni>(p.in, w, panel, base, p.t, nr, a, b);
        } else {
            using W = std::conditional_t<F == Format::F32, float, uint16_t>;
            const W * wp = static_cast<const W *>(w.values) + panel * w.in * cols;
            const float * x[kRows];
            for (int r = 0; r < kRows; r++) {
                const int64_t src = base + r;
                x[r] = r < nr && src >= 0 && src < p.t ? p.in.x + src * w.in : p.zeros;
            }
            // Six rows by sixteen outputs leave four YMM registers for weights and broadcasts.
            for (int64_t i = 0; i < w.in; i++, wp += cols) {
                const __m256 lo = load<F>(wp), hi = load<F>(wp + 8);
#define FMA_ROW(r) { const __m256 v = _mm256_broadcast_ss(x[r] + i); \
    a[r] = _mm256_fmadd_ps(v, lo, a[r]); b[r] = _mm256_fmadd_ps(v, hi, b[r]); }
                FMA_ROW(0) FMA_ROW(1) FMA_ROW(2) FMA_ROW(3) FMA_ROW(4) FMA_ROW(5)
#undef FMA_ROW
            }
        }
    }
    for (int r = 0; r < nr; r++) {
        float * out = p.y + (row + r - p.from) * p.stride + col;
        float * dst = nc == cols ? out : tail;
        _mm256_storeu_ps(dst, a[r]);
        _mm256_storeu_ps(dst + 8, b[r]);
        if (nc < cols) std::copy_n(tail, nc, out);
    }
}

// The last decoder convolution has only one output. Vectorize along its input channels.
// In int8 mode the encoders' unrounded projections use this reduction order as well.
template <Format F, bool Vnni>
void contiguous(const Product & p, int64_t begin, int64_t end, int64_t first, int64_t last) {
    const Packed & w = p.w;
    for (int64_t o = first; o < last; o++) {
        for (int64_t row = begin; row < end; row++) {
            float y = p.bias[o];
            for (auto term : p.terms) {
                const int64_t src = row + term.offset, idx = term.tap * w.out + o;
                if (src < 0 || src >= p.t) continue;
                if constexpr (F == Format::Int8) {
                    const int8_t * x = p.in.bytes + src * p.in.padded;
                    const int8_t * v = static_cast<const int8_t *>(w.values) + idx * p.in.padded;
                    __m256i a = _mm256_setzero_si256();
                    for (int64_t i = 0; i < p.in.padded; i += 32) {
                        a = dot<Vnni>(a, _mm256_loadu_si256((const __m256i *) (x + i)), _mm256_loadu_si256((const __m256i *) (v + i)));
                    }
                    __m128i b = _mm_add_epi32(_mm256_castsi256_si128(a), _mm256_extracti128_si256(a, 1));
                    b = _mm_add_epi32(b, _mm_srli_si128(b, 8));
                    b = _mm_add_epi32(b, _mm_srli_si128(b, 4));
                    const int32_t sum = _mm_cvtsi128_si32(b) + (Vnni ? w.sums[idx] : 0);
                    const float scale = w.scales[idx] * p.in.scales[src];
                    y = _mm_cvtss_f32(_mm_fmadd_ss(_mm_set_ss((float) sum), _mm_set_ss(scale), _mm_set_ss(y)));
                } else {
                    using W = std::conditional_t<F == Format::F32, float, uint16_t>;
                    const W * v = static_cast<const W *>(w.values) + idx * w.in;
                    const float * x = p.in.x + src * w.in;
                    __m256 a = _mm256_setzero_ps();
                    int64_t i = 0;
                    for (; i + 8 <= w.in; i += 8) a = _mm256_add_ps(a, _mm256_mul_ps(_mm256_loadu_ps(x + i), load<F>(v + i)));
                    if (i < w.in) {
                        alignas(32) float sums[8];
                        _mm256_store_ps(sums, a);
                        for (; i < w.in; i++) {
                            float wi;
                            if constexpr (F == Format::F32) wi = v[i];
                            else if constexpr (F == Format::F16) wi = f16_to_f32(v[i]);
                            else wi = bf16_value(v[i]);
                            sums[0] += x[i] * wi;
                        }
                        a = _mm256_load_ps(sums);
                    }
                    y += sum8(a);
                }
            }
            p.y[(row - p.from) * p.stride + o] = y;
        }
    }
}

template <Format F, bool Vnni, bool Exact>
void rows(const Product & p, int64_t begin, int64_t end, int64_t first, int64_t last) {
    if (p.w.out == 1 || (Exact && F != Format::Int8)) {
        contiguous<F, Vnni>(p, begin, end, first * kCols, std::min(last * kCols, p.w.out));
        return;
    }
    for (int64_t j = first; j < last; j++) {
        for (int64_t r = begin; r < end; r += kRows) tile<F, Vnni>(p, r, j * kCols);
    }
}

template <bool Vnni, bool Exact>
void run_rows(const Product & p, int64_t begin, int64_t end, int64_t first, int64_t last) {
    switch (p.w.format) {
        case Format::F32: rows<Format::F32, false, Exact>(p, begin, end, first, last); break;
        case Format::F16: rows<Format::F16, false, Exact>(p, begin, end, first, last); break;
        case Format::BF16: rows<Format::BF16, false, Exact>(p, begin, end, first, last); break;
        case Format::Int8: rows<Format::Int8, Vnni, false>(p, begin, end, first, last); break;
    }
}

Product make_product(const Input & in, int64_t t, const Packed & w, const float * bias, float * y,
                     int64_t dilation, const float * zeros, int64_t stride = 0, int64_t phase = 0) {
    Product p{w, in, bias, y, t, stride ? stride * w.out : w.out, {}, zeros};
    p.terms.reserve(stride ? 2 : w.k);
    // Always visit taps in increasing order, including the second half of the phases.
    for (int64_t tap = 0; tap < w.k; tap++) {
        if (stride) {
            const int64_t delta = phase + stride / 2 - tap;
            if (delta % stride == 0) p.terms.push_back({tap, delta / stride});
        } else {
            p.terms.push_back({tap, tap * dilation - (w.k - 1) * dilation / 2});
        }
    }
    return p;
}

template <bool Vnni, bool Exact>
void run(const float * x, int64_t t, const LinearOut * outs, int n, int64_t dilation, int64_t stride,
         const Snake * snake, const RmsModulate * mod, float * work) {
    if (t <= 0 || n <= 0) return;
    thread_local Input in;
    const Packed & w = *outs[0].w;
    in.prepare<Vnni, Exact>(x, t, w, snake, mod, work);
    const int64_t phases = stride ? stride : 1;
    auto input_format = [](Format f) { return f == Format::F16 ? Format::F32 : f; };
    const std::vector<float> zeros(w.in);
    std::vector<Product> products;
    int64_t total = 0;
    for (int j = 0; j < n; j++) {
        const auto & o = outs[j];
        if (o.w->in != w.in || input_format(o.w->format) != input_format(w.format)) throw std::logic_error("incompatible linear group");
        for (int64_t phase = 0; phase < phases; phase++) {
            products.push_back(make_product(in, t, *o.w, o.bias, o.y + phase * o.w->out, dilation, zeros.data(), stride, phase));
            total += tiles(o.w->out, kCols);
        }
    }
    if (!total) return;
    struct Job { const Product * p; int64_t begin, end, first, last; };
    std::vector<Job> jobs;
    const int64_t workers = in_parallel() ? 1 : threads();
    const int64_t chunk = w.k == 1 && total >= workers * 4 ? t : kChunk;
    const int64_t per = workers == 1 ? total : tiles(total * tiles(t, chunk), workers * 8);
    for (const auto & p : products) {
        const int64_t panels = tiles(p.w.out, kCols);
        for (int64_t i = 0; i < t; i += chunk) {
            for (int64_t j = 0; j < panels; j += per) {
                jobs.push_back({&p, i, std::min(i + chunk, t), j, std::min(j + per, panels)});
            }
        }
    }
    parallel_for((int64_t) jobs.size(), [&](int64_t i) {
        const auto & j = jobs[i];
        run_rows<Vnni, Exact>(*j.p, j.begin, j.end, j.first, j.last);
    });
}

// Keep both projections and the skip add together for each 96-frame range. The first
// snake sees the entire input (including the dilated neighbours) before any row is replaced.
template <bool Vnni, bool Exact>
float * residual_units(float * x, int64_t t, const ResidualUnit * units, int count, float * work) {
    thread_local Input input;
    for (int j = 0; j < count; j++) {
        const auto & u = units[j];
        const Packed & a = *u.conv1, & b = *u.conv2;
        if (b.k != 1 || a.out != b.in || b.out != a.in) throw std::logic_error("invalid residual projections");
        input.prepare<Vnni, Exact>(x, t, a, &u.snake1, nullptr, work);
        const std::vector<float> zeros(std::max(a.in, b.in));
        const auto first = make_product(input, t, a, u.bias1, nullptr, u.dilation, zeros.data());
        parallel_for(tiles(t, kChunk), [&](int64_t index) {
            thread_local Scratch<float> hidden, delta;
            thread_local Input inner;
            const int64_t r = index * kChunk, n = std::min(kChunk, t - r);
            auto p = first;
            p.y = hidden.get(n * a.out);
            p.from = r;
            run_rows<Vnni, Exact>(p, r, r + n, 0, tiles(a.out, kCols));
            inner.prepare<Vnni, Exact>(p.y, n, b, &u.snake2, nullptr, p.y);
            auto q = make_product(inner, n, b, u.bias2, delta.get(n * b.out), 1, zeros.data());
            run_rows<Vnni, Exact>(q, 0, n, 0, tiles(b.out, kCols));
            float * out = x + r * b.out;
            int64_t i = 0;
            for (; i + 8 <= n * b.out; i += 8) {
                _mm256_storeu_ps(out + i, _mm256_add_ps(_mm256_loadu_ps(out + i), _mm256_loadu_ps(q.y + i)));
            }
            for (; i < n * b.out; i++) out[i] += q.y[i];
        });
    }
    return x;
}

template <bool Vnni, bool Exact> void install(Kernels & k) {
    k.pack = pack<Exact>;
    k.conv1d = [](const float * x, int64_t t, const Packed & w, const float * b, int64_t d, float * y) {
        const LinearOut out{&w, b, y};
        run<Vnni, Exact>(x, t, &out, 1, d, 0, nullptr, nullptr, nullptr);
    };
    k.linear_group = [](const float * x, int64_t t, const LinearOut * outs, int n, const RmsModulate * mod, float * work) {
        run<Vnni, Exact>(x, t, outs, n, 1, 0, nullptr, mod, work);
    };
    k.conv_transpose = [](const float * x, int64_t t, const Packed & w, const float * b, int64_t s, float * y) {
        const LinearOut out{&w, b, y};
        run<Vnni, Exact>(x, t, &out, 1, 0, s, nullptr, nullptr, nullptr);
    };
    k.snake_conv1d = [](const float * x, int64_t t, const Snake & pre, float * work, const Packed & w,
                       const float * b, int64_t d, float * y) {
        const LinearOut out{&w, b, y};
        run<Vnni, Exact>(x, t, &out, 1, d, 0, &pre, nullptr, work);
    };
    k.snake_conv_transpose = [](const float * x, int64_t t, const Snake & pre, float * work, const Packed & w,
                               const float * b, int64_t s, float * y) {
        const LinearOut out{&w, b, y};
        run<Vnni, Exact>(x, t, &out, 1, 0, s, &pre, nullptr, work);
    };
    k.residual_units = residual_units<Vnni, Exact>;
}

}  // namespace

void set_products(Kernels & k, bool vnni, bool exact) {
    if (vnni) exact ? install<true, true>(k) : install<true, false>(k);
    else exact ? install<false, true>(k) : install<false, false>(k);
}

}  // namespace irodori::avx2
