// Derived in 2026 by willailora from 0.1.7's bench/peak.cpp for the Windows (MSVC) build, which cannot build the GCC
// target attributes and inline assembly bench/peak.cpp has since 0.2.0; see the Windows section of README.md.
// The host's peak on 1 to N threads: float32 FMA, the BF16 dot product (vdpbf16ps) and the VNNI one (vpdpbusd) on
// 512-bit registers, and the bandwidth of reading memory far larger than the caches. The MSVC build measures
// 256-bit FMA and AVX-VNNI on AVX2 hosts. One JSON line per thread count:
//
//   peak [threads]
//
// An FMA is 2 operations per lane (16 lanes); vdpbf16ps 4 (32 products summed in pairs into 16 lanes), vpdpbusd 8
// (64 byte products summed in fours). Each thread runs 12 independent chains, more than the latency times the ports.

#include <immintrin.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

#ifdef _MSC_VER
#include "kernels/cpu.h"
#include "peak-avx2.h"
#endif

namespace {

constexpr int kChains = 12;
constexpr int64_t kIters = 20'000'000;

double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

template <typename F> double on_threads(int n, F && f) {
    std::atomic<int> ready{0};
    std::atomic<bool> go{false};
    std::vector<std::thread> pool;
    for (int i = 0; i < n; i++) {
        pool.emplace_back([&, i] {
            ready++;
            while (!go) {
            }
            f(i);
        });
    }
    while (ready < n) {
    }
    const double t0 = now();
    go = true;
    for (std::thread & t : pool) t.join();
    return now() - t0;
}

#ifdef _MSC_VER
thread_local volatile float g_sink;
#else
volatile float g_sink;

__attribute__((target("avx512f"))) void fma_chains() {
    __m512 a[kChains], b = _mm512_set1_ps(0.999f), c = _mm512_set1_ps(1e-7f);
    for (int j = 0; j < kChains; j++) a[j] = _mm512_set1_ps((float) j);
    for (int64_t i = 0; i < kIters; i++) {
        for (int j = 0; j < kChains; j++) a[j] = _mm512_fmadd_ps(a[j], b, c);
    }
    __m512 s = a[0];
    for (int j = 1; j < kChains; j++) s = _mm512_add_ps(s, a[j]);
    g_sink = _mm512_reduce_add_ps(s);
}

__attribute__((target("avx512f,avx512bf16"))) void bf16_chains() {
    __m512 a[kChains];
    const __m512bh b = (__m512bh) _mm512_set1_epi16(0x3f80), c = (__m512bh) _mm512_set1_epi16(0x3380);
    for (int j = 0; j < kChains; j++) a[j] = _mm512_set1_ps((float) j);
    for (int64_t i = 0; i < kIters; i++) {
        for (int j = 0; j < kChains; j++) a[j] = _mm512_dpbf16_ps(a[j], b, c);
    }
    __m512 s = a[0];
    for (int j = 1; j < kChains; j++) s = _mm512_add_ps(s, a[j]);
    g_sink = _mm512_reduce_add_ps(s);
}

__attribute__((target("avx512f,avx512vnni"))) void vnni_chains() {
    __m512i a[kChains];
    const __m512i b = _mm512_set1_epi8(1), c = _mm512_set1_epi8(-1);
    for (int j = 0; j < kChains; j++) a[j] = _mm512_set1_epi32(j);
    for (int64_t i = 0; i < kIters; i++) {
        for (int j = 0; j < kChains; j++) a[j] = _mm512_dpbusd_epi32(a[j], b, c);
    }
    __m512i s = a[0];
    for (int j = 1; j < kChains; j++) s = _mm512_add_epi32(s, a[j]);
    g_sink = (float) _mm512_reduce_add_epi32(s);
}

__attribute__((target("avx512f"))) float read_sum(const float * p, int64_t n) {
    __m512 s0 = _mm512_setzero_ps(), s1 = s0, s2 = s0, s3 = s0;
    for (int64_t i = 0; i + 64 <= n; i += 64) {
        s0 = _mm512_add_ps(s0, _mm512_loadu_ps(p + i));
        s1 = _mm512_add_ps(s1, _mm512_loadu_ps(p + i + 16));
        s2 = _mm512_add_ps(s2, _mm512_loadu_ps(p + i + 32));
        s3 = _mm512_add_ps(s3, _mm512_loadu_ps(p + i + 48));
    }
    return _mm512_reduce_add_ps(_mm512_add_ps(_mm512_add_ps(s0, s1), _mm512_add_ps(s2, s3)));
}

#endif

}  // namespace

int main(int argc, char ** argv) {
    const int most = argc > 1 ? std::atoi(argv[1]) : (int) std::thread::hardware_concurrency();
#ifdef _MSC_VER
    const auto cpu = irodori::cpu_features();
    if (!cpu.avx2) {
        std::fprintf(stderr, "the CPU lacks AVX2, FMA or F16C\n");
        return 1;
    }
    const bool vnni = cpu.avx_vnni;
    std::fprintf(stderr, "measuring AVX2 FMA%s with 256-bit registers\n", vnni ? " and AVX-VNNI" : "");
#else
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f")) {
        std::fprintf(stderr, "the CPU lacks AVX-512F\n");
        return 1;
    }
    const bool bf16 = __builtin_cpu_supports("avx512bf16"), vnni = __builtin_cpu_supports("avx512vnni");
#endif
    // 1 GiB, read 4 times by each thread's share.
    const int64_t n = (int64_t) 1 << 28;
    std::vector<float> memory((size_t) n, 1.0f);
    std::vector<int> counts;
    for (int t = 1; t < most; t *= 2) counts.push_back(t);
    counts.push_back(most);
    for (int threads : counts) {
#ifdef _MSC_VER
        const double ops = (double) threads * kIters * kChains * 8;
        const double fma = 2 * ops / on_threads(threads, [](int) { g_sink = fma_avx2(kIters); }) / 1e9;
        const double dp = 0;
        const double vn = vnni ? 8 * ops / on_threads(threads, [](int) { g_sink = vnni_avx2(kIters); }) / 1e9 : 0;
#else
        const double ops = (double) threads * kIters * kChains * 16;
        const double fma = 2 * ops / on_threads(threads, [](int) { fma_chains(); }) / 1e9;
        const double dp = bf16 ? 4 * ops / on_threads(threads, [](int) { bf16_chains(); }) / 1e9 : 0;
        const double vn = vnni ? 8 * ops / on_threads(threads, [](int) { vnni_chains(); }) / 1e9 : 0;
#endif
        const int64_t share = n / threads;
        const double read = on_threads(threads, [&](int i) {
            float s = 0;
            for (int pass = 0; pass < 4; pass++) {
                // Else the compiler reads once for the four passes, which give the same sum.
#ifdef _MSC_VER
                _ReadWriteBarrier();
#else
                asm volatile("" ::: "memory");
#endif
                s += read_sum(memory.data() + i * share, share);
            }
            g_sink = s;
        });
        std::printf("{\"threads\":%d,\"fma_f32_gflops\":%.1f,\"dpbf16_gflops\":%.1f,\"vnni_gops\":%.1f,\"read_gbps\":%.1f}\n", threads, fma, dp, vn,
                    4.0 * n * sizeof(float) / read / 1e9);
    }
}
