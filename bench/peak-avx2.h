#pragma once

#include <cstdint>

float fma_avx2(int64_t iters);
float vnni_avx2(int64_t iters);
float read_sum(const float * p, int64_t n);
