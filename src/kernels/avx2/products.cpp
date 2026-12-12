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
    std::vector<float> zeros;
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
    constexpr int64_t cols = F == Format::Int8 ? kIntCols : kCols;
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
        if constexpr (cols == 16) b[r] = _mm256_loadu_ps(bias + 8);
    }
    for (const auto & term : p.terms) {
        const int64_t panel = term.tap * tiles(w.out, cols) + col / cols;
        const int64_t base = row + term.offset;
        if (base >= p.t || base + nr <= 0) continue;
        if constexpr (F == Format::Int8) {
            const int64_t nb = tiles(w.in, kBlock), at = panel * nb * cols;
            Blocks block;
            block.count = nb;
            block.w = static_cast<const int8_t *>(w.values) + at * kBlock;
            block.weights = w.scales.data() + at;
            block.sums = w.sums.data() + at;
            for (int r = 0; r < kRows; r++) {
                const int64_t src = base + r;
                const bool valid = r < nr && src >= 0 && src < p.t;
                block.x[r] = p.in.bytes.data() + (valid ? src * nb * kBlock : 0);
                block.scales[r] = valid ? p.in.scales.data() + src * nb : p.zeros.data();
            }
            accumulate<Vnni>(block, a);
        } else {
            using W = std::conditional_t<F == Format::F32, float, uint16_t>;
            const W * wp = static_cast<const W *>(w.values) + panel * w.in * cols;
            const float * x[kRows];
            for (int r = 0; r < kRows; r++) {
                const int64_t src = base + r;
                x[r] = r < nr && src >= 0 && src < p.t ? p.in.x + src * w.in : p.zeros.data();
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
        float * out = p.y + (row + r) * p.stride + col;
        float * dst = nc == cols ? out : tail;
        _mm256_storeu_ps(dst, a[r]);
        if constexpr (cols == 16) _mm256_storeu_ps(dst + 8, b[r]);
        if (nc < cols) std::copy_n(tail, nc, out);
    }
}

template <bool Vnni>
void run(const float * x, int64_t t, const Packed & w, const float * bias, int64_t dilation, int64_t stride, float * y) {
    if (!t || !w.out) return;
#ifdef _WIN32
    // Products on a thread never overlap. Keep small quantization buffers across DiT layers and codec tiles.
    thread_local Input scratch;
    Input local;
    constexpr int64_t max_blocks = (2 << 20) / kBlock;
    Input & input = w.format == Format::Int8 && t * tiles(w.in, kBlock) <= max_blocks ? scratch : local;
    input.prepare(x, t, w, Vnni);
#else
    const Input input(x, t, w, Vnni);
#endif
    const int64_t phases = stride ? stride : 1;
    const int64_t cols = w.format == Format::Int8 ? kIntCols : kCols;
    const int64_t panels = tiles(w.out, cols);
    std::vector<Product> products;
    for (int64_t phase = 0; phase < phases; phase++) {
        Product p{w, input, bias, y + phase * w.out, t, phases * w.out, {}, std::vector<float>(w.in)};
        for (int64_t tap = 0; tap < w.k; tap++) {
            if (stride) {
                // The input frame at offset d contributes when phase = d * stride + tap - padding.
                const int64_t delta = phase + stride / 2 - tap;
                if (delta % stride == 0) p.terms.push_back({tap, delta / stride});
            } else {
                p.terms.push_back({tap, tap * dilation - (w.k - 1) * dilation / 2});
            }
        }
        products.push_back(std::move(p));
    }
    const int64_t chunks = tiles(t, 96);
    const int64_t per = tiles(panels, tiles(6LL * threads(), phases * chunks));
    const int64_t groups = tiles(panels, per);
    parallel_for(phases * chunks * groups, [&](int64_t job) {
        const auto & p = products[job / groups / chunks];
        const int64_t start = job / groups % chunks * 96, first = job % groups * per;
        for (int64_t panel = first; panel < std::min(panels, first + per); panel++) {
            for (int64_t row = start; row < std::min(t, start + 96); row += kRows) {
                const int64_t col = panel * cols;
                switch (w.format) {
                    case Format::F32: tile<Format::F32>(p, row, col); break;
                    case Format::F16: tile<Format::F16>(p, row, col); break;
                    case Format::BF16: tile<Format::BF16>(p, row, col); break;
                    case Format::Int8: tile<Format::Int8, Vnni>(p, row, col); break;
                }
            }
        }
    });
}

}  // namespace

template <bool Vnni>
void conv1d(const float * x, int64_t t, const Packed & w, const float * bias, int64_t dilation, float * y) {
    run<Vnni>(x, t, w, bias, dilation, 0, y);
}

template <bool Vnni>
void conv_transpose(const float * x, int64_t t, const Packed & w, const float * bias, int64_t stride, float * y) {
    run<Vnni>(x, t, w, bias, 0, stride, y);
}

template void conv1d<true>(const float *, int64_t, const Packed &, const float *, int64_t, float *);
template void conv1d<false>(const float *, int64_t, const Packed &, const float *, int64_t, float *);
template void conv_transpose<true>(const float *, int64_t, const Packed &, const float *, int64_t, float *);
template void conv_transpose<false>(const float *, int64_t, const Packed &, const float *, int64_t, float *);

}  // namespace irodori::avx2
