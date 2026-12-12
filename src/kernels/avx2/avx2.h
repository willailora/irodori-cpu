#pragma once

#include "kernels.h"

namespace irodori::avx2 {

constexpr int64_t kCols = 16, kIntCols = 8, kRows = 6;
static_assert(kRows == 6, "the unrolled products use six rows");

inline int64_t tiles(int64_t n, int64_t width) { return (n + width - 1) / width; }

void pack(const Source & w, Format format, Packed & p);

template <bool Vnni>
void conv1d(const float * x, int64_t t, const Packed & w, const float * bias, int64_t dilation, float * y);

template <bool Vnni>
void conv_transpose(const float * x, int64_t t, const Packed & w, const float * bias, int64_t stride, float * y);

}  // namespace irodori::avx2
