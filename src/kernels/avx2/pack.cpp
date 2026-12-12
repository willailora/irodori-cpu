#include <immintrin.h>

#include <algorithm>
#include <cstring>
#include <stdexcept>

#include "avx2.h"
#include "numeric.h"
#include "parallel.h"

namespace irodori::avx2 {
namespace {

void expand(const Source & w, int64_t r, float * row) {
    if (w.type == DType::F32) {
        std::copy_n(static_cast<const float *>(w.data) + r * w.in, w.in, row);
    } else if (w.type == DType::F16) {
        const auto * h = static_cast<const uint16_t *>(w.data) + r * w.in;
        int64_t i = 0;
        for (; i + 8 <= w.in; i += 8) _mm256_storeu_ps(row + i, _mm256_cvtph_ps(_mm_loadu_si128((const __m128i *) (h + i))));
        for (; i < w.in; i++) row[i] = f16_to_f32(h[i]);
    } else {
        const auto * b = static_cast<const Q8Block *>(w.data) + r * w.in / kBlock;
        for (int64_t i = 0; i < w.in; i += kBlock, ++b) {
            const __m256 d = _mm256_set1_ps(f16_to_f32(b->d));
            for (int j = 0; j < kBlock; j += 8) {
                const __m128i q = _mm_loadl_epi64((const __m128i *) (b->q + j));
                _mm256_storeu_ps(row + i + j, _mm256_mul_ps(d, _mm256_cvtepi32_ps(_mm256_cvtepi8_epi32(q))));
            }
        }
    }
}

}  // namespace

// A panel holds consecutive output channels for each input, or four consecutive bytes per channel for vpdpbusd.
void pack(const Source & w, Format format, Packed & p) {
    if (format == Format::F32 && w.type != DType::F32) throw std::logic_error("an F32 weight is packed from F32 alone");
    if (w.type == DType::Q8_0 && w.in % kBlock) throw std::logic_error("Q8_0 rows need whole blocks");
    p.format = format;
    p.in = w.in;
    p.out = w.out;
    p.k = w.k;
    const int64_t cols = format == Format::Int8 ? kIntCols : kCols;
    const int64_t ot = tiles(w.out, cols), nb = tiles(w.in, kBlock), rows = w.k * ot * cols;
    if (format == Format::Int8) {
        p.store.assign((size_t) (rows * nb * kBlock), 0);
        p.scales.assign((size_t) (rows * nb), 0.0f);
        p.sums.assign(p.scales.size(), 0);
    } else {
        p.store.assign((size_t) (rows * w.in) * (format == Format::F32 ? 4 : 2), 0);
    }
    parallel_for(w.k * ot, [&](int64_t panel) {
        const int64_t first = panel % ot * cols;
        std::vector<float> row((size_t) w.in);
        for (int64_t c = 0; c < cols && first + c < w.out; c++) {
            const int64_t r = panel / ot * w.out + first + c;
            const int64_t at = panel * w.in * cols + c;
            if (format == Format::F32) {
                const auto * src = static_cast<const float *>(w.data) + r * w.in;
                auto * dst = reinterpret_cast<float *>(p.store.data()) + at;
                for (int64_t i = 0; i < w.in; i++) dst[i * kCols] = src[i];
            } else if (format == Format::F16 && w.type == DType::F16) {
                const auto * src = static_cast<const uint16_t *>(w.data) + r * w.in;
                auto * dst = reinterpret_cast<uint16_t *>(p.store.data()) + at;
                for (int64_t i = 0; i < w.in; i++) dst[i * kCols] = src[i];
            } else if (format != Format::Int8) {
                expand(w, r, row.data());
                auto * dst = reinterpret_cast<uint16_t *>(p.store.data()) + at;
                int64_t i = 0;
                if (format == Format::F16) {
                    for (; i + 8 <= w.in; i += 8) {
                        alignas(16) uint16_t h[8];
                        _mm_store_si128((__m128i *) h, _mm256_cvtps_ph(_mm256_loadu_ps(row.data() + i), _MM_FROUND_TO_NEAREST_INT));
                        for (int j = 0; j < 8; j++) dst[(i + j) * kCols] = h[j];
                    }
                }
                for (; i < w.in; i++) dst[i * kCols] = format == Format::BF16 ? bf16_bits(row[i]) : f16_bits(row[i]);
            } else {
                if (w.type != DType::Q8_0) expand(w, r, row.data());
                for (int64_t j = 0; j < nb; j++) {
                    const int64_t block = (panel * nb + j) * kIntCols;
                    int8_t quantized[kBlock];
                    const int8_t * q = quantized;
                    if (w.type == DType::Q8_0) {
                        const Q8Block & b = static_cast<const Q8Block *>(w.data)[r * nb + j];
                        p.scales[block + c] = f16_to_f32(b.d);
                        q = b.q;
                    } else {
                        p.scales[block + c] = quantize_block(row.data() + j * kBlock, std::min(kBlock, w.in - j * kBlock), quantized);
                    }
                    auto * dst = p.store.data() + block * kBlock + c * 4;
                    int32_t sum = 0;
                    for (int i = 0; i < kBlock; i++) sum += q[i];
                    for (int i = 0; i < kBlock; i += 4) std::memcpy(dst + i * kIntCols, q + i, 4);
                    p.sums[block + c] = 128 * sum;
                }
            }
        }
    });
    p.values = p.store.data();
}

}  // namespace irodori::avx2
